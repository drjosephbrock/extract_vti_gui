// The whole extraction on the real case in example/ (skipped when it's absent): a sphere of
// radius 1 (the wall) in a [-15, 15]^3 far field.
// - A rotated box around the sphere: voxels inside the sphere have no value, voxels outside it do,
//   binned voxels hold the mean of their cells, filled ones stay within the binned range.
// - A box reaching past the far field: voxels beyond x = 15 have no value.
// Writes build/example_sphere.vti for a look in ParaView.
#undef NDEBUG // the asserts are the test, keep them in Release builds
#include "extract/export_vti.h"
#include "us3d/us3d_data.h"
#include "us3d/us3d_grid.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {

namespace fs = std::filesystem;

double seconds(std::chrono::steady_clock::time_point since)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count();
}

double norm(const ExtractionBox::Vec3& p)
{
    return std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
}

} // namespace

int main()
{
    const fs::path dir = EVTI_EXAMPLE_DIR;
    if (!fs::exists(dir / "grid.h5") || !fs::exists(dir / "data.h5")) {
        std::puts("extract_example: example/ not found, skipped");
        return 77;
    }
    auto t = std::chrono::steady_clock::now();
    const us3d::Grid g = us3d::readGrid(dir / "grid.h5");
    const us3d::DataFile data(dir / "data.h5");
    data.checkMatches("run_1", g);
    const us3d::BoundaryFaces& b = g.boundary;
    const OutsideTest outside(b.xyz, b.nodes, b.normal);
    std::printf("grid + outside test: %.2f s, %lld triangles\n", seconds(t), static_cast<long long>(outside.numTriangles()));

    // The wall is a faceted unit sphere: its nodes lie on r = 1, its facets inside by at most the
    // sagitta of their longest edge, L^2 / 8.
    const int wall = g.zones[2].id;
    double longest = 0.0;
    for (int64_t f = 0; f < b.numFaces(); ++f) {
        if (b.zone[static_cast<size_t>(f)] != wall)
            continue;
        const int32_t* n = &b.nodes[4 * static_cast<size_t>(f)];
        const int corners = n[3] < 0 ? 3 : 4;
        for (int k = 0; k < corners; ++k) {
            const double* p = &b.xyz[3 * static_cast<size_t>(n[k])];
            const double* q = &b.xyz[3 * static_cast<size_t>(n[(k + 1) % corners])];
            assert(std::abs(norm({p[0], p[1], p[2]}) - 1.0) < 1e-5); // the file's nodes are within 3e-6
            longest = std::max(longest, norm({p[0] - q[0], p[1] - q[1], p[2] - q[2]}));
        }
    }
    const double band = longest * longest / 8.0 + 1e-5;
    std::printf("wall: unit sphere, longest edge %.4f, facet band %.2e\n", longest, band);

    // Box A: around the sphere, turned 20 degrees about (1, 1, 0), voxel size from Suggest.
    ExtractionBox box = ExtractionBox::around({0, 0, 0}, {3, 3, 3}, 1.0, Quaternion::fromAxisAngle({1, 1, 0}, 20));
    const ExtractionBox::Vec3 s = box.size();
    const double h = suggestVoxelSize(s[0] * s[1] * s[2], countInside(box, g.centroids));
    box = ExtractionBox::around({0, 0, 0}, {3, 3, 3}, h, box.orientation);
    t = std::chrono::steady_clock::now();
    const Extraction e = prepareExtraction(box, g.centroids, outside);
    std::printf("box A: h %g, %lld x %lld x %lld voxels, prepared in %.2f s: binned %lld, filled %lld, no value %lld\n", h,
                static_cast<long long>(box.voxels[0]), static_cast<long long>(box.voxels[1]),
                static_cast<long long>(box.voxels[2]), seconds(t), static_cast<long long>(e.count(kBinned)),
                static_cast<long long>(e.count(kFilled)), static_cast<long long>(e.count(kNoValue)));

    // Empty voxels are classified by their centre; a voxel straddling the wall can hold fluid
    // centroids (binned) even with its centre inside the sphere.
    int64_t solidInside = 0, straddling = 0;
    for (int64_t v = 0; v < box.numVoxels(); ++v) {
        const double r = norm(box.voxelCentre(v));
        const int8_t m = e.mask[static_cast<size_t>(v)];
        if (r > 1.0 + 1e-5)
            assert(m != kNoValue);
        else if (m == kBinned)
            ++straddling;
        else if (r < 1.0 - band) {
            assert(m == kNoValue);
            ++solidInside;
        }
    }
    std::printf("box A: %lld empty voxels inside the sphere, %lld binned voxels with their centre inside it\n",
                static_cast<long long>(solidInside), static_cast<long long>(straddling));
    assert(solidInside > 0 && e.count(kFilled) > 0 && e.count(kBinned) > 0);

    // Values: binned voxels are their cells' mean; filled voxels lie within the binned range.
    const int T = 4;
    const std::vector<double> cellT = data.gather("run_1", T, e.bins.cells);
    const std::vector<double> voxT = sampleVariable(e, cellT);
    std::vector<double> sum(static_cast<size_t>(box.numVoxels()), 0.0);
    for (size_t i = 0; i < e.bins.cells.size(); ++i)
        sum[static_cast<size_t>(e.bins.voxels[i])] += cellT[i];
    double lo = std::numeric_limits<double>::max(), hi = -lo;
    for (int64_t v = 0; v < box.numVoxels(); ++v)
        if (e.mask[static_cast<size_t>(v)] == kBinned) {
            const double mean = sum[static_cast<size_t>(v)] / e.bins.counts[static_cast<size_t>(v)];
            assert(std::abs(voxT[static_cast<size_t>(v)] - mean) <= 1e-12 * std::abs(mean));
            lo = std::min(lo, mean);
            hi = std::max(hi, mean);
        }
    for (int64_t v = 0; v < box.numVoxels(); ++v) {
        const double x = voxT[static_cast<size_t>(v)];
        if (e.mask[static_cast<size_t>(v)] == kNoValue)
            assert(std::isnan(x));
        else
            assert(x >= lo - 1e-9 && x <= hi + 1e-9);
    }
    std::printf("T on box A: binned range %.4g .. %.4g\n", lo, hi);

    // Export every variable plus velocity and mask.
    extract::ExportSettings settings;
    settings.run = "run_1";
    for (int v = 0; v < static_cast<int>(data.variables().size()); ++v)
        settings.variables.push_back(v);
    const fs::path out = fs::current_path() / "example_sphere.vti";
    t = std::chrono::steady_clock::now();
    extract::exportVti(out, e, data, settings);
    const uintmax_t bytes = fs::file_size(out);
    const uintmax_t payload = static_cast<uintmax_t>(box.numVoxels()) * (4 * (9 + 3) + 1) + 11 * 8;
    std::printf("wrote %s: %.1f MB in %.2f s\n", out.string().c_str(), static_cast<double>(bytes) / 1e6, seconds(t));
    assert(bytes > payload && bytes < payload + 4096); // the arrays plus a header

    // Box B: straddles the far field at x = 15. Beyond it there is no fluid.
    const ExtractionBox past = ExtractionBox::around({15, 0, 0}, {4, 4, 4}, 0.25);
    const Extraction p = prepareExtraction(past, g.centroids, outside);
    int64_t beyond = 0;
    for (int64_t v = 0; v < past.numVoxels(); ++v) {
        const double x = past.voxelCentre(v)[0];
        const int8_t m = p.mask[static_cast<size_t>(v)];
        if (x > 15.0) {
            assert(m == kNoValue);
            ++beyond;
        } else {
            assert(m != kNoValue);
        }
    }
    std::printf("box B: %lld of %lld voxels past the far field, all without a value\n", static_cast<long long>(beyond),
                static_cast<long long>(past.numVoxels()));
    assert(beyond == past.numVoxels() / 2);

    std::puts("extract_example: ok");
    return 0;
}
