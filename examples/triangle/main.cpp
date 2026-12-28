// SPDX-License-Identifier: Apache-2.0
//
// The smallest NEXFORGE program that draws something: one triangle.

#include "example_app.hpp"

#include <array>

namespace {

class TriangleExample final : public nf::examples::Example {
  public:
    std::string title() const override { return "NEXFORGE triangle"; }
    std::string description() const override { return "Draws one coloured triangle."; }

    nf::Status setup(nf::ray::Renderer& renderer) override {
        // Without a camera, positions are in Vulkan clip space: X and Y go from -1
        // to 1, and +Y points down.
        const nf::Vec3 normal{0.0F, 0.0F, 1.0F};
        const auto mesh = renderer.create_mesh({{
                                                    {{0.0F, -0.6F, 0.5F}, normal, {1, 0, 0}},
                                                    {{-0.6F, 0.6F, 0.5F}, normal, {0, 0, 1}},
                                                    {{0.6F, 0.6F, 0.5F}, normal, {0, 1, 0}},
                                                },
                                                {0, 1, 2}});
        if (!mesh) {
            return mesh.error();
        }
        draws_[0].mesh = mesh.value();
        draws_[0].lit = false;
        return {};
    }

    nf::ray::FrameInput frame(nf::ray::Extent extent) override {
        return {extent, {0.01F, 0.012F, 0.02F, 1.0F}, {}, draws_};
    }

  private:
    std::array<nf::ray::DrawItem, 1> draws_;
};

} // namespace

int main(int argc, char** argv) {
    TriangleExample example;
    return nf::examples::run_example(argc, argv, example);
}
