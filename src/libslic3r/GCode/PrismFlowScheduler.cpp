#include "PrismFlowScheduler.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <tuple>

namespace Slic3r::PrismFlow {
namespace {

struct HeadRoute
{
    std::vector<unsigned int> sequence;
    size_t cfs_changes { 0 };
    size_t next_reload { 0 };
    unsigned int final_source { empty_source };
};

using HeadRoutes = std::vector<HeadRoute>;

bool contains(const std::vector<unsigned int> &values, unsigned int value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

auto route_key(const HeadRoute &route)
{
    return std::tuple<size_t, size_t, size_t, const std::vector<unsigned int> &> {
        route.cfs_changes + route.next_reload,
        route.cfs_changes,
        route.next_reload,
        route.sequence
    };
}

bool route_better(const HeadRoute &candidate, const HeadRoute &current)
{
    return route_key(candidate) < route_key(current);
}

bool build_head_routes(const std::vector<unsigned int> &required,
                       const std::vector<unsigned int> &next_required,
                       unsigned int initially_loaded,
                       HeadRoutes &routes)
{
    routes.clear();
    if (required.size() > 4)
        return false;
    if (required.empty())
        return true;

    std::vector<unsigned int> sequence = required;
    std::sort(sequence.begin(), sequence.end());
    if (std::adjacent_find(sequence.begin(), sequence.end()) != sequence.end())
        return false;

    do {
        HeadRoute candidate;
        candidate.sequence = sequence;
        candidate.final_source = sequence.back();
        unsigned int loaded = initially_loaded;
        for (unsigned int source : sequence) {
            if (loaded != source)
                ++candidate.cfs_changes;
            loaded = source;
        }
        if (!next_required.empty() && !contains(next_required, candidate.final_source))
            candidate.next_reload = 1;

        auto same_final = std::find_if(routes.begin(), routes.end(), [&](const HeadRoute &route) {
            return route.final_source == candidate.final_source;
        });
        if (same_final == routes.end())
            routes.emplace_back(std::move(candidate));
        else if (route_better(candidate, *same_final))
            *same_final = std::move(candidate);
    } while (std::next_permutation(sequence.begin(), sequence.end()));

    return !routes.empty();
}

auto plan_key(const SchedulerPlan &plan)
{
    std::vector<unsigned int> deterministic_order;
    deterministic_order.reserve(plan.order.size() * 2);
    for (const SchedulerStep &step : plan.order) {
        deterministic_order.emplace_back(step.head);
        deterministic_order.emplace_back(step.source);
    }
    return std::tuple<size_t, size_t, size_t, size_t, std::vector<unsigned int>> {
        plan.cfs_changes + plan.next_layer_reload_lower_bound,
        plan.cfs_changes,
        plan.head_changes,
        plan.next_layer_reload_lower_bound,
        std::move(deterministic_order)
    };
}

bool plan_better(const SchedulerPlan &candidate, const SchedulerPlan &current)
{
    return plan_key(candidate) < plan_key(current);
}

struct SchedulerStateKey
{
    std::array<unsigned int, head_count> loaded_source;
    unsigned int active_head {no_active_head};

    auto as_tuple() const
    {
        return std::tie(loaded_source, active_head);
    }

    bool operator<(const SchedulerStateKey &rhs) const { return as_tuple() < rhs.as_tuple(); }
};

SchedulerStateKey state_key(const SchedulerState &state)
{
    return {state.loaded_source, state.active_head};
}

bool deterministic_order_less(const std::vector<SchedulerStep> &lhs,
                              const std::vector<SchedulerStep> &rhs)
{
    return std::lexicographical_compare(lhs.begin(), lhs.end(), rhs.begin(), rhs.end(),
        [](const SchedulerStep &a, const SchedulerStep &b) {
            return std::tie(a.head, a.source) < std::tie(b.head, b.source);
        });
}

void collect_layer_candidate(
    const SchedulerState &start,
    const std::array<HeadRoutes, head_count> &routes_by_head,
    const std::array<size_t, head_count> &route_choice,
    const std::vector<unsigned int> &head_order,
    const std::vector<unsigned int> *allowed_final_sources,
    std::map<SchedulerStateKey, SchedulerPlan> &candidates)
{
    SchedulerPlan candidate;
    candidate.end_state = start;
    unsigned int active = start.active_head;

    for (unsigned int head : head_order) {
        const HeadRoute &route = routes_by_head[head][route_choice[head]];
        if (active < head_count && active != head)
            ++candidate.head_changes;
        active = head;
        candidate.cfs_changes += route.cfs_changes;
        for (unsigned int source : route.sequence)
            candidate.order.push_back({source, head});
        candidate.end_state.loaded_source[head] = route.final_source;
    }
    candidate.end_state.active_head = active;

    if (allowed_final_sources && !allowed_final_sources->empty() &&
        (candidate.order.empty() || !contains(*allowed_final_sources, candidate.order.back().source)))
        return;

    const SchedulerStateKey key = state_key(candidate.end_state);
    auto found = candidates.find(key);
    if (found == candidates.end() ||
        std::tie(candidate.cfs_changes, candidate.head_changes) <
            std::tie(found->second.cfs_changes, found->second.head_changes) ||
        (std::tie(candidate.cfs_changes, candidate.head_changes) ==
             std::tie(found->second.cfs_changes, found->second.head_changes) &&
         deterministic_order_less(candidate.order, found->second.order)))
        candidates[key] = std::move(candidate);
}

void collect_head_orders(
    const SchedulerState &start,
    const std::array<HeadRoutes, head_count> &routes_by_head,
    const std::array<size_t, head_count> &route_choice,
    std::vector<unsigned int> heads,
    const std::vector<unsigned int> *allowed_final_sources,
    std::map<SchedulerStateKey, SchedulerPlan> &candidates)
{
    std::sort(heads.begin(), heads.end());
    do {
        collect_layer_candidate(start, routes_by_head, route_choice, heads,
                                allowed_final_sources, candidates);
    } while (std::next_permutation(heads.begin(), heads.end()));
}

void collect_route_choices(
    const SchedulerState &start,
    const std::array<HeadRoutes, head_count> &routes_by_head,
    const std::vector<unsigned int> &heads,
    size_t depth,
    std::array<size_t, head_count> &route_choice,
    const std::vector<unsigned int> *allowed_final_sources,
    std::map<SchedulerStateKey, SchedulerPlan> &candidates)
{
    if (depth == heads.size()) {
        collect_head_orders(start, routes_by_head, route_choice, heads,
                            allowed_final_sources, candidates);
        return;
    }

    const unsigned int head = heads[depth];
    for (size_t route = 0; route < routes_by_head[head].size(); ++route) {
        route_choice[head] = route;
        collect_route_choices(start, routes_by_head, heads, depth + 1,
                              route_choice, allowed_final_sources, candidates);
    }
}

bool enumerate_layer_plans(
    const SchedulerState &start,
    const std::array<std::vector<unsigned int>, head_count> &required_by_head,
    const std::vector<unsigned int> *allowed_final_sources,
    std::map<SchedulerStateKey, SchedulerPlan> &candidates)
{
    candidates.clear();
    if (start.active_head != no_active_head && start.active_head >= head_count)
        return false;

    std::set<unsigned int> assigned;
    std::array<HeadRoutes, head_count> routes_by_head;
    std::vector<unsigned int> nonempty_heads;
    const std::vector<unsigned int> no_lookahead;
    for (unsigned int head = 0; head < head_count; ++head) {
        for (unsigned int source : required_by_head[head]) {
            if (!assigned.insert(source).second)
                return false;
        }
        if (!build_head_routes(required_by_head[head], no_lookahead,
                               start.loaded_source[head], routes_by_head[head]))
            return false;
        if (!required_by_head[head].empty())
            nonempty_heads.emplace_back(head);
    }

    if (nonempty_heads.empty()) {
        SchedulerPlan identity;
        identity.end_state = start;
        candidates.emplace(state_key(start), std::move(identity));
        return true;
    }

    std::array<size_t, head_count> route_choice {};
    collect_route_choices(start, routes_by_head, nonempty_heads, 0,
                          route_choice, allowed_final_sources, candidates);
    return !candidates.empty();
}

void emit_candidate(const SchedulerState &start,
                    const std::array<HeadRoutes, head_count> &routes_by_head,
                    const std::array<size_t, head_count> &route_choice,
                    const std::vector<unsigned int> &head_order,
                    const std::vector<unsigned int> *allowed_final_sources,
                    std::optional<SchedulerPlan> &best)
{
    SchedulerPlan candidate;
    candidate.end_state = start;
    unsigned int active = start.active_head;

    for (unsigned int head : head_order) {
        const HeadRoute &route = routes_by_head[head][route_choice[head]];
        if (active < head_count && active != head)
            ++candidate.head_changes;
        active = head;
        candidate.cfs_changes += route.cfs_changes;
        candidate.next_layer_reload_lower_bound += route.next_reload;
        for (unsigned int source : route.sequence)
            candidate.order.push_back({source, head});
        candidate.end_state.loaded_source[head] = route.final_source;
    }
    candidate.end_state.active_head = active;

    if (allowed_final_sources && !allowed_final_sources->empty() &&
        (candidate.order.empty() || !contains(*allowed_final_sources, candidate.order.back().source)))
        return;

    if (!best || plan_better(candidate, *best))
        best = std::move(candidate);
}

void enumerate_head_orders(const SchedulerState &start,
                           const std::array<HeadRoutes, head_count> &routes_by_head,
                           const std::array<size_t, head_count> &route_choice,
                           std::vector<unsigned int> heads,
                           const std::vector<unsigned int> *allowed_final_sources,
                           std::optional<SchedulerPlan> &best)
{
    std::sort(heads.begin(), heads.end());
    do {
        emit_candidate(start, routes_by_head, route_choice, heads,
                       allowed_final_sources, best);
    } while (std::next_permutation(heads.begin(), heads.end()));
}

void enumerate_route_choices(const SchedulerState &start,
                             const std::array<HeadRoutes, head_count> &routes_by_head,
                             const std::vector<unsigned int> &heads,
                             size_t depth,
                             std::array<size_t, head_count> &route_choice,
                             const std::vector<unsigned int> *allowed_final_sources,
                             std::optional<SchedulerPlan> &best)
{
    if (depth == heads.size()) {
        enumerate_head_orders(start, routes_by_head, route_choice, heads,
                              allowed_final_sources, best);
        return;
    }

    const unsigned int head = heads[depth];
    for (size_t route = 0; route < routes_by_head[head].size(); ++route) {
        route_choice[head] = route;
        enumerate_route_choices(start, routes_by_head, heads, depth + 1,
                                route_choice, allowed_final_sources, best);
    }
}

} // namespace

bool plan_layer(const SchedulerState &start,
                const std::array<std::vector<unsigned int>, head_count> &required_by_head,
                const std::array<std::vector<unsigned int>, head_count> &next_required_by_head,
                SchedulerPlan &out,
                const std::vector<unsigned int> *allowed_final_sources)
{
    if (start.active_head != no_active_head && start.active_head >= head_count)
        return false;

    std::set<unsigned int> assigned;
    std::array<HeadRoutes, head_count> routes_by_head;
    std::vector<unsigned int> nonempty_heads;
    for (unsigned int head = 0; head < head_count; ++head) {
        for (unsigned int source : required_by_head[head]) {
            if (!assigned.insert(source).second)
                return false;
        }
        if (!build_head_routes(required_by_head[head], next_required_by_head[head],
                               start.loaded_source[head], routes_by_head[head]))
            return false;
        if (!required_by_head[head].empty())
            nonempty_heads.emplace_back(head);
    }

    if (nonempty_heads.empty()) {
        out = SchedulerPlan {};
        out.end_state = start;
        return true;
    }

    std::array<size_t, head_count> route_choice {};
    std::optional<SchedulerPlan> best;
    enumerate_route_choices(start, routes_by_head, nonempty_heads, 0,
                            route_choice, allowed_final_sources, best);
    if (!best)
        return false;
    out = std::move(*best);
    return true;
}

bool plan_layers_global(
    const SchedulerState &start,
    const std::vector<std::array<std::vector<unsigned int>, head_count>> &required_by_layer,
    const std::vector<std::vector<unsigned int>> &allowed_final_sources,
    GlobalSchedulerPlan &out)
{
    struct Record
    {
        size_t cfs_changes {0};
        size_t head_changes {0};
        SchedulerStateKey previous;
        std::vector<SchedulerStep> order;
        bool has_previous {false};
    };

    out = GlobalSchedulerPlan {};
    if (start.active_head != no_active_head && start.active_head >= head_count)
        return false;
    if (!allowed_final_sources.empty() && allowed_final_sources.size() != required_by_layer.size())
        return false;
    if (required_by_layer.empty()) {
        out.end_state = start;
        return true;
    }

    std::vector<std::map<SchedulerStateKey, Record>> history(required_by_layer.size() + 1);
    history.front().emplace(state_key(start), Record {});

    for (size_t layer = 0; layer < required_by_layer.size(); ++layer) {
        auto &next_states = history[layer + 1];
        const std::vector<unsigned int> *allowed =
            allowed_final_sources.empty() || allowed_final_sources[layer].empty() ?
                nullptr : &allowed_final_sources[layer];

        for (const auto &[previous_key, previous_record] : history[layer]) {
            SchedulerState previous_state;
            previous_state.loaded_source = previous_key.loaded_source;
            previous_state.active_head = previous_key.active_head;

            std::map<SchedulerStateKey, SchedulerPlan> layer_plans;
            if (!enumerate_layer_plans(previous_state, required_by_layer[layer],
                                       allowed, layer_plans))
                continue;

            for (auto &[end_key, layer_plan] : layer_plans) {
                Record candidate;
                candidate.cfs_changes = previous_record.cfs_changes + layer_plan.cfs_changes;
                candidate.head_changes = previous_record.head_changes + layer_plan.head_changes;
                candidate.previous = previous_key;
                candidate.order = std::move(layer_plan.order);
                candidate.has_previous = true;

                auto found = next_states.find(end_key);
                const bool better_cost = found == next_states.end() ||
                    std::tie(candidate.cfs_changes, candidate.head_changes) <
                        std::tie(found->second.cfs_changes, found->second.head_changes);
                const bool deterministic_tie = found != next_states.end() &&
                    std::tie(candidate.cfs_changes, candidate.head_changes) ==
                        std::tie(found->second.cfs_changes, found->second.head_changes) &&
                    (candidate.previous < found->second.previous ||
                     (!(found->second.previous < candidate.previous) &&
                      deterministic_order_less(candidate.order, found->second.order)));
                if (better_cost || deterministic_tie)
                    next_states[end_key] = std::move(candidate);
            }
        }
        if (next_states.empty())
            return false;
    }

    auto best = history.back().begin();
    for (auto it = std::next(history.back().begin()); it != history.back().end(); ++it) {
        if (std::tie(it->second.cfs_changes, it->second.head_changes, it->first) <
            std::tie(best->second.cfs_changes, best->second.head_changes, best->first))
            best = it;
    }

    out.layers.resize(required_by_layer.size());
    out.cfs_changes = best->second.cfs_changes;
    out.head_changes = best->second.head_changes;
    out.end_state.loaded_source = best->first.loaded_source;
    out.end_state.active_head = best->first.active_head;

    SchedulerStateKey cursor = best->first;
    for (size_t layer = required_by_layer.size(); layer > 0; --layer) {
        const Record &record = history[layer].at(cursor);
        out.layers[layer - 1] = record.order;
        cursor = record.previous;
    }
    return true;
}

} // namespace Slic3r::PrismFlow
