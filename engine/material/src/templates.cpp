// SPDX-License-Identifier: Apache-2.0
#include "nexforge/material/templates.hpp"

#include <array>
#include <initializer_list>
#include <utility>

namespace nf::material {
namespace {

constexpr Vec4 all(float value) { return {value, value, value, value}; }
constexpr Vec4 rgb(float r, float g, float b) { return {r, g, b, 0.0F}; }

/// Puts a graph together by the names of its pins.
class Builder {
  public:
    using Values = std::initializer_list<std::pair<std::string_view, Vec4>>;

    NodeId add(std::string_view type, Vec2 place, Values values = {}) {
        const NodeId id = graph_.add(*find_type(type), place);
        set(id, values);
        return id;
    }
    void set(NodeId id, Values values) {
        Node& node = *graph_.find(id);
        for (const auto& [key, value] : values) {
            const std::size_t pin = *find_pin(node.type->inputs, key);
            NF_VERIFY(node.type->inputs[pin].size != 0 || value == all(value.x),
                      "an input of any length has one number, so colours need a node");
            node.values.at(pin) = value;
        }
    }
    void link(NodeId from, std::string_view output, NodeId to, std::string_view input) {
        const Status done =
            graph_.connect({from, *find_pin(graph_.find(from)->type->outputs, output), to,
                            *find_pin(graph_.find(to)->type->inputs, input)});
        NF_VERIFY(done.ok(), "the links of templates are right");
    }
    /// A colour node left of an input.
    void tint(Vec4 colour, Vec2 place, NodeId to, std::string_view input) {
        link(add("colour", place, {{"value", colour}}), "rgb", to, input);
    }
    [[nodiscard]] Settings& settings() { return graph_.settings; }
    [[nodiscard]] NodeId output() const { return graph_.output().id; }
    Graph finish() { return std::move(graph_); }

