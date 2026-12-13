// Reads the writer's extended output (rotated box, several arrays, a vector, Int8, NaN) back
// through VTK's own vtkXMLImageDataReader, the reader ParaView uses.
#undef NDEBUG // the asserts are the test, keep them in Release builds
#include "vti/vti_writer.h"

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkMatrix3x3.h>
#include <vtkNew.h>
#include <vtkType.h>
#include <vtkXMLImageDataReader.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

int main()
{
    vti::ImageGeometry image;
    image.cells = {4, 3, 2};
    image.origin = {-1.25, 0.5, 2.0};
    image.spacing = {0.25, 0.25, 0.25};
    // Box axes: x' = (cos a, sin a, 0), y' = (-sin a, cos a, 0), z' = z; columns of the matrix.
    const double a = 0.4, c = std::cos(a), s = std::sin(a);
    image.direction = {c, -s, 0.0, s, c, 0.0, 0.0, 0.0, 1.0};

    const size_t n = 4 * 3 * 2;
    std::vector<int8_t> mask(n);
    std::vector<float> rho(n), velocity(3 * n);
    std::vector<double> temperature(n);
    for (size_t i = 0; i < n; ++i) {
        mask[i] = static_cast<int8_t>(i % 3);
        rho[i] = mask[i] == 0 ? std::numeric_limits<float>::quiet_NaN() : 1.0f + static_cast<float>(i);
        temperature[i] = 250.0 + 0.5 * static_cast<double>(i);
        for (int k = 0; k < 3; ++k)
            velocity[3 * i + k] = static_cast<float>(10 * i + k);
    }
    const vti::CellArray arrays[] = {
        {"rhosAir", std::span<const float>(rho)},
        {"velocity", std::span<const float>(velocity), 3},
        {"T", std::span<const double>(temperature)},
        {"mask", std::span<const int8_t>(mask)},
    };
    const auto file = std::filesystem::temp_directory_path() / "vti_readback_test.vti";
    vti::writeCellData(file, image, arrays);

    vtkNew<vtkXMLImageDataReader> reader;
    reader->SetFileName(file.string().c_str());
    reader->Update();
    vtkImageData* img = reader->GetOutput();
    assert(img && reader->GetErrorCode() == 0);

    int dims[3];
    img->GetDimensions(dims); // points, not cells
    assert(dims[0] == 5 && dims[1] == 4 && dims[2] == 3);
    assert(img->GetNumberOfCells() == static_cast<vtkIdType>(n));
    double origin[3], spacing[3];
    img->GetOrigin(origin);
    img->GetSpacing(spacing);
    for (int k = 0; k < 3; ++k) {
        assert(origin[k] == image.origin[k]);
        assert(spacing[k] == image.spacing[k]);
    }
    const double* m = img->GetDirectionMatrix()->GetData(); // row-major
    for (int k = 0; k < 9; ++k)
        assert(std::abs(m[k] - image.direction[k]) < 1e-15);

    // The last point of the image sits at origin + R * (n * h).
    double last[3];
    img->GetPoint(img->GetNumberOfPoints() - 1, last);
    const double ext[3] = {4 * 0.25, 3 * 0.25, 2 * 0.25};
    for (int r = 0; r < 3; ++r) {
        double want = image.origin[r];
        for (int col = 0; col < 3; ++col)
            want += image.direction[3 * r + col] * ext[col];
        assert(std::abs(last[r] - want) < 1e-12);
    }

    vtkCellData* cd = img->GetCellData();
    assert(cd->GetNumberOfArrays() == 4);
    assert(cd->GetScalars() && std::string(cd->GetScalars()->GetName()) == "rhosAir");
    assert(cd->GetVectors() && std::string(cd->GetVectors()->GetName()) == "velocity");

    vtkDataArray* r = cd->GetArray("rhosAir");
    vtkDataArray* v = cd->GetArray("velocity");
    vtkDataArray* t = cd->GetArray("T");
    vtkDataArray* k = cd->GetArray("mask");
    assert(r && v && t && k);
    assert(r->GetDataType() == VTK_FLOAT && v->GetDataType() == VTK_FLOAT);
    assert(t->GetDataType() == VTK_DOUBLE && k->GetDataType() == VTK_TYPE_INT8);
    assert(v->GetNumberOfComponents() == 3 && v->GetNumberOfTuples() == static_cast<vtkIdType>(n));
    for (size_t i = 0; i < n; ++i) {
        const auto id = static_cast<vtkIdType>(i);
        if (mask[i] == 0)
            assert(std::isnan(r->GetComponent(id, 0)));
        else
            assert(r->GetComponent(id, 0) == rho[i]);
        assert(t->GetComponent(id, 0) == temperature[i]);
        assert(k->GetComponent(id, 0) == mask[i]);
        for (int comp = 0; comp < 3; ++comp)
            assert(v->GetComponent(id, comp) == velocity[3 * i + comp]);
    }

    std::filesystem::remove(file);
    std::puts("vti_readback: ok");
    return 0;
}
