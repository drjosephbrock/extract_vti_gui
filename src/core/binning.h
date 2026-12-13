#pragma once

#include "core/extraction_box.h"

#include <cstdint>
#include <span>
#include <vector>

// Binning (ADR 0002): which cell centroids fall in which voxel of a box. Depends only on the grid
// and the box, so it is computed once per box geometry and reused for every datafile, run and
// variable.
struct BinMap {
    std::vector<int64_t> cells;  // 0-based cells whose centroid is in the box, ascending
    std::vector<int64_t> voxels; // the voxel each of those cells is in
    std::vector<int32_t> counts; // per voxel: how many centroids it holds
};

// `centroids`: 3 per cell. A centroid on a voxel's min face belongs to that voxel; one on the box's
// max face is outside (voxels are half-open).
BinMap binCentroids(const ExtractionBox& box, std::span<const double> centroids);

// Centroids inside the box's extent (for Suggest, ADR 0007).
int64_t countInside(const ExtractionBox& box, std::span<const double> centroids);

// Per voxel, the unweighted mean of `cellValues` (one per bins.cells entry, same order) over its
// centroids; NaN in voxels without any. `out` has one entry per voxel.
void binMeans(const BinMap& bins, std::span<const double> cellValues, std::span<double> out);
