// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/skin.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <limits>
#include <numeric>
#include <thread>
#include <unordered_map>

namespace nf::geometry {
namespace {

using Index = std::uint32_t;

/// Weaker than this cannot be seen.
constexpr float weakest = 0.002F;

struct PlaceHash {
    std::size_t operator()(Vec3 p) const {
        // Adding 0 makes -0 the same as 0.
        const auto bits = [](float f) {
            return std::size_t{std::bit_cast<std::uint32_t>(f + 0.0F)};
        };
        return (bits(p.x) * 73856093U) ^ (bits(p.y) * 19349663U) ^ (bits(p.z) * 83492791U);
    }
};
using Places = std::unordered_map<Vec3, Index, PlaceHash>;

/// Gives points at the same place the same number.
struct Welded {
    Surface surface;
    std::vector<Index> number; ///< For each point of the original.
};
Welded weld(const Surface& surface) {
    Welded result;
    Places known;
    for (const Vec3 p : surface.points) {
        const auto [found, is_new] =
            known.try_emplace(p, static_cast<Index>(result.surface.points.size()));
        if (is_new) {
            result.surface.points.push_back(p);
        }
        result.number.push_back(found->second);
    }
    for (const auto& [a, b, c] : surface.triangles) {
        const std::array<Index, 3> t{result.number[a], result.number[b], result.number[c]};
        if (t[0] != t[1] && t[1] != t[2] && t[2] != t[0]) {
            result.surface.triangles.push_back(t);
        }
    }
    return result;
}

Vec3 nearest_on(const BoneLine& line, Vec3 p) {
    const Vec3 way = line.to - line.from;
    const float size = dot(way, way);
    const float t = size > 0.0F ? std::clamp(dot(p - line.from, way) / size, 0.0F, 1.0F) : 0.0F;
    return line.from + way * t;
}

/// The share of each corner in the place of a triangle that is nearest to a point.
std::array<float, 3> nearest_in(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    // From "Real-Time Collision Detection" by Christer Ericson: looks in which region p is.
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;
    const Vec3 ap = p - a;
    const float d1 = dot(ab, ap);
    const float d2 = dot(ac, ap);
    if (d1 <= 0.0F && d2 <= 0.0F) {
        return {1.0F, 0.0F, 0.0F};
    }
    const Vec3 bp = p - b;
    const float d3 = dot(ab, bp);
    const float d4 = dot(ac, bp);
    if (d3 >= 0.0F && d4 <= d3) {
        return {0.0F, 1.0F, 0.0F};
    }
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0F && d1 >= 0.0F && d3 <= 0.0F) {
        const float v = d1 / (d1 - d3);
        return {1.0F - v, v, 0.0F};
    }
    const Vec3 cp = p - c;
    const float d5 = dot(ab, cp);
    const float d6 = dot(ac, cp);
    if (d6 >= 0.0F && d5 <= d6) {
        return {0.0F, 0.0F, 1.0F};
    }
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0F && d2 >= 0.0F && d6 <= 0.0F) {
        const float w = d2 / (d2 - d6);
        return {1.0F - w, 0.0F, w};
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0F && d4 - d3 >= 0.0F && d5 - d6 >= 0.0F) {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return {0.0F, 1.0F - w, w};
    }
    const float all = va + vb + vc;
    if (!(all > 0.0F)) {
        return {1.0F, 0.0F, 0.0F}; // A triangle without an area.
    }
    return {va / all, vb / all, vc / all};
}

/// A symmetric matrix with few entries: what is beside the diagonal, row by row.
struct Spread {
    std::vector<Index> first;
    std::vector<Index> to;
    std::vector<float> flow;
    std::vector<float> diagonal;

    void multiply(const std::vector<float>& x, std::vector<float>& out) const {
        for (std::size_t i = 0; i < diagonal.size(); ++i) {
            float sum = diagonal[i] * x[i];
            for (Index k = first[i]; k < first[i + 1]; ++k) {
                sum -= flow[k] * x[to[k]];
            }
            out[i] = sum;
        }
    }
};

