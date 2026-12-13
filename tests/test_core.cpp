// The extraction core without any files: box geometry, binning, the outside test (against shapes
// made of unit cubes, where inside/outside is known exactly), the layered fill, and a whole
// extraction of a synthetic case.
#undef NDEBUG // the asserts are the test, keep them in Release builds
#include "core/extraction.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <tuple>
#include <vector>

namespace {

using Vec3 = ExtractionBox::Vec3;
using Cube = std::tuple<int, int, int>;

bool near(double a, double b, double tol = 1e-12)
{
    return std::abs(a - b) < tol;
}

bool near(const Vec3& a, const Vec3& b)
{
    return near(a[0], b[0]) && near(a[1], b[1]) && near(a[2], b[2]);
}

void testBox()
{
    const ExtractionBox b = ExtractionBox::around({1, 2, 3}, {2, 1, 0.5}, 0.5);
    assert((b.voxels == std::array<int64_t, 3>{4, 2, 1}));
    assert(near(b.origin(), {0, 1.5, 2.75}));
    assert(near(b.voxelCentre(0), {0.25, 1.75, 3.0}));
    assert(near(b.voxelCentre(7), {1.75, 2.25, 3.0}));
    assert(voxelsToCover(1.0, 0.1) == 10 && voxelsToCover(1.01, 0.1) == 11 && voxelsToCover(0.0, 0.1) == 1);
    assert(near(suggestVoxelSize(1000.0, 1000), 1.0) && near(suggestVoxelSize(1.0, 3), 0.69) && suggestVoxelSize(1.0, 0) == 0.0);
    assert(near(suggestVoxelSize(2.0e-9, 2000), 0.0001)); // cbrt(1e-12) = 1e-4

    // 90 degrees about z: local x = world y, local y = -world x.
    const ExtractionBox r = ExtractionBox::around({0, 0, 0}, {2, 1, 1}, 1.0, Quaternion::fromAxisAngle({0, 0, 1}, 90));
    assert((r.voxels == std::array<int64_t, 3>{2, 1, 1}));
    assert(near(r.origin(), {0.5, -1, -0.5}));
    assert(near(r.voxelCentre(1), {0, 0.5, 0}));
}

void testBinning()
{
    const ExtractionBox r = ExtractionBox::around({0, 0, 0}, {2, 1, 1}, 1.0, Quaternion::fromAxisAngle({0, 0, 1}, 90));
    // Cells: in voxel 1, in voxel 0, on the max face (outside), off to the side (outside), in voxel 0.
    const std::vector<double> centroids = {0, 0.5, 0, 0, -0.5, 0, 0.1, 1.0 + 1e-12, 0, 2, 0, 0, 0.2, -0.9, 0.1};
    const BinMap m = binCentroids(r, centroids);
    assert((m.cells == std::vector<int64_t>{0, 1, 4}));
    assert((m.voxels == std::vector<int64_t>{1, 0, 0}));
    assert((m.counts == std::vector<int32_t>{2, 1}));
    assert(countInside(r, centroids) == 3);

    std::vector<double> means(2);
    binMeans(m, std::vector<double>{10, 20, 40}, means);
    assert(means[0] == 30 && means[1] == 10);

    const ExtractionBox empty = ExtractionBox::around({5, 5, 5}, {1, 1, 1}, 1.0);
    std::vector<double> none(1);
    binMeans(binCentroids(empty, centroids), {}, none);
    assert(std::isnan(none[0]));
}

// The boundary of a set of unit cubes, as quads. normalsInto = true: normals point into the set
// (the set is the fluid); false: out of it (the set is a solid body).
struct Surface {
    std::vector<double> xyz;
    std::vector<int32_t> nodes;
    std::vector<double> normals;
};

Surface surfaceOf(const std::set<Cube>& cubes, bool normalsInto)
{
    Surface s;
    std::map<Cube, int32_t> id;
    const auto node = [&](int x, int y, int z) {
        const auto [it, added] = id.try_emplace({x, y, z}, static_cast<int32_t>(id.size()));
        if (added)
            s.xyz.insert(s.xyz.end(), {double(x), double(y), double(z)});
        return it->second;
    };
    for (const auto& [x, y, z] : cubes)
        for (int axis = 0; axis < 3; ++axis)
            for (int side = 0; side < 2; ++side) {
                int n[3] = {x, y, z};
                n[axis] += side ? 1 : -1;
                if (cubes.contains({n[0], n[1], n[2]}))
                    continue;
                // The face's 4 corners in the plane `axis` = cube + side.
                const int u = (axis + 1) % 3, v = (axis + 2) % 3;
                int c[4][3];
                for (int k = 0; k < 4; ++k) {
                    c[k][0] = x;
                    c[k][1] = y;
                    c[k][2] = z;
                    c[k][axis] += side;
                    c[k][u] += (k == 1 || k == 2);
                    c[k][v] += (k >= 2);
                }
                for (const auto& p : c)
                    s.nodes.push_back(node(p[0], p[1], p[2]));
                double nrm[3] = {0, 0, 0};
                nrm[axis] = (side ? 1.0 : -1.0) * (normalsInto ? -1.0 : 1.0);
                s.normals.insert(s.normals.end(), nrm, nrm + 3);
            }
    return s;
}

bool inSet(const std::set<Cube>& cubes, const Vec3& p)
{
    return cubes.contains({int(std::floor(p[0])), int(std::floor(p[1])), int(std::floor(p[2]))});
}

// Random points and points hugging concave edges and corners, against the exact answer.
void checkShape(const std::set<Cube>& cubes, bool setIsFluid, double lo, double hi)
{
    const Surface s = surfaceOf(cubes, setIsFluid);
    const OutsideTest test(s.xyz, s.nodes, s.normals);
    std::mt19937_64 rng(3);
    std::uniform_real_distribution<double> coord(lo, hi), jitter(-0.02, 0.02);
    int wrong = 0, total = 0;
    const auto check = [&](const Vec3& p) {
        const bool outside = setIsFluid ? !inSet(cubes, p) : inSet(cubes, p);
        if (test.isOutside(p) != outside) {
            std::fprintf(stderr, "(%g, %g, %g) misclassified\n", p[0], p[1], p[2]);
            ++wrong;
        }
        ++total;
    };
    for (int i = 0; i < 20000; ++i)
        check({coord(rng), coord(rng), coord(rng)});
    for (int x = int(lo); x <= int(hi); ++x) // near every lattice edge and corner
        for (int y = int(lo); y <= int(hi); ++y)
            for (int z = int(lo); z <= int(hi); ++z)
                for (int k = 0; k < 8; ++k)
                    check({x + jitter(rng), y + jitter(rng), z + 0.5 + jitter(rng)}),
                        check({x + jitter(rng), y + jitter(rng), z + jitter(rng)});
    assert(wrong == 0 && total > 20000);
}

void testOutside()
{
    // A solid L-shaped body with a block on top: concave edges and a concave corner, fluid around.
    checkShape({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, false, -1.5, 3.5);

    // A fluid domain: a 4x4x4 block (the far field) around a 2x2x2 solid body with a notch cut
    // into it, so the body has concave edges too.
    std::set<Cube> fluid;
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y)
            for (int z = 0; z < 4; ++z) {
                const bool body = x >= 1 && x <= 2 && y >= 1 && y <= 2 && z >= 1 && z <= 2 && !(x == 2 && y == 2 && z == 2);
                if (!body)
                    fluid.insert({x, y, z});
            }
    checkShape(fluid, true, -1.0, 5.0);

    // A solid wedge with a 14 degree knife edge: the triangle (0,0) (4,0) (4,1) extruded over
    // z in [0, 1]. Near acute edges a face normal gives the wrong side; pseudo-normals don't.
    {
        const std::vector<double> xyz = {0, 0, 0, 4, 0, 0, 4, 1, 0, 0, 0, 1, 4, 0, 1, 4, 1, 1};
        const std::vector<int32_t> nodes = {
            0, 1, 2, -1, 3, 4, 5, -1,           // bottom, top
            0, 1, 4, 3, 1, 2, 5, 4, 2, 0, 3, 5, // sides AB, BC, CA
        };
        const double up = std::hypot(1.0, 4.0);
        const std::vector<double> normals = {0, 0, -1, 0, 0, 1, 0, -1, 0, 1, 0, 0, -1 / up, 4 / up, 0};
        const OutsideTest wedge(xyz, nodes, normals);
        const auto inWedge = [](const Vec3& p) { return p[2] > 0 && p[2] < 1 && p[1] > 0 && p[0] < 4 && p[1] < p[0] / 4; };
        std::mt19937_64 rng(5);
        std::uniform_real_distribution<double> x(-1, 5), y(-1, 2), z(-0.5, 1.5), tip(-0.3, 0.3);
        int wrong = 0;
        for (int i = 0; i < 40000; ++i) {
            const Vec3 p = i % 2 ? Vec3{x(rng), y(rng), z(rng)} : Vec3{tip(rng), tip(rng) * 0.3, z(rng)};
            wrong += wedge.isOutside(p) != inWedge(p);
        }
        assert(wrong == 0);
    }

    // Signed distance: inside the domain positive, behind the body negative.
    const Surface s = surfaceOf(fluid, true);
    const OutsideTest test(s.xyz, s.nodes, s.normals);
    assert(near(test.signedDistance({0.5, 0.5, 0.5}), 0.5));
    assert(near(test.signedDistance({1.5, 1.5, 1.5}), -0.5));
    assert(near(test.signedDistance({-2, 0.5, 0.5}), -2));
    assert(test.numTriangles() == 2 * static_cast<int64_t>(s.nodes.size() / 4));
}

void testFill()
{
    const double a = 1.0, b = 7.0;
    {
        std::vector<int8_t> state = {kBinned, kFilled, kFilled, kFilled, kBinned};
        const FillPlan plan = planFill({5, 1, 1}, state);
        assert(plan.passes == 2 && (plan.pass == std::vector<int32_t>{0, 1, 2, 1, 0}));
        std::vector<double> v = {a, 0, 0, 0, b};
        applyFill(plan, v);
        assert((v == std::vector<double>{a, a, (a + b) / 2, b, b}));
    }
    {
        // A voxel with no value blocks the fill; candidates beyond it stay without a value.
        std::vector<int8_t> state = {kBinned, kNoValue, kFilled, kFilled};
        const FillPlan plan = planFill({4, 1, 1}, state);
        assert(plan.passes == 0 && plan.order.empty());
        assert((state == std::vector<int8_t>{kBinned, kNoValue, kNoValue, kNoValue}));
    }
    {
        // 3x3: binned 10 at (0,0) and 20 at (2,0). Pass 1 is the middle row and (1,0); pass 2 the
        // top row, from pass-1 values only: (0,2) = (10+15)/2, (1,2) = (10+15+20)/3, (2,2) = (15+20)/2.
        std::vector<int8_t> state(9, kFilled);
        state[0] = state[2] = kBinned;
        const FillPlan plan = planFill({3, 3, 1}, state);
        std::vector<double> v(9, 0.0);
        v[0] = 10;
        v[2] = 20;
        applyFill(plan, v);
        assert((v == std::vector<double>{10, 15, 20, 10, 15, 20, 12.5, 15, 17.5}));
    }
    {
        // Diagonal neighbours count (26-neighbourhood): every voxel of a 3x3x3 is one pass away.
        std::vector<int8_t> state(27, kFilled);
        state[13] = kBinned;
        const FillPlan plan = planFill({3, 3, 3}, state);
        assert(plan.passes == 1 && plan.order.size() == 26);
    }
}

// A whole extraction: the fluid domain of testOutside, centroids on a 0.5 lattice in the fluid,
// a box bigger than the domain with 0.25 voxels (most voxels empty, some outside).
void testExtraction()
{
    std::set<Cube> fluid;
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y)
            for (int z = 0; z < 4; ++z)
                if (!(x >= 1 && x <= 2 && y >= 1 && y <= 2 && z >= 1 && z <= 2))
                    fluid.insert({x, y, z});
    const Surface s = surfaceOf(fluid, true);
    const OutsideTest test(s.xyz, s.nodes, s.normals);

