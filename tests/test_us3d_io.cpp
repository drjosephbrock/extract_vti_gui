// The US3D readers on a hand-made grid of two unit cubes side by side (x in [0,1] and [1,2]):
// zones, face-centre centroids (ADR 0015), fluid-side normals whichever /ifn column holds the
// cell, /xce when present, and a datafile with ghost rows, several runs and a mismatched run.
#undef NDEBUG // the asserts are the test, keep them in Release builds
#include "us3d/us3d_data.h"
#include "us3d/us3d_grid.h"

#include <hdf5.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

hid_t createFile(const fs::path& file)
{
    const hid_t f = H5Fcreate(file.string().c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    assert(f >= 0);
    return f;
}

// Creates any missing parent groups of `name`.
hid_t parents()
{
    const hid_t lcpl = H5Pcreate(H5P_LINK_CREATE);
    H5Pset_create_intermediate_group(lcpl, 1);
    return lcpl;
}

void write2d(hid_t f, const char* name, hid_t fileType, hid_t memType, hsize_t rows, hsize_t cols, const void* data)
{
    const hsize_t d[2] = {rows, cols};
    const hid_t space = H5Screate_simple(2, d, nullptr), lcpl = parents();
    const hid_t ds = H5Dcreate2(f, name, fileType, space, lcpl, H5P_DEFAULT, H5P_DEFAULT);
    assert(ds >= 0 && H5Dwrite(ds, memType, H5S_ALL, H5S_ALL, H5P_DEFAULT, data) >= 0);
    H5Dclose(ds);
    H5Pclose(lcpl);
    H5Sclose(space);
}

void writeInts(hid_t f, const char* name, hsize_t rows, hsize_t cols, const std::vector<int32_t>& v)
{
    assert(v.size() == rows * cols);
    write2d(f, name, H5T_STD_I32LE, H5T_NATIVE_INT32, rows, cols, v.data());
}

void writeDoubles(hid_t f, const char* name, hsize_t rows, hsize_t cols, const std::vector<double>& v)
{
    assert(v.size() == rows * cols);
    write2d(f, name, H5T_IEEE_F64LE, H5T_NATIVE_DOUBLE, rows, cols, v.data());
}

void writeNames(hid_t f, const char* name, const std::vector<std::string>& names)
{
    const size_t len = 20;
    std::string buf;
    for (const std::string& n : names)
        buf += n + std::string(len - n.size(), ' ');
    const hid_t type = H5Tcopy(H5T_C_S1);
    H5Tset_size(type, len);
    const hsize_t d[1] = {names.size()};
    const hid_t space = H5Screate_simple(1, d, nullptr), lcpl = parents();
    const hid_t ds = H5Dcreate2(f, name, type, space, lcpl, H5P_DEFAULT, H5P_DEFAULT);
    assert(ds >= 0 && H5Dwrite(ds, type, H5S_ALL, H5S_ALL, H5P_DEFAULT, buf.data()) >= 0);
    H5Dclose(ds);
    H5Pclose(lcpl);
    H5Sclose(space);
    H5Tclose(type);
}

void writeAttribute(hid_t f, const char* group, const char* name, int32_t value)
{
    hid_t g = H5Lexists(f, group, H5P_DEFAULT) > 0 ? H5Gopen2(f, group, H5P_DEFAULT) : -1;
    if (g < 0) {
        const hid_t lcpl = parents();
        g = H5Gcreate2(f, group, lcpl, H5P_DEFAULT, H5P_DEFAULT);
        H5Pclose(lcpl);
    }
    const hid_t space = H5Screate(H5S_SCALAR);
    const hid_t a = H5Acreate2(g, name, H5T_STD_I32LE, space, H5P_DEFAULT, H5P_DEFAULT);
    assert(a >= 0 && H5Awrite(a, H5T_NATIVE_INT32, &value) >= 0);
    H5Aclose(a);
    H5Sclose(space);
    H5Gclose(g);
}

// Node (i, j, k) at (i, j, k), i in 0..2, j and k in 0..1; 1-based id.
int32_t node(int i, int j, int k)
{
    return 1 + i + 3 * j + 6 * k;
}

constexpr int64_t kFaces = 12, kGhosts = 11;

enum class CellCount { Attribute, Iet };

void writeGrid(const fs::path& file, CellCount count, bool withXce)
{
    std::vector<double> xcn;
    for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 3; ++i)
                xcn.insert(xcn.end(), {double(i), double(j), double(k)});

    // Rows: [n, nodes x4, cell, cell, bc]. Boundary faces put their cell in column 7 (as US3D's
    // example does) except the second wall face and the x = 0 face, which use column 6.
    const std::vector<int32_t> ifn = {
        // interior face x = 1 between cells 1 and 2
        4, node(1, 0, 0), node(1, 1, 0), node(1, 1, 1), node(1, 0, 1), 1, 2, 2,
        // wall: the two bottom faces (z = 0)
        4, node(0, 0, 0), node(1, 0, 0), node(1, 1, 0), node(0, 1, 0), 0, 1, 3,
        4, node(1, 0, 0), node(1, 1, 0), node(2, 1, 0), node(2, 0, 0), 2, 0, 3,
        // farfield, cell 1: x = 0, y = 0, y = 1, top
        4, node(0, 0, 0), node(0, 1, 0), node(0, 1, 1), node(0, 0, 1), 1, 0, 10,
        4, node(0, 0, 0), node(1, 0, 0), node(1, 0, 1), node(0, 0, 1), 0, 1, 10,
        4, node(0, 1, 0), node(0, 1, 1), node(1, 1, 1), node(1, 1, 0), 0, 1, 10,
        4, node(0, 0, 1), node(1, 0, 1), node(1, 1, 1), node(0, 1, 1), 0, 1, 10,
        // farfield, cell 2: x = 2, y = 0, y = 1, and the top split into two triangles
        4, node(2, 0, 0), node(2, 1, 0), node(2, 1, 1), node(2, 0, 1), 0, 2, 10,
        4, node(1, 0, 0), node(2, 0, 0), node(2, 0, 1), node(1, 0, 1), 0, 2, 10,
        4, node(1, 1, 0), node(1, 1, 1), node(2, 1, 1), node(2, 1, 0), 0, 2, 10,
        3, node(1, 0, 1), node(2, 0, 1), node(2, 1, 1), 0, 0, 2, 10,
        3, node(1, 0, 1), node(2, 1, 1), node(1, 1, 1), 0, 0, 2, 10,
    };
    const std::vector<int32_t> zdefs = {
        10, 0, 1, 1, 12, 0, 0,          // nodes
        12, 0, 2, 1, 2, 0, 0,           // cells
        13, 0, 3, 1, 1, 2, 0,           // interior faces
        13, 0, 4, 2, 3, 3, 0,           // wall
        13, 0, 5, 4, 12, 10, 0,         // farfield
    };

    const hid_t f = createFile(file);
    writeDoubles(f, "/xcn", 12, 3, xcn);
    writeInts(f, "/ifn", kFaces, 8, ifn);
    writeInts(f, "/zones/zdefs", 5, 7, zdefs);
    writeNames(f, "/zones/znames", {"nodes", "cells", "interior", "body", "farfield"});
    if (count == CellCount::Attribute) {
        writeAttribute(f, "/info/grid", "nc", 2);
        writeAttribute(f, "/info/grid", "ng", static_cast<int32_t>(kGhosts));
    } else {
        writeInts(f, "/iet", 2, 1, {4, 4});
    }
    if (withXce)
        writeDoubles(f, "/xce", 2, 3, {0.25, 0.5, 0.5, 1.75, 0.5, 0.5});
    H5Fclose(f);
}