/// Solves matrix * x = b with conjugate gradients, beginning with something near the result.
std::vector<float> solve(const Spread& matrix, const std::vector<float>& b, std::vector<float> x) {
    const std::size_t n = b.size();
    std::vector<float> r(n);
    matrix.multiply(x, r);
    for (std::size_t i = 0; i < n; ++i) {
        r[i] = b[i] - r[i];
    }
    std::vector<float> z(n);
    std::vector<float> p(n);
    std::vector<float> q(n);
    const auto product = [n](const std::vector<float>& u, const std::vector<float>& v) {
        double sum = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            sum += static_cast<double>(u[i]) * static_cast<double>(v[i]);
        }
        return sum;
    };
    const auto precondition = [&] {
        for (std::size_t i = 0; i < n; ++i) {
            z[i] = r[i] / matrix.diagonal[i];
        }
    };
    precondition();
    p = z;
    double rz = product(r, z);
    const double enough = rz * 1e-6; // Nobody sees a thousandth of a weight.
    for (int round = 0; round < 400 && rz > enough && rz > 0.0; ++round) {
        matrix.multiply(p, q);
        const double pq = product(p, q);
        if (!(pq > 0.0)) {
            break;
        }
        const auto alpha = static_cast<float>(rz / pq);
        for (std::size_t i = 0; i < n; ++i) {
            x[i] += alpha * p[i];
            r[i] -= alpha * q[i];
        }
        precondition();
        const double next = product(r, z);
        const auto beta = static_cast<float>(next / rz);
        rz = next;
        for (std::size_t i = 0; i < n; ++i) {
            p[i] = z[i] + beta * p[i];
        }
    }
    return x;
}

} // namespace

float PointWeights::of(std::uint32_t bone) const {
    float sum = 0.0F;
    for (std::size_t i = 0; i < bones_per_point; ++i) {
        sum += bones.at(i) == bone ? weights.at(i) : 0.0F;
    }
    return sum;
}

float PointWeights::sum() const { return weights[0] + weights[1] + weights[2] + weights[3]; }

void PointWeights::add(std::uint32_t bone, float weight) {
    std::size_t place = 0;
    for (std::size_t i = 0; i < bones_per_point; ++i) {
        if (weights.at(i) > 0.0F && bones.at(i) == bone) {
            weights.at(i) += weight;
            return;
        }
        place = weights.at(i) < weights.at(place) ? i : place;
    }
    if (weight > weights.at(place)) {
        bones.at(place) = static_cast<std::uint16_t>(bone);
        weights.at(place) = weight;
    }
}

void PointWeights::set(std::uint32_t bone, float weight) {
    weight = std::clamp(weight, 0.0F, 1.0F);
    const float before = of(bone);
    float others = sum() - before;
    // Whoever had it gets it back, and nobody has more than there is.
    const float wanted = std::min(
        weight < before && others > weakest ? others + before - weight : others, 1.0F - weight);
    std::size_t place = bones_per_point;
    for (std::size_t i = 0; i < bones_per_point; ++i) {
        if (bones.at(i) == bone && weights.at(i) > 0.0F) {
            weights.at(i) = 0.0F;
            place = std::min(place, i);
        }
    }
    if (place == bones_per_point) {
        place = static_cast<std::size_t>(std::ranges::min_element(weights) - weights.begin());
        others -= weights.at(place);
        weights.at(place) = 0.0F;
    }
    for (float& other : weights) {
        other = others > 0.0F ? other * wanted / others : 0.0F;
    }
    bones.at(place) = static_cast<std::uint16_t>(bone);
    weights.at(place) = weight;
    tidy();
}

void PointWeights::tidy(bool whole) {
    std::array<std::pair<float, std::uint16_t>, bones_per_point> all;
    for (std::size_t i = 0; i < bones_per_point; ++i) {
        const float weight = weights.at(i) > weakest ? weights.at(i) : 0.0F;
        all.at(i) = {weight, weight > 0.0F ? bones.at(i) : std::uint16_t{0}};
    }
    std::ranges::stable_sort(all, [](const auto& a, const auto& b) { return a.first > b.first; });
    const float total = all[0].first + all[1].first + all[2].first + all[3].first;
    const float scale = total > 0.0F && (whole || total > 1.0F) ? 1.0F / total : 1.0F;
    // Whole steps of 1/10000. The strongest takes what rounding leaves over.
    constexpr float steps = 10000.0F;
    std::array<int, bones_per_point> parts{};
    for (std::size_t i = 0; i < bones_per_point; ++i) {
        parts.at(i) = static_cast<int>(std::lround(all.at(i).first * scale * steps));
    }
    const int wanted = static_cast<int>(std::lround(std::min(total * scale, 1.0F) * steps));
    parts[0] += wanted - std::accumulate(parts.begin(), parts.end(), 0);
    for (std::size_t i = 0; i < bones_per_point; ++i) {
        bones.at(i) = parts.at(i) > 0 ? all.at(i).second : std::uint16_t{0};
        weights.at(i) = static_cast<float>(std::max(parts.at(i), 0)) / steps;
    }
}

