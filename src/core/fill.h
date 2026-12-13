#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

// The layered fill (ADR 0002): pass 1 gives every fill candidate that has a binned 26-neighbour
// the mean of its binned neighbours; pass p gives the candidates next to pass p-1 the mean of
// their neighbours from passes before p; and so on until no candidate is next to a filled voxel.
// The order of passes depends only on which voxels are binned and which are candidates, so it is
// planned once per box geometry and applied to every variable.

// Voxel states, also the values of the `mask` array (ADR 0003).
enum VoxelState : int8_t {
    kNoValue = 0, // outside the fluid, or a candidate no filled voxel reaches
    kBinned = 1,  // has at least one centroid
    kFilled = 2,  // a fill candidate: inside the fluid, no centroid
};

struct FillPlan {
    std::array<int64_t, 3> dims{};
    std::vector<int32_t> pass;  // per voxel: 0 binned, p >= 1 filled in pass p, -1 no value
    std::vector<int64_t> order; // the filled voxels, by pass
    int32_t passes = 0;
};

// `state`: one VoxelState per voxel (i fastest). Candidates (kFilled) that no pass reaches are set
// to kNoValue in `state`.
FillPlan planFill(const std::array<int64_t, 3>& dims, std::span<int8_t> state);

// `values`: one per voxel, set on binned voxels; fills the planned voxels in place.
void applyFill(const FillPlan& plan, std::span<double> values);
