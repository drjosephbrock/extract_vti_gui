#include "core/fill.h"

#include <stdexcept>

namespace {

// Calls f(neighbour) for each of the up to 26 neighbours of voxel v.
template <class F>
void forNeighbours(const std::array<int64_t, 3>& n, int64_t v, F f)
{
    const int64_t i = v % n[0], j = (v / n[0]) % n[1], k = v / (n[0] * n[1]);
    for (int64_t dk = -1; dk <= 1; ++dk) {
        const int64_t kk = k + dk;
        if (kk < 0 || kk >= n[2])
            continue;
        for (int64_t dj = -1; dj <= 1; ++dj) {
            const int64_t jj = j + dj;
            if (jj < 0 || jj >= n[1])
                continue;
            for (int64_t di = -1; di <= 1; ++di) {
                const int64_t ii = i + di;
                if (ii < 0 || ii >= n[0] || (di == 0 && dj == 0 && dk == 0))
                    continue;
                f(ii + n[0] * (jj + n[1] * kk));
            }
        }
    }
}

} // namespace

FillPlan planFill(const std::array<int64_t, 3>& dims, std::span<int8_t> state)
{
    FillPlan plan;
    plan.dims = dims;
    const int64_t total = dims[0] * dims[1] * dims[2];
    if (static_cast<int64_t>(state.size()) != total)
        throw std::invalid_argument("planFill: one state per voxel");
    plan.pass.assign(static_cast<size_t>(total), -1);

    std::vector<int64_t> front;
    for (int64_t v = 0; v < total; ++v)
        if (state[static_cast<size_t>(v)] == kBinned) {
            plan.pass[static_cast<size_t>(v)] = 0;
            front.push_back(v);
        }
    // Breadth-first from the binned voxels through candidates: a voxel's pass is its distance.
    std::vector<int64_t> next;
    for (int32_t p = 1; !front.empty(); ++p) {
        next.clear();
        for (const int64_t v : front)
            forNeighbours(dims, v, [&](int64_t nb) {
                if (state[static_cast<size_t>(nb)] == kFilled && plan.pass[static_cast<size_t>(nb)] < 0) {
                    plan.pass[static_cast<size_t>(nb)] = p;
                    next.push_back(nb);
                }
            });
        if (!next.empty())
            plan.passes = p;
        plan.order.insert(plan.order.end(), next.begin(), next.end());
        front.swap(next);
    }
    for (int64_t v = 0; v < total; ++v)
        if (state[static_cast<size_t>(v)] == kFilled && plan.pass[static_cast<size_t>(v)] < 0)
            state[static_cast<size_t>(v)] = kNoValue;
    return plan;
}

void applyFill(const FillPlan& plan, std::span<double> values)
{
    if (values.size() != plan.pass.size())
        throw std::invalid_argument("applyFill: one value per voxel");
    // Voxels come in pass order, so every neighbour from an earlier pass already has its value.
    for (const int64_t v : plan.order) {
        const int32_t p = plan.pass[static_cast<size_t>(v)];
        double sum = 0.0;
        int count = 0;
        forNeighbours(plan.dims, v, [&](int64_t nb) {
            const int32_t q = plan.pass[static_cast<size_t>(nb)];
            if (q >= 0 && q < p) {
                sum += values[static_cast<size_t>(nb)];
                ++count;
            }
        });
        values[static_cast<size_t>(v)] = sum / count; // count >= 1: v was reached from pass p - 1
    }
}