bool near(double a, double b)
{
    return std::abs(a - b) < 1e-12;
}

void checkVector(const std::vector<double>& v, int64_t i, double x, double y, double z)
{
    const size_t at = 3 * static_cast<size_t>(i);
    if (!(near(v[at], x) && near(v[at + 1], y) && near(v[at + 2], z))) {
        std::fprintf(stderr, "item %lld: (%g, %g, %g), expected (%g, %g, %g)\n", static_cast<long long>(i), v[at],
                     v[at + 1], v[at + 2], x, y, z);
        assert(false);
    }
}

void testGrid(const fs::path& dir)
{
    const fs::path file = dir / "grid.h5";
    writeGrid(file, CellCount::Attribute, false);
    double lastProgress = -1.0;
    const us3d::Grid g = us3d::readGrid(file, [&](double p) { lastProgress = p; });
    assert(lastProgress == 1.0);

    assert(g.numNodes == 12 && g.numFaces == kFaces && g.numCells == 2 && g.numGhosts == kGhosts);
    assert(g.zones.size() == 2);
    assert(g.zones[0].id == 4 && g.zones[0].bcType == 3 && g.zones[0].name == "body");
    assert(g.zones[0].firstFace == 1 && g.zones[0].endFace == 3);
    assert(g.zones[1].id == 5 && g.zones[1].bcType == 10 && g.zones[1].name == "farfield");
    assert(g.zones[1].firstFace == 3 && g.zones[1].endFace == 12);

    // Cell 1: six faces, so the mean of their centres is the cube's centre. Cell 2 has seven (its
    // top is two triangles, centres (5/3, 1/3, 1) and (4/3, 2/3, 1)), so the mean is pulled up.
    assert(!g.centroidsFromFile);
    checkVector(g.centroids, 0, 0.5, 0.5, 0.5);
    checkVector(g.centroids, 1, 1.5, 0.5, 4.0 / 7.0);

    const us3d::BoundaryFaces& b = g.boundary;
    assert(b.numFaces() == 11 && b.numNodes() == 12);
    assert((b.zone == std::vector<int32_t>{4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5}));
    assert((b.cell == std::vector<int64_t>{0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 1}));
    assert(b.nodes[4 * 9 + 3] == -1 && b.nodes[4 * 10 + 3] == -1 && b.nodes[4 * 8 + 3] >= 0);
    // Every normal points into its cube, whatever its node order or cell column.
    const double expected[11][3] = {
        {0, 0, 1}, {0, 0, 1},                                     // bottoms
        {1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, -1},             // cell 1
        {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, -1}, {0, 0, -1}, // cell 2
    };
    for (int64_t i = 0; i < 11; ++i)
        checkVector(b.normal, i, expected[i][0], expected[i][1], expected[i][2]);
    checkVector(b.centre, 0, 0.5, 0.5, 0.0);
    checkVector(b.centre, 9, 5.0 / 3.0, 1.0 / 3.0, 1.0);
    // Face nodes index the compact node list.
    for (int64_t i = 0; i < 11; ++i)
        for (int k = 0; k < 4; ++k) {
            const int32_t n = b.nodes[4 * static_cast<size_t>(i) + k];
            assert(n == -1 || (n >= 0 && n < b.numNodes()));
        }

    // Without nc/ng attributes: nc from /iet, ng = boundary faces. With /xce: used as is.
    writeGrid(file, CellCount::Iet, true);
    const us3d::Grid x = us3d::readGrid(file);
    assert(x.numCells == 2 && x.numGhosts == kGhosts && x.centroidsFromFile);
    checkVector(x.centroids, 0, 0.25, 0.5, 0.5);
    checkVector(x.centroids, 1, 1.75, 0.5, 0.5);
    fs::remove(file);
}