  private:
    Graph graph_;
};

Graph plain() { return Graph(); }

Graph brushed_metal() {
    Builder b;
    const auto uv = b.add("tiling", {-960, 60}, {{"tiling", {2.0F, 90.0F, 0, 0}}});
    const auto lines = b.add("noise", {-720, 60}, {{"scale", all(3)}, {"detail", all(3)}});
    const auto rough = b.add("remap", {-460, 60},
                             {{"from_low", all(0.3F)},
                              {"from_high", all(0.7F)},
                              {"to_low", all(0.22F)},
                              {"to_high", all(0.48F)}});
    const auto tint = b.add("colour", {-300, -110}, {{"value", rgb(1.0F, 0.71F, 0.29F)}});
    b.link(uv, "out", lines, "place");
    b.link(lines, "out", rough, "a");
    b.link(tint, "rgb", b.output(), "colour");
    b.link(rough, "out", b.output(), "roughness");
    b.set(b.output(), {{"metallic", all(1)}});
    return b.finish();
}

Graph bricks() {
    Builder b;
    const auto wall =
        b.add("bricks", {-1020, 40},
              {{"count", {4, 10, 0, 0}}, {"gap", all(0.016F)}, {"bevel", all(0.012F)}});
    const auto dirt = b.add("noise", {-1020, 300}, {{"scale", all(18)}, {"detail", all(6)}});
    const auto dark = b.add("colour", {-760, -220}, {{"value", rgb(0.22F, 0.055F, 0.03F)}});
    const auto light = b.add("colour", {-760, -60}, {{"value", rgb(0.50F, 0.17F, 0.09F)}});
    const auto stone = b.add("mix", {-520, -140});
    const auto spots = b.add("remap", {-760, 300}, {{"to_low", all(0.6F)}, {"to_high", all(1.3F)}});
    const auto dirty = b.add("multiply", {-360, -60});
    const auto mortar = b.add("mix", {-200, -40});
    b.tint(rgb(0.32F, 0.30F, 0.27F), {-420, -250}, mortar, "a");
    const auto height = b.add("add", {-520, 200});
    const auto small = b.add("multiply", {-640, 420}, {{"b", all(0.12F)}});
    const auto bump = b.add("bump", {-300, 200}, {{"strength", all(0.9F)}});
    b.link(dark, "rgb", stone, "a");
    b.link(light, "rgb", stone, "b");
    b.link(wall, "random", stone, "amount");
    b.link(dirt, "out", spots, "a");
    b.link(stone, "out", dirty, "a");
    b.link(spots, "out", dirty, "b");
    b.link(dirty, "out", mortar, "b");
    b.link(wall, "mask", mortar, "amount");
    b.link(wall, "mask", height, "a");
    b.link(dirt, "out", small, "a");
    b.link(small, "out", height, "b");
    b.link(height, "out", bump, "height");
    b.link(mortar, "out", b.output(), "colour");
    b.link(bump, "out", b.output(), "normal");
    b.set(b.output(), {{"roughness", all(0.88F)}});
    return b.finish();
}

Graph tech_tiles() {
    Builder b;
    const auto tiles = b.add("hexagons", {-860, 20},
                             {{"scale", all(5)}, {"gap", all(0.05F)}, {"bevel", all(0.09F)}});
    const auto tint = b.add("mix", {-420, -160});
    b.tint(rgb(0.02F, 0.03F, 0.05F), {-660, -330}, tint, "a");
    b.tint(rgb(0.20F, 0.27F, 0.36F), {-660, -180}, tint, "b");
    const auto rough =
        b.add("remap", {-560, 60}, {{"to_low", all(0.22F)}, {"to_high", all(0.45F)}});
    const auto bump = b.add("bump", {-420, 300}, {{"strength", all(1.2F)}});
    const auto gap = b.add("one_minus", {-620, 480});
    const auto glow = b.add("multiply", {-360, 480});
    b.tint(rgb(0.01F, 0.20F, 0.9F), {-620, 600}, glow, "a");
    b.link(tiles, "mask", tint, "amount");
    b.link(tiles, "random", rough, "a");
    b.link(tiles, "mask", bump, "height");
    b.link(tiles, "mask", gap, "a");
    b.link(gap, "out", glow, "b");
    b.link(tint, "out", b.output(), "colour");
    b.link(rough, "out", b.output(), "roughness");
    b.link(bump, "out", b.output(), "normal");
    b.link(glow, "out", b.output(), "glow");
    b.set(b.output(), {{"metallic", all(0.85F)}});
    return b.finish();
}

Graph marble() {
    Builder b;
    const auto place = b.add("object_position", {-1080, 0});
    const auto noise = b.add("noise", {-860, 0},
                             {{"scale", all(3)}, {"detail", all(7)}, {"roughness", all(0.55F)}});
    const auto centre = b.add("subtract", {-620, 0}, {{"b", all(0.5F)}});
    const auto line = b.add("absolute", {-440, 0});
    const auto vein = b.add("smooth_step", {-280, 0}, {{"low", all(0.0F)}, {"high", all(0.055F)}});
    const auto tint = b.add("mix", {-200, -180});
    b.tint(rgb(0.09F, 0.10F, 0.13F), {-660, -330}, tint, "a");
    b.tint(rgb(0.80F, 0.79F, 0.76F), {-660, -180}, tint, "b");
    b.link(place, "out", noise, "place");
    b.link(noise, "out", centre, "a");
    b.link(centre, "out", line, "a");
    b.link(line, "out", vein, "a");
    b.link(vein, "out", tint, "amount");
    b.link(tint, "out", b.output(), "colour");
    b.set(b.output(), {{"roughness", all(0.16F)}});
    return b.finish();
}

Graph rusty_metal() {
    Builder b;
    const auto place = b.add("object_position", {-1060, 60});
    const auto spots = b.add("noise", {-840, 60},
                             {{"scale", all(4)}, {"detail", all(6)}, {"roughness", all(0.5F)}});
    const auto rust = b.add("smooth_step", {-600, 60}, {{"low", all(0.46F)}, {"high", all(0.58F)}});
    const auto tint = b.add("mix", {-360, -160});
    b.tint(rgb(0.50F, 0.51F, 0.53F), {-660, -330}, tint, "a");
    b.tint(rgb(0.24F, 0.072F, 0.022F), {-660, -180}, tint, "b");
    const auto metal = b.add("one_minus", {-360, 20});
    const auto rough = b.add("mix", {-360, 130}, {{"a", all(0.30F)}, {"b", all(0.95F)}});
    const auto bump = b.add("bump", {-360, 320}, {{"strength", all(0.8F)}});
    b.link(place, "out", spots, "place");
    b.link(spots, "out", rust, "a");
    b.link(rust, "out", tint, "amount");
    b.link(rust, "out", metal, "a");
    b.link(rust, "out", rough, "amount");
    b.link(rust, "out", bump, "height");
    b.link(tint, "out", b.output(), "colour");
    b.link(metal, "out", b.output(), "metallic");
    b.link(rough, "out", b.output(), "roughness");
    b.link(bump, "out", b.output(), "normal");
    return b.finish();
}

Graph lava() {
    Builder b;
    const auto place = b.add("object_position", {-1180, 40});
    const auto bend = b.add("noise", {-960, 200}, {{"scale", all(4)}, {"detail", all(4)}});
    const auto some = b.add("multiply", {-740, 200}, {{"b", all(0.22F)}});
    const auto time = b.add("time", {-960, 420}, {{"speed", all(0.02F)}});
    const auto drift = b.add("add", {-560, 260});
    const auto bent = b.add("add", {-400, 60});
    const auto cells = b.add("cells", {-1180, 560}, {{"scale", all(6)}});
    const auto hot = b.add("smooth_step", {-940, 560}, {{"low", all(0.0F)}, {"high", all(0.3F)}});
    const auto crack = b.add("one_minus", {-700, 560});
    const auto sharp = b.add("power", {-520, 560}, {{"b", all(2.5F)}});
    const auto glow = b.add("multiply", {-280, 400});
    const auto bump = b.add("bump", {-700, 720}, {{"strength", all(1.0F)}});
    b.tint(rgb(1.5F, 0.16F, 0.004F), {-520, 720}, glow, "a");
    b.link(place, "out", bend, "place");
    b.link(bend, "out", some, "a");
    b.link(some, "out", drift, "a");
    b.link(time, "out", drift, "b");
    b.link(place, "out", bent, "a");
    b.link(drift, "out", bent, "b");
    b.link(bent, "out", cells, "place");
    b.link(cells, "edge", hot, "a");
    b.link(hot, "out", crack, "a");
    b.link(crack, "out", sharp, "a");
    b.link(sharp, "out", glow, "b");
    b.link(hot, "out", bump, "height");
    b.link(glow, "out", b.output(), "glow");
    b.link(bump, "out", b.output(), "normal");
    b.set(b.output(), {{"colour", rgb(0.022F, 0.017F, 0.015F)}, {"roughness", all(0.9F)}});
    return b.finish();
}

Graph car_paint() {
    Builder b;
    b.settings().shading = Shading::ClearCoat;
    const auto own = b.add("object_colour", {-620, -60});
    const auto dark = b.add("multiply", {-420, 40}, {{"b", all(0.25F)}});
    const auto rim = b.add("fresnel", {-620, 200}, {{"power", all(2)}});
    const auto tint = b.add("mix", {-220, -60});
    b.link(own, "out", dark, "a");
    b.link(own, "out", tint, "a");
    b.link(dark, "out", tint, "b");
    b.link(rim, "out", tint, "amount");
    b.link(tint, "out", b.output(), "colour");
    b.set(b.output(), {{"metallic", all(0.7F)},
                       {"roughness", all(0.45F)},
                       {"custom", all(1.0F)},
                       {"custom2", all(0.06F)}});
    return b.finish();
}

Graph glass() {
    Builder b;
    b.settings().blend = Blend::Translucent;
    b.settings().shading = Shading::Thin;
    b.settings().refraction = Refraction::Index;
    const auto rim = b.add("fresnel", {-420, 120}, {{"power", all(3)}});
    const auto cover = b.add("multiply", {-200, 120}, {{"b", all(0.35F)}});
    b.link(rim, "out", cover, "a");
    b.link(cover, "out", b.output(), "opacity");
    b.set(b.output(), {{"colour", rgb(0.65F, 0.80F, 0.85F)},
                       {"roughness", all(0.04F)},
                       {"subsurface", rgb(0.90F, 0.97F, 0.95F)},
                       {"refraction", {1.35F, 1.35F, 0.0F, 0.0F}}});
    return b.finish();
}

Graph frosted_glass() {
    Builder b;
    b.settings().blend = Blend::Translucent;
    b.settings().shading = Shading::Thin;
    b.settings().refraction = Refraction::Index;
    const auto grain = b.add("noise", {-620, 120}, {{"scale", all(60)}, {"detail", all(2)}});
    const auto bump = b.add("bump", {-400, 120}, {{"strength", all(0.15F)}});
    b.link(grain, "out", bump, "height");
    b.link(bump, "out", b.output(), "normal");
    b.set(b.output(), {{"colour", rgb(0.75F, 0.85F, 0.90F)},
                       {"roughness", all(0.45F)},
                       {"opacity", all(0.12F)},
                       {"subsurface", rgb(0.80F, 0.93F, 0.95F)},
                       {"refraction", {1.15F, 1.15F, 0.0F, 0.0F}}});
    return b.finish();
}

Graph jade() {
    Builder b;
    b.settings().shading = Shading::Subsurface;
    const auto place = b.add("object_position", {-880, 0});
    const auto cloud = b.add("noise", {-660, 0}, {{"scale", all(3)}, {"detail", all(5)}});
    const auto tint = b.add("mix", {-420, 0});
    b.tint(rgb(0.01F, 0.08F, 0.03F), {-660, -260}, tint, "a");
    b.tint(rgb(0.06F, 0.26F, 0.11F), {-660, -130}, tint, "b");
    b.link(place, "out", cloud, "place");
    b.link(cloud, "out", tint, "amount");
    b.link(tint, "out", b.output(), "colour");
    b.link(tint, "out", b.output(), "subsurface");
    b.set(b.output(), {{"roughness", all(0.18F)}, {"opacity", all(0.35F)}});
    return b.finish();
}

Graph velvet() {
    Builder b;
    b.settings().shading = Shading::Cloth;
    const auto own = b.add("object_colour", {-640, 0});
    const auto deep = b.add("multiply", {-420, 0}, {{"b", all(0.35F)}});
    const auto fuzz = b.add("mix", {-420, 160}, {{"b", all(1.0F)}, {"amount", all(0.35F)}});
    b.link(own, "out", deep, "a");
    b.link(own, "out", fuzz, "a");
    b.link(deep, "out", b.output(), "colour");
    b.link(fuzz, "out", b.output(), "subsurface");
    b.set(b.output(), {{"roughness", all(0.55F)}, {"custom", all(1.0F)}});
    return b.finish();
}

Graph waving() {
    Builder b;
    b.settings().shading = Shading::Foliage;
    b.settings().double_sided = true;
    const auto place = b.add("object_position", {-1100, 200});
    const auto parts = b.add("split", {-900, 200});
    const auto time = b.add("time", {-900, 400}, {{"speed", all(0.6F)}});
    const auto along = b.add("multiply", {-700, 200}, {{"b", all(0.9F)}});
    const auto moved = b.add("subtract", {-520, 260});
    const auto swing = b.add("sine", {-360, 260});
    const auto high = b.add("multiply", {-200, 260}, {{"b", all(0.08F)}});
    const auto up = b.add("normal", {-360, 420});
    const auto way = b.add("multiply", {-60, 320});
    const auto check = b.add("checker", {-420, -100}, {{"scale", all(6)}});
    const auto tint = b.add("mix", {-200, -100});
    b.tint(rgb(0.85F, 0.30F, 0.05F), {-420, -360}, tint, "a");
    b.tint(rgb(0.90F, 0.85F, 0.75F), {-420, -230}, tint, "b");
    b.link(check, "out", tint, "amount");
    b.link(tint, "out", b.output(), "colour");
    b.link(tint, "out", b.output(), "subsurface");
    b.link(place, "out", parts, "v");
    b.link(parts, "x", along, "a");
    b.link(along, "out", moved, "a");
    b.link(time, "out", moved, "b");
    b.link(moved, "out", swing, "a");
    b.link(swing, "out", high, "a");
    b.link(high, "out", way, "a");
    b.link(up, "out", way, "b");
    b.link(way, "out", b.output(), "offset");
    b.set(b.output(), {{"roughness", all(0.8F)}});
    return b.finish();
}

constexpr std::array list{
    Template{"Plain", "One colour, to build on", plain},
    Template{"Bricks", "A wall with mortar and dirt", bricks},
    Template{"Tech tiles", "Hexagons with light between them", tech_tiles},
    Template{"Brushed gold", "Metal with fine lines", brushed_metal},
    Template{"Rusty metal", "Bare metal and rust", rusty_metal},
    Template{"Marble", "Polished stone with veins", marble},
    Template{"Car paint", "Clear coat over the colour of each shape", car_paint},
    Template{"Glass", "Clear, and bends what is behind it", glass},
    Template{"Frosted glass", "Blurs what is behind it", frosted_glass},
    Template{"Jade", "Light goes into the stone", jade},
    Template{"Velvet", "Cloth in the colour of each shape", velvet},
    Template{"Waving cloth", "Moves, and light comes through", waving},
    Template{"Lava", "Glows and flows", lava},
};

} // namespace

std::span<const Template> templates() { return list; }

} // namespace nf::material