Surface surface_of(const PolyMesh& mesh) {
    Surface surface;
    surface.points = mesh.points;
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        const std::vector<Index> cut = triangulate(mesh, f);
        for (std::size_t i = 0; i + 2 < cut.size(); i += 3) {
            surface.triangles.push_back({cut[i], cut[i + 1], cut[i + 2]});
        }
    }
    return surface;
}

std::vector<PointWeights> automatic_weights(const Surface& original,
                                            std::span<const BoneLine> bones) {
    std::vector<PointWeights> result(original.points.size());
    if (bones.empty() || original.points.empty()) {
        return result;
    }
    const Welded welded = weld(original);
    const Surface& surface = welded.surface;
    const std::size_t n = surface.points.size();

    // How heat flows between points, and how much surface each has.
    std::vector<Vec3> normals(n);
    std::vector<float> areas(n, 0.0F);
    std::vector<std::tuple<Index, Index, float>> flows;
    flows.reserve(surface.triangles.size() * 6);
    for (const auto& t : surface.triangles) {
        const Vec3 normal = cross(surface.points[t[1]] - surface.points[t[0]],
                                  surface.points[t[2]] - surface.points[t[0]]);
        const float twice = length(normal);
        for (std::size_t i = 0; i < 3; ++i) {
            const Index a = t.at(i);
            const Index b = t.at((i + 1) % 3);
            const Index c = t.at((i + 2) % 3);
            normals[a] = normals[a] + normal;
            areas[a] += twice / 6.0F;
            // The cotangent of the angle at c. Long thin triangles would make it extreme.
            const float along =
                dot(surface.points[a] - surface.points[c], surface.points[b] - surface.points[c]);
            const float flow = 0.5F * std::clamp(along / std::max(twice, 1e-20F), 0.05F, 10.0F);
            flows.emplace_back(a, b, flow);
            flows.emplace_back(b, a, flow);
        }
    }
    std::ranges::sort(flows, {},
                      [](const auto& f) { return std::pair(std::get<0>(f), std::get<1>(f)); });

    // Each point is heated by its nearest bone, the more the nearer that is.
    Vec3 low = surface.points.front();
    Vec3 high = low;
    for (const Vec3 p : surface.points) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    const float closest = std::max(length(high - low) * 1e-3F, 1e-12F);
    std::vector<std::vector<Index>> nearest(n);
    std::vector<float> heat(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3 p = surface.points[i];
        float best = std::numeric_limits<float>::infinity();
        std::vector<float> distances(bones.size());
        for (std::size_t b = 0; b < bones.size(); ++b) {
            const Vec3 out = p - nearest_on(bones[b], p);
            // A bone outside of the surface, such as that of the other leg, counts as farther.
            const bool inside = dot(out, normals[i]) >= 0.0F;
            distances[b] = std::max(length(out), closest) * (inside ? 1.0F : 2.0F);
            best = std::min(best, distances[b]);
        }
        for (std::size_t b = 0; b < bones.size(); ++b) {
            if (distances[b] <= best * 1.0001F) {
                nearest[i].push_back(static_cast<Index>(b));
            }
        }
        // With 1, limbs would be soft everywhere. This keeps that to the joints.
        constexpr float power = 3.0F;
        heat[i] = power * std::max(areas[i], closest * closest) / (best * best);
    }

    Spread matrix;
    matrix.diagonal = heat;
    for (std::size_t k = 0; k < flows.size(); ++k) {
        const auto [a, b, flow] = flows[k];
        while (matrix.first.size() <= a) {
            matrix.first.push_back(static_cast<Index>(matrix.to.size()));
        }
        if (k > 0 && std::get<0>(flows[k - 1]) == a && std::get<1>(flows[k - 1]) == b) {
            matrix.flow.back() += flow;
        } else {
            matrix.to.push_back(b);
            matrix.flow.push_back(flow);
        }
        matrix.diagonal[a] += flow;
    }
    while (matrix.first.size() <= n) {
        matrix.first.push_back(static_cast<Index>(matrix.to.size()));
    }

    std::vector<std::vector<std::pair<float, Index>>> found(n);
    std::vector<std::vector<float>> spreads(bones.size());
    const auto spread_from = [&](std::size_t b) {
        std::vector<float> source(n, 0.0F);
        std::vector<float> begin(n, 0.0F);
        bool any = false;
        for (std::size_t i = 0; i < n; ++i) {
            if (std::ranges::find(nearest[i], static_cast<Index>(b)) != nearest[i].end()) {
                begin[i] = 1.0F / static_cast<float>(nearest[i].size());
                source[i] = heat[i] * begin[i];
                any = true;
            }
        }
        if (any) {
            spreads[b] = solve(matrix, source, std::move(begin));
        }
    };
    {
        // Each bone on its own, so several can be worked out at the same time.
        std::atomic<std::size_t> next = 0;
        const auto work = [&] {
            for (std::size_t b = next++; b < bones.size(); b = next++) {
                spread_from(b);
            }
        };
        constexpr std::size_t worth_it = 2000;
        const std::size_t cores =
            n > worth_it ? std::clamp(std::thread::hardware_concurrency(), 1U, 16U) : 1U;
        std::vector<std::thread> helpers;
        for (std::size_t i = 1; i < std::min(cores, bones.size()); ++i) {
            helpers.emplace_back(work);
        }
        work();
        for (std::thread& helper : helpers) {
            helper.join();
        }
    }
    for (std::size_t b = 0; b < bones.size(); ++b) {
        const std::vector<float>& spread = spreads[b];
        for (std::size_t i = 0; i < spread.size(); ++i) {
            if (spread[i] > 0.01F) {
                found[i].emplace_back(spread[i], static_cast<Index>(b));
            }
        }
    }
    std::vector<PointWeights> own(n);
    for (std::size_t i = 0; i < n; ++i) {
        std::ranges::sort(found[i], [](const auto& a, const auto& b) { return a.first > b.first; });
        for (std::size_t k = 0; k < std::min(found[i].size(), bones_per_point); ++k) {
            own[i].bones.at(k) = static_cast<std::uint16_t>(found[i][k].second);
            own[i].weights.at(k) = found[i][k].first;
        }
        if (found[i].empty()) {
            own[i].bones[0] = static_cast<std::uint16_t>(nearest[i].front());
            own[i].weights[0] = 1.0F;
        }
        own[i].tidy(true);
    }
    for (std::size_t i = 0; i < result.size(); ++i) {
        result[i] = own[welded.number[i]];
    }
    return result;
}

