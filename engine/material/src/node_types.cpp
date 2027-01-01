// SPDX-License-Identifier: Apache-2.0
#include "nexforge/material/node_types.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace nf::material {
namespace {

using Edit = Pin::Edit;

// --- Shorter ways to write the table below.

Pin any(std::string_view key, std::string_view name, float start = 0.0F) {
    return {key, name, 0, Edit::Number, {start, start, start, start}};
}
Pin number(std::string_view key, std::string_view name, float start = 0.0F,
           Edit edit = Edit::Number) {
    return {key, name, 1, edit, {start, start, start, start}};
}
Pin pair(std::string_view key, std::string_view name, float x, float y) {
    return {key, name, 2, Edit::Vector, {x, y, 0.0F, 0.0F}};
}
Pin vector(std::string_view key, std::string_view name, Vec3 v = {}) {
    return {key, name, 3, Edit::Vector, {v.x, v.y, v.z, 0.0F}};
}
Pin colour(std::string_view key, std::string_view name, Vec3 v) {
    return {key, name, 3, Edit::Colour, {v.x, v.y, v.z, 0.0F}};
}
Pin coordinates() { return {"uv", "UVs", 2, Edit::None, {}, true, "surface_uv()"}; }
/// For patterns that fill space. Flat coordinates work, too.
Pin place() { return {"place", "Coordinates", 3, Edit::None, {}, true, "vec3(surface_uv(), 0.0)"}; }
Pin texture(std::string_view key, std::string_view name) {
    return {key, name, texture_size, Edit::None, {}, true, "-"};
}
Pin setting(Pin pin) {
    pin.linkable = false;
    return pin;
}
Pin out(std::string_view key, std::string_view name, int size, std::string_view code) {
    return {key, name, size, Edit::None, {}, true, code};
}
Pin result(std::string_view code, int size = 0) { return out("out", "", size, code); }

/// A node that does the same with one, two or three inputs of any length.
NodeType maths(std::string_view key, std::string_view name, std::string_view help,
               std::vector<Pin> inputs, std::string_view code, std::string_view library = {}) {
    return {key, name, help, Category::Maths, std::move(inputs), {result(code)}, {}, library};
}

std::vector<NodeType> make_types() {
    using enum Category;
    std::vector<NodeType> types;
    const auto add = [&types](NodeType type) { types.push_back(std::move(type)); };

    add({"output",
         "Material",
         "What the surface looks like in the end",
         Output,
         {colour("colour", "Base colour", {0.8F, 0.8F, 0.8F}),
          number("metallic", "Metallic", 0.0F, Edit::Fraction),
          number("specular", "Specular", 0.5F, Edit::Fraction),
          number("roughness", "Roughness", 0.6F, Edit::Fraction),
          number("anisotropy", "Anisotropy", 0.0F),
          colour("glow", "Emissive colour", {}),
          number("opacity", "Opacity", 1.0F, Edit::Fraction),
          number("opacity_mask", "Opacity mask", 1.0F, Edit::Fraction),
          {"normal", "Normal", 3, Edit::None, {}, true, "vec3(0.0, 0.0, 1.0)"},
          vector("tangent", "Tangent", {1.0F, 0.0F, 0.0F}),
          vector("offset", "World position offset"),
          colour("subsurface", "Subsurface colour", {0.5F, 0.5F, 0.5F}),
          number("custom", "Custom data 0", 1.0F, Edit::Fraction),
          number("custom2", "Custom data 1", 0.1F, Edit::Fraction),
          number("occlusion", "Ambient occlusion", 1.0F, Edit::Fraction),
          {"refraction", "Refraction", 2, Edit::Number, {1.0F, 1.0F, 0.0F, 0.0F}},
          number("depth_offset", "Pixel depth offset", 0.0F, Edit::Positive)},
         {}});

    add({"picture",
         "Texture sample",
         "A picture from the project",
         Pictures,
         {coordinates(), texture("texture", "Tex"), number("mip", "Mip")},
         {out("rgb", "RGB", 3, "$.rgb"), out("r", "R", 1, "$.r"), out("g", "G", 1, "$.g"),
          out("b", "B", 1, "$.b"), out("a", "A", 1, "$.a"), out("rgba", "RGBA", 4, "$")}});
    add({"texture_object",
         "Texture object",
         "A whole picture, for the input Tex of several nodes",
         Pictures,
         {},
         {out("texture", "Tex", texture_size, "")}});
    add({"aligned",
         "World aligned texture",
         "Places a picture from three sides, in metres. It needs no UVs and has no seams",
         Pictures,
         {{"place", "Position", 3, Edit::None, {}, true, "surface_position()"},
          texture("texture", "Tex"),
          number("size", "Size in metres", 1.0F, Edit::Positive),
          number("sharp", "Sharpness", 4.0F, Edit::Positive)},
         {out("rgb", "RGB", 3, "$.rgb"), out("r", "R", 1, "$.r"), out("g", "G", 1, "$.g"),
          out("b", "B", 1, "$.b"), out("a", "A", 1, "$.a"), out("rgba", "RGBA", 4, "$")},
         {},
         "sides"});
    add({"coordinates",
         "TexCoord",
         "Where a point of the surface is in a texture. More tiles make the texture smaller",
         Pictures,
         {setting(number("u", "U tiling", 1.0F)), setting(number("v", "V tiling", 1.0F))},
         {result("(surface_uv() * vec2({u}, {v}))", 2)}});
    add({"world_coordinates",
         "World coordinates",
         "Places a texture in metres, whatever the size of the object. For floors and walls",
         Pictures,
         {number("size", "Size in metres", 1.0F, Edit::Positive)},
         {result("(nf_world_uv() / max({size}, 1e-4))", 2)},
         {},
         "world_uv"});
    add({"tiling",
         "Tile and move",
         "Makes a texture smaller or larger, and moves it",
         Pictures,
         {coordinates(), pair("tiling", "Tiling", 1.0F, 1.0F),
          pair("offset", "Offset", 0.0F, 0.0F)},
         {result("({uv} * {tiling} + {offset})", 2)}});
    add({"rotate",
         "Rotate",
         "Turns a texture around its middle",
         Pictures,
         {coordinates(), number("angle", "Angle", 45.0F, Edit::Angle),
          pair("middle", "Middle", 0.5F, 0.5F)},
         {result("nf_rotate({uv} - {middle}, radians({angle})) + {middle}", 2)},
         {},
         "rotate"});
    add({"scroll",
         "Panner",
         "Lets a texture flow as time goes on",
         Pictures,
         {coordinates(), pair("speed", "Speed", 0.1F, 0.0F)},
         {result("({uv} + fract({speed} * seconds()))", 2)},
         {},
         {},
         true});
    add({"normal_strength",
         "Normal strength",
         "Makes the details of a normal map deeper or flatter",
         Pictures,
         {{"normal", "Normal", 3, Edit::None, {}, true, "vec3(0.0, 0.0, 1.0)"},
          number("strength", "Strength", 1.0F)},
         {result("normalize(vec3({normal}.xy * {strength}, max({normal}.z, 1e-3)))", 3)}});
    add({"blend_normals",
         "Blend normals",
         "Puts the details of two normal maps together",
         Pictures,
         {{"a", "A", 3, Edit::None, {}, true, "vec3(0.0, 0.0, 1.0)"},
          {"b", "B", 3, Edit::None, {}, true, "vec3(0.0, 0.0, 1.0)"}},
         {result("normalize(vec3({a}.xy + {b}.xy, max({a}.z * {b}.z, 1e-3)))", 3)}});
    add({"bump",
         "Normal from height",
         "Makes bright parts stand out, without a normal map",
         Pictures,
         {number("height", "Height"), number("strength", "Strength", 1.0F)},
         {result("nf_bump({height}, {strength})", 3)},
         {},
         "bump"});

    add({"flipbook",
         "Flipbook",
         "Shows the drawings of a picture one after the other",
         Pictures,
         {coordinates(), number("columns", "Columns", 4.0F, Edit::Count),
          number("rows", "Rows", 4.0F, Edit::Count), number("frame", "Frame")},
         {result("nf_flipbook({uv}, {columns}, {rows}, {frame})", 2)},
         {},
         "flipbook"});
    add({"bump_offset",
         "Bump offset",
         "Makes flat textures look deep when one moves past them",
         Pictures,
         {coordinates(), number("height", "Height", 0.5F), number("ratio", "Ratio", 0.05F),
          number("middle", "Reference", 0.5F)},
         {result("({uv} + nf_slant() * (({height} - {middle}) * {ratio}))", 2)},
         {},
         "slant"});
    add({"radial",
         "Radial coordinates",
         "Around a middle: how far around, and how far away",
         Pictures,
         {coordinates(), pair("middle", "Middle", 0.5F, 0.5F)},
         {out("angle", "Angle", 1, "(atan($.y, $.x) / 6.28318531 + 0.5)"),
          out("distance", "Distance", 1, "length($)")},
         "vec2 $ = {uv} - {middle};"});

    add({"number",
         "Number",
         "One number",
         Values,
         {setting(number("value", "Value", 1.0F))},
         {result("{value}", 1)}});
    add({"colour",
         "Colour",
         "One colour",
         Values,
         {setting(colour("value", "Colour", {0.8F, 0.3F, 0.1F}))},
         {out("rgb", "RGB", 3, "{value}"), out("r", "R", 1, "{value}.r"),
          out("g", "G", 1, "{value}.g"), out("b", "B", 1, "{value}.b")}});
    add({"vector2",
         "Vector 2",
         "Two numbers, for example a tiling",
         Values,
         {setting(pair("value", "Value", 1.0F, 1.0F))},
         {result("{value}", 2)}});
    add({"vector3",
         "Vector 3",
         "Three numbers",
         Values,
         {setting(vector("value", "Value"))},
         {result("{value}", 3)}});
    add({"time",
         "Time",
         "The seconds that have passed",
         Values,
         {setting(number("speed", "Speed", 1.0F))},
         {result("(seconds() * {speed})", 1)},
         {},
         {},
         true});

    add({"position",
         "World position",
         "Where a point is in the world, in metres",
         Surface,
         {},
         {result("surface_position()", 3)}});
    add({"object_position",
         "Object position",
         "Where a point is on its object, in metres. A pattern stays on it when it moves",
         Surface,
         {},
         {result("object_position()", 3)}});
    add({"normal",
         "World normal",
         "Where the surface faces",
         Surface,
         {},
         {result("surface_normal()", 3)}});
    add({"viewer",
         "Camera direction",
         "From the surface to the camera",
         Surface,
         {},
         {result("to_viewer()", 3)}});
    add({"fresnel",
         "Fresnel",
         "0 where one looks straight at the surface, 1 at its rim",
         Surface,
         {number("power", "Power", 5.0F, Edit::Positive)},
         {result("pow(1.0 - clamp(dot(surface_normal(), to_viewer()), 0.0, 1.0), "
                 "max({power}, 0.01))",
                 1)}});
    add({"camera",
         "Camera position",
         "Where the camera is, in metres",
         Surface,
         {},
         {result("camera_position()", 3)}});
    add({"depth",
         "Pixel depth",
         "How far the camera is away, in metres",
         Surface,
         {},
         {result("camera_distance()", 1)}});
    add({"screen",
         "Screen position",
         "Where a point is in the picture, from 0 to 1",
         Surface,
         {},
         {result("screen_position()", 2)}});
    add({"object_centre",
         "Object centre",
         "Where the middle of the object is in the world. Gives each object something of its own",
         Surface,
         {},
         {result("object_centre()", 3)}});
    add({"object_size",
         "Object scale",
         "The scale of the object along its own axes",
         Surface,
         {},
         {result("object_size()", 3)}});
    add({"reflection",
         "Reflection vector",
         "Where one would look in a mirror",
         Surface,
         {{"normal", "World normal", 3, Edit::None, {}, true, "surface_normal()"}},
         {result("reflect(-to_viewer(), normalize({normal}))", 3)}});
    add({"to_world",
         "Tangent to world",
         "Turns a normal from a normal map into a direction in the world",
         Surface,
         {{"normal", "Normal", 3, Edit::None, {}, true, "vec3(0.0, 0.0, 1.0)"}},
         {result("nf_to_world({normal})", 3)},
         {},
         "to_world"});
    add({"object_colour",
         "Object colour",
         "The colour of the shape in the inspector, so that one material fits many",
         Surface,
         {},
         {result("object_colour()", 3)}});

    add({"noise",
         "Noise",
         "Random soft spots, like clouds, dirt or rust",
         Patterns,
         {place(), number("scale", "Scale", 5.0F), number("detail", "Detail", 4.0F, Edit::Count),
          number("roughness", "Roughness", 0.5F, Edit::Fraction)},
         {result("nf_fractal({place} * {scale}, {detail}, {roughness})", 1)},
         {},
         "random noise"});
    add({"cells",
         "Cells",
         "Like stones, scales or cracks",
         Patterns,
         {place(), number("scale", "Scale", 5.0F),
          number("uneven", "Uneven", 1.0F, Edit::Fraction)},
         {out("distance", "Distance", 1, "$.x"), out("edge", "Edge", 1, "$.y"),
          out("random", "Random", 1, "$.z")},
         "vec3 $ = nf_cells({place} * {scale}, {uneven});",
         "random cells"});
    add({"bricks",
         "Bricks",
         "1 on bricks, 0 between them",
         Patterns,
         {coordinates(), pair("count", "Count", 4.0F, 8.0F),
          number("gap", "Gap", 0.02F, Edit::Positive),
          number("bevel", "Bevel", 0.01F, Edit::Positive),
          number("shift", "Shift", 0.5F, Edit::Fraction)},
         {out("mask", "Bricks", 1, "$.x"), out("random", "Random", 1, "$.y")},
         "vec2 $ = nf_bricks({uv}, {count}, {gap}, {bevel}, {shift});",
         "random bricks"});
    add({"hexagons",
         "Hexagons",
         "1 on the tiles, 0 between them",
         Patterns,
         {coordinates(), number("scale", "Scale", 6.0F),
          number("gap", "Gap", 0.06F, Edit::Positive),
          number("bevel", "Bevel", 0.06F, Edit::Positive)},
         {out("mask", "Tiles", 1, "$.x"), out("random", "Random", 1, "$.y"),
          out("distance", "Distance", 1, "$.z")},
         "vec3 $ = nf_hexagons({uv} * {scale}, {gap}, {bevel});",
         "random hexagons"});
    add({"checker",
         "Checker",
         "Like a chess board",
         Patterns,
         {coordinates(), number("scale", "Scale", 8.0F)},
         {result("nf_checker({uv} * {scale})", 1)},
         {},
         "checker"});

    add({"radial_gradient",
         "Radial gradient",
         "1 in the middle, and 0 outside of a circle",
         Patterns,
         {coordinates(), pair("middle", "Middle", 0.5F, 0.5F),
          number("radius", "Radius", 0.5F, Edit::Positive),
          number("hardness", "Hardness", 0.0F, Edit::Fraction)},
         {result("(1.0 - smoothstep({radius} * min({hardness}, 0.999), max({radius}, 1e-5), "
                 "distance({uv}, {middle})))",
                 1)}});
    add({"waves",
         "Waves",
         "Stripes that go softly up and down",
         Patterns,
         {coordinates(), number("count", "Count", 8.0F), number("bend", "Bend")},
         {result("(0.5 + 0.5 * sin(({uv}.x * {count} + {bend}) * 6.28318531))", 1)}});

    add(maths("add", "Add", "A + B", {any("a", "A"), any("b", "B")}, "({a} + {b})"));
    add(maths("subtract", "Subtract", "A - B", {any("a", "A"), any("b", "B")}, "({a} - {b})"));
    add(maths("multiply", "Multiply", "A x B", {any("a", "A", 1.0F), any("b", "B", 1.0F)},
              "({a} * {b})"));
    add(maths("divide", "Divide", "A / B. Gives 0 where B is 0",
              {any("a", "A", 1.0F), any("b", "B", 1.0F)}, "nf_divide({a}, {b})", "divide"));
    add(maths("power", "Power", "A to the power of B", {any("a", "A", 1.0F), any("b", "B", 2.0F)},
              "pow(max({a}, @(0.0)), {b})"));
    add({"mix",
         "Lerp",
         "Goes from A to B as Alpha goes from 0 to 1",
         Maths,
         {any("a", "A"), any("b", "B", 1.0F), number("amount", "Alpha", 0.5F, Edit::Fraction)},
         {result("mix({a}, {b}, {amount})")}});
    add(maths("one_minus", "One minus", "1 - A. Turns black into white", {any("a", "A")},
              "(1.0 - {a})"));
    add({"clamp",
         "Clamp",
         "Keeps A between two numbers",
         Maths,
         {any("a", "A"), number("low", "Min", 0.0F), number("high", "Max", 1.0F)},
         {result("clamp({a}, min({low}, {high}), max({low}, {high}))")}});
    add({"remap",
         "Remap",
         "Moves a range of numbers onto another one",
         Maths,
         {any("a", "A"), number("from_low", "From min", 0.0F),
          number("from_high", "From max", 1.0F), number("to_low", "To min", 0.0F),
          number("to_high", "To max", 1.0F)},
         {result("mix(@({to_low}), @({to_high}), clamp(nf_divide({a} - {from_low}, "
                 "@({from_high} - {from_low})), 0.0, 1.0))")},
         {},
         "divide"});
    add({"smooth_step",
         "Smooth step",
         "Goes softly from 0 to 1 between two numbers",
         Maths,
         {any("a", "A"), number("low", "Min", 0.4F), number("high", "Max", 0.6F)},
         {result("smoothstep({low}, max({high}, {low} + 1e-5), {a})")}});
    add({"step",
         "Step",
         "1 where A is at least the edge, otherwise 0",
         Maths,
         {any("a", "A"), number("edge", "Edge", 0.5F)},
         {result("step({edge}, {a})")}});
    add(maths("minimum", "Min", "The smaller one", {any("a", "A"), any("b", "B")},
              "min({a}, {b})"));
    add(maths("maximum", "Max", "The larger one", {any("a", "A"), any("b", "B")}, "max({a}, {b})"));
    add(maths("absolute", "Abs", "Without the minus", {any("a", "A")}, "abs({a})"));
    add(maths("root", "Square root", "", {any("a", "A", 1.0F)}, "sqrt(max({a}, @(0.0)))"));
    add(maths("floor", "Floor", "The whole number below", {any("a", "A")}, "floor({a})"));
    add(maths("fraction", "Frac", "What is behind the point, so it repeats from 0 to 1",
              {any("a", "A")}, "fract({a})"));
    add(maths("sine", "Sine", "Swings between -1 and 1. Once around is 1", {any("a", "A")},
              "sin({a} * 6.28318531)"));
    add(maths("cosine", "Cosine", "Like Sine, but begins with 1", {any("a", "A")},
              "cos({a} * 6.28318531)"));

    add(maths("tangent", "Tangent of", "", {any("a", "A")}, "tan({a} * 6.28318531)"));
    add(maths("arcsine", "Arcsine", "The angle for a sine. Once around is 1", {any("a", "A")},
              "(asin(clamp({a}, @(-1.0), @(1.0))) / 6.28318531)"));
    add(maths("arccosine", "Arccosine", "The angle for a cosine. Once around is 1", {any("a", "A")},
              "(acos(clamp({a}, @(-1.0), @(1.0))) / 6.28318531)"));
    add({"arctangent2",
         "Arctangent2",
         "The angle of a direction. Once around is 1",
         Maths,
         {number("y", "Y"), number("x", "X", 1.0F)},
         {result("(({x} == 0.0 && {y} == 0.0) ? 0.0 : atan({y}, {x}) / 6.28318531)", 1)}});
    add(maths("saturate", "Saturate", "Keeps A between 0 and 1", {any("a", "A")},
              "clamp({a}, @(0.0), @(1.0))"));
    add(maths("ceiling", "Ceil", "The whole number above", {any("a", "A")}, "ceil({a})"));
    add(maths("round", "Round", "The nearest whole number", {any("a", "A")}, "round({a})"));
    add(maths("truncate", "Truncate", "Without what is behind the point", {any("a", "A")},
              "trunc({a})"));
    add(maths("sign", "Sign", "-1, 0 or 1", {any("a", "A")}, "sign({a})"));
    add(maths("modulo", "Fmod", "What is left after dividing A by B",
              {any("a", "A"), any("b", "B", 1.0F)}, "({a} - {b} * floor(nf_divide({a}, {b})))",
              "divide"));
    add({"if",
         "If",
         "Chooses by comparing A with B",
         Maths,
         {number("a", "A"), number("b", "B", 0.5F), any("greater", "A > B", 1.0F),
          any("equal", "A = B", 1.0F), any("less", "A < B")},
         {result("(abs({a} - {b}) < 1e-5 ? {equal} : {a} > {b} ? {greater} : {less})")}});
    add({"posterize",
         "Posterize",
         "Only leaves so many steps",
         Maths,
         {any("a", "A"), number("steps", "Steps", 4.0F, Edit::Count)},
         {result("(floor({a} * {steps} + 0.5) / {steps})")}});
    add(maths("logarithm", "Logarithm2", "", {any("a", "A", 1.0F)}, "log2(max({a}, @(1e-10)))"));
    add(maths("exponential", "Exponential2", "2 to the power of A", {any("a", "A")},
              "exp2(min({a}, @(60.0)))"));

    add({"combine",
         "Combine",
         "Puts single numbers together",
         Vectors,
         {number("x", "X / R"), number("y", "Y / G"), number("z", "Z / B"),
          number("w", "W / A", 1.0F)},
         {out("xyz", "XYZ", 3, "vec3({x}, {y}, {z})"), out("xy", "XY", 2, "vec2({x}, {y})"),
          out("xyzw", "XYZW", 4, "vec4({x}, {y}, {z}, {w})")}});
    add({"split",
         "Split",
         "Takes the single numbers out",
         Vectors,
         {{"v", "Vector", 4, Edit::Vector, {}}},
         {out("x", "X / R", 1, "{v}.x"), out("y", "Y / G", 1, "{v}.y"),
          out("z", "Z / B", 1, "{v}.z"), out("w", "W / A", 1, "{v}.w")}});
    add({"dot",
         "Dot product",
         "How much two directions agree",
         Vectors,
         {vector("a", "A", {0, 1, 0}), vector("b", "B", {0, 1, 0})},
         {result("dot({a}, {b})", 1)}});
    add({"cross",
         "Cross product",
         "The direction that stands on both",
         Vectors,
         {vector("a", "A", {1, 0, 0}), vector("b", "B", {0, 1, 0})},
         {result("cross({a}, {b})", 3)}});
    add({"normalise",
         "Normalize",
         "Makes a direction 1 long",
         Vectors,
         {vector("v", "Vector", {0, 1, 0})},
         {result("({v} / max(length({v}), 1e-6))", 3)}});
    add({"length", "Length", "", Vectors, {vector("v", "Vector")}, {result("length({v})", 1)}});
    add({"distance",
         "Distance",
         "How far two places are apart",
         Vectors,
         {vector("a", "A"), vector("b", "B")},
         {result("distance({a}, {b})", 1)}});

    add({"reflect",
         "Reflect",
         "Throws a direction back from a surface",
         Vectors,
         {vector("v", "Vector", {0, -1, 0}), vector("normal", "Normal", {0, 1, 0})},
         {result("reflect({v}, normalize({normal} + vec3(0.0, 1e-9, 0.0)))", 3)}});
    add({"rotate_axis",
         "Rotate about axis",
         "Turns a direction or a place around an axis. Once around is 1",
         Vectors,
         {vector("v", "Vector"), vector("axis", "Axis", {0, 1, 0}), number("angle", "Angle"),
          vector("pivot", "Pivot")},
         {result("nf_turn({v}, {axis}, {angle}, {pivot})", 3)},
         {},
         "turn"});

    add({"adjust",
         "Hue and saturation",
         "Shifts the hue, and makes colours stronger or brighter",
         Colours,
         {colour("colour", "Colour", {0.8F, 0.3F, 0.1F}), number("hue", "Hue", 0.0F),
          number("saturation", "Saturation", 1.0F, Edit::Positive),
          number("brightness", "Brightness", 1.0F, Edit::Positive)},
         {result("nf_adjust({colour}, {hue}, {saturation}, {brightness})", 3)},
         {},
         "adjust"});
    add({"contrast",
         "Contrast",
         "Moves dark and bright apart",
         Colours,
         {colour("colour", "Colour", {0.5F, 0.5F, 0.5F}), number("contrast", "Contrast", 1.5F)},
         {result("max(({colour} - 0.18) * {contrast} + 0.18, vec3(0.0))", 3)}});
    add({"brightness",
         "Desaturate",
         "How bright a colour looks, without the colour",
         Colours,
         {colour("colour", "Colour", {0.5F, 0.5F, 0.5F})},
         {result("dot({colour}, vec3(0.2126, 0.7152, 0.0722))", 1)}});

    add({"overlay",
         "Overlay",
         "Makes dark parts darker and bright ones brighter",
         Colours,
         {colour("base", "Base", {0.5F, 0.5F, 0.5F}), colour("blend", "Blend", {0.5F, 0.5F, 0.5F})},
         {result("mix(2.0 * {base} * {blend}, 1.0 - 2.0 * (1.0 - {base}) * (1.0 - {blend}), "
                 "step(0.5, {base}))",
                 3)}});
    add({"screen_blend",
         "Screen",
         "Brightens, like two projectors on one wall",
         Colours,
         {colour("base", "Base", {0.5F, 0.5F, 0.5F}), colour("blend", "Blend", {0.5F, 0.5F, 0.5F})},
         {result("(1.0 - (1.0 - {base}) * (1.0 - {blend}))", 3)}});
    add({"soft_light",
         "Soft light",
         "A softer Overlay",
         Colours,
         {colour("base", "Base", {0.5F, 0.5F, 0.5F}), colour("blend", "Blend", {0.5F, 0.5F, 0.5F})},
         {result("((1.0 - 2.0 * {blend}) * {base} * {base} + 2.0 * {blend} * {base})", 3)}});
    add({"black_body",
         "Black body",
         "The colour of something that glows with heat: 1,900 is a candle, 6,500 is daylight",
         Colours,
         {number("kelvin", "Kelvin", 1900.0F, Edit::Positive)},
         {result("nf_black_body({kelvin})", 3)},
         {},
         "black_body"});

    add({"comment",
         "Comment",
         "A frame with a title. Nodes inside of it move along",
         Other,
         {},
         {}});
    return types;
}

const std::vector<NodeType>& all() {
    static const std::vector<NodeType> types = make_types();
    return types;
}

const NodeType& known(std::string_view key) { return *find_type(key); }

constexpr std::array<std::pair<std::string_view, std::string_view>, 17> library{{
    {"random", R"(
// After Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020.
vec3 nf_random(vec3 cell) {
    uvec3 v = uvec3(ivec3(floor(cell))) * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return vec3(v >> 8u) / 16777216.0;
}
)"},
    {"noise", R"(
float nf_slope(vec3 corner, vec3 from) { return dot(nf_random(corner) * 2.0 - 1.0, from); }
float nf_noise(vec3 p) {
    const vec3 i = floor(p);
    const vec3 f = p - i;
    const vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    const vec2 o = vec2(0.0, 1.0);
    const vec4 near = vec4(nf_slope(i, f), nf_slope(i + o.yxx, f - o.yxx),
                           nf_slope(i + o.xyx, f - o.xyx), nf_slope(i + o.yyx, f - o.yyx));
    const vec4 far = vec4(nf_slope(i + o.xxy, f - o.xxy), nf_slope(i + o.yxy, f - o.yxy),
                          nf_slope(i + o.xyy, f - o.xyy), nf_slope(i + o.yyy, f - o.yyy));
    const vec4 flat_ = mix(near, far, u.z);
    return mix(mix(flat_.x, flat_.y, u.x), mix(flat_.z, flat_.w, u.x), u.y);
}
float nf_fractal(vec3 p, float detail, float roughness) {
    const int count = int(clamp(detail, 1.0, 10.0));
    float sum = 0.0;
    float weight = 1.0;
    float all_ = 0.0;
    for (int i = 0; i < count; ++i) {
        sum += weight * nf_noise(p);
        all_ += weight;
        weight *= clamp(roughness, 0.0, 1.0);
        p = p * 2.0 + 17.3;
    }
    return clamp(0.5 + sum / all_, 0.0, 1.0);
}
)"},
    {"cells", R"(
// The distance to the nearest point, how far away the edge is, and a number for the cell.
vec3 nf_cells(vec3 p, float uneven) {
    const vec3 base = floor(p);
    float first = 9.0;
    float second = 9.0;
    vec3 cell = base;
    for (int i = 0; i < 27; ++i) {
        const vec3 other = base + vec3(i % 3, (i / 3) % 3, i / 9) - 1.0;
        const vec3 point = other + 0.5 + (nf_random(other) - 0.5) * clamp(uneven, 0.0, 1.0);
        const float d = distance(p, point);
        if (d < first) {
            second = first;
            first = d;
            cell = other;
        } else if (d < second) {
            second = d;
        }
    }
    return vec3(first, second - first, nf_random(cell + 57.0).x);
}
)"},
    {"bricks", R"(
vec2 nf_bricks(vec2 uv, vec2 count, float gap, float bevel, float shift) {
    const vec2 many = max(count, vec2(0.001));
    vec2 p = uv * many;
    p.x += shift * mod(floor(p.y), 2.0);
    const vec2 f = fract(p);
    const vec2 to_edge = min(f, 1.0 - f) / many;
    const float d = min(to_edge.x, to_edge.y) - gap * 0.5;
    // Never sharper than two pixels.
    const float soft = max(bevel, 2.0 * length(vec2(length(dFdx(uv)), length(dFdy(uv)))));
    return vec2(smoothstep(0.0, max(soft, 1e-5), d), nf_random(vec3(floor(p), 3.0)).x);
}
)"},
    {"hexagons", R"(
vec3 nf_hexagons(vec2 p, float gap, float bevel) {
    const vec2 s = vec2(1.0, 1.7320508);
    const vec2 a = mod(p, s) - s * 0.5;
    const vec2 b = mod(p - s * 0.5, s) - s * 0.5;
    const vec2 g = dot(a, a) < dot(b, b) ? a : b;
    const vec2 middle = p - g;
    const vec2 far = abs(g);
    const float to_edge = 0.5 - max(dot(far, s * 0.5), far.x);
    const float soft = max(bevel, 2.0 * length(vec2(length(dFdx(p)), length(dFdy(p)))));
    return vec3(smoothstep(0.0, max(soft, 1e-5), to_edge - gap * 0.5),
                nf_random(vec3(round(middle * vec2(2.0, 1.1547005)), 5.0)).x, length(g) * 2.0);
}
)"},
    {"checker", R"(
float nf_checker(vec2 p) { return mod(floor(p.x) + floor(p.y), 2.0); }
)"},
    {"world_uv", R"(
// Seen from the side that the surface faces most.
vec2 nf_world_uv() {
    const vec3 p = surface_position();
    const vec3 n = surface_normal();
    const vec3 a = abs(n);
    if (a.y >= a.x && a.y >= a.z) {
        return vec2(p.x, n.y < 0.0 ? -p.z : p.z);
    }
    return a.x > a.z ? vec2(n.x < 0.0 ? p.z : -p.z, -p.y) : vec2(n.z < 0.0 ? -p.x : p.x, -p.y);
}
)"},
    {"rotate", R"(
vec2 nf_rotate(vec2 p, float angle) {
    return vec2(cos(angle) * p.x - sin(angle) * p.y, sin(angle) * p.x + cos(angle) * p.y);
}
)"},
    {"bump", R"(
// How the height changes along the texture follows from how both change between pixels.
vec3 nf_bump(float height, float strength) {
    const vec2 across = dFdx(surface_uv());
    const vec2 down = dFdy(surface_uv());
    const vec2 change = vec2(dFdx(height), dFdy(height));
    const float size = across.x * down.y - down.x * across.y;
    if (abs(size) < 1e-14) {
        return vec3(0.0, 0.0, 1.0);
    }
    vec2 slope = vec2(change.x * down.y - change.y * across.y,
                      change.y * across.x - change.x * down.x) / size;
    slope *= strength * 0.02;
    slope /= max(length(slope) / 3.0, 1.0);
    return normalize(vec3(-slope.x, slope.y, 1.0));
}
)"},
    {"sides", R"(
vec3 nf_sides(float sharp) {
    const vec3 weights = pow(abs(surface_normal()), vec3(max(sharp, 0.01)));
    return weights / max(weights.x + weights.y + weights.z, 1e-5);
}
)"},
    {"flipbook", R"(
vec2 nf_flipbook(vec2 uv, float columns, float rows, float frame) {
    const vec2 many = max(vec2(floor(columns), floor(rows)), 1.0);
    const float number = mod(floor(frame), many.x * many.y);
    return (fract(uv) + vec2(mod(number, many.x), floor(number / many.x))) / many;
}
)"},
    {"slant", R"(
// The way to the viewer, as the texture sees it.
vec2 nf_slant() {
    const vec3 n = surface_normal();
    const vec3 dx = dFdx(surface_position());
    const vec3 dy = dFdy(surface_position());
    const vec2 across = dFdx(surface_uv());
    const vec2 down = dFdy(surface_uv());
    const float size = across.x * down.y - down.x * across.y;
    if (abs(size) < 1e-20) {
        return vec2(0.0);
    }
    vec3 right = (dx * down.y - dy * across.y) / size;
    vec3 low = (dy * across.x - dx * down.x) / size;
    const vec3 v = to_viewer();
    const vec2 slant = vec2(dot(v, right) / max(dot(right, right), 1e-10),
                            dot(v, low) / max(dot(low, low), 1e-10));
    return slant * length(right) / max(dot(n, v), 0.2);
}
)"},
    {"to_world", R"(
vec3 nf_to_world(vec3 detail) {
    const vec3 n = surface_normal();
    const vec3 dx = dFdx(surface_position());
    const vec3 dy = dFdy(surface_position());
    const vec2 across = dFdx(surface_uv());
    const vec2 down = dFdy(surface_uv());
    const float size = across.x * down.y - down.x * across.y;
    if (abs(size) < 1e-20) {
        return n;
    }
    vec3 right = (dx * down.y - dy * across.y) * sign(size);
    vec3 up = (dx * down.x - dy * across.x) * sign(size);
    right = normalize(right - n * dot(n, right) + 1e-20);
    up = normalize(up - n * dot(n, up) + 1e-20);
    return normalize(right * detail.x + up * detail.y + n * detail.z);
}
)"},
    {"turn", R"(
vec3 nf_turn(vec3 v, vec3 axis, float angle, vec3 pivot) {
    const vec3 a = axis / max(length(axis), 1e-6);
    const float turned = angle * 6.28318531;
    const vec3 p = v - pivot;
    return pivot + p * cos(turned) + cross(a, p) * sin(turned) +
           a * dot(a, p) * (1.0 - cos(turned));
}
)"},
    {"black_body", R"(
// After Krystek, "An algorithm to calculate correlated colour temperature", 1985.
vec3 nf_black_body(float kelvin) {
    const float t = clamp(kelvin, 1000.0, 15000.0);
    const float u = (0.860117757 + 1.54118254e-4 * t + 1.28641212e-7 * t * t) /
                    (1.0 + 8.42420235e-4 * t + 7.08145163e-7 * t * t);
    const float v = (0.317398726 + 4.22806245e-5 * t + 4.20481691e-8 * t * t) /
                    (1.0 - 2.89741816e-5 * t + 1.61456053e-7 * t * t);
    const float x = 3.0 * u / (2.0 * u - 8.0 * v + 4.0);
    const float y = 2.0 * v / (2.0 * u - 8.0 * v + 4.0);
    const vec3 xyz = vec3(x / y, 1.0, (1.0 - x - y) / y);
    const vec3 rgb = mat3(3.2404542, -0.9692660, 0.0556434, -1.5371385, 1.8760108, -0.2040259,
                          -0.4985314, 0.0415560, 1.0572252) * xyz;
    return max(rgb, vec3(0.0)) / max(max(rgb.r, rgb.g), max(rgb.b, 1e-5));
}
)"},
    {"divide", R"(
float nf_divide(float a, float b) { return b == 0.0 ? 0.0 : a / b; }
vec2 nf_divide(vec2 a, vec2 b) { return vec2(nf_divide(a.x, b.x), nf_divide(a.y, b.y)); }
vec3 nf_divide(vec3 a, vec3 b) { return vec3(nf_divide(a.xy, b.xy), nf_divide(a.z, b.z)); }
vec4 nf_divide(vec4 a, vec4 b) { return vec4(nf_divide(a.xyz, b.xyz), nf_divide(a.w, b.w)); }
)"},
    {"adjust", R"(
vec3 nf_adjust(vec3 colour, float hue, float saturation, float brightness) {
    // Turns around the grey axis.
    const vec3 axis = vec3(0.57735027);
    const float angle = hue * 6.28318531;
    vec3 turned = colour * cos(angle) + cross(axis, colour) * sin(angle) +
                  axis * dot(axis, colour) * (1.0 - cos(angle));
    const float grey = dot(turned, vec3(0.2126, 0.7152, 0.0722));
    return max(mix(vec3(grey), turned, saturation) * brightness, vec3(0.0));
}
)"},
}};

} // namespace