    std::vector<double> centroids, values;
    for (const auto& [x, y, z] : fluid)
        for (int k = 0; k < 8; ++k) {
            const Vec3 c{x + 0.25 + 0.5 * (k & 1), y + 0.25 + 0.5 * ((k >> 1) & 1), z + 0.25 + 0.5 * (k >> 2)};
            centroids.insert(centroids.end(), c.begin(), c.end());
            values.push_back(c[0] + 2 * c[1] + 3 * c[2]);
        }

    const ExtractionBox box = ExtractionBox::around({2, 2, 2}, {5, 5, 5}, 0.25);
    double last = -1;
    const Extraction e = prepareExtraction(box, centroids, test, [&](double p) { last = p; });
    assert(last == 1.0);
    std::vector<double> cellValues;
    for (const int64_t c : e.bins.cells)
        cellValues.push_back(values[static_cast<size_t>(c)]);
    const std::vector<double> v = sampleVariable(e, cellValues);

    int64_t binned = 0, filled = 0, none = 0;
    for (int64_t i = 0; i < box.numVoxels(); ++i) {
        const Vec3 p = box.voxelCentre(i);
        const bool isFluid = inSet(fluid, p);
        const int8_t m = e.mask[static_cast<size_t>(i)];
        assert(isFluid == (m != kNoValue));
        assert(std::isnan(v[static_cast<size_t>(i)]) == (m == kNoValue));
        if (m == kBinned) {
            ++binned;
            assert(e.bins.counts[static_cast<size_t>(i)] == 1); // 0.25 voxels, 0.5 lattice
        } else if (m == kFilled) {
            ++filled;
            assert(v[i] >= 1.5 - 1e-9 && v[i] <= 22.5 + 1e-9); // within the data's range
        } else {
            ++none;
        }
    }
    assert(binned == static_cast<int64_t>(centroids.size() / 3) && filled == 7 * binned && none > 0);
    assert(binned == e.count(kBinned) && filled == e.count(kFilled) && none == e.count(kNoValue));
}

} // namespace

int main()
{
    testBox();
    testBinning();
    testOutside();
    testFill();
    testExtraction();
    std::puts("core: ok");
    return 0;
}
