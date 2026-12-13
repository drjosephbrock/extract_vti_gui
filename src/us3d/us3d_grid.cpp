#include "us3d/us3d_grid.h"

#include "us3d/hdf5_util.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace us3d {
namespace {

using h5::Id;

constexpr int kFaceZone = 13;  // zdefs column 1
constexpr int kInteriorBc = 2; // zdefs column 6 of an interior face zone
constexpr int64_t kRowsPerRead = 1 << 20;

// /ifn row: [node count, n1, n2, n3, n4 (0 if a triangle), cell, cell, BC type]; nodes and cells
// 1-based. A boundary face's other cell is 0 or a ghost (> nc). Which column holds the real cell
// varies between files, so neither column is assumed to be the fluid side.
constexpr int kCellColumns[2] = {5, 6};

std::vector<Zone> readZones(hid_t file, int64_t numFaces)
{
    std::vector<hsize_t> shape;
    const std::vector<int32_t> defs = h5::readInts(file, "/zones/zdefs", shape);
    const std::vector<std::string> names = h5::readNames(file, "/zones/znames");
    if (shape.size() != 2 || shape[1] != 7 || names.size() != shape[0])
        throw std::runtime_error("/zones/zdefs must be (zones x 7) with one /zones/znames entry per zone");

    std::vector<Zone> zones;
    for (size_t i = 0; i < names.size(); ++i) {
        const int32_t* d = &defs[7 * i];
        if (d[0] != kFaceZone || d[5] == kInteriorBc)
            continue;
        Zone z{d[2], d[5], names[i], int64_t{d[3]} - 1, int64_t{d[4]}};
        if (z.firstFace < 0 || z.endFace < z.firstFace || z.endFace > numFaces)
            throw std::runtime_error("zone \"" + z.name + "\" points outside /ifn");
        zones.push_back(std::move(z));
    }
    if (zones.empty())
        throw std::runtime_error("no boundary face zones in /zones/zdefs");
    std::sort(zones.begin(), zones.end(), [](const Zone& a, const Zone& b) { return a.firstFace < b.firstFace; });
    return zones;
}

int64_t readCellCount(hid_t file)
{
    if (const auto nc = h5::intAttribute(file, "/info/grid", "nc"); nc && *nc > 0)
        return *nc;
    if (h5::exists(file, "/iet")) {
        const Id iet(H5Dopen2(file, "/iet", H5P_DEFAULT), "cannot open /iet");
        return static_cast<int64_t>(h5::dims(iet).at(0));
    }
    throw std::runtime_error("cannot tell the number of cells: no /info/grid attribute nc and no /iet");
}

std::vector<double> readNodes(hid_t file, int64_t& numNodes)
{
    const Id xcn(H5Dopen2(file, "/xcn", H5P_DEFAULT), "missing dataset /xcn");
    const std::vector<hsize_t> d = h5::dims(xcn);
    if (d.size() != 2 || d[1] != 3)
        throw std::runtime_error("/xcn must be (nodes x 3)");
    numNodes = static_cast<int64_t>(d[0]);
    std::vector<double> xyz(3 * static_cast<size_t>(numNodes));
    h5::readRows(xcn, H5T_NATIVE_DOUBLE, 0, numNodes, 3, xyz.data());
    return xyz;
}

std::string faceRowText(int64_t row)
{
    return "/ifn row " + std::to_string(row + 1);
}

// Checks a row's node count and node ids; returns the node count.
int checkFace(const int32_t* row, int64_t rowIndex, int64_t numNodes)
{
    const int n = row[0];
    if (n != 3 && n != 4)
        throw std::runtime_error(faceRowText(rowIndex) + " has " + std::to_string(n) +
                                 " nodes (only triangles and quads are supported)");
    for (int k = 1; k <= n; ++k)
        if (row[k] < 1 || row[k] > numNodes)
            throw std::runtime_error(faceRowText(rowIndex) + " refers to node " + std::to_string(row[k]) +
                                     " (the grid has " + std::to_string(numNodes) + ")");
    return n;
}

std::array<double, 3> faceCentre(const int32_t* row, int n, const std::vector<double>& xyz)
{
    std::array<double, 3> c{};
    for (int k = 1; k <= n; ++k)
        for (int a = 0; a < 3; ++a)
            c[a] += xyz[3 * static_cast<size_t>(row[k] - 1) + a];
    for (double& v : c)
        v /= n;
    return c;
}

bool isCell(int64_t c, int64_t nc)
{
    return c >= 1 && c <= nc;
}

// ADR 0015: each cell's centroid is the mean of its faces' centres; one streamed pass over /ifn.
std::vector<double> centroidsFromFaces(hid_t file, const Grid& g, const std::vector<double>& xyz,
                                       const std::function<void(double)>& progress)
{
    const Id ifn(H5Dopen2(file, "/ifn", H5P_DEFAULT), "missing dataset /ifn");
    const size_t nc = static_cast<size_t>(g.numCells);
    std::vector<double> sum(3 * nc, 0.0);
    std::vector<uint32_t> count(nc, 0);
    std::vector<int32_t> rows;
    for (int64_t first = 0; first < g.numFaces; first += kRowsPerRead) {
        const int64_t n = std::min(kRowsPerRead, g.numFaces - first);
        rows.resize(8 * static_cast<size_t>(n));
        h5::readRows(ifn, H5T_NATIVE_INT32, first, n, 8, rows.data());
        for (int64_t r = 0; r < n; ++r) {
            const int32_t* row = &rows[8 * static_cast<size_t>(r)];
            const std::array<double, 3> c = faceCentre(row, checkFace(row, first + r, g.numNodes), xyz);
            bool any = false;
            for (const int col : kCellColumns) {
                if (!isCell(row[col], g.numCells))
                    continue;
                const size_t cell = static_cast<size_t>(row[col] - 1);
                for (int a = 0; a < 3; ++a)
                    sum[3 * cell + a] += c[a];
                ++count[cell];
                any = true;
            }
            if (!any)
                throw std::runtime_error(faceRowText(first + r) + " has no cell between 1 and nc = " +
                                         std::to_string(g.numCells));
        }
        if (progress)
            progress(static_cast<double>(first + n) / static_cast<double>(g.numFaces));
    }
    for (size_t cell = 0; cell < nc; ++cell) {
        if (count[cell] == 0)
            throw std::runtime_error("cell " + std::to_string(cell + 1) + " has no faces in /ifn");
        for (int a = 0; a < 3; ++a)
            sum[3 * cell + a] /= count[cell];
    }
    return sum;
}

BoundaryFaces readBoundary(hid_t file, const Grid& g, const std::vector<double>& xyz)
{
    const Id ifn(H5Dopen2(file, "/ifn", H5P_DEFAULT), "missing dataset /ifn");
    BoundaryFaces b;
    std::vector<int32_t> local(static_cast<size_t>(g.numNodes), -1); // file node (0-based) -> index in b.xyz
    std::vector<int32_t> rows;
    for (const Zone& z : g.zones) {
        const int64_t n = z.endFace - z.firstFace;
        rows.resize(8 * static_cast<size_t>(n));
        h5::readRows(ifn, H5T_NATIVE_INT32, z.firstFace, n, 8, rows.data());
        for (int64_t r = 0; r < n; ++r) {
            const int32_t* row = &rows[8 * static_cast<size_t>(r)];
            const int64_t rowIndex = z.firstFace + r;
            const int count = checkFace(row, rowIndex, g.numNodes);

            const bool left = isCell(row[5], g.numCells), right = isCell(row[6], g.numCells);
            if (left == right)
                throw std::runtime_error(faceRowText(rowIndex) + " in boundary zone \"" + z.name +
                                         "\" must have exactly one cell between 1 and nc");
            const int64_t cell = (left ? row[5] : row[6]) - 1;

            std::array<std::array<double, 3>, 4> p{};
            for (int k = 0; k < 4; ++k) {
                if (k >= count) {
                    b.nodes.push_back(-1);
                    continue;
                }
                const size_t node = static_cast<size_t>(row[k + 1] - 1);
                if (local[node] < 0) {
                    local[node] = static_cast<int32_t>(b.xyz.size() / 3);
                    b.xyz.insert(b.xyz.end(), &xyz[3 * node], &xyz[3 * node] + 3);
                }
                b.nodes.push_back(local[node]);
                std::copy_n(&xyz[3 * node], 3, p[k].begin());
            }

            const std::array<double, 3> c = faceCentre(row, count, xyz);
            // Area vector: (p2 - p0) x (p3 - p1) for a quad, (p1 - p0) x (p2 - p0) for a triangle.
            std::array<double, 3> u{}, v{};
            for (int a = 0; a < 3; ++a) {
                u[a] = count == 4 ? p[2][a] - p[0][a] : p[1][a] - p[0][a];
                v[a] = count == 4 ? p[3][a] - p[1][a] : p[2][a] - p[0][a];
            }
            std::array<double, 3> nrm{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            // Point it into the fluid: towards the centroid of the cell it bounds.
            double side = 0.0, len = 0.0;
            for (int a = 0; a < 3; ++a) {
                side += nrm[a] * (g.centroids[3 * static_cast<size_t>(cell) + a] - c[a]);
                len += nrm[a] * nrm[a];
            }
            len = std::sqrt(len);
            const double scale = len > 0.0 ? (side < 0.0 ? -1.0 : 1.0) / len : 0.0;
            for (double& x : nrm)
                x *= scale;

            b.zone.push_back(z.id);
            b.cell.push_back(cell);
            b.centre.insert(b.centre.end(), c.begin(), c.end());
            b.normal.insert(b.normal.end(), nrm.begin(), nrm.end());
        }
    }
    return b;
}

} // namespace

Grid readGrid(const std::filesystem::path& file, const std::function<void(double)>& progress)
{
    const Id f(h5::openReadOnly(file), "cannot open " + file.string() + " as HDF5");
    Grid g;
    {
        const Id ifn(H5Dopen2(f, "/ifn", H5P_DEFAULT), "missing dataset /ifn");
        const std::vector<hsize_t> d = h5::dims(ifn);
        if (d.size() != 2 || d[1] != 8)
            throw std::runtime_error("/ifn must be (faces x 8)");
        g.numFaces = static_cast<int64_t>(d[0]);
    }
    g.zones = readZones(f, g.numFaces);
    g.numCells = readCellCount(f);
    int64_t boundaryFaces = 0;
    for (const Zone& z : g.zones)
        boundaryFaces += z.endFace - z.firstFace;
    g.numGhosts = h5::intAttribute(f, "/info/grid", "ng").value_or(boundaryFaces);

    // All node coordinates, while centroids and the boundary are built (nn x 3 doubles).
    const std::vector<double> xyz = readNodes(f, g.numNodes);

    if (h5::exists(f, "/xce")) {
        const Id xce(H5Dopen2(f, "/xce", H5P_DEFAULT), "cannot open /xce");
        const std::vector<hsize_t> d = h5::dims(xce);
        if (d.size() != 2 || d[1] != 3 || static_cast<int64_t>(d[0]) < g.numCells)
            throw std::runtime_error("/xce must be (cells x 3) with at least nc rows");
        g.centroids.resize(3 * static_cast<size_t>(g.numCells));
        h5::readRows(xce, H5T_NATIVE_DOUBLE, 0, g.numCells, 3, g.centroids.data());
        g.centroidsFromFile = true;
        if (progress)
            progress(1.0);
    } else {
        g.centroids = centroidsFromFaces(f, g, xyz, progress);
    }

    g.boundary = readBoundary(f, g, xyz);
    return g;
}

} // namespace us3d
