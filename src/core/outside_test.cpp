#include "core/outside_test.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace {

using Vec3 = OutsideTest::Vec3;

Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 scale(const Vec3& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

// Interior angle at a between b and c.
double angle(const Vec3& a, const Vec3& b, const Vec3& c)
{
    const Vec3 u = sub(b, a), v = sub(c, a);
    return std::atan2(std::sqrt(dot(cross(u, v), cross(u, v))), dot(u, v));
}

double boxDistance2(const Vec3& p, const Vec3& lo, const Vec3& hi)
{
    double d = 0.0;
    for (int a = 0; a < 3; ++a) {
        const double t = p[a] < lo[a] ? lo[a] - p[a] : (p[a] > hi[a] ? p[a] - hi[a] : 0.0);
        d += t * t;
    }
    return d;
}

// Where the closest point of triangle abc to p lies.
enum class Feature { VertexA, VertexB, VertexC, EdgeAB, EdgeBC, EdgeCA, Face };

// Ericson, Real-Time Collision Detection, 5.1.5.
Vec3 closestOnTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c, Feature& feature)
{
    const Vec3 ab = sub(b, a), ac = sub(c, a), ap = sub(p, a);
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) {
        feature = Feature::VertexA;
        return a;
    }
    const Vec3 bp = sub(p, b);
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) {
        feature = Feature::VertexB;
        return b;
    }
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        feature = Feature::EdgeAB;
        return add(a, scale(ab, d1 / (d1 - d3)));
    }
    const Vec3 cp = sub(p, c);
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) {
        feature = Feature::VertexC;
        return c;
    }
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        feature = Feature::EdgeCA;
        return add(a, scale(ac, d2 / (d2 - d6)));
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
        feature = Feature::EdgeBC;
        return add(b, scale(sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
    }
    feature = Feature::Face;
    const double denom = 1.0 / (va + vb + vc);
    return add(a, add(scale(ab, vb * denom), scale(ac, vc * denom)));
}

constexpr int32_t kLeafSize = 4;

} // namespace

OutsideTest::OutsideTest(std::span<const double> xyz, std::span<const int32_t> faceNodes,
                         std::span<const double> faceNormals)
    : m_xyz(xyz.begin(), xyz.end())
{
    if (xyz.size() % 3 != 0 || faceNodes.size() % 4 != 0 || faceNormals.size() != faceNodes.size() / 4 * 3)
        throw std::invalid_argument("OutsideTest: xyz needs 3 values per node, faces 4 nodes and 3 normal values each");
    const int32_t numNodes = static_cast<int32_t>(xyz.size() / 3);

    // Triangles, each normal turned to agree with its face's (into the fluid).
    std::unordered_map<uint64_t, int32_t> edgeOf;
    const auto edge = [&](int32_t a, int32_t b) {
        const uint64_t key = (static_cast<uint64_t>(std::min(a, b)) << 32) | static_cast<uint32_t>(std::max(a, b));
        const auto [it, added] = edgeOf.try_emplace(key, static_cast<int32_t>(m_edgeNormal.size()));
        if (added)
            m_edgeNormal.push_back({0.0, 0.0, 0.0});
        return it->second;
    };
    m_vertexNormal.assign(static_cast<size_t>(numNodes), {0.0, 0.0, 0.0});
    for (size_t f = 0; f < faceNodes.size() / 4; ++f) {
        const int32_t* n = &faceNodes[4 * f];
        const Vec3 faceNormal{faceNormals[3 * f], faceNormals[3 * f + 1], faceNormals[3 * f + 2]};
        const int corners = n[3] < 0 ? 3 : 4;
        for (int k = 0; k < corners; ++k)
            if (n[k] < 0 || n[k] >= numNodes)
                throw std::invalid_argument("OutsideTest: face node out of range");
        const int32_t split[2][3] = {{n[0], n[1], n[2]}, {n[0], n[2], n[3]}};
        for (int t = 0; t < corners - 2; ++t) {
            Triangle tri{{split[t][0], split[t][1], split[t][2]}, {}, {}};
            const Vec3 a = vertex(tri.v[0]), b = vertex(tri.v[1]), c = vertex(tri.v[2]);
            Vec3 nrm = cross(sub(b, a), sub(c, a));
            const double len = std::sqrt(dot(nrm, nrm));
            if (!(len > 0.0))
                continue; // degenerate: has no side
            tri.normal = scale(nrm, (dot(nrm, faceNormal) < 0.0 ? -1.0 : 1.0) / len);
            for (int k = 0; k < 3; ++k) {
                tri.e[k] = edge(tri.v[k], tri.v[(k + 1) % 3]);
                m_edgeNormal[static_cast<size_t>(tri.e[k])] = add(m_edgeNormal[static_cast<size_t>(tri.e[k])], tri.normal);
                const double w = angle(vertex(tri.v[k]), vertex(tri.v[(k + 1) % 3]), vertex(tri.v[(k + 2) % 3]));
                m_vertexNormal[static_cast<size_t>(tri.v[k])] =
                    add(m_vertexNormal[static_cast<size_t>(tri.v[k])], scale(tri.normal, w));
            }
            m_tris.push_back(tri);
        }
    }
    if (m_tris.empty())
        throw std::invalid_argument("OutsideTest: no boundary faces with area");

    std::vector<Vec3> centroid(m_tris.size());
    for (size_t t = 0; t < m_tris.size(); ++t)
        centroid[t] = scale(add(add(vertex(m_tris[t].v[0]), vertex(m_tris[t].v[1])), vertex(m_tris[t].v[2])), 1.0 / 3.0);
    m_order.resize(m_tris.size());
    for (size_t t = 0; t < m_order.size(); ++t)
        m_order[t] = static_cast<int32_t>(t);
    m_nodes.reserve(2 * m_tris.size() / kLeafSize + 1);
    build(0, static_cast<int32_t>(m_tris.size()), centroid);
}