std::vector<PointWeights>
transfer_weights(const Surface& from, std::span<const PointWeights> weights, const Surface& to) {
    std::vector<PointWeights> result(to.points.size());
    if (weights.size() != from.points.size() || weights.empty()) {
        return result;
    }
    if (from.points.size() == to.points.size() && from.triangles == to.triangles) {
        std::ranges::copy(weights, result.begin()); // The points were only moved.
        return result;
    }
    Places known;
    for (std::size_t i = 0; i < from.points.size(); ++i) {
        known.try_emplace(from.points[i], static_cast<Index>(i));
    }
    for (std::size_t i = 0; i < to.points.size(); ++i) {
        const Vec3 p = to.points[i];
        if (const auto same = known.find(p); same != known.end()) {
            result[i] = weights[same->second];
            continue;
        }
        float best = std::numeric_limits<float>::infinity();
        std::array<Index, 3> corners{};
        std::array<float, 3> shares{1.0F, 0.0F, 0.0F};
        for (const auto& t : from.triangles) {
            const Vec3 a = from.points[t[0]];
            const Vec3 b = from.points[t[1]];
            const Vec3 c = from.points[t[2]];
            const auto share = nearest_in(p, a, b, c);
            const float distance = length(a * share[0] + b * share[1] + c * share[2] - p);
            if (distance < best) {
                best = distance;
                corners = t;
                shares = share;
            }
        }
        // Twelve bones at most, of which the four strongest stay.
        std::vector<std::pair<std::uint16_t, float>> sums;
        float total = 0.0F;
        for (std::size_t c = 0; c < 3; ++c) {
            const PointWeights& corner = weights[corners.at(c)];
            total += corner.sum() * shares.at(c);
            for (std::size_t k = 0; k < bones_per_point; ++k) {
                const auto found = std::ranges::find(sums, corner.bones.at(k),
                                                     &std::pair<std::uint16_t, float>::first);
                if (found == sums.end()) {
                    sums.emplace_back(corner.bones.at(k), corner.weights.at(k) * shares.at(c));
                } else {
                    found->second += corner.weights.at(k) * shares.at(c);
                }
            }
        }
        for (const auto& [bone, weight] : sums) {
            result[i].add(bone, weight);
        }
        result[i].tidy(total > 0.999F);
    }
    return result;
}

