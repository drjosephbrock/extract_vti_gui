#include "core/extraction_box.h"

#include <algorithm>
#include <cmath>

ExtractionBox::Vec3 ExtractionBox::size() const
{
    return {static_cast<double>(voxels[0]) * voxelSize, static_cast<double>(voxels[1]) * voxelSize,
            static_cast<double>(voxels[2]) * voxelSize};
}

ExtractionBox::Vec3 ExtractionBox::origin() const
{
    const Quaternion::Matrix3 r = axes();
    const Vec3 s = size();
    Vec3 o = center;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            o[row] -= r[row][col] * s[col] / 2.0;
    return o;
}

ExtractionBox::Vec3 ExtractionBox::voxelCentre(int64_t index) const
{
    const int64_t ijk[3] = {index % voxels[0], (index / voxels[0]) % voxels[1], index / (voxels[0] * voxels[1])};
    const Quaternion::Matrix3 r = axes();
    Vec3 p = origin();
    for (int col = 0; col < 3; ++col) {
        const double t = (static_cast<double>(ijk[col]) + 0.5) * voxelSize;
        for (int row = 0; row < 3; ++row)
            p[row] += r[row][col] * t;
    }
    return p;
}

ExtractionBox ExtractionBox::around(const Vec3& center, const Vec3& size, double voxelSize, const Quaternion& orientation)
{
    ExtractionBox b;
    b.center = center;
    b.orientation = orientation.normalized();
    b.voxelSize = voxelSize;
    for (int a = 0; a < 3; ++a)
        b.voxels[a] = voxelsToCover(size[a], voxelSize);
    return b;
}

int64_t voxelsToCover(double length, double voxelSize)
{
    if (!(length > 0.0) || !(voxelSize > 0.0))
        return 1;
    return std::max<int64_t>(1, static_cast<int64_t>(std::ceil(length / voxelSize - 1e-9)));
}

double suggestVoxelSize(double volume, int64_t centroids)
{
    if (centroids <= 0 || !(volume > 0.0))
        return 0.0;
    const double h = std::cbrt(volume / static_cast<double>(centroids));
    const double scale = std::pow(10.0, std::floor(std::log10(h)) - 1.0); // two significant digits
    return std::round(h / scale) * scale;
}
