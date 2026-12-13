#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

// Reading a US3D solution datafile (data.h5): variable names, runs, and cell values.
// `/solution/<run>/interior` holds (nc + ng) rows x nsv columns: the real cells, then one ghost
// cell per boundary face (ADR 0010). Only real cells are read here.
namespace us3d {

struct Grid;

class DataFile {
public:
    // Reads the file's variable names and runs. Throws std::runtime_error if it isn't a datafile.
    explicit DataFile(std::filesystem::path file);

    const std::filesystem::path& path() const { return m_path; }
    // /info/solver/svnames, trailing blanks removed; column order of every run's interior.
    const std::vector<std::string>& variables() const { return m_variables; }
    // The groups under /solution, numerically ordered: run_1, run_2, ..., run_10.
    const std::vector<std::string>& runs() const { return m_runs; }

    // Rows of `run`'s interior dataset (nc + ng for a datafile that matches its grid).
    int64_t rows(const std::string& run) const;

    // Throws std::runtime_error, naming both counts, unless `run` has nc + ng rows for `grid`.
    void checkMatches(const std::string& run, const Grid& grid) const;

    // Variable `variable` (column) of `run` for cells [first, first + count), 0-based.
    void readCells(const std::string& run, int variable, int64_t first, int64_t count, double* out) const;

    // Variable `variable` of `run` for the given 0-based cells, which must be sorted ascending
    // (repeats allowed). Reads only the row blocks that contain them.
    std::vector<double> gather(const std::string& run, int variable, std::span<const int64_t> cells) const;

private:
    std::filesystem::path m_path;
    std::vector<std::string> m_variables;
    std::vector<std::string> m_runs;
};

} // namespace us3d
