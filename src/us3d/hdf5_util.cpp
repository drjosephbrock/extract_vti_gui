#include "us3d/hdf5_util.h"

#include <algorithm>
#include <stdexcept>

namespace us3d::h5 {

void check(herr_t status, const std::string& what)
{
    if (status < 0)
        throw std::runtime_error(what);
}

hid_t openReadOnly(const std::filesystem::path& file)
{
    H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr);
    return H5Fopen(file.string().c_str(), H5F_ACC_RDONLY, H5P_DEFAULT);
}

bool exists(hid_t file, const std::string& path)
{
    // H5Lexists needs every parent to exist, so walk down one component at a time.
    for (size_t slash = path.find('/', 1);; slash = path.find('/', slash + 1)) {
        const std::string part = path.substr(0, slash);
        if (H5Lexists(file, part.c_str(), H5P_DEFAULT) <= 0)
            return false;
        if (slash == std::string::npos)
            return true;
    }
}

std::vector<hsize_t> dims(hid_t dataset)
{
    const Id space(H5Dget_space(dataset), "cannot read a dataspace");
    std::vector<hsize_t> d(static_cast<size_t>(std::max(H5Sget_simple_extent_ndims(space), 0)));
    H5Sget_simple_extent_dims(space, d.data(), nullptr);
    return d;
}

namespace {

void readBlock(hid_t dataset, hid_t memType, const hsize_t start[2], const hsize_t size[2], void* out)
{
    const Id file(H5Dget_space(dataset), "cannot read a dataspace");
    check(H5Sselect_hyperslab(file, H5S_SELECT_SET, start, nullptr, size, nullptr), "bad row range");
    const Id mem(H5Screate_simple(2, size, nullptr), "cannot create a dataspace");
    check(H5Dread(dataset, memType, mem, file, H5P_DEFAULT, out), "cannot read rows of a dataset");
}

} // namespace

void readRows(hid_t dataset, hid_t memType, int64_t first, int64_t count, hsize_t cols, void* out)
{
    if (count <= 0)
        return;
    const hsize_t start[2] = {static_cast<hsize_t>(first), 0}, size[2] = {static_cast<hsize_t>(count), cols};
    readBlock(dataset, memType, start, size, out);
}

void readColumn(hid_t dataset, hid_t memType, int64_t first, int64_t count, hsize_t col, void* out)
{
    if (count <= 0)
        return;
    const hsize_t start[2] = {static_cast<hsize_t>(first), col}, size[2] = {static_cast<hsize_t>(count), 1};
    readBlock(dataset, memType, start, size, out);
}

std::vector<int32_t> readInts(hid_t file, const char* name, std::vector<hsize_t>& shape)
{
    const Id ds(H5Dopen2(file, name, H5P_DEFAULT), std::string("missing dataset ") + name);
    shape = dims(ds);
    hsize_t n = 1;
    for (const hsize_t d : shape)
        n *= d;
    std::vector<int32_t> v(n);
    check(H5Dread(ds, H5T_NATIVE_INT32, H5S_ALL, H5S_ALL, H5P_DEFAULT, v.data()), std::string("cannot read ") + name);
    return v;
}

std::vector<std::string> readNames(hid_t file, const char* name)
{
    const Id ds(H5Dopen2(file, name, H5P_DEFAULT), std::string("missing dataset ") + name);
    const Id type(H5Dget_type(ds), "cannot read a datatype");
    if (H5Tget_class(type) != H5T_STRING || H5Tis_variable_str(type) > 0)
        throw std::runtime_error(std::string(name) + " is not a fixed-length string dataset");
    const size_t len = H5Tget_size(type);
    const std::vector<hsize_t> d = dims(ds);
    const size_t n = d.empty() ? 1 : d[0];
    std::string buf(n * len, ' ');
    const Id mem(H5Tcopy(H5T_C_S1), "cannot create a datatype");
    H5Tset_size(mem, len);
    check(H5Dread(ds, mem, H5S_ALL, H5S_ALL, H5P_DEFAULT, buf.data()), std::string("cannot read ") + name);
    std::vector<std::string> names;
    for (size_t i = 0; i < n; ++i) {
        std::string s = buf.substr(i * len, len);
        s.erase(s.find_last_not_of(std::string(" \0", 2)) + 1);
        names.push_back(s);
    }
    return names;
}

std::optional<int64_t> intAttribute(hid_t file, const std::string& object, const char* name)
{
    if (!exists(file, object) || H5Aexists_by_name(file, object.c_str(), name, H5P_DEFAULT) <= 0)
        return std::nullopt;
    const Id attr(H5Aopen_by_name(file, object.c_str(), name, H5P_DEFAULT, H5P_DEFAULT),
                  "cannot open attribute " + object + " " + name);
    int64_t value = 0;
    check(H5Aread(attr, H5T_NATIVE_INT64, &value), "cannot read attribute " + object + " " + name);
    return value;
}

} // namespace us3d::h5
