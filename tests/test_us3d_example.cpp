// The US3D readers on the real case in example/ (skipped when it's absent). Checks against data
// the readers don't use themselves:
// - centroids (mean of face centres, ADR 0015) agree with the mean of each cell's nodes from
//   conn.h5 /ien, to within the cell's own size;
// - every boundary normal points to the side of its cell's node mean;
// - the datafile's interior rows are the cells first, then the ghosts (ADR 0010): neighbouring
//   cells across interior faces hold similar values with that reading and not with the other.
#undef NDEBUG // the asserts are the test, keep them in Release builds
#include "us3d/hdf5_util.h"
#include "us3d/us3d_data.h"
#include "us3d/us3d_grid.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

namespace {

namespace fs = std::filesystem;
using us3d::h5::Id;

std::vector<int32_t> readAll(const fs::path& file, const char* name, std::vector<hsize_t>& shape)
{
    const Id f(us3d::h5::openReadOnly(file), "cannot open " + file.string());
    return us3d::h5::readInts(f, name, shape);
}

std::vector<double> readXcn(const fs::path& file)
{
    const Id f(us3d::h5::openReadOnly(file), "cannot open " + file.string());
    const Id ds(H5Dopen2(f, "/xcn", H5P_DEFAULT), "no /xcn");
    const auto d = us3d::h5::dims(ds);
    std::vector<double> xyz(d[0] * 3);
    us3d::h5::readRows(ds, H5T_NATIVE_DOUBLE, 0, static_cast<int64_t>(d[0]), 3, xyz.data());
    return xyz;
}

} // namespace

