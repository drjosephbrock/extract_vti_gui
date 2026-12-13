#include "vti/vti_writer.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <stdexcept>

namespace vti {
namespace {

constexpr std::array<double, 9> kIdentity{1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};

// The spec writes real lists with Fortran '(es23.15,1x,es23.15,...)' and then trim(adjustl(...)):
// each value right-justified in 23 columns, a single space between fields, leading blanks removed.
// Values are therefore separated by two or three spaces; kept so the output matches byte for byte.
// (Fortran drops the 'E' for exponents beyond +-99, printf doesn't; no coordinate gets there.)
std::string realList(std::span<const double> values)
{
    std::string s;
    for (size_t i = 0; i < values.size(); ++i) {
        char field[64];
        std::snprintf(field, sizeof field, "%23.15E", values[i]);
        if (i > 0)
            s += ' ';
        s += field;
    }
    return s.substr(s.find_first_not_of(' '));
}

std::string xmlEscape(const std::string& text)
{
    std::string s;
    for (const char c : text) {
        switch (c) {
        case '&': s += "&amp;"; break;
        case '<': s += "&lt;"; break;
        case '>': s += "&gt;"; break;
        case '"': s += "&quot;"; break;
        default: s += c;
        }
    }
    return s;
}

const char* vtkType(const Values& values)
{
    static constexpr const char* names[] = {"Int8", "Int32", "Int64", "Float32", "Float64"};
    return names[values.index()];
}

size_t valueCount(const Values& values)
{
    return std::visit([](auto span) { return span.size(); }, values);
}

uint64_t byteCount(const Values& values)
{
    return std::visit([](auto span) { return static_cast<uint64_t>(span.size_bytes()); }, values);
}

const char* bytes(const Values& values)
{
    return std::visit([](auto span) { return reinterpret_cast<const char*>(span.data()); }, values);
}

void validate(const ImageGeometry& image, std::span<const CellArray> arrays)
{
    for (int a = 0; a < 3; ++a) {
        if (image.cells[a] < 1)
            throw std::invalid_argument("vti: every axis needs at least one cell");
        if (!(image.spacing[a] > 0.0) || !std::isfinite(image.spacing[a]))
            throw std::invalid_argument("vti: spacing must be positive and finite");
        if (!std::isfinite(image.origin[a]))
            throw std::invalid_argument("vti: origin must be finite");
    }
    for (const double d : image.direction)
        if (!std::isfinite(d))
            throw std::invalid_argument("vti: direction must be finite");
    if (arrays.empty())
        throw std::invalid_argument("vti: no arrays to write");

    const uint64_t cells = static_cast<uint64_t>(image.cells[0]) * static_cast<uint64_t>(image.cells[1]) *
                           static_cast<uint64_t>(image.cells[2]);
    std::set<std::string> names;
    for (const CellArray& array : arrays) {
        if (array.name.empty())
            throw std::invalid_argument("vti: an array has no name");
        if (!names.insert(array.name).second)
            throw std::invalid_argument("vti: array \"" + array.name + "\" appears twice");
        if (array.components < 1)
            throw std::invalid_argument("vti: array \"" + array.name + "\" needs at least one component");
        const uint64_t expected = cells * static_cast<uint64_t>(array.components);
        if (valueCount(array.values) != expected)
            throw std::invalid_argument("vti: array \"" + array.name + "\" has " +
                                        std::to_string(valueCount(array.values)) + " values, expected " +
                                        std::to_string(expected));
    }
}

} // namespace

void writeCellData(const std::filesystem::path& file, const ImageGeometry& image, std::span<const CellArray> arrays)
{
    static_assert(std::endian::native == std::endian::little || std::endian::native == std::endian::big);
    validate(image, arrays);

    // Extents are in point indices: nx cells span points 0..nx.
    const std::string extent = "0 " + std::to_string(image.cells[0]) + " 0 " + std::to_string(image.cells[1]) +
                               " 0 " + std::to_string(image.cells[2]);

    std::string xml = "<?xml version=\"1.0\"?>\n";
    xml += "<VTKFile type=\"ImageData\" version=\"1.0\" byte_order=\"";
    xml += std::endian::native == std::endian::little ? "LittleEndian" : "BigEndian";
    xml += "\" header_type=\"UInt64\">\n";
    xml += "  <ImageData WholeExtent=\"" + extent + "\" Origin=\"" + realList(image.origin) + "\" Spacing=\"" +
           realList(image.spacing) + "\"";
    if (image.direction != kIdentity)
        xml += " Direction=\"" + realList(image.direction) + "\"";
    xml += ">\n";
    xml += "    <Piece Extent=\"" + extent + "\">\n";

    xml += "      <CellData";
    for (const CellArray& array : arrays)
        if (array.components == 1) {
            xml += " Scalars=\"" + xmlEscape(array.name) + "\"";
            break;
        }
    for (const CellArray& array : arrays)
        if (array.components == 3) {
            xml += " Vectors=\"" + xmlEscape(array.name) + "\"";
            break;
        }
    xml += ">\n";

    // Each appended block is [UInt64 byte count][data]; offsets count from just after the '_'.
    uint64_t offset = 0;
    for (const CellArray& array : arrays) {
        xml += "        <DataArray type=\"" + std::string(vtkType(array.values)) + "\" Name=\"" +
               xmlEscape(array.name) + "\" NumberOfComponents=\"" + std::to_string(array.components) +
               "\" format=\"appended\" offset=\"" + std::to_string(offset) + "\"/>\n";
        offset += sizeof(uint64_t) + byteCount(array.values);
    }
    xml += "      </CellData>\n";
    xml += "    </Piece>\n";
    xml += "  </ImageData>\n";
    xml += "  <AppendedData encoding=\"raw\">\n";
    xml += "_";

    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out)
        throw std::runtime_error("vti: cannot open " + file.string() + " for writing");
    out.write(xml.data(), static_cast<std::streamsize>(xml.size()));
    for (const CellArray& array : arrays) {
        const uint64_t n = byteCount(array.values);
        out.write(reinterpret_cast<const char*>(&n), sizeof n);
        out.write(bytes(array.values), static_cast<std::streamsize>(n));
    }
    static constexpr char tail[] = "\n  </AppendedData>\n</VTKFile>\n";
    out.write(tail, sizeof tail - 1);
    out.close();
    if (!out)
        throw std::runtime_error("vti: writing " + file.string() + " failed");
}

} // namespace vti
