// SPDX-License-Identifier: Apache-2.0
#include "nexforge/physics/world.hpp"

#include "nexforge/core/log.hpp"

// Has to come first.
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <tuple>

namespace nf::physics {
namespace {

// Two layers, so that fixed bodies are not tested against each other.
constexpr JPH::ObjectLayer fixed_layer = 0;
constexpr JPH::ObjectLayer moving_layer = 1;

class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
  public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer));
    }
};

class LayerVsBroadPhase final : public JPH::ObjectVsBroadPhaseLayerFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
        return a == moving_layer || b != JPH::BroadPhaseLayer(0);
    }
};

class LayerPairs final : public JPH::ObjectLayerPairFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        return a == moving_layer || b == moving_layer;
    }
};

constexpr JPH::uint max_bodies = 65536;
constexpr JPH::uint max_contacts = 65536;
/// Smaller things are treated as this large, since Jolt needs some thickness.
constexpr float least_half_size = 0.001F;
/// Beyond these, 32-bit numbers are too coarse for collisions.
constexpr float greatest_size = 10'000.0F;
constexpr float greatest_distance = 100'000.0F;

#ifdef JPH_ENABLE_ASSERTS
bool assertion_failed(const char* expression, const char* message, const char* file,
                      JPH::uint line) {
    log::error("physics", "{}:{}: {} {}", file, line, expression, message ? message : "");
    // The program ends now, so do not rely on anybody showing the log.
    std::fprintf(stderr, "Jolt: %s:%u: %s %s\n", file, line, expression, message ? message : "");
    return true;
}
#endif

/// Things that Jolt keeps for the whole program.
void prepare_jolt() {
    static const bool done = [] {
        JPH::RegisterDefaultAllocator();
        JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = assertion_failed;)
        JPH::Factory::sInstance = new JPH::Factory(); // Lives until the program ends.
        JPH::RegisterTypes();
        return true;
    }();
    (void)done;
}

JPH::Vec3 to_jolt(Vec3 v) { return {v.x, v.y, v.z}; }
JPH::Quat to_jolt(Quat q) { return JPH::Quat(q.x, q.y, q.z, q.w).Normalized(); }
Vec3 from_jolt(JPH::Vec3 v) { return {v.GetX(), v.GetY(), v.GetZ()}; }

Error problem(std::string_view what) { return make_error(ErrorCode::InvalidArgument, "{}", what); }

Result<JPH::ShapeRefC> finish(const JPH::ShapeSettings& settings) {
    const auto result = settings.Create();
    if (result.HasError()) {
        return problem(std::string_view(result.GetError().c_str(), result.GetError().size()));
    }
    return JPH::ShapeRefC(result.Get());
}

Result<JPH::ShapeRefC> make_box(Vec3 half_size) {
    const Vec3 half{std::max(half_size.x, least_half_size), std::max(half_size.y, least_half_size),
                    std::max(half_size.z, least_half_size)};
    // Slightly round edges make collisions faster. The size stays the same.
    const float rounding =
        std::min(JPH::cDefaultConvexRadius * 0.4F, std::min({half.x, half.y, half.z}) * 0.5F);
    return finish(JPH::BoxShapeSettings(to_jolt(half), rounding));
}

/// A box around the points, for ones that have no volume.
Result<JPH::ShapeRefC> make_box_around(const std::vector<Vec3>& points) {
    Vec3 low = points.front();
    Vec3 high = low;
    for (const Vec3 p : points) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    auto box = make_box((high - low) * 0.5F);
    if (!box) {
        return box;
    }
    JPH::StaticCompoundShapeSettings placed;
    placed.AddShape(to_jolt((low + high) * 0.5F), JPH::Quat::sIdentity(), box.value());
    return finish(placed);
}