int32_t OutsideTest::build(int32_t first, int32_t count, std::vector<Vec3>& centroid)
{
    const int32_t index = static_cast<int32_t>(m_nodes.size());
    m_nodes.emplace_back();
    Node node;
    node.lo = {std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    node.hi = scale(node.lo, -1.0);
    Vec3 clo = node.lo, chi = node.hi;
    for (int32_t i = first; i < first + count; ++i) {
        const Triangle& t = m_tris[static_cast<size_t>(m_order[static_cast<size_t>(i)])];
        for (const int32_t v : t.v)
            for (int a = 0; a < 3; ++a) {
                node.lo[a] = std::min(node.lo[a], m_xyz[3 * static_cast<size_t>(v) + a]);
                node.hi[a] = std::max(node.hi[a], m_xyz[3 * static_cast<size_t>(v) + a]);
            }
        const Vec3& c = centroid[static_cast<size_t>(m_order[static_cast<size_t>(i)])];
        for (int a = 0; a < 3; ++a) {
            clo[a] = std::min(clo[a], c[a]);
            chi[a] = std::max(chi[a], c[a]);
        }
    }
    if (count <= kLeafSize) {
        node.first = first;
        node.count = count;
    } else {
        // Split at the median centroid along the centroids' longest extent.
        int axis = 0;
        for (int a = 1; a < 3; ++a)
            if (chi[a] - clo[a] > chi[axis] - clo[axis])
                axis = a;
        const int32_t half = count / 2;
        std::nth_element(m_order.begin() + first, m_order.begin() + first + half, m_order.begin() + first + count,
                         [&](int32_t x, int32_t y) {
                             return centroid[static_cast<size_t>(x)][axis] < centroid[static_cast<size_t>(y)][axis];
                         });
        node.left = build(first, half, centroid);
        node.right = build(first + half, count - half, centroid);
    }
    m_nodes[static_cast<size_t>(index)] = node;
    return index;
}

double OutsideTest::signedDistance(const Vec3& p) const
{
    double best = std::numeric_limits<double>::infinity();
    Vec3 bestPoint{}, bestNormal{};
    int32_t stack[128];
    int depth = 0;
    stack[depth++] = 0;
    while (depth > 0) {
        const Node& node = m_nodes[static_cast<size_t>(stack[--depth])];
        if (boxDistance2(p, node.lo, node.hi) >= best)
            continue;
        if (node.left < 0) {
            for (int32_t i = node.first; i < node.first + node.count; ++i) {
                const Triangle& t = m_tris[static_cast<size_t>(m_order[static_cast<size_t>(i)])];
                Feature feature;
                const Vec3 q = closestOnTriangle(p, vertex(t.v[0]), vertex(t.v[1]), vertex(t.v[2]), feature);
                const Vec3 d = sub(p, q);
                const double d2 = dot(d, d);
                if (d2 >= best)
                    continue;
                best = d2;
                bestPoint = q;
                switch (feature) {
                case Feature::VertexA: bestNormal = m_vertexNormal[static_cast<size_t>(t.v[0])]; break;
                case Feature::VertexB: bestNormal = m_vertexNormal[static_cast<size_t>(t.v[1])]; break;
                case Feature::VertexC: bestNormal = m_vertexNormal[static_cast<size_t>(t.v[2])]; break;
                case Feature::EdgeAB: bestNormal = m_edgeNormal[static_cast<size_t>(t.e[0])]; break;
                case Feature::EdgeBC: bestNormal = m_edgeNormal[static_cast<size_t>(t.e[1])]; break;
                case Feature::EdgeCA: bestNormal = m_edgeNormal[static_cast<size_t>(t.e[2])]; break;
                case Feature::Face: bestNormal = t.normal; break;
                }
            }
            continue;
        }
        // Visit the nearer child first: push it last.
        const Node& l = m_nodes[static_cast<size_t>(node.left)];
        const Node& r = m_nodes[static_cast<size_t>(node.right)];
        const bool leftNearer = boxDistance2(p, l.lo, l.hi) <= boxDistance2(p, r.lo, r.hi);
        if (depth + 2 > static_cast<int>(std::size(stack)))
            throw std::runtime_error("OutsideTest: tree too deep");
        stack[depth++] = leftNearer ? node.right : node.left;
        stack[depth++] = leftNearer ? node.left : node.right;
    }
    const double distance = std::sqrt(best);
    return dot(sub(p, bestPoint), bestNormal) < 0.0 ? -distance : distance;
}

bool OutsideTest::isOutside(const Vec3& p) const
{
    return signedDistance(p) < 0.0;
}
