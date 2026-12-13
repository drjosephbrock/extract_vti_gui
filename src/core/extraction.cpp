#include "core/extraction.h"

#include <algorithm>
#include <limits>
#include <thread>

namespace {

// Runs f(first, end) over [0, n) in chunks on all hardware threads; f must not throw.
template <class F>
void parallelChunks(int64_t n, F f)
{
    const int64_t threads = std::max<int64_t>(1, std::thread::hardware_concurrency());
    if (n < 4096 || threads == 1) {
        f(int64_t{0}, n);
        return;
    }
    std::vector<std::thread> pool;
    const int64_t chunk = (n + threads - 1) / threads;
    for (int64_t first = 0; first < n; first += chunk)
        pool.emplace_back(f, first, std::min(n, first + chunk));
    for (std::thread& t : pool)
        t.join();
}

} // namespace

int64_t Extraction::count(VoxelState state) const
{
    return std::count(mask.begin(), mask.end(), static_cast<int8_t>(state));
}

Extraction prepareExtraction(const ExtractionBox& box, std::span<const double> centroids, const OutsideTest& outside,
                             const std::function<void(double)>& progress)
{
    Extraction e;
    e.box = box;
    e.bins = binCentroids(box, centroids);
    if (progress)
        progress(0.1);

    const int64_t total = box.numVoxels();
    e.mask.assign(static_cast<size_t>(total), kBinned);
    std::vector<int64_t> empty;
    for (int64_t v = 0; v < total; ++v)
        if (e.bins.counts[static_cast<size_t>(v)] == 0)
            empty.push_back(v);

    // Classification is the expensive part: one closest-point query per empty voxel.
    parallelChunks(static_cast<int64_t>(empty.size()), [&](int64_t first, int64_t end) {
        for (int64_t i = first; i < end; ++i) {
            const int64_t v = empty[static_cast<size_t>(i)];
            e.mask[static_cast<size_t>(v)] = outside.isOutside(box.voxelCentre(v)) ? kNoValue : kFilled;
        }
    });
    if (progress)
        progress(0.9);

    e.fill = planFill(box.voxels, e.mask);
    if (progress)
        progress(1.0);
    return e;
}

std::vector<double> sampleVariable(const Extraction& e, std::span<const double> cellValues)
{
    std::vector<double> values(static_cast<size_t>(e.box.numVoxels()));
    binMeans(e.bins, cellValues, values);
    applyFill(e.fill, values);
    for (size_t v = 0; v < values.size(); ++v)
        if (e.mask[v] == kNoValue)
            values[v] = std::numeric_limits<double>::quiet_NaN();
    return values;
}
