#pragma once

// Small HDF5 helpers shared by the US3D readers. Internal to src/us3d (pulls in hdf5.h).
// Id, check, dims, readRows and readNames are adapted from solver_set_bcs
// (src/solvers/us3d/us3d_io.cpp).

#include <hdf5.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace us3d::h5 {

// Owns any HDF5 id; H5Idec_ref closes files, groups, datasets, spaces, types and attributes alike.
class Id {
public:
    Id(hid_t id, const std::string& what)
        : m_id(id)
    {
        if (id < 0)
            throw std::runtime_error(what);
    }
    ~Id() { H5Idec_ref(m_id); }
    Id(const Id&) = delete;
    Id& operator=(const Id&) = delete;
    operator hid_t() const { return m_id; }

private:
    hid_t m_id;
};

void check(herr_t status, const std::string& what);

// Opens read-only; HDF5's own error printing is turned off (the exceptions say what went wrong).
hid_t openReadOnly(const std::filesystem::path& file);

// True if every component of an absolute path such as "/info/grid" exists.
bool exists(hid_t file, const std::string& path);

std::vector<hsize_t> dims(hid_t dataset);

// Rows [first, first + count) of a 2-D dataset with `cols` columns, row-major into `out`.
void readRows(hid_t dataset, hid_t memType, int64_t first, int64_t count, hsize_t cols, void* out);

// Rows [first, first + count) of one column of a 2-D dataset, contiguous into `out`.
void readColumn(hid_t dataset, hid_t memType, int64_t first, int64_t count, hsize_t col, void* out);

// A whole integer dataset and its shape.
std::vector<int32_t> readInts(hid_t file, const char* name, std::vector<hsize_t>& shape);

// A 1-D fixed-length string dataset, trailing blanks and NULs removed.
std::vector<std::string> readNames(hid_t file, const char* name);

// An integer attribute `name` of the object at `object`, if both exist.
std::optional<int64_t> intAttribute(hid_t file, const std::string& object, const char* name);

} // namespace us3d::h5
