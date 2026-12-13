#include "us3d/us3d_data.h"

#include "us3d/hdf5_util.h"
#include "us3d/us3d_grid.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace us3d {
namespace {

using h5::Id;

constexpr int64_t kRowsPerRead = 1 << 20;

std::string interiorPath(const std::string& run)
{
    return "/solution/" + run + "/interior";
}

// "run_12" -> 12; names without a number sort after those with one, by name.
int64_t runNumber(const std::string& name)
{
    size_t start = name.size();
    while (start > 0 && std::isdigit(static_cast<unsigned char>(name[start - 1])))
        --start;
    return start == name.size() || name.size() - start > 15 ? -1 : std::stoll(name.substr(start));
}

class Interior {
public:
    Interior(const std::filesystem::path& path, const std::string& run, const std::vector<std::string>& variables)
        : m_file(h5::openReadOnly(path), "cannot open " + path.string() + " as HDF5")
        , m_ds(H5Dopen2(m_file, interiorPath(run).c_str(), H5P_DEFAULT),
               path.string() + " has no run \"" + run + "\" (no " + interiorPath(run) + ")")
    {
        const std::vector<hsize_t> d = h5::dims(m_ds);
        if (d.size() != 2 || d[1] != variables.size())
            throw std::runtime_error(interiorPath(run) + " must have one column per variable (" +
                                     std::to_string(variables.size()) + ")");
        m_rows = static_cast<int64_t>(d[0]);
    }
    int64_t rows() const { return m_rows; }
    void read(int variable, int64_t first, int64_t count, double* out) const
    {
        h5::readColumn(m_ds, H5T_NATIVE_DOUBLE, first, count, static_cast<hsize_t>(variable), out);
    }

private:
    Id m_file;
    Id m_ds;
    int64_t m_rows = 0;
};

} // namespace

DataFile::DataFile(std::filesystem::path file)
    : m_path(std::move(file))
{
    const Id f(h5::openReadOnly(m_path), "cannot open " + m_path.string() + " as HDF5");
    if (!h5::exists(f, "/info/solver/svnames") || !h5::exists(f, "/solution"))
        throw std::runtime_error(m_path.string() + " is not a US3D datafile (no /info/solver/svnames or /solution)");
    m_variables = h5::readNames(f, "/info/solver/svnames");

    const Id solution(H5Gopen2(f, "/solution", H5P_DEFAULT), "cannot open /solution");
    H5G_info_t info{};
    h5::check(H5Gget_info(solution, &info), "cannot list /solution");
    for (hsize_t i = 0; i < info.nlinks; ++i) {
        const ssize_t len = H5Lget_name_by_idx(solution, ".", H5_INDEX_NAME, H5_ITER_INC, i, nullptr, 0, H5P_DEFAULT);
        if (len <= 0)
            continue;
        std::string name(static_cast<size_t>(len) + 1, '\0');
        H5Lget_name_by_idx(solution, ".", H5_INDEX_NAME, H5_ITER_INC, i, name.data(), name.size(), H5P_DEFAULT);
        name.resize(static_cast<size_t>(len));
        if (h5::exists(f, interiorPath(name)))
            m_runs.push_back(name);
    }
    if (m_runs.empty())
        throw std::runtime_error(m_path.string() + " has no runs (no /solution/<run>/interior)");
    std::sort(m_runs.begin(), m_runs.end(), [](const std::string& a, const std::string& b) {
        const int64_t na = runNumber(a), nb = runNumber(b);
        if ((na < 0) != (nb < 0))
            return na >= 0;
        return na != nb ? na < nb : a < b;
    });
}

int64_t DataFile::rows(const std::string& run) const
{
    return Interior(m_path, run, m_variables).rows();
}

void DataFile::checkMatches(const std::string& run, const Grid& grid) const
{
    const int64_t have = rows(run), want = grid.numCells + grid.numGhosts;
    if (have != want)
        throw std::runtime_error(m_path.filename().string() + " " + run + " has " + std::to_string(have) +
                                 " rows, but the grid has nc + ng = " + std::to_string(grid.numCells) + " + " +
                                 std::to_string(grid.numGhosts) + " = " + std::to_string(want) +
                                 ": this datafile is not a solution on this grid");
}

void DataFile::readCells(const std::string& run, int variable, int64_t first, int64_t count, double* out) const
{
    if (variable < 0 || variable >= static_cast<int>(m_variables.size()))
        throw std::out_of_range("variable " + std::to_string(variable) + " out of range");
    const Interior in(m_path, run, m_variables);
    if (first < 0 || count < 0 || first + count > in.rows())
        throw std::out_of_range("rows out of range");
    in.read(variable, first, count, out);
}

std::vector<double> DataFile::gather(const std::string& run, int variable, std::span<const int64_t> cells) const
{
    if (variable < 0 || variable >= static_cast<int>(m_variables.size()))
        throw std::out_of_range("variable " + std::to_string(variable) + " out of range");
    std::vector<double> values(cells.size());
    if (cells.empty())
        return values;
    if (!std::is_sorted(cells.begin(), cells.end()) || cells.front() < 0)
        throw std::invalid_argument("gather: cells must be sorted and non-negative");
    const Interior in(m_path, run, m_variables);
    if (cells.back() >= in.rows())
        throw std::out_of_range("gather: cell " + std::to_string(cells.back()) + " past the end of " + run);

    std::vector<double> block;
    for (size_t i = 0; i < cells.size();) {
        // A block of rows starting at the next cell wanted; take every wanted cell inside it.
        const int64_t first = cells[i], count = std::min(kRowsPerRead, in.rows() - first);
        block.resize(static_cast<size_t>(count));
        in.read(variable, first, count, block.data());
        for (; i < cells.size() && cells[i] < first + count; ++i)
            values[i] = block[static_cast<size_t>(cells[i] - first)];
    }
    return values;
}

} // namespace us3d
