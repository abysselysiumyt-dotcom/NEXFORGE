// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace nf::editor {

/// What the time of a frame is spent on. The first ones are the work of the processor, the
/// others that of the graphics card. Both work at the same time.
enum class Stage {
    Interface, ///< Panels and menus.
    Play,      ///< Physics.
    Scene,     ///< Finding out what there is to draw.
    Prepare,   ///< Telling the graphics card.
    GpuSky,
    GpuClouds,
    GpuShadows,
    GpuObjects,
    GpuBackground,
    GpuParticles,
    GpuInterface,
    GpuWater,
};
inline constexpr std::size_t stage_count = 12;
inline constexpr std::size_t cpu_stage_count = 4;

[[nodiscard]] const char* name_of(Stage stage);

/// One frame. Times are in milliseconds.
struct FrameSample {
    float interval = 0.0F; ///< From the frame before to this one.
    std::array<float, stage_count> stages{};
    bool gpu_measured = false; ///< Some graphics cards have no clock.

    [[nodiscard]] float& operator[](Stage stage) {
        return stages.at(static_cast<std::size_t>(stage));
    }
    [[nodiscard]] float operator[](Stage stage) const {
        return stages.at(static_cast<std::size_t>(stage));
    }
    [[nodiscard]] float cpu() const;
    [[nodiscard]] float gpu() const;
};

struct FrameSummary {
    FrameSample average;
    std::size_t frames = 0;
    /// Of a hundred frames, one takes longer than this. Such frames are felt as jerks.
    float slowest_interval = 0.0F;
    [[nodiscard]] float per_second() const {
        return average.interval > 0.0F ? 1000.0F / average.interval : 0.0F;
    }
};
[[nodiscard]] FrameSummary summarise(std::span<const FrameSample> samples);

/// The one that takes the most time of all.
[[nodiscard]] Stage slowest_stage(const FrameSample& sample);

/// Says in a sentence what one would have to make faster.
[[nodiscard]] std::string verdict(const FrameSummary& summary);

/// The last frames, for a chart of them.
class FrameHistory {
  public:
    static constexpr std::size_t capacity = 240;

    void add(const FrameSample& sample);
    void clear() { samples_.clear(); }
    [[nodiscard]] const std::vector<FrameSample>& samples() const { return samples_; }
    /// Of the last `count` frames.
    [[nodiscard]] FrameSummary recent(std::size_t count) const;

  private:
    std::vector<FrameSample> samples_; ///< The oldest first.
};

/// Tries the scene with one quality after the other while the camera turns around, which is
/// the hardest case: the clouds then have to be painted for every frame.
class SpeedTest {
  public:
    struct Run {
        std::string name;
        FrameSummary summary;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };
    static constexpr float seconds_each = 5.0F;
    /// Not counted, because everything is made anew at first.
    static constexpr float seconds_ignored = 1.0F;

    void start(std::vector<std::string> names);
    /// Forgets the run that is not complete, and all others, too.
    void cancel();
    [[nodiscard]] bool running() const { return current_ < names_.size(); }
    /// Which of the names is tried now.
    [[nodiscard]] std::size_t current() const { return current_; }
    /// How far the whole test is, from 0 to 1.
    [[nodiscard]] float progress() const;
    /// Give it every frame while it runs. The size is that of the picture in pixels.
    void add(const FrameSample& sample, std::uint32_t width, std::uint32_t height);
    [[nodiscard]] const std::vector<Run>& runs() const { return runs_; }

  private:
    std::vector<std::string> names_;
    std::size_t current_ = 0;
    float seconds_ = 0.0F;
    std::vector<FrameSample> samples_;
    std::vector<Run> runs_;
};

struct ComputerFacts {
    std::string version;
    std::string gpu;
    std::string system;
    std::size_t objects = 0;
    std::uint32_t draw_calls = 0;
    std::uint64_t triangles = 0;
    std::uint64_t memory_bytes = 0;
};
/// The results as text, to send to somebody.
[[nodiscard]] std::string describe(std::span<const SpeedTest::Run> runs,
                                   const ComputerFacts& facts);

} // namespace nf::editor