std::vector<PointWeights> rounded_weights(const PolyMesh& mesh,
                                          std::span<const PointWeights> weights, int levels) {
    if (levels <= 0) {
        return {weights.begin(), weights.end()};
    }
    // Rounding only mixes points, whatever they are. So weights can take the place of their
    // coordinates, three bones at a time.
    std::vector<std::uint16_t> used;
    for (const PointWeights& point : weights) {
        for (std::size_t k = 0; k < bones_per_point; ++k) {
            if (point.weights.at(k) > 0.0F) {
                used.push_back(point.bones.at(k));
            }
        }
    }
    std::ranges::sort(used);
    const auto repeated = std::ranges::unique(used);
    used.erase(repeated.begin(), repeated.end());

    std::vector<PointWeights> result;
    std::vector<float> totals;
    for (std::size_t first = 0; first < used.size() || first == 0; first += 3) {
        const auto weight = [&](const PointWeights& point, std::size_t k) {
            return first + k < used.size() ? point.of(used[first + k]) : 0.0F;
        };
        PolyMesh mixed;
        mixed.faces = mesh.faces;
        for (const PointWeights& point : weights) {
            mixed.points.push_back({weight(point, 0), weight(point, 1), weight(point, 2)});
        }
        mixed = rounded(mixed, levels);
        result.resize(mixed.points.size());
        totals.resize(mixed.points.size(), 0.0F);
        for (std::size_t i = 0; i < mixed.points.size(); ++i) {
            const Vec3 sums = mixed.points[i];
            const std::array<float, 3> values{sums.x, sums.y, sums.z};
            for (std::size_t k = 0; k < 3 && first + k < used.size(); ++k) {
                if (values.at(k) > 0.0F) {
                    result[i].add(used[first + k], values.at(k));
                    totals[i] += values.at(k);
                }
            }
        }
    }
    for (std::size_t i = 0; i < result.size(); ++i) {
        result[i].tidy(totals[i] > 0.999F);
    }
    return result;
}

Mat4 bend_matrix(const PointWeights& weights, std::span<const Mat4> bones) {
    Mat4 sum;
    sum.elements.fill(0.0F);
    float left = 1.0F;
    for (std::size_t k = 0; k < bones_per_point; ++k) {
        if (weights.weights.at(k) <= 0.0F || weights.bones.at(k) >= bones.size()) {
            continue;
        }
        left -= weights.weights.at(k);
        for (std::size_t e = 0; e < sum.elements.size(); ++e) {
            sum.elements.at(e) += bones[weights.bones.at(k)].elements.at(e) * weights.weights.at(k);
        }
    }
    for (std::size_t i = 0; i < 4; ++i) {
        sum.at(i, i) += left;
    }
    return sum;
}

void bend(MeshData& mesh, std::span<const PointWeights> weights, std::span<const Mat4> bones) {
    for (std::size_t i = 0; i < std::min(mesh.vertices.size(), weights.size()); ++i) {
        const Mat4 matrix = bend_matrix(weights[i], bones);
        Vertex& vertex = mesh.vertices[i];
        vertex.position = transform_point(matrix, vertex.position);
        const auto columns = normal_matrix(matrix);
        const Vec3 normal = columns[0] * vertex.normal.x + columns[1] * vertex.normal.y +
                            columns[2] * vertex.normal.z;
        if (length(normal) > 1e-12F) {
            vertex.normal = normalise(normal);
        }
    }
}

