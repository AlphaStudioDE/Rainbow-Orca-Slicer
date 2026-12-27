#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <limits>
#include <numeric>
#include <tuple>

#include "libslic3r/GCode/PrismFlowScheduler.hpp"

using namespace Slic3r::PrismFlow;

namespace {

struct BruteCost
{
    unsigned projected = std::numeric_limits<unsigned>::max();
    unsigned cfs = std::numeric_limits<unsigned>::max();
    unsigned heads = std::numeric_limits<unsigned>::max();
    unsigned next = std::numeric_limits<unsigned>::max();
};

static BruteCost brute_force_best(
    const SchedulerState &start,
    const std::array<std::vector<unsigned int>, head_count> &required,
    const std::array<std::vector<unsigned int>, head_count> &next_required)
{
    std::vector<SchedulerStep> steps;
    for (unsigned head = 0; head < head_count; ++head)
        for (unsigned source : required[head])
            steps.push_back({source, head});

    std::vector<unsigned> permutation(steps.size());
    std::iota(permutation.begin(), permutation.end(), 0u);
    BruteCost best;
    do {
        auto loaded = start.loaded_source;
        unsigned active = start.active_head;
        BruteCost cost {0, 0, 0, 0};
        for (unsigned index : permutation) {
            const SchedulerStep &step = steps[index];
            if (active < head_count && active != step.head)
                ++cost.heads;
            active = step.head;
            if (loaded[step.head] != step.source)
                ++cost.cfs;
            loaded[step.head] = step.source;
        }
        for (unsigned head = 0; head < head_count; ++head) {
            if (!next_required[head].empty() &&
                std::find(next_required[head].begin(), next_required[head].end(), loaded[head]) == next_required[head].end())
                ++cost.next;
        }
        cost.projected = cost.cfs + cost.next;
        if (std::tie(cost.projected, cost.cfs, cost.heads, cost.next) <
            std::tie(best.projected, best.cfs, best.heads, best.next))
            best = cost;
    } while (std::next_permutation(permutation.begin(), permutation.end()));
    return best;
}

} // namespace

TEST_CASE("PrismFlow scheduler preserves already loaded exact sources", "[PrismFlowScheduler]")
{
    SchedulerState state;
    state.loaded_source = {0, 4, 8, 12};
    state.active_head = 2;
    const std::array<std::vector<unsigned int>, head_count> required {{{0}, {4}, {8}, {12}}};

    SchedulerPlan plan;
    REQUIRE(plan_layer(state, required, required, plan));
    REQUIRE(plan.cfs_changes == 0);
    REQUIRE(plan.head_changes == 3);
    REQUIRE(plan.order.front().head == 2);
    REQUIRE(plan.order.front().source == 8);
}

TEST_CASE("PrismFlow scheduler leaves the next required source loaded", "[PrismFlowScheduler]")
{
    SchedulerState state;
    state.loaded_source[3] = 12;
    state.active_head = 3;
    std::array<std::vector<unsigned int>, head_count> required;
    std::array<std::vector<unsigned int>, head_count> next;
    required[3] = {12, 14};
    next[3] = {14};

    SchedulerPlan plan;
    REQUIRE(plan_layer(state, required, next, plan));
    REQUIRE(plan.cfs_changes == 1);
    REQUIRE(plan.order[0].source == 12);
    REQUIRE(plan.order[1].source == 14);
    REQUIRE(plan.end_state.loaded_source[3] == 14);
    REQUIRE(plan.next_layer_reload_lower_bound == 0);
}

TEST_CASE("PrismFlow scheduler rejects invalid physical mappings", "[PrismFlowScheduler]")
{
    SchedulerState state;
    std::array<std::vector<unsigned int>, head_count> required;
    std::array<std::vector<unsigned int>, head_count> next;
    required[0] = {3};
    required[2] = {3};

    SchedulerPlan plan;
    REQUIRE_FALSE(plan_layer(state, required, next, plan));

    required = {};
    required[1] = {0, 1, 2, 3, 4};
    REQUIRE_FALSE(plan_layer(state, required, next, plan));
}

TEST_CASE("PrismFlow scheduler preserves a constrained wipe-tower wall source", "[PrismFlowScheduler]")
{
    SchedulerState state;
    state.loaded_source = {0, 4, 8, 12};
    state.active_head = 0;
    std::array<std::vector<unsigned int>, head_count> required;
    std::array<std::vector<unsigned int>, head_count> next;
    required[0] = {0, 1};
    required[1] = {4};
    next[0] = {0};
    const std::vector<unsigned int> wall_sources {0};

    SchedulerPlan plan;
    REQUIRE(plan_layer(state, required, next, plan, &wall_sources));
    REQUIRE(plan.order.back().source == 0);
    REQUIRE(plan.end_state.loaded_source[0] == 0);
}

