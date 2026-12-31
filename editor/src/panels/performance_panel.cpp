// SPDX-License-Identifier: Apache-2.0
#include "panels/performance_panel.hpp"

#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace nf::editor {
namespace {

constexpr ImVec4 cpu_colour = ui::colour::axis_z;
constexpr ImVec4 gpu_colour = ui::colour::accent;

/// Large numbers with spaces between the thousands.
std::string grouped(std::uint64_t number) {
    std::string text = std::to_string(number);
    for (auto i = static_cast<std::ptrdiff_t>(text.size()) - 3; i > 0; i -= 3) {
        text.insert(static_cast<std::size_t>(i), " ");
    }
    return text;
}

void draw_stages(const char* title, ImVec4 tint, const FrameSample& average, std::size_t first,
                 std::size_t end, float total) {
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    const float line = ImGui::GetTextLineHeight() + ui::px(4.0F);
    const auto draw_row = [&](const char* name, float value, ImVec4 colour) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const std::string number = std::format("{:.1f} ms", value);
        const float number_width = ImGui::CalcTextSize(number.c_str()).x;
        ui::fitted_text(list, at, width - number_width - ui::px(6.0F), ui::packed(colour), name);
        list.AddText({at.x + width - number_width, at.y}, ui::packed(colour), number.c_str());
        ImGui::Dummy({width, line});
        return at;
    };
    draw_row(title, total, tint);
    // All bars share one scale, so that those of both columns can be compared.
    const float scale = std::max({average.cpu(), average.gpu(), 1.0F});
    for (std::size_t i = first; i < end; ++i) {
        const float value = average.stages.at(i);
        const ImVec2 at = draw_row(name_of(static_cast<Stage>(i)), value,
                                   value < 0.05F ? ui::colour::quiet : ui::colour::text);
        const float y = at.y + ImGui::GetTextLineHeight() + ui::px(1.0F);
        list.AddRectFilled({at.x, y}, {at.x + width, y + ui::px(2.0F)},
                           ui::packed(ui::colour::button));
        list.AddRectFilled({at.x, y},
                           {at.x + width * std::min(value / scale, 1.0F), y + ui::px(2.0F)},
                           ui::packed(tint));
    }
}

void draw_chart(const FrameHistory& history) {
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const ImVec2 space = ImGui::GetContentRegionAvail();
    const ImVec2 size{std::max(space.x, 1.0F), std::max(space.y, ui::px(60.0F))};
    const ImVec2 high{low.x + size.x, low.y + size.y};
    ImGui::InvisibleButton("chart", size);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled(low, high, ui::packed(ui::colour::field), ui::px(4.0F));
    list.PushClipRect(low, high, true);

    const auto& samples = history.samples();
    float top = 40.0F; // Always shows the line for 30 frames per second.
    for (const FrameSample& sample : samples) {
        top = std::max(top, std::max({sample.interval, sample.cpu(), sample.gpu()}) * 1.1F);
    }
    const float step = size.x / static_cast<float>(FrameHistory::capacity);
    const auto x = [&](std::size_t i) {
        return high.x - static_cast<float>(samples.size() - i) * step;
    };
    const auto y = [&](float time) { return high.y - time / top * size.y; };
    for (std::size_t i = 0; i < samples.size(); ++i) {
        list.AddRectFilled({x(i), y(samples[i].interval)}, {x(i) + step, high.y},
                           ui::packed(ui::colour::button));
    }
    for (const auto& [time, name] :
         {std::pair{1000.0F / 60.0F, "60 fps"}, std::pair{1000.0F / 30.0F, "30 fps"}}) {
        if (time > top * 0.08F) { // Otherwise the names would lie on top of each other.
            list.AddLine({low.x, y(time)}, {high.x, y(time)},
                         ui::packed(ui::faded(ui::colour::quiet, 0.5F)));
            list.AddText({low.x + ui::px(6.0F), y(time) - ImGui::GetTextLineHeight()},
                         ui::packed(ui::colour::quiet), name);
        }
    }
    const auto draw_line = [&](auto value, ImVec4 colour) {
        for (std::size_t i = 1; i < samples.size(); ++i) {
            list.AddLine({x(i - 1), y(value(samples[i - 1]))}, {x(i), y(value(samples[i]))},
                         ui::packed(colour), ui::px(1.5F));
        }
    };
    draw_line([](const FrameSample& sample) { return sample.cpu(); }, cpu_colour);
    draw_line([](const FrameSample& sample) { return sample.gpu(); }, gpu_colour);
    list.PopClipRect();

    if (ImGui::IsItemHovered() && !samples.empty()) {
        const float from_right = (high.x - ImGui::GetIO().MousePos.x) / step;
        const auto back = static_cast<std::size_t>(std::max(from_right, 0.0F));
        if (back < samples.size()) {
            const FrameSample& sample = samples[samples.size() - 1 - back];
            ImGui::SetTooltip("Frame: %.1f ms\nProcessor: %.1f ms\nGraphics card: %.1f ms",
                              static_cast<double>(sample.interval),
                              static_cast<double>(sample.cpu()), static_cast<double>(sample.gpu()));
        }
    }
}