Neighbours::Neighbours(const Surface& surface) {
    const Welded welded = weld(surface);
    const std::size_t n = welded.surface.points.size();
    std::vector<std::pair<Index, Index>> pairs;
    for (const auto& t : welded.surface.triangles) {
        for (std::size_t i = 0; i < 3; ++i) {
            pairs.emplace_back(t.at(i), t.at((i + 1) % 3));
            pairs.emplace_back(t.at((i + 1) % 3), t.at(i));
        }
    }
    std::ranges::sort(pairs);
    const auto repeated = std::ranges::unique(pairs);
    pairs.erase(repeated.begin(), repeated.end());
    // One of the points at each place stands for all of them.
    std::vector<Index> one(n);
    for (std::size_t i = surface.points.size(); i-- > 0;) {
        one[welded.number[i]] = static_cast<Index>(i);
    }
    std::vector<Index> starts(n + 1, 0);
    for (const auto& [a, b] : pairs) {
        ++starts[a + 1];
    }
    std::partial_sum(starts.begin(), starts.end(), starts.begin());
    for (const Index number : welded.number) {
        first_.push_back(static_cast<Index>(list_.size()));
        for (Index k = starts[number]; k < starts[number + 1]; ++k) {
            list_.push_back(one[pairs[k].second]);
        }
    }
    first_.push_back(static_cast<Index>(list_.size()));
}

std::span<const std::uint32_t> Neighbours::of(std::uint32_t point) const {
    return std::span(list_).subspan(first_[point], first_[point + 1] - first_[point]);
}

bool paint(std::vector<PointWeights>& weights, std::uint32_t bone, const Brush& brush,
           std::span<const Vec3> places, const Neighbours& neighbours,
           const std::vector<bool>& reachable) {
    if (weights.size() != places.size() || !(brush.radius > 0.0F)) {
        return false;
    }
    bool changed = false;
    const std::vector<PointWeights> before =
        brush.mode == Brush::Mode::Smooth ? weights : std::vector<PointWeights>{};
    for (std::size_t i = 0; i < weights.size(); ++i) {
        const float away = length(places[i] - brush.centre) / brush.radius;
        if (!(away < 1.0F) || (!reachable.empty() && !reachable[i])) {
            continue;
        }
        const float soft = 1.0F - away * away;
        const float amount = std::clamp(brush.strength, 0.0F, 1.0F) * soft * soft;
        const PointWeights old = weights[i];
        const float now = old.of(bone);
        switch (brush.mode) {
        case Brush::Mode::Add:
            weights[i].set(bone, now + amount);
            break;
        case Brush::Mode::Subtract:
            weights[i].set(bone, now - amount);
            break;
        case Brush::Mode::Set:
            weights[i].set(bone, now + (brush.value - now) * amount);
            break;
        case Brush::Mode::Smooth: {
            // All bones at once, so that the sum stays the same.
            const auto around = neighbours.of(static_cast<std::uint32_t>(i));
            if (around.empty()) {
                break;
            }
            std::array<std::pair<std::uint16_t, float>, 64> sums{};
            std::size_t used = 0;
            float total = 0.0F;
            const auto mix = [&](const PointWeights& from, float share) {
                for (std::size_t k = 0; k < bones_per_point; ++k) {
                    const float weight = from.weights.at(k) * share;
                    if (weight <= 0.0F) {
                        continue;
                    }
                    total += weight;
                    const auto end = sums.begin() + static_cast<std::ptrdiff_t>(used);
                    const auto found = std::find_if(sums.begin(), end, [&](const auto& sum) {
                        return sum.first == from.bones.at(k);
                    });
                    if (found != end) {
                        found->second += weight;
                    } else if (used < sums.size()) {
                        sums.at(used++) = {from.bones.at(k), weight};
                    }
                }
            };
            mix(old, 1.0F - amount);
            for (const std::uint32_t other : around) {
                mix(before[other], amount / static_cast<float>(around.size()));
            }
            PointWeights mixed;
            for (std::size_t k = 0; k < used; ++k) {
                mixed.add(sums.at(k).first, sums.at(k).second);
            }
            mixed.tidy(total > 0.999F);
            weights[i] = mixed;
            break;
        }
        }
        changed |= weights[i] != old;
    }
    return changed;
}

} // namespace nf::geometry
