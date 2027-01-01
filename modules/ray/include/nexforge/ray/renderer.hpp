// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/core/image.hpp"
#include "nexforge/core/math.hpp"
#include "nexforge/core/result.hpp"
#include "nexforge/geometry/mesh_data.hpp"
#include "nexforge/geometry/skin.hpp"
#include "nexforge/platform/vulkan_surface.hpp"

#include <array>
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

struct TextureTag;
/// Refers to a texture that a Renderer owns. Use it only with that renderer.
using TextureHandle = Handle<TextureTag>;

struct MaterialTag;
/// Refers to a set of textures that a Renderer owns. Use it only with that renderer.
using MaterialHandle = Handle<MaterialTag>;

struct ShaderTag;
/// Refers to the code of a material that a Renderer owns. Use it only with that renderer.
using ShaderHandle = Handle<ShaderTag>;

struct TextureOptions {
    /// Colours are sRGB. Everything else, such as normals and roughness, is plain numbers.
    bool srgb = true;
    /// Smaller copies for things far away. Without these they flicker.
    bool mipmaps = false;
    bool smooth = true; ///< Off shows the pixels as squares.
    Wrap wrap_u = Wrap::Clamp;
    Wrap wrap_v = Wrap::Clamp;
};

/// The pictures on a surface. All follow the glTF 2.0 material model. Leave out what is
/// not needed. Each is multiplied with the values in Surface.
struct MaterialTextures {
    TextureHandle colour = {};             ///< sRGB. Alpha is used for cut-outs.
    TextureHandle metallic_roughness = {}; ///< Roughness in green, metallic in blue.
    TextureHandle normal = {};             ///< In tangent space, with +Y up.
    TextureHandle occlusion = {};          ///< In red.
    TextureHandle emission = {};           ///< sRGB.
};

/// The most pictures that one ProgrammedMaterial can have.
inline constexpr std::size_t max_material_pictures = 11;
/// The same for numbers.
inline constexpr std::size_t max_material_values = 1024;

/// How the result of a shader is put into the picture.
enum class Blend {
    Opaque,   ///< It covers what is behind.
    Layer,    ///< Its colour is added to what is behind, of which 1 - alpha is left.
    Multiply, ///< Like a coloured filter.
};

/// What a shader needs besides its code.
struct ShaderOptions {
    /// Anything but Opaque is drawn after everything else, from back to front, and throws no
    /// shadow.
    Blend blend = Blend::Opaque;
    bool holes = false;  ///< It sets the mask, and points below the alpha_cutoff are left out.
    bool offset = false; ///< material_offset() moves the surface.
    /// It looks at a picture of everything that is opaque. Then it is drawn like a transparent
    /// one, whatever the blend is.
    bool behind = false;
    bool depth_test = true; ///< Off: is seen through everything.
    bool wireframe = false; ///< Only its edges. Ignored if the GPU cannot do it.

    [[nodiscard]] bool transparent() const { return behind || blend != Blend::Opaque; }
};

/// A material that calculates its surface itself. Of a DrawItem's Surface, only alpha_cutoff
/// and double_sided count then.
struct ProgrammedMaterial {
    ShaderHandle shader;
    std::span<const TextureHandle> pictures; ///< picture_0 and so on. White where there is none.
    std::span<const Vec4> values;            ///< What value(0) and so on give.
};

/// How a surface reacts to light.
struct Surface {
    float metallic = 0.0F;  ///< 0 for plastic, wood or skin; 1 for metals.
    float roughness = 0.6F; ///< 0 is a mirror, 1 is chalk.
    Vec3 emission;          ///< Light that the surface gives off itself.
    float normal_strength = 1.0F;
    float occlusion_strength = 1.0F;
    /// Points whose alpha is below this are not drawn.
    float alpha_cutoff = 0.0F;
    bool double_sided = false;
};

struct Light {
    enum class Type { Directional, Point } type = Type::Directional;
    Vec3 position;                     ///< Of a point light.
    Vec3 direction{0.0F, -1.0F, 0.0F}; ///< Where a directional light shines to. Length 1.
    /// Colour and strength. A white surface that faces a directional light of strength 1
    /// looks white. A point light of strength 1 does the same at a distance of 1 m, and
    /// gets weaker with the square of the distance.
    Vec3 strength{1.0F, 1.0F, 1.0F};
    /// Things throw shadows in this light. Only for directional lights, and only the
    /// strongest of those can have them. Needs a camera with perspective.
    bool shadows = false;
};

