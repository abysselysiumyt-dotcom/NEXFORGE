// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/frame_history.hpp"

#include <doctest/doctest.h>

using namespace nf;
using namespace nf::editor;
using doctest::Approx;

namespace {

FrameSample frame(float interval, float panels, float clouds, bool measured = true) {
    FrameSample sample;
    sample.interval = interval;
    sample[Stage::Interface] = panels;
    sample[Stage::GpuClouds] = clouds;
    sample.gpu_measured = measured;
    return sample;
}

} // namespace

TEST_CASE("Frames are averaged, and single slow ones show") {
    std::vector<FrameSample> samples(198, frame(10, 2, 4));
    samples.push_back(frame(110, 2, 4));
    samples.push_back(frame(210, 2, 4));
    const FrameSummary summary = summarise(samples);
    CHECK(summary.frames == 200);
    CHECK(summary.average.interval == Approx(11.5F));
    CHECK(summary.per_second() == Approx(1000.0F / 11.5F));
    CHECK(summary.slowest_interval == Approx(10.0F).epsilon(0.001));
    samples.push_back(frame(310, 2, 4));
    CHECK(summarise(samples).slowest_interval == Approx(110.0F));
    CHECK(summary.average.cpu() == Approx(2.0F));
    CHECK(summary.average.gpu() == Approx(4.0F));
    CHECK(slowest_stage(summary.average) == Stage::GpuClouds);
    CHECK(summarise({}).per_second() == 0.0F);
}

TEST_CASE("Frames without a time from the graphics card do not lower its average") {
    const std::vector<FrameSample> samples{frame(10, 2, 6), frame(10, 4, 0, false)};
    const FrameSummary summary = summarise(samples);
    CHECK(summary.average.gpu_measured);
    CHECK(summary.average.gpu() == Approx(6.0F));
    CHECK(summary.average.cpu() == Approx(3.0F));
}

TEST_CASE("The verdict names what to make faster") {
    const auto says = [](const FrameSample& sample) {
        const std::vector<FrameSample> samples(5, sample);
        return verdict(summarise(samples));
    };
    CHECK(says(frame(16.7F, 3, 5)) == "Smooth. There is time to spare.");
    CHECK(says(frame(30, 3, 28)) == "The graphics card sets the pace, mostly with: Clouds.");
    CHECK(says(frame(16.7F, 3, 16)) == "The graphics card sets the pace, mostly with: Clouds.");
    CHECK(says(frame(30, 28, 3)) == "The processor sets the pace, mostly with: Panels.");
    CHECK(says(frame(100, 3, 5)) == "Something outside of NEXFORGE sets the pace.");
    CHECK(says(frame(100, 3, 0, false)) == "This graphics card cannot measure its own time.");
    CHECK(verdict({}) == "Nothing was measured yet.");
}

TEST_CASE("The history keeps the newest frames") {
    FrameHistory history;
    CHECK(history.recent(60).frames == 0);
    for (std::size_t i = 0; i < FrameHistory::capacity + 10; ++i) {
        history.add(frame(static_cast<float>(i), 0, 0));
    }
    REQUIRE(history.samples().size() == FrameHistory::capacity);
    CHECK(history.samples().front().interval == 10.0F);
    CHECK(history.recent(2).average.interval == Approx(248.5F));
}

TEST_CASE("The speed test tries everything, without the frames right after a change") {
    SpeedTest test;
    CHECK_FALSE(test.running());
    test.start({"Fast", "Best"});
    CHECK(test.progress() == 0.0F);
    for (int i = 0; i < 8; ++i) { // The first second is slow.
        test.add(frame(125, 90, 1), 640, 360);
    }
    for (int i = 0; i < 31; ++i) {
        test.add(frame(125, 10, 50), 640, 360);
    }
    CHECK(test.current() == 0);
    CHECK(test.progress() == Approx(0.4875F));
    test.add(frame(125, 10, 50), 640, 360);
    CHECK(test.current() == 1);
    REQUIRE(test.runs().size() == 1);
    CHECK(test.runs()[0].summary.average.cpu() == Approx(10.0F));
    // So slow that only a few frames fit into the time.
    for (int i = 0; i < 2; ++i) {
        test.add(frame(3000, 10, 2900), 1280, 720);
        CHECK(test.running());
    }
    test.add(frame(3000, 10, 2900), 1280, 720);
    CHECK_FALSE(test.running());
    CHECK(test.progress() == 1.0F);

    const std::string text =
        describe(test.runs(), {"0.1", "Some GPU", "Windows", 7, 12, 3456, 5 * 1024 * 1024});
    for (const char* part : {"Some GPU", "7 objects, 12 draw calls, 3456 triangles, 5 MB",
                             "Fast (640x360): 8 fps, frame 125.0 ms, slowest 1% 125.0 ms",
                             "Panels 10.00", "Clouds 50.00", "Best (1280x720): 0 fps"}) {
        CHECK_MESSAGE(text.find(part) != std::string::npos, part << " is missing in:\n" << text);
    }
    test.start({"Fast"});
    CHECK(test.runs().empty());
    test.cancel();
    CHECK_FALSE(test.running());
}
