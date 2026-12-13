#pragma once

#include "core/binning.h"
#include "core/extraction_box.h"
#include "core/fill.h"
#include "core/outside_test.h"

#include <functional>
#include <span>
#include <vector>

// Everything about a box that depends only on the grid and the box's geometry (ADR 0002): which
// centroids fall in which voxel, each voxel's state (the `mask` array) and the fill plan. Prepared
// on Compute; every datafile, run and variable then only needs sampleVariable.
struct Extraction {
    ExtractionBox box;
    BinMap bins;
    std::vector<int8_t> mask; // per voxel: a VoxelState
    FillPlan fill;

    int64_t count(VoxelState state) const;
};

// Bins the centroids, classifies every empty voxel's centre with `outside` (ADR 0004, on all
// threads), and plans the fill. `progress` (optional) gets 0..1.
Extraction prepareExtraction(const ExtractionBox& box, std::span<const double> centroids, const OutsideTest& outside,
                             const std::function<void(double)>& progress = {});

// One variable on the box's voxels: `cellValues` holds one value per extraction.bins.cells entry
// (same order). Binned voxels get their mean, filled voxels the fill, the rest NaN.
std::vector<double> sampleVariable(const Extraction& extraction, std::span<const double> cellValues);