void testData(const fs::path& dir)
{
    const fs::path gridFile = dir / "grid.h5", file = dir / "data.h5";
    writeGrid(gridFile, CellCount::Attribute, false);
    const us3d::Grid g = us3d::readGrid(gridFile);

    // value = 100 * run + 10 * row + column; rows 0..1 cells, then 11 ghosts.
    const auto run = [](int r, int64_t rows) {
        std::vector<double> v;
        for (int64_t i = 0; i < rows; ++i)
            for (int c = 0; c < 3; ++c)
                v.push_back(100.0 * r + 10.0 * static_cast<double>(i) + c);
        return v;
    };
    const hid_t f = createFile(file);
    writeNames(f, "/info/solver/svnames", {"rho", "u", "T"});
    writeDoubles(f, "/solution/run_10/interior", 13, 3, run(10, 13));
    writeDoubles(f, "/solution/run_2/interior", 13, 3, run(2, 13));
    writeDoubles(f, "/solution/run_1/interior", 12, 3, run(1, 12)); // one row short
    H5Fclose(f);

    const us3d::DataFile data(file);
    assert((data.variables() == std::vector<std::string>{"rho", "u", "T"}));
    assert((data.runs() == std::vector<std::string>{"run_1", "run_2", "run_10"}));
    assert(data.rows("run_2") == 13 && data.rows("run_1") == 12);

    data.checkMatches("run_2", g);
    bool threw = false;
    try {
        data.checkMatches("run_1", g);
    } catch (const std::runtime_error& e) {
        threw = std::string(e.what()).find("12 rows") != std::string::npos;
    }
    assert(threw);

    double two[2];
    data.readCells("run_10", 2, 0, 2, two);
    assert(two[0] == 1002.0 && two[1] == 1012.0);
    const int64_t cells[] = {0, 1, 1};
    assert((data.gather("run_2", 1, cells) == std::vector<double>{201.0, 211.0, 211.0}));

    threw = false;
    try {
        us3d::DataFile bad(gridFile);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
    fs::remove(file);
    fs::remove(gridFile);
}

} // namespace

int main()
{
    H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr); // writeAttribute probes for groups that may not exist yet
    const fs::path dir = fs::temp_directory_path() / "evti_us3d_io_test";
    fs::create_directories(dir);
    testGrid(dir);
    testData(dir);
    fs::remove_all(dir);
    std::puts("us3d_io: ok");
    return 0;
}
