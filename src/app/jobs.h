#pragma once

#include "app/project.h"

#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

// The work Compute and Export do off the GUI thread (ADR 0008, 0010). Plain functions over
// immutable inputs: callers copy what they need from the Project, run these on a worker, and hand
// the results back on the GUI thread.
namespace jobs {

// Voxels above which a preview is coarsened, and an export warns (ADR 0007, 0008).
constexpr int64_t kVoxelBudget = int64_t{256} * 256 * 256;

// The geometry a box is previewed at: itself, or for a box over `budget` voxels the same box with
// the voxel size multiplied by the smallest whole factor that brings it under.
ExtractionBox previewGeometry(const ExtractionBox& box, int64_t budget = kVoxelBudget);

struct ComputeInput {
    int id = 0;
    ExtractionBox geometry;                       // the box as it was when Compute started
    std::shared_ptr<const Extraction> extraction; // reusable if prepared for previewGeometry(geometry)
};
struct ComputeOutput {
    int id = 0;
    ExtractionBox geometry; // copied from the input: the result is only kept if the box still has it
    BoxPreview preview;
};

using Progress = std::function<void(double)>; // 0..1, called on the worker thread

std::vector<ComputeOutput> computePreviews(const std::vector<ComputeInput>& boxes, const us3d::Grid& grid,
                                           const OutsideTest& outside, const us3d::DataFile& data,
                                           const std::string& run, int variable, const std::atomic<bool>& cancel,
                                           const Progress& progress = {});

// The file a box is exported to: `pattern` with {box}, {data} (datafile name without extension)
// and {run} replaced; characters that aren't safe in file names become '_'.
QString exportFileName(const QString& pattern, const QString& box, const QString& datafile, const QString& run);

struct ExportInput {
    QString file;
    ExtractionBox geometry;
    std::shared_ptr<const Extraction> extraction; // reused when prepared for exactly `geometry`
};

// Writes every box at its full voxel size; `variables` empty means all of them. Throws on the
// first error.
void exportBoxes(const std::vector<ExportInput>& boxes, const us3d::Grid& grid, const OutsideTest& outside,
                 const us3d::DataFile& data, const std::string& run, const std::vector<int>& variables, bool float64,
                 bool velocity, const std::atomic<bool>& cancel, const Progress& progress = {});

} // namespace jobs