Result<JPH::ShapeRefC> make_shape(const Collider& collider, bool moving) {
    const bool finite = is_finite(collider.half_size) && std::isfinite(collider.radius) &&
                        std::ranges::all_of(collider.points, [](Vec3 p) { return is_finite(p); });
    if (!finite) {
        return problem("A collider has numbers that are not finite");
    }
    const auto reach = [](Vec3 v) {
        return std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
    };
    if (reach(collider.half_size) > greatest_size || collider.radius > greatest_size ||
        reach(collider.pose.position) > greatest_size ||
        std::ranges::any_of(collider.points, [&](Vec3 p) { return reach(p) > greatest_size; })) {
        return problem("It is larger than 10 km");
    }
    switch (collider.type) {
    case Collider::Type::Box:
        return make_box(collider.half_size);
    case Collider::Type::Sphere:
        return finish(JPH::SphereShapeSettings(std::max(collider.radius, least_half_size)));
    case Collider::Type::Hull: {
        if (collider.points.empty()) {
            return problem("A hull needs points");
        }
        JPH::Array<JPH::Vec3> points;
        points.reserve(collider.points.size());
        for (const Vec3 p : collider.points) {
            points.push_back(to_jolt(p));
        }
        auto hull = finish(JPH::ConvexHullShapeSettings(points, 0.01F));
        // Jolt accepts flat hulls, but not for things that move fast.
        const bool solid = hull && hull.value()->GetInnerRadius() >= least_half_size * 0.5F;
        return solid ? hull : make_box_around(collider.points);
    }
    case Collider::Type::Mesh: {
        if (moving) {
            return problem("Only fixed bodies can have the shape of a mesh");
        }
        JPH::VertexList vertices;
        for (const Vec3 p : collider.points) {
            vertices.push_back({p.x, p.y, p.z});
        }
        JPH::IndexedTriangleList triangles;
        for (std::size_t i = 0; i + 2 < collider.indices.size(); i += 3) {
            const std::uint32_t a = collider.indices[i];
            const std::uint32_t b = collider.indices[i + 1];
            const std::uint32_t c = collider.indices[i + 2];
            if (std::max({a, b, c}) >= collider.points.size()) {
                return problem("A mesh uses points that it does not have");
            }
            triangles.push_back({a, b, c, 0});
        }
        JPH::MeshShapeSettings settings(std::move(vertices), std::move(triangles));
        settings.Sanitize(); // Removes triangles without an area.
        if (settings.mIndexedTriangles.empty()) {
            return problem("A mesh has no surface");
        }
        return finish(settings);
    }
    }
    return problem("Unknown kind of collider");
}

} // namespace

class World::Impl {
  public:
    Impl() : memory_(16 * 1024 * 1024), jobs_(JPH::cMaxPhysicsJobs) {
        system_.Init(max_bodies, 0, max_contacts, max_contacts, layers_, layer_vs_broad_phase_,
                     layer_pairs_);
        system_.SetGravity({0.0F, -gravity, 0.0F});
        JPH::PhysicsSettings settings = system_.GetPhysicsSettings();
        // Resting things sink in by this much, which is visible at the default of 2 cm.
        settings.mPenetrationSlop = 0.003F;
        system_.SetPhysicsSettings(settings);
    }
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    ~Impl() {
        JPH::BodyIDVector all;
        system_.GetBodies(all);
        for (const JPH::BodyID id : all) {
            bodies().RemoveBody(id);
            bodies().DestroyBody(id);
        }
    }

