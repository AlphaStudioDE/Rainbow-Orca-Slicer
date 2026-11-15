#include "VWSNetworkOptimizer.hpp"

#include <algorithm>
#include <cmath>

namespace Slic3r::VWSSupport {

VWSNetwork optimize_network_for_printability(const VWSNetwork &network, const VWSConfig &config)
{
    VWSNetwork out = network;
    if (out.nodes.empty())
        return out;

    const double max_web_link = 4.0 + 3.0 * std::clamp(config.web_density, 0.0, 1.0);
    const double web_radius = std::max(0.46, 0.38 + 0.16 * std::clamp(config.web_density, 0.0, 1.0));
    const double brace_radius = std::max(0.50, web_radius * 1.12);
    double max_node_z = 0.0;
    double max_web_z = 0.0;
    for (const VWSNode &node : out.nodes) {
        max_node_z = std::max(max_node_z, node.position.z());
        if (node.role == VWSNodeRole::Web)
            max_web_z = std::max(max_web_z, node.position.z());
    }
    const double top_parent_threshold_z = std::max(2.2, max_web_z - 1.45);

    std::vector<size_t> web_nodes;
    std::vector<size_t> root_hubs;
    for (size_t node_id = 0; node_id < out.nodes.size(); ++ node_id) {
        if (out.nodes[node_id].role == VWSNodeRole::Web)
            web_nodes.push_back(node_id);
        else if (out.nodes[node_id].role == VWSNodeRole::MainVein &&
                 out.nodes[node_id].position.z() >= top_parent_threshold_z &&
                 out.nodes[node_id].radius_mm <= 1.05)
            root_hubs.push_back(node_id);
    }

    auto has_edge = [&out](size_t a, size_t b) {
        return std::any_of(out.edges.begin(), out.edges.end(), [a, b](const VWSEdge &edge) {
            return (edge.from == a && edge.to == b) || (edge.from == b && edge.to == a);
        });
    };

    for (size_t web_id : web_nodes) {
        std::vector<std::pair<double, size_t>> neighbors;
        const Vec3d &p = out.nodes[web_id].position;
        for (size_t other_id : web_nodes) {
            if (other_id == web_id)
                continue;
            const Vec3d &q = out.nodes[other_id].position;
            if (std::abs(p.z() - q.z()) > 1.2)
                continue;
            const double xy = (q.head<2>() - p.head<2>()).norm();
            if (xy >= 3.0 && xy <= max_web_link)
                neighbors.emplace_back(xy, other_id);
        }
        std::sort(neighbors.begin(), neighbors.end());

        size_t added = 0;
        for (const auto &[xy, other_id] : neighbors) {
            if (added >= 2)
                break;
            if (has_edge(web_id, other_id))
                continue;
            out.add_edge(web_id, other_id, VWSEdgeRole::WebLink, web_radius, 0.30);
            ++ added;
        }
    }

    for (size_t hub_id : root_hubs) {
        std::vector<std::pair<double, size_t>> targets;
        const Vec3d &hub = out.nodes[hub_id].position;
        for (size_t web_id : web_nodes) {
            const Vec3d &web = out.nodes[web_id].position;
            const double dz = web.z() - hub.z();
            if (dz < 0.20 || dz > 1.65)
                continue;
            const double xy = (web.head<2>() - hub.head<2>()).norm();
            if (xy / std::max(0.6, dz) <= 1.85)
                targets.emplace_back(xy + 0.25 * dz, web_id);
        }
        std::sort(targets.begin(), targets.end());

        size_t added = 0;
        for (const auto &[score, web_id] : targets) {
            if (added >= 4)
                break;
            if (has_edge(hub_id, web_id))
                continue;
            out.add_edge(hub_id, web_id, VWSEdgeRole::MainVein, out.nodes[web_id].radius_mm, out.nodes[web_id].risk);
            ++ added;
        }
    }

    std::vector<size_t> brace_nodes;
    const size_t edge_count_before_bracing = out.edges.size();
    brace_nodes.reserve(edge_count_before_bracing);
    for (size_t edge_id = 0; edge_id < edge_count_before_bracing; ++ edge_id) {
        const VWSEdge &edge = out.edges[edge_id];
        if (edge.from >= out.nodes.size() || edge.to >= out.nodes.size())
            continue;
        if (edge.role != VWSEdgeRole::RootTrunk && edge.role != VWSEdgeRole::MainVein)
            continue;

        const Vec3d &a = out.nodes[edge.from].position;
        const Vec3d &b = out.nodes[edge.to].position;
        const double dz = std::abs(b.z() - a.z());
        if (dz < 3.0)
            continue;

        Vec3d p = a + 0.48 * (b - a);
        p.z() = 0.5 * (a.z() + b.z());
        const size_t brace_node = out.add_node(p, VWSNodeRole::SecondaryVein, brace_radius, std::max(out.nodes[edge.from].risk, out.nodes[edge.to].risk));
        brace_nodes.push_back(brace_node);
    }

    for (size_t i = 0; i < brace_nodes.size(); ++ i) {
        std::vector<std::pair<double, size_t>> neighbors;
        const Vec3d &p = out.nodes[brace_nodes[i]].position;
        for (size_t j = 0; j < brace_nodes.size(); ++ j) {
            if (i == j)
                continue;
            const Vec3d &q = out.nodes[brace_nodes[j]].position;
            if (std::abs(p.z() - q.z()) > 1.8)
                continue;
            const double xy = (q.head<2>() - p.head<2>()).norm();
            if (xy >= 3.0 && xy <= 11.0)
                neighbors.emplace_back(xy, brace_nodes[j]);
        }
        std::sort(neighbors.begin(), neighbors.end());

        size_t added = 0;
        for (const auto &[xy, other_id] : neighbors) {
            if (added >= 3)
                break;
            if (has_edge(brace_nodes[i], other_id))
                continue;
            out.add_edge(brace_nodes[i], other_id, VWSEdgeRole::CrossLink, brace_radius, 0.42);
            ++ added;
        }
    }

    return out;
}

} // namespace Slic3r::VWSSupport
