// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/frame_history.hpp"

#include "nexforge/core/format.hpp"

#include <algorithm>
#include <numeric>

namespace nf::editor {
namespace {

float sum(std::span<const float> values) {
    return std::accumulate(values.begin(), values.end(), 0.0F);
}

Stage slowest_of(const FrameSample& sample, std::size_t first, std::size_t count) {
    const auto part = std::span(sample.stages).subspan(first, count);
    return static_cast<Stage>(
        first + static_cast<std::size_t>(std::ranges::max_element(part) - part.begin()));
}

Stage slowest_gpu(const FrameSample& sample) {
    return slowest_of(sample, cpu_stage_count, stage_count - cpu_stage_count);
}

} // namespace

const char* name_of(Stage stage) {
    switch (stage) {
    case Stage::Interface:
        return "Panels";
    case Stage::Play:
        return "Physics";
    case Stage::Scene:
        return "Scene";
    case Stage::Prepare:
        return "Commands";
    case Stage::GpuSky:
        return "Sky colours";
    case Stage::GpuClouds:
        return "Clouds";
    case Stage::GpuShadows:
        return "Shadows";
    case Stage::GpuObjects:
        return "Objects";
    case Stage::GpuBackground:
        return "Background";
    case Stage::GpuParticles:
        return "Particles";
    case Stage::GpuInterface:
        return "Interface";
    case Stage::GpuWater:
        return "Water";
    }
    return "";
}

Stage slowest_stage(const FrameSample& sample) { return slowest_of(sample, 0, stage_count); }

float FrameSample::cpu() const { return sum(std::span(stages).first(cpu_stage_count)); }
float FrameSample::gpu() const { return sum(std::span(stages).subspan(cpu_stage_count)); }

FrameSummary summarise(std::span<const FrameSample> samples) {
    FrameSummary summary;
    summary.frames = samples.size();
    if (samples.empty()) {
        return summary;
    }
    std::vector<float> intervals;
    // A graphics card can fail to answer in time for single frames.
    std::size_t measured = 0;
    for (const FrameSample& sample : samples) {
        intervals.push_back(sample.interval);
        summary.average.interval += sample.interval;
        measured += sample.gpu_measured ? 1U : 0U;
        for (std::size_t i = 0; i < stage_count; ++i) {
            summary.average.stages.at(i) += sample.stages.at(i);
        }
    }
    summary.average.gpu_measured = measured > 0;
    const auto frames = static_cast<float>(samples.size());
    summary.average.interval /= frames;
    for (std::size_t i = 0; i < stage_count; ++i) {
        summary.average.stages.at(i) /=
            i < cpu_stage_count ? frames : static_cast<float>(std::max<std::size_t>(measured, 1));
    }
    const std::size_t rank = (samples.size() - 1) * 99 / 100;
    std::ranges::nth_element(intervals, intervals.begin() + static_cast<std::ptrdiff_t>(rank));
    summary.slowest_interval = intervals[rank];
    return summary;
}

std::string verdict(const FrameSummary& summary) {
    const FrameSample& average = summary.average;
    if (summary.frames == 0) {
        return "Nothing was measured yet.";
    }
    const float cpu = average.cpu();
    const float gpu = average.gpu();
    // Both take part of the interval only when something else sets the pace: the screen.
    if (average.interval < 1000.0F / 50.0F && std::max(cpu, gpu) < average.interval * 0.8F) {
        return "Smooth. There is time to spare.";
    }
    if (average.gpu_measured && gpu >= cpu && gpu > average.interval * 0.5F) {
        return std::format("The graphics card sets the pace, mostly with: {}.",
                           name_of(slowest_gpu(average)));
    }
    if (cpu > average.interval * 0.5F) {
        return std::format("The processor sets the pace, mostly with: {}.",
                           name_of(slowest_of(average, 0, cpu_stage_count)));
    }
    return average.gpu_measured ? "Something outside of NEXFORGE sets the pace."
                                : "This graphics card cannot measure its own time.";
}

void FrameHistory::add(const FrameSample& sample) {
    if (samples_.size() == capacity) {
        samples_.erase(samples_.begin());
    }
    samples_.push_back(sample);
}

FrameSummary FrameHistory::recent(std::size_t count) const {
    return summarise(std::span(samples_).last(std::min(count, samples_.size())));
}

void SpeedTest::start(std::vector<std::string> names) {
    cancel();
    names_ = std::move(names);
}

void SpeedTest::cancel() {
    names_.clear();
    runs_.clear();
    samples_.clear();
    current_ = 0;
    seconds_ = 0.0F;
}

float SpeedTest::progress() const {
    if (names_.empty()) {
        return 0.0F;
    }
    return (static_cast<float>(current_) + std::min(seconds_ / seconds_each, 1.0F)) /
           static_cast<float>(names_.size());
}

void SpeedTest::add(const FrameSample& sample, std::uint32_t width, std::uint32_t height) {
    if (!running()) {
        return;
    }
    seconds_ += sample.interval / 1000.0F;
    if (seconds_ > seconds_ignored) {
        samples_.push_back(sample);
    }
    // On a very slow computer, a few frames say more than none.
    if (seconds_ < seconds_each || samples_.size() < 3) {
        return;
    }
    runs_.push_back({names_[current_], summarise(samples_), width, height});
    samples_.clear();
    seconds_ = 0.0F;
    ++current_;
}

std::string describe(std::span<const SpeedTest::Run> runs, const ComputerFacts& facts) {
    std::string text = std::format("NEXFORGE Studio {} speed test\nGraphics card: {}\nSystem: {}\n",
                                   facts.version, facts.gpu, facts.system);
    text += std::format("Scene: {} objects, {} draw calls, {} triangles, {} MB graphics memory\n",
                        facts.objects, facts.draw_calls, facts.triangles,
                        facts.memory_bytes / (1024 * 1024));
    for (const SpeedTest::Run& run : runs) {
        const FrameSummary& summary = run.summary;
        const FrameSample& average = summary.average;
        text += std::format("\n{} ({}x{}): {:.0f} fps, frame {:.1f} ms, slowest 1% {:.1f} ms\n",
                            run.name, run.width, run.height, summary.per_second(), average.interval,
                            summary.slowest_interval);
        const auto list = [&](const char* title, std::size_t first, std::size_t end) {
            text += title;
            for (std::size_t i = first; i < end; ++i) {
                text += std::format("{}{} {:.2f}", i == first ? "" : ", ",
                                    name_of(static_cast<Stage>(i)), average.stages.at(i));
            }
            text += "\n";
        };
        list(std::format("  Processor {:.1f} ms: ", average.cpu()).c_str(), 0, cpu_stage_count);
        if (average.gpu_measured) {
            list(std::format("  Graphics card {:.1f} ms: ", average.gpu()).c_str(), cpu_stage_count,
                 stage_count);
        } else {
            text += "  Graphics card: cannot measure its time\n";
        }
    }
    return text;
}

} // namespace nf::editor