    Result<BodyHandle> add(const BodyDesc& desc) {
        if (desc.colliders.empty()) {
            return problem("A body needs a collider");
        }
        if (!is_finite(desc.pose.position) || !(desc.mass > 0.0F) || !std::isfinite(desc.mass) ||
            !(desc.friction >= 0.0F) || !(desc.bounce >= 0.0F)) {
            return problem("A body has a position, mass, friction or bounce that is not valid");
        }
        const Vec3 place = desc.pose.position;
        if (std::max({std::abs(place.x), std::abs(place.y), std::abs(place.z)}) >
            greatest_distance) {
            return problem("It is more than 100 km away");
        }
        JPH::StaticCompoundShapeSettings compound;
        for (const Collider& collider : desc.colliders) {
            const auto shape = make_shape(collider, desc.moving);
            if (!shape) {
                return shape.error();
            }
            compound.AddShape(to_jolt(collider.pose.position), to_jolt(collider.pose.rotation),
                              shape.value());
        }
        const auto shape = finish(compound);
        if (!shape) {
            return shape.error();
        }
        JPH::BodyCreationSettings settings(shape.value(), to_jolt(desc.pose.position),
                                           to_jolt(desc.pose.rotation),
                                           desc.moving   ? JPH::EMotionType::Dynamic
                                           : desc.driven ? JPH::EMotionType::Kinematic
                                                         : JPH::EMotionType::Static,
                                           desc.moving || desc.driven ? moving_layer : fixed_layer);
        settings.mFriction = desc.friction;
        settings.mRestitution = desc.bounce;
        // Jolt slows everything down a little by default, as if there were air.
        settings.mLinearDamping = 0.0F;
        settings.mAngularDamping = 0.05F;
        if (desc.moving) {
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = desc.mass;
            // Fast things must not pass through thin ones.
            settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
        }
        const JPH::BodyID id = bodies().CreateAndAddBody(
            settings, desc.moving || desc.driven ? JPH::EActivation::Activate
                                                 : JPH::EActivation::DontActivate);
        if (id.IsInvalid()) {
            return make_error(ErrorCode::Unsupported, "There are more than {} bodies", max_bodies);
        }
        return handles_.insert(id);
    }

    void step(float seconds) {
        if (!optimised_) {
            system_.OptimizeBroadPhase();
            optimised_ = true;
        }
        const JPH::EPhysicsUpdateError error = system_.Update(seconds, 1, &memory_, &jobs_);
        if (error != JPH::EPhysicsUpdateError::None && !warned_) {
            warned_ = true;
            log::warning("physics", "Too many things touch at once. Some of it is ignored.");
        }
    }

    JPH::BodyID find(BodyHandle body) const {
        const JPH::BodyID* id = handles_.find(body);
        NF_VERIFY(id != nullptr, "the body does not exist");
        return *id;
    }
    JPH::BodyInterface& bodies() { return system_.GetBodyInterface(); }
    const JPH::BodyLockInterface& locks() const { return system_.GetBodyLockInterface(); }

  private:
    // The system keeps references to the first three.
    BroadPhaseLayers layers_;
    LayerVsBroadPhase layer_vs_broad_phase_;
    LayerPairs layer_pairs_;
    JPH::TempAllocatorImplWithMallocFallback memory_;
    // One thread is enough so far, see docs/project/BUILD_STATUS.md. Jolt's own thread pool
    // runs out of jobs when its threads do not get to run between many quick steps.
    JPH::JobSystemSingleThreaded jobs_;
    JPH::PhysicsSystem system_;
    HandlePool<JPH::BodyID, BodyTag> handles_;
    bool optimised_ = false;
    bool warned_ = false;
};

