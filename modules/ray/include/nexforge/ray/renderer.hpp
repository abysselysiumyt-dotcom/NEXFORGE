// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/core/image.hpp"
#include "nexforge/core/math.hpp"
#include "nexforge/core/result.hpp"
#include "nexforge/geometry/mesh_data.hpp"
#include "nexforge/platform/vulkan_surface.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nf::ray {

enum class GpuType { Discrete, Integrated, Virtual, Software, Other };

[[nodiscard]] std::string_view to_string(GpuType type);

struct GpuInfo {
    std::uint32_t index = 0; ///< Pass this to RendererDesc::gpu_index.
    std::string name;
    GpuType type = GpuType::Other;
    std::string api_version;
    std::uint64_t device_memory_bytes = 0;
    /// Empty when NEXFORGE can use this GPU, otherwise what it lacks.
    std::string rejection_reason;
};

struct Extent {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    friend bool operator==(const Extent&, const Extent&) = default;
};

/// Linear-light colour.
struct Colour {
    float r = 0.0F;
    float g = 0.0F;
    float b = 0.0F;
    float a = 1.0F;
};

enum class Validation {
    Off,
    IfAvailable, ///< Warn and continue when the validation layer is missing.
    Required,    ///< Fail when the validation layer is missing.
};

struct RendererDesc {
    std::string application_name = "NEXFORGE";
    /// What to present to. Null renders offscreen. Must outlive the renderer.
    const platform::VulkanSurfaceProvider* surface = nullptr;
    Validation validation = Validation::Off;
    bool vsync = true;
    /// Overrides automatic selection.
    std::optional<std::uint32_t> gpu_index;
};

struct MeshTag;
/// Refers to a mesh that a Renderer owns. Use it only with that renderer.
using MeshHandle = Handle<MeshTag>;

struct DrawItem {
    MeshHandle mesh;
    Mat4 transform;                ///< Object to world space. May mirror and scale unevenly.
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Linear light. Multiplied with the vertex colours.
    bool lit = true;               ///< Unlit objects show their colour unchanged.
};

struct FrameInput {
    /// Output size in pixels. For a window, its current framebuffer size.
    Extent extent;
    Colour clear_colour;
    /// World to clip space, for example from OrbitCamera::view_projection().
    Mat4 view_projection;
    /// What to draw, in any order. Only used during the call.
    std::span<const DrawItem> draws;
};

enum class FrameOutcome {
    Rendered,
    Skipped, ///< Nothing to draw to right now, for example a minimised window.
};

struct RendererStats {
    std::uint64_t frames_rendered = 0;
    std::uint64_t target_rebuilds = 0; ///< Swapchain or offscreen target re-creations.
    std::size_t meshes = 0;            ///< Created and not destroyed.
    bool validation_active = false;
    std::uint64_t validation_errors = 0;
    std::uint64_t validation_warnings = 0;
};

/// Lists the GPUs in this machine, including ones NEXFORGE cannot use.
[[nodiscard]] Result<std::vector<GpuInfo>> list_gpus();

/// Draws frames of opaque meshes with a fixed preview light.
/// Use from one thread at a time.
class Renderer {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Renderer>> create(const RendererDesc& desc);

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    /// Waits for the GPU to finish before releasing anything.
    ~Renderer();

    /// Copies a mesh to the GPU and waits for it, so do this while loading rather
    /// than every frame.
    [[nodiscard]] Result<MeshHandle> create_mesh(const geometry::MeshData& data);
    /// Frames already being drawn may still use the mesh; its memory is freed after.
    [[nodiscard]] Status destroy_mesh(MeshHandle mesh);

    /// Fails without drawing anything if an item's mesh does not exist.
    [[nodiscard]] Result<FrameOutcome> render(const FrameInput& input);

    /// Renders a frame, waits for it and returns its pixels. Slow: it is meant
    /// for screenshots and tests. Returns no image when the frame was skipped.
    [[nodiscard]] Result<std::optional<Image>> render_and_capture(const FrameInput& input);

    [[nodiscard]] const GpuInfo& gpu() const;
    [[nodiscard]] RendererStats stats() const;

  private:
    class Impl;
    explicit Renderer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace nf::ray
