#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Reading a US3D grid.h5 for extraction: the boundary surface (for display and the outside test,
// ADR 0004) and one centroid per cell (for binning, ADR 0002, 0015). Interior faces are only
// streamed through to compute centroids; nothing else of the grid is kept.
namespace us3d {

// One boundary face zone (a /zones/zdefs row of face type 13 whose BC type isn't 2, interior).
struct Zone {
    int id = 0;     // zdefs column 3
    int bcType = 0; // zdefs column 6
    std::string name;
    int64_t firstFace = 0, endFace = 0; // 0-based /ifn rows, end exclusive
};

// The grid's boundary faces, in zone order.
struct BoundaryFaces {
    std::vector<double> xyz;     // the nodes the faces use, 3 per node
    std::vector<int32_t> nodes;  // 4 per face, 0-based into xyz; the 4th is -1 for a triangle
    std::vector<int32_t> zone;   // per face: its Zone::id
    std::vector<int64_t> cell;   // per face: the 0-based cell it bounds (its fluid side)
    std::vector<double> centre;  // 3 per face: the mean of its nodes
    std::vector<double> normal;  // 3 per face: unit normal pointing into the fluid (0 if degenerate)

    int64_t numFaces() const { return static_cast<int64_t>(zone.size()); }
    int64_t numNodes() const { return static_cast<int64_t>(xyz.size() / 3); }
};

struct Grid {
    int64_t numNodes = 0, numFaces = 0;
    int64_t numCells = 0;  // nc: real cells, 0-based indices 0..nc-1 here (1..nc in the file)
    int64_t numGhosts = 0; // ng: one per boundary face; datafiles store them after the real cells
    std::vector<Zone> zones;
    BoundaryFaces boundary;
    std::vector<double> centroids;  // 3 per cell
    bool centroidsFromFile = false; // /xce was present; otherwise the mean of each cell's face centres
};

// Reads `file`. `progress` (optional) is called with 0..1 while centroids are computed. Throws
// std::runtime_error with a readable message for a file that isn't a usable US3D grid.
Grid readGrid(const std::filesystem::path& file, const std::function<void(double)>& progress = {});

} // namespace us3d
