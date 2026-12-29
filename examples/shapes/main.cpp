// SPDX-License-Identifier: Apache-2.0
//
// Shows a scene file, which you can look at from all sides.

#include "example_app.hpp"

#include "nexforge/core/log.hpp"
#include "nexforge/platform/system.hpp"
#include "nexforge/project/asset_library.hpp"
#include "nexforge/project/project.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <filesystem>
#include <memory>
#include <optional>

namespace {

using nf::Vec3;
using nf::platform::MouseButton;

class ShapesExample final : public nf::examples::Example {
  public:
    std::string title() const override { return "NEXFORGE shapes"; }
    std::string description() const override {
        return "Shows a scene. Name a .nfscene file to open that instead of the default.\n\n"
               "Left drag       Orbit\n"
               "Right drag      Pan (the middle button works too)\n"
               "Mouse wheel     Zoom";
    }

    nf::Status set_file(const std::filesystem::path& file) override {
        file_ = file;
        return {};
    }

    nf::Status setup(nf::ray::Renderer& renderer) override {
        if (file_.empty()) {
            const auto directory = nf::platform::executable_directory();
            if (!directory) {
                return directory.error();
            }
            file_ = directory.value() / "shapes.nfscene";
        }
        auto scene = nf::scene::load_scene(file_);
        if (!scene) {
            return scene.error();
        }
        scene_ = std::move(scene).value();
        nf::log::info("shapes", "Opened {} with {} entities", nf::display_path(file_),
                      scene_.size());

        auto scene_renderer = nf::SceneRenderer::create(renderer);
        if (!scene_renderer) {
            return scene_renderer.error();
        }
        scene_renderer_ = std::move(scene_renderer).value();
        if (const auto folder = nf::project::Project::find_folder(file_)) {
            scene_renderer_->models().set_finder([library = nf::project::AssetLibrary(*folder)](
                                                     nf::AssetId id) { return library.find(id); });
        }
        return {};
    }

    void teardown() override { scene_renderer_.reset(); }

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
        const auto picture = scene_renderer_->collect(scene_);
        nf::ray::FrameInput input{
            extent, {0.045F, 0.055F, 0.075F, 1.0F}, camera_.view_projection(aspect), picture.draws};
        input.lighting = picture.lighting;
        return input;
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

    std::filesystem::path file_;
    nf::scene::Scene scene_;
    std::unique_ptr<nf::SceneRenderer> scene_renderer_;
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
