#pragma once

#include "core/quaternion.h"

#include <array>
#include <cstdint>

// An extraction box (CONTEXT.md): a possibly rotated box of cubic voxels (ADR 0006, 0007).
// Its local axes are the columns of orientation.toMatrix(); voxel (i, j, k) spans
// [i, i+1) x [j, j+1) x [k, k+1) voxel sizes from origin() along them. Voxels are numbered
// i + nx * (j + ny * k), VTK's (and Fortran's) order.
struct ExtractionBox {
    using Vec3 = std::array<double, 3>;

    Vec3 center{};
    Quaternion orientation;               // identity: axis aligned
    double voxelSize = 1.0;               // h
    std::array<int64_t, 3> voxels{1, 1, 1}; // nx, ny, nz along the box's own axes

    // Row-major rotation; column c is local axis c in world coordinates.
    Quaternion::Matrix3 axes() const { return orientation.toMatrix(); }
    Vec3 size() const;   // voxels * h along each local axis
    Vec3 origin() const; // world position of the local min corner
    int64_t numVoxels() const { return voxels[0] * voxels[1] * voxels[2]; }
    Vec3 voxelCentre(int64_t index) const;

    // A box around `center` whose extent along each local axis is `size` rounded up to whole voxels.
    static ExtractionBox around(const Vec3& center, const Vec3& size, double voxelSize, const Quaternion& orientation = {});
};

// Whole voxels needed to cover `length` (at least 1). A length within 1e-9 voxel of a whole number
// isn't rounded up past it, so sizes that came from n * h stay n.
int64_t voxelsToCover(double length, double voxelSize);

// ADR 0007 Suggest: (volume / centroids)^(1/3) rounded to two significant digits; 0 if no centroids.
double suggestVoxelSize(double volume, int64_t centroids);
