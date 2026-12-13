#include "extract/export_vti.h"

#include "us3d/us3d_data.h"

#include <algorithm>
#include <deque>
#include <map>
#include <stdexcept>
#include <variant>

namespace extract {

vti::ImageGeometry imageGeometry(const ExtractionBox& box)
{
    vti::ImageGeometry g;
    g.cells = box.voxels;
    g.origin = box.origin();
    g.spacing = {box.voxelSize, box.voxelSize, box.voxelSize};
    const Quaternion::Matrix3 r = box.axes();
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            g.direction[3 * row + col] = r[row][col];
    return g;
}

void exportVti(const std::filesystem::path& file, const Extraction& extraction, const us3d::DataFile& data,
               const ExportSettings& settings)
{
    const std::vector<std::string>& names = data.variables();
    for (const int v : settings.variables)
        if (v < 0 || v >= static_cast<int>(names.size()))
            throw std::out_of_range("export: variable " + std::to_string(v) + " out of range");

    int uvw[3] = {-1, -1, -1};
    for (int k = 0; k < 3; ++k) {
        const auto it = std::find(names.begin(), names.end(), std::string(1, "uvw"[k]));
        uvw[k] = it == names.end() ? -1 : static_cast<int>(it - names.begin());
    }
    const bool velocity = settings.velocity && uvw[0] >= 0 && uvw[1] >= 0 && uvw[2] >= 0 &&
                          std::find(names.begin(), names.end(), "velocity") == names.end();

    // Each variable needed, sampled once.
    std::map<int, std::vector<double>> sampled;
    const auto sample = [&](int v) -> const std::vector<double>& {
        auto it = sampled.find(v);
        if (it == sampled.end())
            it = sampled.emplace(v, sampleVariable(extraction, data.gather(settings.run, v, extraction.bins.cells))).first;
        return it->second;
    };

    // CellArray only views values; Float32 copies live here (a deque never moves its elements).
    const size_t n = static_cast<size_t>(extraction.box.numVoxels());
    std::deque<std::vector<float>> floats;
    std::vector<vti::CellArray> arrays;
    const auto add = [&](const std::string& name, const std::vector<double>& values, int components) {
        if (settings.precision == Precision::Float64) {
            arrays.push_back({name, std::span<const double>(values), components});
        } else {
            floats.emplace_back(values.begin(), values.end());
            arrays.push_back({name, std::span<const float>(floats.back()), components});
        }
    };

    for (const int v : settings.variables)
        add(names[static_cast<size_t>(v)], sample(v), 1);

    std::vector<double> vectors;
    if (velocity) {
        vectors.resize(3 * n);
        for (int k = 0; k < 3; ++k) {
            const std::vector<double>& c = sample(uvw[k]);
            for (size_t i = 0; i < n; ++i)
                vectors[3 * i + static_cast<size_t>(k)] = c[i];
        }
        add("velocity", vectors, 3);
    }
    arrays.push_back({"mask", std::span<const int8_t>(extraction.mask)});

    vti::writeCellData(file, imageGeometry(extraction.box), arrays);
}

} // namespace extract