int main()
{
    const fs::path dir = EVTI_EXAMPLE_DIR;
    if (!fs::exists(dir / "grid.h5") || !fs::exists(dir / "data.h5") || !fs::exists(dir / "conn.h5")) {
        std::puts("us3d_example: example/ not found, skipped");
        return 77;
    }

    const auto t0 = std::chrono::steady_clock::now();
    const us3d::Grid g = us3d::readGrid(dir / "grid.h5");
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("readGrid: %.2f s, nc %lld, ng %lld, boundary faces %lld\n", seconds,
                static_cast<long long>(g.numCells), static_cast<long long>(g.numGhosts),
                static_cast<long long>(g.boundary.numFaces()));

    assert(g.numCells == 451380 && g.numGhosts == 31752 && g.numFaces == 1326956 && g.numNodes == 426400);
    assert(!g.centroidsFromFile);
    assert(g.zones.size() == 3);
    assert(g.zones[0].name == "inflow" && g.zones[0].bcType == 10);
    assert(g.zones[1].name == "outflow" && g.zones[1].bcType == 36);
    assert(g.zones[2].name == "wall" && g.zones[2].bcType == 3);
    assert(g.boundary.numFaces() == g.numGhosts);

    // Each cell's node mean and size (largest node distance from it), from conn.h5 /ien.
    const std::vector<double> xcn = readXcn(dir / "grid.h5");
    std::vector<hsize_t> shape;
    const std::vector<int32_t> ien = readAll(dir / "conn.h5", "/ien", shape);
    assert(shape.size() == 2 && static_cast<int64_t>(shape[0]) == g.numCells);
    const size_t cols = shape[1], nc = static_cast<size_t>(g.numCells);
    std::vector<double> nodeMean(3 * nc), size(nc);
    double worst = 0.0;
    for (size_t c = 0; c < nc; ++c) {
        const int32_t* row = &ien[c * cols];
        int count = 0;
        for (size_t k = 1; k < cols && row[k] > 0; ++k, ++count)
            for (int a = 0; a < 3; ++a)
                nodeMean[3 * c + a] += xcn[3 * static_cast<size_t>(row[k] - 1) + a];
        assert(count >= 4);
        for (int a = 0; a < 3; ++a)
            nodeMean[3 * c + a] /= count;
        double r = 0.0, d = 0.0;
        for (size_t k = 1; k < cols && row[k] > 0; ++k) {
            double s = 0.0;
            for (int a = 0; a < 3; ++a)
                s += std::pow(xcn[3 * static_cast<size_t>(row[k] - 1) + a] - nodeMean[3 * c + a], 2);
            r = std::max(r, std::sqrt(s));
        }
        for (int a = 0; a < 3; ++a)
            d += std::pow(g.centroids[3 * c + a] - nodeMean[3 * c + a], 2);
        size[c] = r;
        worst = std::max(worst, std::sqrt(d) / r);
    }
    std::printf("centroid vs node mean: worst distance %.3f of the cell's size\n", worst);
    assert(worst < 0.5);

    // Boundary normals: unit, and towards their cell's node mean.
    const us3d::BoundaryFaces& b = g.boundary;
    for (int64_t f = 0; f < b.numFaces(); ++f) {
        const size_t i = static_cast<size_t>(f), c = static_cast<size_t>(b.cell[i]);
        double len = 0.0, side = 0.0;
        for (int a = 0; a < 3; ++a) {
            len += b.normal[3 * i + a] * b.normal[3 * i + a];
            side += b.normal[3 * i + a] * (nodeMean[3 * c + a] - b.centre[3 * i + a]);
        }
        assert(std::abs(len - 1.0) < 1e-12);
        assert(side > 0.0);
    }

    // Datafile: variables, the row check, and the cells-then-ghosts layout.
    const us3d::DataFile data(dir / "data.h5");
    assert(data.runs() == std::vector<std::string>{"run_1"});
    assert(data.variables().size() == 9 && data.variables()[1] == "u" && data.variables()[4] == "T");
    data.checkMatches("run_1", g);

    // Ghost k (row nc + k) belongs to boundary face k in /ifn order. A ghost holds its BC's image
    // of the cell beside it: at the no-slip wall u_ghost = -u_cell, elsewhere about u_cell. Under
    // the other reading (ghosts first) the pairs are no better than random.
    const int64_t ng = g.numGhosts, rows = g.numCells + ng;
    std::vector<double> u(static_cast<size_t>(rows)), T(static_cast<size_t>(rows));
    data.readCells("run_1", 1, 0, rows, u.data());
    data.readCells("run_1", 4, 0, rows, T.data());
    const int wall = g.zones[2].id;
    double reflected = 0.0, copied = 0.0, ghostsFirst = 0.0, random = 0.0;
    int64_t walls = 0;
    std::mt19937_64 pick(7);
    for (int64_t k = 0; k < ng; ++k) {
        const size_t c = static_cast<size_t>(b.cell[static_cast<size_t>(k)]), ghost = static_cast<size_t>(g.numCells + k);
        if (b.zone[static_cast<size_t>(k)] == wall) {
            reflected += std::abs(u[ghost] + u[c]);
            ++walls;
        } else {
            copied += std::abs(u[ghost] - u[c]);
        }
        ghostsFirst += std::abs(u[static_cast<size_t>(k)] - u[static_cast<size_t>(ng) + c]);
        random += std::abs(u[ghost] - u[pick() % static_cast<uint64_t>(g.numCells)]);
    }
    reflected /= static_cast<double>(walls);
    copied /= static_cast<double>(ng - walls);
    ghostsFirst /= static_cast<double>(ng);
    random /= static_cast<double>(ng);
    std::printf("u ghost vs its cell: wall |g + c| %.3g, other |g - c| %.3g; ghosts-first %.3g; random %.3g\n",
                reflected, copied, ghostsFirst, random);
    assert(walls > 0);
    assert(reflected < 1e-3 * random && copied < 1e-2 * random && ghostsFirst > 0.5 * random);

    // gather agrees with a plain read.
    std::mt19937_64 rng(42);
    std::vector<int64_t> cells(5000);
    for (int64_t& c : cells)
        c = static_cast<int64_t>(rng() % static_cast<uint64_t>(g.numCells));
    std::sort(cells.begin(), cells.end());
    const std::vector<double> got = data.gather("run_1", 4, cells);
    for (size_t i = 0; i < cells.size(); ++i)
        assert(got[i] == T[static_cast<size_t>(cells[i])]);

    std::puts("us3d_example: ok");
    return 0;
}
