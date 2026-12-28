// SPDX-License-Identifier: Apache-2.0
//
// A cube, a sphere and a plane that you can look at from all sides.

#include "example_app.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/orbit_camera.hpp"

#include <array>
#include <optional>

namespace {

using nf::Vec3;
using nf::platform::MouseButton;

class ShapesExample final : public nf::examples::Example {
  public:
    std::string title() const override { return "NEXFORGE shapes"; }
    std::string description() const override {
        return "Draws a cube, a sphere and a plane.\n\n"
               "Left drag       Orbit\n"
               "Right drag      Pan (the middle button works too)\n"
               "Mouse wheel     Zoom";
    }

    nf::Status setup(nf::ray::Renderer& renderer) override {
        const std::array meshes{
            renderer.create_mesh(nf::geometry::make_plane(8.0F, 8.0F)),
            renderer.create_mesh(nf::geometry::make_cube(1.0F)),
            renderer.create_mesh(nf::geometry::make_sphere(0.6F)),
        };
        for (std::size_t i = 0; i < meshes.size(); ++i) {
            if (!meshes[i]) {
                return meshes[i].error();
            }
            draws_[i].mesh = meshes[i].value();
        }
        draws_[0].colour = {0.32F, 0.34F, 0.38F};
        draws_[1].colour = {0.90F, 0.28F, 0.05F};
        draws_[1].transform = nf::translation({-0.9F, 0.5F, 0.0F}) *
                              nf::rotation({0.0F, 1.0F, 0.0F}, nf::radians(25.0F));
        draws_[2].colour = {0.05F, 0.38F, 0.65F};
        draws_[2].transform = nf::translation({0.9F, 0.6F, 0.0F});
        return {};
    }

    void on_event(const nf::platform::Event& event, nf::ray::Extent extent) override {
        if (const auto* button = std::get_if<nf::platform::MouseButtonChanged>(&event)) {
            if (button->pressed) {
                dragging_ = button->button;
            } else if (dragging_ == button->button) {
                dragging_.reset();
            }
        } else if (const auto* scroll = std::get_if<nf::platform::MouseScrolled>(&event)) {
            camera_.zoom(scroll->steps);
        } else if (const auto* move = std::get_if<nf::platform::MouseMoved>(&event)) {
            drag(*move, extent);
        }
    }

    nf::ray::FrameInput frame(nf::ray::Extent extent) override {
        const float aspect = extent.height == 0 ? 1.0F
                                                : static_cast<float>(extent.width) /
                                                      static_cast<float>(extent.height);
        return {extent, {0.045F, 0.055F, 0.075F, 1.0F}, camera_.view_projection(aspect), draws_};
    }

  private:
    void drag(nf::platform::MouseMoved position, nf::ray::Extent extent) {
        if (dragging_ && extent.height != 0) {
            const auto height = static_cast<float>(extent.height);
            const float right = (position.x - mouse_.x) / height;
            const float down = (position.y - mouse_.y) / height;
            if (dragging_ == MouseButton::Left) {
                // Dragging over the full height of the window turns by half a circle.
                camera_.orbit(-right * nf::radians(180.0F), down * nf::radians(180.0F));
            } else {
                camera_.pan(right, down);
            }
        }
        mouse_ = position;
    }

    std::array<nf::ray::DrawItem, 3> draws_;
    nf::scene::OrbitCamera camera_{
        {0.0F, 0.45F, 0.0F}, 5.0F, nf::radians(30.0F), nf::radians(22.0F)};
    std::optional<MouseButton> dragging_;
    nf::platform::MouseMoved mouse_;
};

} // namespace

int main(int argc, char** argv) {
    ShapesExample example;
    return nf::examples::run_example(argc, argv, example);
}