TEST_CASE("PrismFlow scheduler matches exhaustive CFS-first search", "[PrismFlowScheduler]")
{
    for (unsigned scenario = 0; scenario < 96; ++scenario) {
        SchedulerState state;
        state.active_head = scenario % head_count;
        std::array<std::vector<unsigned int>, head_count> required;
        std::array<std::vector<unsigned int>, head_count> next;
        std::array<unsigned, head_count> per_head {};
        const unsigned count = 1u + scenario % 6u;

        for (unsigned i = 0; i < count; ++i) {
            const unsigned source = (scenario * 5u + i * 7u) % 16u;
            unsigned head = (scenario + i * 3u) % head_count;
            while (per_head[head] >= 4u)
                head = (head + 1u) % head_count;
            ++per_head[head];
            required[head].push_back(source);
            if (((scenario >> (i % 5u)) & 1u) != 0u)
                next[head].push_back(source);
        }
        for (unsigned head = 0; head < head_count; ++head) {
            if (!required[head].empty() && ((scenario + head) & 1u) != 0u)
                state.loaded_source[head] = required[head].front();
        }

        SchedulerPlan plan;
        REQUIRE(plan_layer(state, required, next, plan));
        const BruteCost best = brute_force_best(state, required, next);
        CHECK(plan.cfs_changes == best.cfs);
        CHECK(plan.head_changes == best.heads);
        CHECK(plan.next_layer_reload_lower_bound == best.next);
        CHECK(unsigned(plan.cfs_changes) + plan.next_layer_reload_lower_bound == best.projected);
    }
}

TEST_CASE("PrismFlow global planner optimizes head position across layer boundaries", "[PrismFlowScheduler]")
{
    SchedulerState state;
    state.loaded_source = {0, 4, 8, 12};
    state.active_head = 0;

    std::vector<std::array<std::vector<unsigned int>, head_count>> layers(2);
    layers[0][0] = {0};
    layers[0][1] = {4};
    layers[0][2] = {8};
    layers[1][1] = {4};

    GlobalSchedulerPlan plan;
    REQUIRE(plan_layers_global(state, layers, {}, plan));
    REQUIRE(plan.layers.size() == 2);
    CHECK(plan.cfs_changes == 0);
    CHECK(plan.head_changes == 2);
    CHECK(plan.layers[0].back().head == 1);
    CHECK(plan.layers[1].front().head == 1);
}

TEST_CASE("PrismFlow global planner keeps every constrained Type 3 wall terminal valid", "[PrismFlowScheduler]")
{
    SchedulerState state;
    state.loaded_source = {0, 4, 8, 12};
    state.active_head = 3;

    std::vector<std::array<std::vector<unsigned int>, head_count>> layers(3);
    layers[0][0] = {0, 1};
    layers[0][1] = {4};
    layers[1][0] = {0};
    layers[1][2] = {8, 9};
    layers[2][0] = {1};
    layers[2][3] = {12};

    const std::vector<std::vector<unsigned int>> wall_sources {{0}, {0}, {1}};
    GlobalSchedulerPlan plan;
    REQUIRE(plan_layers_global(state, layers, wall_sources, plan));
    REQUIRE(plan.layers.size() == layers.size());
    for (size_t layer = 0; layer < wall_sources.size(); ++layer) {
        REQUIRE_FALSE(plan.layers[layer].empty());
        CHECK(std::find(wall_sources[layer].begin(), wall_sources[layer].end(),
                        plan.layers[layer].back().source) != wall_sources[layer].end());
    }
}

TEST_CASE("PrismFlow global planner rejects an impossible wall terminal", "[PrismFlowScheduler]")
{
    SchedulerState state;
    std::vector<std::array<std::vector<unsigned int>, head_count>> layers(1);
    layers[0][0] = {0};
    layers[0][1] = {4};

    GlobalSchedulerPlan plan;
    CHECK_FALSE(plan_layers_global(state, layers, {{8}}, plan));
}

TEST_CASE("PrismFlow plans all sixteen slots across dense layers", "[PrismFlowScheduler]")
{
    std::vector<std::array<std::vector<unsigned int>, head_count>> layers(30);
    for (auto &layer : layers)
        for (unsigned source = 0; source < 16; ++source)
            layer[source / 4].push_back(source);
    GlobalSchedulerPlan plan;
    REQUIRE(plan_layers_global({}, layers, {}, plan));
    REQUIRE(plan.layers.size() == layers.size());
    CHECK(plan.cfs_changes == 16 + 12 * (layers.size() - 1));
    CHECK(plan.head_changes == 3 * layers.size());
    SchedulerState state;
    size_t reloads = 0, switches = 0;
    for (const auto &order : plan.layers) {
        REQUIRE(order.size() == 16);
        unsigned seen = 0;
        for (const SchedulerStep &s : order) {
            REQUIRE(s.source < 16);
            REQUIRE(s.head == s.source / 4);
            seen |= 1u << s.source;
            reloads += state.loaded_source[s.head] != s.source;
            switches += state.active_head != no_active_head && state.active_head != s.head;
            state.loaded_source[s.head] = s.source;
            state.active_head = s.head;
        }
        CHECK(seen == 0xffffu);
    }
    CHECK(reloads == plan.cfs_changes);
    CHECK(switches == plan.head_changes);
    CHECK(state.loaded_source == plan.end_state.loaded_source);
    CHECK(state.active_head == plan.end_state.active_head);
}

TEST_CASE("PrismFlow validates empty layers and duplicate slots", "[PrismFlowScheduler]")
{
    std::vector<std::array<std::vector<unsigned int>, head_count>> layers(1);
    GlobalSchedulerPlan plan;
    REQUIRE(plan_layers_global({}, layers, {}, plan));
    REQUIRE(plan.layers.size() == 1);
    CHECK(plan.layers.front().empty());
    CHECK_FALSE(plan_layers_global({}, layers, {{0}}, plan));
    layers.front()[0] = {0, 1};
    layers.front()[1] = {1};
    CHECK_FALSE(plan_layers_global({}, layers, {}, plan));
}
