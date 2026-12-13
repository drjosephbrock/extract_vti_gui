#include "core/binning.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {

// Calls f(cell, i, j, k) for every centroid inside the box's extent.
template <class F>
void forEachInside(const ExtractionBox& box, std::span<const double> centroids, F f)
{
    if (centroids.size() % 3 != 0)
        throw std::invalid_argument("binning: centroids must have 3 values per cell");
    const Quaternion::Matrix3 r = box.axes();
    const ExtractionBox::Vec3 o = box.origin();
    const double inv = 1.0 / box.voxelSize;
    const int64_t n = static_cast<int64_t>(centroids.size() / 3);
    for (int64_t c = 0; c < n; ++c) {
        const double* x = &centroids[3 * static_cast<size_t>(c)];
        const double d[3] = {x[0] - o[0], x[1] - o[1], x[2] - o[2]};
        int64_t ijk[3];
        bool inside = true;
        for (int a = 0; a < 3 && inside; ++a) {
            // Local coordinate along axis a: column a of R dotted with d (x_local = R^T d).
            const double t = (r[0][a] * d[0] + r[1][a] * d[1] + r[2][a] * d[2]) * inv;
            if (!(t >= 0.0) || t >= static_cast<double>(box.voxels[a]))
                inside = false;
            else
                ijk[a] = std::min(static_cast<int64_t>(t), box.voxels[a] - 1);
        }
        if (inside)
            f(c, ijk[0], ijk[1], ijk[2]);
    }
}

} // namespace

BinMap binCentroids(const ExtractionBox& box, std::span<const double> centroids)
{
    BinMap m;
    m.counts.assign(static_cast<size_t>(box.numVoxels()), 0);
    const int64_t nx = box.voxels[0], ny = box.voxels[1];
    forEachInside(box, centroids, [&](int64_t cell, int64_t i, int64_t j, int64_t k) {
        const int64_t v = i + nx * (j + ny * k);
        m.cells.push_back(cell);
        m.voxels.push_back(v);
        ++m.counts[static_cast<size_t>(v)];
    });
    return m;
}

int64_t countInside(const ExtractionBox& box, std::span<const double> centroids)
{
    int64_t n = 0;
    forEachInside(box, centroids, [&](int64_t, int64_t, int64_t, int64_t) { ++n; });
    return n;
}

void binMeans(const BinMap& bins, std::span<const double> cellValues, std::span<double> out)
{
    if (cellValues.size() != bins.cells.size() || out.size() != bins.counts.size())
        throw std::invalid_argument("binMeans: sizes don't match the bin map");
    std::fill(out.begin(), out.end(), 0.0);
    for (size_t i = 0; i < bins.cells.size(); ++i)
        out[static_cast<size_t>(bins.voxels[i])] += cellValues[i];
    for (size_t v = 0; v < out.size(); ++v)
        out[v] = bins.counts[v] > 0 ? out[v] / bins.counts[v] : std::numeric_limits<double>::quiet_NaN();
}