void draw_results(const SpeedTest& test) {
    if (!ImGui::BeginTable("results", 5,
                           ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        return;
    }
    for (const char* title : {"Quality", "Speed", "CPU", "GPU", "Slowest"}) {
        ImGui::TableSetupColumn(title);
    }
    ImGui::TableHeadersRow();
    const auto cell = [](const std::string& text) {
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(text.c_str());
    };
    for (const SpeedTest::Run& run : test.runs()) {
        const FrameSample& average = run.summary.average;
        cell(run.name);
        cell(std::format("{:.0f} fps", run.summary.per_second()));
        cell(std::format("{:.1f} ms", average.cpu()));
        cell(average.gpu_measured ? std::format("{:.1f} ms", average.gpu()) : "unknown");
        cell(name_of(slowest_stage(average)));
    }
    ImGui::EndTable();
}

} // namespace

ComputerFacts gather_facts(const ray::Renderer& renderer, std::size_t objects) {
    ComputerFacts facts;
    facts.version = NEXFORGE_VERSION;
    const ray::GpuInfo& gpu = renderer.gpu();
    facts.gpu = std::format("{} ({}, Vulkan {})", gpu.name, to_string(gpu.type), gpu.api_version);
#ifdef _WIN32
    facts.system = "Windows";
#else
    facts.system = "Linux";
#endif
#ifndef NDEBUG
    facts.system += ", debug build, which is slower";
#endif
    facts.objects = objects;
    if (const auto& report = renderer.report()) {
        facts.draw_calls = report->draw_calls;
        facts.triangles = report->triangles;
    }
    facts.memory_bytes = renderer.stats().memory_bytes;
    return facts;
}

PerformancePanel::Request PerformancePanel::draw_overview(const FrameSummary& now, SpeedTest& test,
                                                          const ComputerFacts& facts,
                                                          bool can_test) const {
    Request request = Request::None;
    ImGui::PushFont(ui::bold(), ImGui::GetStyle().FontSizeBase * 1.5F);
    ImGui::Text("%.0f fps", static_cast<double>(now.per_second()));
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0F);
    if (test.running()) {
        if (ui::text_button(icon::close, "Cancel")) {
            request = Request::CancelTest;
        }
        ImGui::ProgressBar(test.progress(), {-1.0F, ui::px(6.0F)}, "");
        ImGui::TextUnformatted("Testing. The camera turns around for some seconds.");
    } else {
        // Above the texts, whose number of lines changes.
        ImGui::BeginDisabled(!can_test);
        if (ui::text_button(icon::gauge, test.runs().empty() ? "Speed test" : "Test again",
                            "Tries this scene with every picture quality, for 15 seconds",
                            test.runs().empty())) {
            request = Request::StartTest;
        }
        ImGui::EndDisabled();
        if (!test.runs().empty()) {
            if (ui::text_button(icon::copy, "Copy results", "Copies them as text", true)) {
                ImGui::SetClipboardText(describe(test.runs(), facts).c_str());
            }
        }
        ImGui::TextUnformatted(verdict(now).c_str());
    }
    ImGui::TextDisabled("%s", std::format("{} draw calls, {} triangles, {} MB on the graphics card",
                                          grouped(facts.draw_calls), grouped(facts.triangles),
                                          facts.memory_bytes / (1024 * 1024))
                                  .c_str());
    ImGui::PopTextWrapPos();
    return request;
}

PerformancePanel::Request PerformancePanel::draw(const FrameHistory& history, SpeedTest& test,
                                                 const ComputerFacts& facts, bool can_test) {
    Request request = Request::None;
    visible_ = ImGui::Begin("Performance");
    if (visible_) {
        const FrameSummary now = history.recent(60);
        const float width = ImGui::GetContentRegionAvail().x;
        const bool wide = width > ui::px(640.0F);
        if (ImGui::BeginTable("parts", wide ? 4 : 3, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("overview", 0, 1.35F);
            if (wide) {
                ImGui::TableSetupColumn("chart", 0, 1.8F);
            }
            ImGui::TableSetupColumn("processor", 0, 1.0F);
            ImGui::TableSetupColumn("graphics", 0, 1.1F);
            // As high as the panel, so that the chart fills it.
            ImGui::TableNextRow(0, std::max(ImGui::GetContentRegionAvail().y - ui::px(6.0F), 1.0F));
            ImGui::TableNextColumn();
            request = draw_overview(now, test, facts, can_test);
            if (wide) {
                ImGui::TableNextColumn();
                if (test.running() || test.runs().empty()) {
                    draw_chart(history);
                } else {
                    draw_results(test);
                    if (ui::text_button(icon::close, "Show the chart again")) {
                        test.cancel();
                    }
                }
            }
            ImGui::TableNextColumn();
            draw_stages("Processor", cpu_colour, now.average, 0, cpu_stage_count,
                        now.average.cpu());
            ImGui::TableNextColumn();
            draw_stages("Graphics card", gpu_colour, now.average, cpu_stage_count, stage_count,
                        now.average.gpu());
            ImGui::EndTable();
        }
    }
    ImGui::End();
    return request;
}

} // namespace nf::editor
