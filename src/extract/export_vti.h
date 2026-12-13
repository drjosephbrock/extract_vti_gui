#pragma once

#include "core/extraction.h"
#include "vti/vti_writer.h"

#include <filesystem>
#include <string>
#include <vector>

namespace us3d {
class DataFile;
}

// Writing one box's VTI image from a datafile (ADR 0005, 0010): the selected variables, a
// `velocity` vector when the datafile has u, v and w, and the Int8 `mask`.
namespace extract {

enum class Precision { Float32, Float64 };

struct ExportSettings {
    std::string run;            // e.g. "run_1"
    std::vector<int> variables; // datafile variable columns, in output order
    Precision precision = Precision::Float32;
    bool velocity = true;       // add `velocity` from u, v, w when the datafile has all three
};

// The image a box is written as: voxels, origin = min corner, spacing h, Direction = its axes.
vti::ImageGeometry imageGeometry(const ExtractionBox& box);

// Reads the needed variables for the box's cells from `data` and writes `file`. The caller has
// checked that `data` matches the grid (us3d::DataFile::checkMatches). Throws on any error.
void exportVti(const std::filesystem::path& file, const Extraction& extraction, const us3d::DataFile& data,
               const ExportSettings& settings);

} // namespace extract