/// A layer of clouds in the sky. Heights are in metres above the ground.
struct Clouds {
    float coverage = 0.5F; ///< 0 is a clear sky, 1 is covered.
    float density = 1.0F;  ///< How little light gets through. 1 is usual.
    float height = 1500.0F;
    float thickness = 1800.0F;
    float shadows = 0.0F; ///< How dark their shadows on the ground are, from 0 to 1.
    /// How finely they are painted: their pixels for each pixel of the picture, along one
    /// side. Limited to 1920 x 1080 pixels in total.
    float detail = 0.5F;
    Vec2 drift; ///< Along X and Z. The clouds look as if the camera had moved this far.
};

/// Air around the planet, whose ground is at a height of 0. It makes the sky blue, and red
/// when the sun is low. All other light from above then comes from it, too.
struct Sky {
    /// Which of the lights is the sun and which is the moon. Both must be directional.
    /// Their strengths count above the air, which swallows more of it the lower they are.
    std::optional<std::size_t> sun = {};
    std::optional<std::size_t> moon = {};
    float brightness = 1.0F; ///< Of the sky alone.
    float stars = 1.0F;      ///< Their brightness at night.
    std::optional<Clouds> clouds = {};
};

/// Mist that gets thinner with height.
struct Fog {
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Multiplied with the light around it.
    /// At a height of 0. In a density of 0.01, 100 m let a bit more than a third through.
    float density = 0.002F;
    float falloff = 0.02F; ///< How much thinner it gets per metre up.
};

struct Lighting {
    std::span<const Light> lights;
    /// Light from all around: from above and from below. A Sky replaces both.
    Vec3 ambient_sky{0.32F, 0.34F, 0.38F};
    Vec3 ambient_ground{0.16F, 0.15F, 0.14F};
    float exposure = 1.0F; ///< Multiplies everything.
    std::optional<Sky> sky = {};
    std::optional<Fog> fog = {};
};

struct DrawItem {
    MeshHandle mesh;
    Mat4 transform;                ///< Object to world space. May mirror and scale unevenly.
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Linear light. Multiplied with the vertex colours.
    bool lit = true;               ///< Unlit objects show their colour unchanged.
    Surface surface = {};
    MaterialHandle material = {}; ///< May be left out.
    bool casts_shadow = true;
};

/// What single particles look like.
enum class ParticleLook {
    Glow,    ///< A soft light.
    Smoke,   ///< A cloud, in the light of the scene.
    Flame,   ///< Tongues of fire.
    Spark,   ///< Bright and small.
    Drop,    ///< Water or snow, in the light of the scene.
    Picture, ///< One of your own. A glow if there is none.
};

/// Makes many small pictures that fly around. Everything follows from the time, so the same
/// time always gives the same picture.
struct ParticleEmitter {
    Mat4 transform; ///< Its size changes everything in proportion.
    ParticleLook look = ParticleLook::Glow;
    double time = 0.0;      ///< In seconds, since it was switched on.
    std::uint32_t seed = 0; ///< Another number gives other particles.

    float rate = 0.0F;       ///< New ones per second.
    std::uint32_t burst = 0; ///< So many at once in the beginning.
    float duration = 1.0F;   ///< When it ends, or repeats. In seconds, like all times.
    float delay = 0.0F;
    bool repeat = true;
    float lifetime = 1.0F;
    /// The spreads say how much particles differ, from 0 to 1.
    float lifetime_spread = 0.0F;

    Vec3 area;          ///< The size of the box in which they begin.
    float angle = 0.0F; ///< Half of the cone around +Y that they fly in, in radians.
    float speed = 1.0F; ///< In metres per second.
    float speed_spread = 0.0F;
    float gravity = 0.0F;    ///< In metres per second squared. Below 0, they rise.
    float drag = 0.0F;       ///< How strongly the air slows them down, per second.
    float turbulence = 0.0F; ///< How fast they wobble, in metres per second.
    float orbit = 0.0F;      ///< How fast they circle around +Y, in radians per second.
    bool ground = false;     ///< They land at a height of 0.

    float size_start = 0.1F;
    float size_end = 0.1F;
    float size_spread = 0.0F;
    float stretch = 0.0F;                ///< Makes them as long as their way in so many seconds.
    Vec3 colour_start{1.0F, 1.0F, 1.0F}; ///< Linear light.
    Vec3 colour_middle{1.0F, 1.0F, 1.0F};
    Vec3 colour_end{1.0F, 1.0F, 1.0F};
    float opacity = 1.0F;
    float glow = 0.0F;     ///< How much light of their colour they give off.
    float additive = 0.0F; ///< 0 covers what is behind, 1 only adds light, like fire.
    float spin = 0.0F;     ///< At most, in radians per second. Then they also begin turned.
    /// For ParticleLook::Picture. It is multiplied with the colours.
    TextureHandle picture = {};
    /// A picture can hold several, in rows from the top left. Particles show them one after the
    /// other during their life.
    std::uint32_t columns = 1;
    std::uint32_t rows = 1;
};

