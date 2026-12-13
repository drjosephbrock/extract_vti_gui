#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

// Is a point outside the fluid domain? (ADR 0004.) The boundary faces of a US3D grid, all zones
// together, enclose its fluid domain. A point is outside when it lies behind the boundary at its
// closest point on it, judged by the angle-weighted pseudo-normal of the feature (face, edge or
// vertex) that closest point lies on (Baerentzen & Aanaes, 2005). Unlike the plain face normal,
// that is right at concave edges and corners too. Quads are split into two triangles.
// Queries are const and thread-safe.
class OutsideTest {
public:
    using Vec3 = std::array<double, 3>;

    // xyz: 3 per node. faceNodes: 4 per face, 0-based, the 4th -1 for a triangle.
    // faceNormals: 3 per face, pointing into the fluid (only their direction matters).
    OutsideTest(std::span<const double> xyz, std::span<const int32_t> faceNodes, std::span<const double> faceNormals);

    bool isOutside(const Vec3& p) const;
    // Distance to the boundary, negative outside the fluid.
    double signedDistance(const Vec3& p) const;

    int64_t numTriangles() const { return static_cast<int64_t>(m_tris.size()); }

private:
    struct Triangle {
        int32_t v[3];
        int32_t e[3]; // edges v0-v1, v1-v2, v2-v0
        Vec3 normal;  // unit, into the fluid
    };
    struct Node {
        Vec3 lo, hi;
        int32_t first = 0, count = 0; // leaf: m_order[first, first + count)
        int32_t left = -1, right = -1;
    };

    int32_t build(int32_t first, int32_t count, std::vector<Vec3>& centroid);
    Vec3 vertex(int32_t v) const { return {m_xyz[3 * v], m_xyz[3 * v + 1], m_xyz[3 * v + 2]}; }

    std::vector<double> m_xyz;
    std::vector<Triangle> m_tris;
    std::vector<Vec3> m_vertexNormal; // angle-weighted sum of incident triangle normals
    std::vector<Vec3> m_edgeNormal;   // sum of the incident triangle normals
    std::vector<Node> m_nodes;        // bounding-volume hierarchy, root first
    std::vector<int32_t> m_order;     // triangle indices, grouped by leaf
};
