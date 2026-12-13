#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <variant>

// Writes cell data on a uniform box as a VTK XML ImageData (.vti) file with appended raw binary.
// A C++ port of docs/vti_writer.f90, which is the format spec (ADR 0001), extended with several
// arrays per file, multi-component arrays, Int8 and an optional Direction (ADR 0005, 0006).
// For one single-component array on an axis-aligned box the output is byte-identical to the
// Fortran writer's (tests/test_vti_writer.cpp checks this against tests/data/f90_*.vti).
namespace vti {

// A uniform image of nx x ny x nz cells.
struct ImageGeometry {
    std::array<int64_t, 3> cells{};             // nx, ny, nz, each >= 1
    std::array<double, 3> origin{};             // world position of the min corner (a point, not a cell centre)
    std::array<double, 3> spacing{1.0, 1.0, 1.0}; // cell size along each image axis, > 0
    // Row-major 3x3 rotation: column c is image axis c in world coordinates. Written only when it
    // isn't exactly the identity, so axis-aligned output matches the Fortran spec.
    std::array<double, 9> direction{1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
};

// Int8, Int32, Int64, Float32 or Float64 values.
using Values = std::variant<std::span<const int8_t>, std::span<const int32_t>, std::span<const int64_t>,
                            std::span<const float>, std::span<const double>>;

// One cell-data array: `components` values per cell, interleaved, cells in VTK order (i fastest,
// then j, then k: the same as a Fortran (nx,ny,nz) array). values.size() == nx*ny*nz*components.
struct CellArray {
    std::string name;
    Values values;
    int components = 1;
};

// Writes (replaces) `file`. The first single-component array becomes the active scalars, and the
// first 3-component array the active vectors. Throws std::invalid_argument for a bad geometry or
// arrays (no arrays, empty or repeated name, wrong size), std::runtime_error if writing fails.
void writeCellData(const std::filesystem::path& file, const ImageGeometry& image, std::span<const CellArray> arrays);

} // namespace vti