/// One of the waves of Water. They are lines without an end.
struct WaterWave {
    Vec2 turn;           ///< Radians per metre along X and Z. Points to where it goes.
    float height = 0.0F; ///< Above the middle, in metres.
    float phase = 0.0F;  ///< At the origin of the world, in radians.
};

/// A level surface with waves, and the water below it. One sees what is solid through it. Works
/// out what it mirrors from the sky and from the picture itself, so things outside of the picture
/// are missing there.
struct Water {
    /// The longest come first. The first tall_wave_count move the surface.
    static constexpr std::size_t wave_count = 24;
    static constexpr std::size_t tall_wave_count = 12;

    Vec3 centre;           ///< Of the surface, without waves.
    Vec2 axis{1.0F, 0.0F}; ///< Where its own X axis points to, along X and Z. Length 1.
    Vec2 half_size{5.0F, 5.0F};
    float depth = 2.0F;
    bool endless = false; ///< Everywhere, and without a bottom.

    std::array<WaterWave, wave_count> waves;
    float pinch = 1.0F;       ///< How far water moves to the side, compared with its way up.
    float wave_height = 0.0F; ///< From trough to crest of the larger waves.

    Vec3 colour{0.01F, 0.09F, 0.13F}; ///< Of deep water. Linear light.
    float clarity = 5.0F;             ///< After so many metres, about a third is left.
    float foam = 0.5F;                ///< From 0 to 1.
    float light_net = 1.0F;           ///< The bright lines on the ground, from 0 to 1.

    /// Height, slopes along X and Z, and foam, in rows along its own X axis. May be empty.
    std::span<const Vec4> ripples = {};
    std::uint32_t ripple_columns = 0;
    std::uint32_t ripple_rows = 0;
    Vec2 ripple_size; ///< Half of the area around the middle that has them.
};

/// Draws a scene into a texture, which the interface can then show.
struct OffscreenView {
    TextureHandle target; ///< From create_render_texture().
    Colour clear_colour;
    Mat4 view_projection;
    std::span<const DrawItem> draws;
    /// Draws a grid of one metre squares on the ground, with the X axis in red and the Z
    /// axis in blue. Needs the position of the camera.
    std::optional<Vec3> grid_eye = {};
    std::optional<Lighting> lighting = {}; ///< See FrameInput.
    float grid_line_width = 1.0F;          ///< In pixels.
    std::span<const ParticleEmitter> particles = {};
    std::span<const Water> waters = {};
    float time = 0.0F; ///< In seconds, for materials that move.
};

struct UiVertex {
    Vec2 position; ///< Pixels from the top left.
    Vec2 uv;
    std::uint32_t colour = 0; ///< sRGB. Red is in the lowest byte, alpha in the highest.
};

struct UiCommand {
    TextureHandle texture; ///< Multiplied with the vertex colours.
    Vec2 clip_min;         ///< Nothing is drawn outside this rectangle.
    Vec2 clip_max;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::uint32_t vertex_offset = 0; ///< Added to each index.
};

struct UiDrawList {
    std::span<const UiVertex> vertices;
    std::span<const std::uint16_t> indices;
    std::span<const UiCommand> commands;
};

/// Triangles for a user interface, drawn in order over everything else.
struct UiDrawData {
    std::span<const UiDrawList> lists;
};

struct FrameInput {
    /// Output size in pixels. For a window, its current framebuffer size.
    Extent extent;
    Colour clear_colour;
    /// World to clip space, for example from OrbitCamera::view_projection().
    Mat4 view_projection;
    /// What to draw, in any order. Only used during the call.
    std::span<const DrawItem> draws;
    /// Drawn before the main picture, in order.
    std::span<const OffscreenView> offscreen_views = {};
    /// Drawn last.
    UiDrawData ui = {};
    /// Without this, a fixed light makes shapes readable.
    std::optional<Lighting> lighting = {};
    std::span<const ParticleEmitter> particles = {};
    std::span<const Water> waters = {};
    float time = 0.0F; ///< In seconds, for materials that move.
};

enum class FrameOutcome {
    Rendered,
    Skipped, ///< Nothing to draw to right now, for example a minimised window.
};

struct RendererStats {
    std::uint64_t frames_rendered = 0;
    std::uint64_t target_rebuilds = 0; ///< Swapchain or offscreen target re-creations.
    std::size_t meshes = 0;            ///< Created and not destroyed.
    std::size_t textures = 0;          ///< Created and not destroyed.
    std::size_t materials = 0;         ///< Created and not destroyed.
    std::uint64_t memory_bytes = 0;    ///< Taken for all of that and for the pictures.
    bool validation_active = false;
    std::uint64_t validation_errors = 0;
    std::uint64_t validation_warnings = 0;
};

