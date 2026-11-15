#pragma once

#include <array>
#include <cstddef>
#include <limits>
#include <vector>

namespace Slic3r::PrismFlow {

constexpr size_t head_count = 4;
constexpr unsigned int empty_source = std::numeric_limits<unsigned int>::max();
constexpr unsigned int no_active_head = std::numeric_limits<unsigned int>::max();

struct SchedulerState
{
    std::array<unsigned int, head_count> loaded_source {
        empty_source, empty_source, empty_source, empty_source
    };
    unsigned int active_head { no_active_head };
};

struct SchedulerStep
{
    unsigned int source { empty_source };
    unsigned int head { no_active_head };
};

struct SchedulerPlan
{
    std::vector<SchedulerStep> order;
    size_t cfs_changes { 0 };
    size_t head_changes { 0 };
    size_t next_layer_reload_lower_bound { 0 };
    SchedulerState end_state;
};

struct GlobalSchedulerPlan
{
    std::vector<std::vector<SchedulerStep>> layers;
    size_t cfs_changes { 0 };
    size_t head_changes { 0 };
    SchedulerState end_state;
};

// Plans one layer using exact physical source identity.  Each source must occur
// in one head only and each head may require at most four sources on a layer.
// The objective is lexicographic and intentionally risk-first:
//   1. current CFS changes + next-layer forced reload lower bound;
//   2. current CFS changes;
//   3. head changes;
//   4. deterministic source order.
// Therefore avoiding any number of head changes can never justify one extra
// physical CFS filament change.
bool plan_layer(const SchedulerState &start,
                const std::array<std::vector<unsigned int>, head_count> &required_by_head,
                const std::array<std::vector<unsigned int>, head_count> &next_required_by_head,
                SchedulerPlan &out,
                const std::vector<unsigned int> *allowed_final_sources = nullptr);

// Plans the complete remaining print as one state graph.  The cost is strictly
// lexicographic: an additional CFS reload is never accepted to save any number
// of physical head changes.  allowed_final_sources, when present for a layer,
// constrains the last source so the Type 3 tower wall is emitted with the
// globally selected structural material.
bool plan_layers_global(
    const SchedulerState &start,
    const std::vector<std::array<std::vector<unsigned int>, head_count>> &required_by_layer,
    const std::vector<std::vector<unsigned int>> &allowed_final_sources,
    GlobalSchedulerPlan &out);

} // namespace Slic3r::PrismFlow