World::World(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
World::~World() = default;

Result<std::unique_ptr<World>> World::create() {
    if (!JPH::VerifyJoltVersionID()) {
        return make_error(ErrorCode::Unsupported, "Jolt Physics was built with other options");
    }
    prepare_jolt();
    return std::unique_ptr<World>(new World(std::make_unique<Impl>()));
}

Result<BodyHandle> World::add(const BodyDesc& desc) { return impl_->add(desc); }
void World::move(BodyHandle body, const Pose& pose, float seconds) {
    impl_->bodies().MoveKinematic(impl_->find(body), to_jolt(pose.position), to_jolt(pose.rotation),
                                  seconds);
}

void World::place(BodyHandle body, const Pose& pose) {
    const JPH::BodyID id = impl_->find(body);
    impl_->bodies().SetLinearAndAngularVelocity(id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
    impl_->bodies().SetPositionAndRotation(id, to_jolt(pose.position), to_jolt(pose.rotation),
                                           JPH::EActivation::Activate);
}

void World::step(float seconds) { impl_->step(seconds); }

Pose World::pose(BodyHandle body) const {
    JPH::RVec3 position;
    JPH::Quat rotation;
    impl_->bodies().GetPositionAndRotation(impl_->find(body), position, rotation);
    return {from_jolt(position),
            {rotation.GetX(), rotation.GetY(), rotation.GetZ(), rotation.GetW()}};
}

Vec3 World::velocity(BodyHandle body) const {
    return from_jolt(impl_->bodies().GetLinearVelocity(impl_->find(body)));
}

void World::set_velocity(BodyHandle body, Vec3 velocity) {
    impl_->bodies().SetLinearVelocity(impl_->find(body), to_jolt(velocity));
}

float World::volume(BodyHandle body) const {
    const JPH::RefConst<JPH::Shape> shape = impl_->bodies().GetShape(impl_->find(body));
    return shape->MustBeStatic() ? 0.0F : std::max(shape->GetVolume(), 0.0F);
}

namespace {

/// Total and below the surface.
std::pair<float, float> volumes(const JPH::Body& body, const Fluid& fluid, JPH::Vec3& centre) {
    float total = 0.0F;
    float below = 0.0F;
    if (!body.GetShape()->MustBeStatic()) {
        body.GetSubmergedVolume(to_jolt(fluid.surface), to_jolt(normalise(fluid.normal)), total,
                                below, centre);
    }
    return {total, std::clamp(below, 0.0F, std::max(total, 0.0F))};
}

} // namespace

float World::volume_below(BodyHandle body, const Fluid& fluid) const {
    const JPH::BodyLockRead lock(impl_->locks(), impl_->find(body));
    JPH::Vec3 centre = JPH::Vec3::sZero();
    return lock.Succeeded() ? volumes(lock.GetBody(), fluid, centre).second : 0.0F;
}

float World::float_in(BodyHandle handle, const Fluid& fluid, float seconds, bool wake) {
    const JPH::BodyID id = impl_->find(handle);
    float below = 0.0F;
    {
        const JPH::BodyLockWrite lock(impl_->locks(), id);
        if (!lock.Succeeded()) {
            return 0.0F;
        }
        JPH::Body& body = lock.GetBody();
        JPH::Vec3 centre = JPH::Vec3::sZero();
        float total = 0.0F;
        std::tie(total, below) = volumes(body, fluid, centre);
        if (below <= 0.0F || !body.IsDynamic()) {
            return below;
        }
        if (body.IsActive()) {
            // Very light things would jump out of the water in one step. So they float as if
            // they had at least a twentieth of its density.
            constexpr float most = 20.0F;
            const float lift = std::min(
                fluid.density * total * body.GetMotionProperties()->GetInverseMass(), most);
            constexpr float linear_drag = 0.5F;
            constexpr float angular_drag = 0.05F;
            body.ApplyBuoyancyImpulse(total, below, centre, lift, linear_drag, angular_drag,
                                      to_jolt(fluid.velocity), {0.0F, -gravity, 0.0F}, seconds);
            // Waves that it makes carry its energy away. Without this it would bob for minutes.
            const float part = below / total;
            if (lift > 1.0F && std::abs(lift * part - 1.0F) > 0.02F) {
                // It floats, but at the turning point of its way up or down, and may look at rest.
                body.ResetSleepTimer();
            }
            const float slower = std::exp(-0.9F * part * seconds);
            const JPH::Vec3 flow = to_jolt(fluid.velocity);
            body.SetLinearVelocity(flow + (body.GetLinearVelocity() - flow) * slower);
            body.SetAngularVelocity(body.GetAngularVelocity() * std::exp(-1.5F * part * seconds));
        }
    }
    if (wake) {
        impl_->bodies().ActivateBody(id);
    }
    return below;
}

bool World::sleeping(BodyHandle body) const { return !impl_->bodies().IsActive(impl_->find(body)); }

} // namespace nf::physics
