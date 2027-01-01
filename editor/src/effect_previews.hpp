// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nf::editor {

/// Draws small pictures of effects and materials, so that one sees what is behind a name. Each is
/// drawn once, and again when the effect changes or while it moves.
class EffectPreviews {
  public:
    static constexpr ray::Extent size{240, 168};
    static constexpr float aspect = 240.0F / 168.0F;
    using Make = std::function<std::optional<scene::Scene>()>;

    /// The renderer must outlive the previews.
    [[nodiscard]] static Result<std::unique_ptr<EffectPreviews>> create(ray::Renderer& renderer);
    EffectPreviews(const EffectPreviews&) = delete;
    EffectPreviews& operator=(const EffectPreviews&) = delete;
    ~EffectPreviews();

    /// Call for each picture that is visible, in every frame. `make` is asked for the effect
    /// when `version` is new. Nothing while the picture is not ready, or if there is none.
    [[nodiscard]] std::optional<ray::TextureHandle>
    show(const std::string& key, std::uint64_t version, bool moving, const Make& make);
    /// Adds the pictures that have to be drawn now. They must be rendered before the next call.
    void collect(float seconds, std::vector<ray::OffscreenView>& views);
    /// Something is still to be drawn, or moves.
    [[nodiscard]] bool busy() const { return busy_; }

    /// For models and pictures in effects.
    [[nodiscard]] SceneRenderer& scenes() { return *scenes_; }
    /// Draws everything anew, since files may have changed.
    void refresh();

  private:
    struct Entry {
        std::uint64_t version = 0;
        std::optional<scene::Scene> scene;
        ray::TextureHandle texture;
        Mat4 camera;
        double still_time = 0.0;
        double time = 0.0;
        bool moving = false;
        bool drawn = false;
        bool moves = true; ///< It can.
        std::uint64_t last_shown = 0;
        // What the renderer reads until the frame is drawn.
        std::vector<ray::DrawItem> draws;
        std::vector<ray::ParticleEmitter> particles;
        std::vector<ray::Light> lights;
    };

    explicit EffectPreviews(ray::Renderer& renderer) : renderer_(renderer) {}

    ray::Renderer& renderer_;
    std::unique_ptr<SceneRenderer> scenes_;
    std::map<std::string, Entry> entries_;
    std::uint64_t frame_ = 1;
    bool busy_ = false;
};

/// When an effect shows best what it is, in seconds.
[[nodiscard]] double best_moment(const scene::Scene& scene);
/// Where most of its particles are at that time.
struct EffectBounds {
    Vec3 centre;
    float radius = 1.0F;
};
[[nodiscard]] EffectBounds bounds_of(const scene::Scene& scene, double time);

} // namespace nf::editor