/// What the GPU does for a frame.
enum class GpuPart {
    Sky,        ///< Its colours, which are kept until the sun moves.
    Clouds,     ///< Kept until the camera, the sun or the clouds move.
    Shadows,    ///< Drawing the scene as the sun sees it.
    Objects,    ///< Including the light on them.
    Background, ///< The sky behind them, the grid, and smoothing the edges.
    Particles,
    Interface,
    Water, ///< Including the copy of the picture that it looks at.
};
inline constexpr std::size_t gpu_part_count = 8;

/// Where the time of one frame went. All times are in milliseconds.
struct FrameReport {
    std::uint64_t frame = 0;   ///< Counted from 1.
    float prepare_time = 0.0F; ///< Work of the CPU in render().
    /// In render() as well, for the GPU to finish earlier frames and for the screen.
    float wait_time = 0.0F;
    /// Indexed by GpuPart. Nothing if this GPU cannot measure time.
    std::optional<std::array<float, gpu_part_count>> gpu_parts = {};
    std::uint32_t draw_calls = 0; ///< For objects, their shadows, particles and the interface.
    std::uint64_t triangles = 0;
};

/// Lists the GPUs in this machine, including ones NEXFORGE cannot use.
[[nodiscard]] Result<std::vector<GpuInfo>> list_gpus();

/// Draws frames of opaque meshes with physically based materials and lights.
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
    /// The same for a mesh that bones bend, with the weights of each vertex. It can have only one
    /// pose in each frame, so every object needs its own.
    [[nodiscard]] Result<MeshHandle> create_mesh(const geometry::MeshData& data,
                                                 std::span<const geometry::PointWeights> weights);
    /// How far each bone moves its points from where they are in the mesh, from the next frame
    /// on. With `shown_bone`, the colours of the vertices say how strongly they follow that bone,
    /// from blue over green to red.
    [[nodiscard]] Status set_pose(MeshHandle mesh, std::span<const Mat4> bones,
                                  std::optional<std::uint32_t> shown_bone = {});
    /// Replaces the weights. Waits for the GPU like create_mesh().
    [[nodiscard]] Status set_weights(MeshHandle mesh,
                                     std::span<const geometry::PointWeights> weights);
    /// Frames already being drawn may still use the mesh; its memory is freed after.
    [[nodiscard]] Status destroy_mesh(MeshHandle mesh);

    /// Copies an image to the GPU and waits for it.
    [[nodiscard]] Result<TextureHandle> create_texture(const Image& image,
                                                       const TextureOptions& options = {});
    /// Makes a black texture that OffscreenView can draw into. Smooth edges have no steps,
    /// and need about five times the memory.
    [[nodiscard]] Result<TextureHandle> create_render_texture(Extent extent,
                                                              bool smooth_edges = false);
    /// Works like destroy_mesh(). Fails while a material uses the texture. The interface of the
    /// next frame may still show it, since it was perhaps put together before.
    [[nodiscard]] Status destroy_texture(TextureHandle texture);

    [[nodiscard]] Result<MaterialHandle> create_material(const MaterialTextures& textures);
    /// Makes a program for materials out of GLSL. shaders/material.glsl says what it has to
    /// define and what it can use. Takes some hundredths of a second.
    [[nodiscard]] Result<ShaderHandle> create_shader(std::string_view code,
                                                     const ShaderOptions& options = {});
    /// Works like destroy_mesh(). Fails while a material uses the shader.
    [[nodiscard]] Status destroy_shader(ShaderHandle shader);
    [[nodiscard]] Result<MaterialHandle> create_material(const ProgrammedMaterial& material);
    /// Gives a programmed material other numbers, as many as it had, from the next frame on.
    [[nodiscard]] Status set_values(MaterialHandle material, std::span<const Vec4> values);
    /// Works like destroy_mesh(). The textures stay.
    [[nodiscard]] Status destroy_material(MaterialHandle material);

    /// Fails without drawing anything if a mesh, texture or material does not exist.
    [[nodiscard]] Result<FrameOutcome> render(const FrameInput& input);

    /// Renders a frame, waits for it and returns its pixels. Slow: it is meant
    /// for screenshots and tests. Returns no image when the frame was skipped.
    [[nodiscard]] Result<std::optional<Image>> render_and_capture(const FrameInput& input);

    [[nodiscard]] const GpuInfo& gpu() const;
    [[nodiscard]] RendererStats stats() const;
    /// About the newest frame that the GPU has finished, which is not the last one that was
    /// rendered. Nothing before that.
    [[nodiscard]] const std::optional<FrameReport>& report() const;

  private:
    class Impl;
    explicit Renderer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace nf::ray
