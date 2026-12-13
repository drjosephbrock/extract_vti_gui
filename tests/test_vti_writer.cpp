// The VTI writer against its format spec (docs/vti_writer.f90, ADR 0001), without VTK:
// - one scalar on an axis-aligned box is byte-identical to the Fortran writer's files
//   (tests/data/f90_*.vti, made by tools/make_vti_goldens.sh from the same arrays as below);
// - the extensions (several arrays, 3 components, Int8, Direction) lay out the appended blocks right;
// - bad input throws and writes nothing.
#undef NDEBUG // the asserts are the test, keep them in Release builds
#include "vti/vti_writer.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

std::string readFile(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    assert(in);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

fs::path tempFile(const char* name)
{
    return fs::temp_directory_path() / name;
}

// The same arrays as tools/vti_golden_driver.f90, in Fortran (i fastest) order.
constexpr int64_t nx = 3, ny = 2, nz = 2;

std::vector<int32_t> goldenInt32()
{
    std::vector<int32_t> v;
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
                v.push_back(i + 10 * j + 100 * k - 50);
    return v;
}

void checkGolden(const char* golden, const vti::ImageGeometry& image, const vti::CellArray& array)
{
    const fs::path out = tempFile("vti_writer_test.vti");
    vti::writeCellData(out, image, std::span(&array, 1));
    const std::string mine = readFile(out), spec = readFile(fs::path(EVTI_TEST_DATA_DIR) / golden);
    if (mine != spec) {
        size_t at = 0;
        while (at < mine.size() && at < spec.size() && mine[at] == spec[at])
            ++at;
        std::fprintf(stderr, "%s differs from the C++ output at byte %zu (sizes %zu vs %zu)\n", golden, at,
                     spec.size(), mine.size());
        assert(false);
    }
    fs::remove(out);
}

void testMatchesFortranSpec()
{
    vti::ImageGeometry box;
    box.cells = {nx, ny, nz};
    box.origin = {-1.5, 0.25, 3.0};
    box.spacing = {0.1, 0.2, 0.3};

    const std::vector<int32_t> a32 = goldenInt32();
    std::vector<int64_t> a64;
    std::vector<float> r32;
    std::vector<double> r64;
    for (const int32_t a : a32) {
        a64.push_back(int64_t{a} * 10000000000);
        r32.push_back(static_cast<float>(a) + 0.25f);
        r64.push_back(static_cast<double>(a) / 3.0);
    }

    checkGolden("f90_int32.vti", box, {"cell_level", std::span<const int32_t>(a32)});
    checkGolden("f90_int64.vti", box, {"big", std::span<const int64_t>(a64)});
    checkGolden("f90_float32.vti", box, {"pressure", std::span<const float>(r32)});

    vti::ImageGeometry unit;
    unit.cells = {nx, ny, nz};
    unit.origin = {0.0, 0.0, 0.0};
    unit.spacing = {1.0 / 64, 0.75 / 48, 0.5 / 32};
    checkGolden("f90_float64.vti", unit, {"third", std::span<const double>(r64)});
}

// The appended block an array's offset points at: [UInt64 byte count][data].
struct Block {
    uint64_t bytes = 0;
    const char* data = nullptr;
};

Block blockAt(const std::string& file, uint64_t offset)
{
    const std::string marker = "<AppendedData encoding=\"raw\">\n_";
    const size_t start = file.find(marker);
    assert(start != std::string::npos);
    const size_t at = start + marker.size() + offset;
    assert(at + sizeof(uint64_t) <= file.size());
    Block b;
    std::memcpy(&b.bytes, file.data() + at, sizeof b.bytes);
    b.data = file.data() + at + sizeof b.bytes;
    assert(at + sizeof b.bytes + b.bytes <= file.size());
    return b;
}

std::vector<uint64_t> offsets(const std::string& file)
{
    std::vector<uint64_t> result;
    for (size_t at = file.find("offset=\""); at != std::string::npos; at = file.find("offset=\"", at + 1))
        result.push_back(std::stoull(file.substr(at + 8)));
    return result;
}

void testSeveralArrays()
{
    vti::ImageGeometry image;
    image.cells = {2, 1, 3};
    image.origin = {1.0, 2.0, 3.0};
    image.spacing = {0.5, 0.5, 0.5};
    const double c = std::cos(0.3), s = std::sin(0.3);
    image.direction = {c, -s, 0.0, s, c, 0.0, 0.0, 0.0, 1.0}; // 0.3 rad about z

    const std::vector<int8_t> mask = {0, 1, 2, 1, 1, 2};
    const std::vector<float> rho = {std::numeric_limits<float>::quiet_NaN(), 1, 2, 3, 4, 5};
    std::vector<float> velocity;
    for (int i = 0; i < 18; ++i)
        velocity.push_back(static_cast<float>(i) * 0.5f);
    const std::vector<double> temperature = {300, 301, 302, 303, 304, 305};
    const vti::CellArray arrays[] = {
        {"mask", std::span<const int8_t>(mask)},
        {"velocity", std::span<const float>(velocity), 3},
        {"rho & <T>", std::span<const float>(rho)},
        {"T", std::span<const double>(temperature)},
    };

    const fs::path out = tempFile("vti_writer_multi.vti");
    vti::writeCellData(out, image, arrays);
    const std::string file = readFile(out);
    fs::remove(out);

    // Header: rotation written, active scalars = first 1-component array, vectors = first 3-component one.
    assert(file.find(" Direction=\"") != std::string::npos);
    assert(file.find("<CellData Scalars=\"mask\" Vectors=\"velocity\">") != std::string::npos);
    assert(file.find("<DataArray type=\"Int8\" Name=\"mask\" NumberOfComponents=\"1\"") != std::string::npos);
    assert(file.find("<DataArray type=\"Float32\" Name=\"velocity\" NumberOfComponents=\"3\"") != std::string::npos);
    assert(file.find("Name=\"rho &amp; &lt;T&gt;\"") != std::string::npos);
    assert(file.find("<DataArray type=\"Float64\" Name=\"T\"") != std::string::npos);

    // Blocks back to back, each offset = previous offset + 8 + bytes.
    const std::vector<uint64_t> off = offsets(file);
    assert((off == std::vector<uint64_t>{0, 8 + 6, 8 + 6 + 8 + 72, 8 + 6 + 8 + 72 + 8 + 24}));

    const Block m = blockAt(file, off[0]), v = blockAt(file, off[1]), r = blockAt(file, off[2]),
                t = blockAt(file, off[3]);
    assert(m.bytes == 6 && std::memcmp(m.data, mask.data(), 6) == 0);
    assert(v.bytes == 72 && std::memcmp(v.data, velocity.data(), 72) == 0);
    assert(r.bytes == 24 && std::memcmp(r.data, rho.data(), 24) == 0); // NaN bits included
    assert(t.bytes == 48 && std::memcmp(t.data, temperature.data(), 48) == 0);
    assert(file.ends_with("\n  </AppendedData>\n</VTKFile>\n"));
    assert(t.data + 48 + std::strlen("\n  </AppendedData>\n</VTKFile>\n") == file.data() + file.size());
}

void testIdentityDirectionNotWritten()
{
    vti::ImageGeometry image;
    image.cells = {1, 1, 1};
    const std::vector<double> one = {7.0};
    const vti::CellArray array{"x", std::span<const double>(one)};
    const fs::path out = tempFile("vti_writer_identity.vti");
    vti::writeCellData(out, image, std::span(&array, 1));
    assert(readFile(out).find("Direction") == std::string::npos);
    fs::remove(out);
}

template <class F>
bool throws(F f)
{
    try {
        f();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void testBadInput()
{
    vti::ImageGeometry image;
    image.cells = {2, 2, 2};
    const std::vector<double> eight(8, 1.0), seven(7, 1.0);
    const fs::path out = tempFile("vti_writer_bad.vti");
    fs::remove(out);

    const auto write = [&](const vti::ImageGeometry& g, std::vector<vti::CellArray> arrays) {
        vti::writeCellData(out, g, arrays);
    };
    const vti::CellArray good{"a", std::span<const double>(eight)};
    assert(throws([&] { write(image, {}); }));                                                  // no arrays
    assert(throws([&] { write(image, {{"a", std::span<const double>(seven)}}); }));             // wrong size
    assert(throws([&] { write(image, {{"a", std::span<const double>(eight), 3}}); }));          // 3 comps need 24
    assert(throws([&] { write(image, {good, good}); }));                                        // repeated name
    assert(throws([&] { write(image, {{"", std::span<const double>(eight)}}); }));              // no name
    vti::ImageGeometry g = image;
    g.cells[1] = 0;
    assert(throws([&] { write(g, {good}); }));
    g = image;
    g.spacing[2] = 0.0;
    assert(throws([&] { write(g, {good}); }));
    g = image;
    g.origin[0] = std::numeric_limits<double>::quiet_NaN();
    assert(throws([&] { write(g, {good}); }));
    assert(!fs::exists(out)); // validation happens before the file is touched
}

} // namespace

int main()
{
    testMatchesFortranSpec();
    testSeveralArrays();
    testIdentityDirectionNotWritten();
    testBadInput();
    std::puts("vti_writer: ok");
    return 0;
}
