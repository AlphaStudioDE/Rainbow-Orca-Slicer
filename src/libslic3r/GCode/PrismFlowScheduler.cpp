#include "PrismFlowScheduler.hpp"

#include <algorithm>
#include <array>
#include <iterator>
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

// With a fixed final source, a head can reuse its currently loaded spool
// first unless that spool must also come last in a multi-source group.
// The same rule applies to the order in which the heads are visited.
bool can_start_with(const std::vector<unsigned int> &group, unsigned int first, unsigned int last)
{
    return (first != last || group.size() == 1) && contains(group, first);
}

std::vector<unsigned int> ordered_group(std::vector<unsigned int> group, unsigned int first, unsigned int last)
{
    std::sort(group.begin(), group.end());
    // Each group contains distinct elements and last is one of them.
    const auto terminal = std::find(group.begin(), group.end(), last);
    std::rotate(terminal, std::next(terminal), group.end());
    if (can_start_with(group, first, last)) {
        const auto initial = std::find(group.begin(), group.end(), first);
        std::rotate(group.begin(), initial, std::next(initial));
    }
    return group;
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
    };
    using States = std::map<SchedulerStateKey, Record>;
    auto retain_best = [](States &states, const SchedulerStateKey &key, const Record &candidate) {
        auto [it, inserted] = states.emplace(key, candidate);
        const auto &old = it->second;
        if (!inserted && std::tie(candidate.cfs_changes, candidate.head_changes, candidate.previous) <
                         std::tie(old.cfs_changes, old.head_changes, old.previous))
            it->second = candidate;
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

    std::vector<States> history(required_by_layer.size() + 1);
    history.front().emplace(state_key(start), Record {});

    for (size_t layer = 0; layer < required_by_layer.size(); ++layer) {
        const auto &required = required_by_layer[layer];
        std::set<unsigned int> assigned;
        std::vector<unsigned int> heads;
        for (unsigned int h = 0; h < head_count; ++h) {
            if (required[h].size() > 4) return false;
            for (unsigned int source : required[h])
                if (!assigned.insert(source).second) return false;
            if (!required[h].empty()) heads.push_back(h);
        }

        // A head is visited once per layer. Its feeder cost depends only on
        // its own initial and final spools. After updating each head we can
        // merge equal partial states immediately: every remaining transition
        // sees identical inputs, including the previous active head.
        States partial;
        for (const auto &[key, record] : history[layer])
            partial.emplace(key, Record{record.cfs_changes, record.head_changes, key});
        for (unsigned int h : heads) {
            States next;
            for (const auto &[key, record] : partial) {
                for (unsigned int last : required[h]) {
                    SchedulerStateKey end = key;
                    end.loaded_source[h] = last;
                    Record candidate = record;
                    candidate.cfs_changes += required[h].size() -
                        size_t(can_start_with(required[h], key.loaded_source[h], last));
                    retain_best(next, end, candidate);
                }
            }
            partial.swap(next);
        }

        auto &next_states = history[layer + 1];
        if (heads.empty()) {
            if (!allowed_final_sources.empty() && !allowed_final_sources[layer].empty())
                return false;
            next_states.swap(partial);
            continue;
        }
        // The tower constrains only the last source of the last head.
        for (const auto &[key, record] : partial) {
            for (unsigned int last : heads) {
                if (!allowed_final_sources.empty() && !allowed_final_sources[layer].empty() &&
                    !contains(allowed_final_sources[layer], key.loaded_source[last]))
                    continue;
                SchedulerStateKey end = key;
                end.active_head = last;
                Record candidate = record;
                candidate.head_changes += heads.size() - 1;
                if (key.active_head != no_active_head && !can_start_with(heads, key.active_head, last))
                    ++candidate.head_changes;
                retain_best(next_states, end, candidate);
            }
        }
        if (next_states.empty()) return false;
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
        // Materialize only the winning path. The sorted middle of each
        // group preserves the former lexicographic tie-break.
        const auto &required = required_by_layer[layer - 1];
        std::vector<unsigned int> heads;
        for (unsigned int h = 0; h < head_count; ++h)
            if (!required[h].empty()) heads.push_back(h);
        if (!heads.empty()) {
            for (unsigned int h : ordered_group(heads, record.previous.active_head, cursor.active_head)) {
                for (unsigned int source : ordered_group(required[h], record.previous.loaded_source[h], cursor.loaded_source[h]))
                    out.layers[layer - 1].push_back({source, h});
            }
        }
        cursor = record.previous;
    }
    return true;
}

} // namespace Slic3r::PrismFlow