std::string_view name_of(Category category) {
    switch (category) {
    case Category::Output:
        return "Output";
    case Category::Pictures:
        return "Textures";
    case Category::Values:
        return "Values";
    case Category::Surface:
        return "Surface";
    case Category::Patterns:
        return "Patterns";
    case Category::Maths:
        return "Math";
    case Category::Vectors:
        return "Vectors";
    case Category::Colours:
        return "Colours";
    case Category::Other:
        return "Other";
    }
    return "";
}

std::span<const NodeType> node_types() { return all(); }

const NodeType* find_type(std::string_view key) {
    const auto found = std::ranges::find(all(), key, &NodeType::key);
    return found == all().end() ? nullptr : &*found;
}

std::optional<std::size_t> find_pin(std::span<const Pin> pins, std::string_view key) {
    const auto found = std::ranges::find(pins, key, &Pin::key);
    return found == pins.end() ? std::nullopt
                               : std::optional(static_cast<std::size_t>(found - pins.begin()));
}

const NodeType& output_type() {
    static const NodeType& type = known("output");
    return type;
}
const NodeType& picture_type() {
    static const NodeType& type = known("picture");
    return type;
}
const NodeType& texture_object_type() {
    static const NodeType& type = known("texture_object");
    return type;
}
const NodeType& aligned_type() {
    static const NodeType& type = known("aligned");
    return type;
}
bool has_picture(const NodeType& type) {
    return &type == &picture_type() || &type == &texture_object_type() || &type == &aligned_type();
}
const NodeType& comment_type() {
    static const NodeType& type = known("comment");
    return type;
}

std::string_view library_code(std::string_view name) {
    const auto found =
        std::ranges::find(library, name, &std::pair<std::string_view, std::string_view>::first);
    return found == library.end() ? std::string_view() : found->second;
}

} // namespace nf::material
