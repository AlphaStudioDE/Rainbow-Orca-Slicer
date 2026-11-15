#include "VWSNetwork.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace Slic3r::VWSSupport {

size_t VWSNetwork::add_node(const Vec3d &position, VWSNodeRole role, double radius_mm, double risk)
{
    this->nodes.push_back({ position, role, radius_mm, risk });
    return this->nodes.size() - 1;
}

void VWSNetwork::add_edge(size_t from, size_t to, VWSEdgeRole role, double radius_mm, double load)
{
    if (from >= this->nodes.size() || to >= this->nodes.size() || from == to)
        return;
    this->edges.push_back({ from, to, role, radius_mm, load });
}

bool VWSNetwork::empty() const
{
    return this->nodes.empty() || this->edges.empty();
}

VWSNetworkStats VWSNetwork::stats() const
{
    VWSNetworkStats out;
    out.roots = this->roots.size();
    out.contacts = this->contacts.size();
    out.nodes = this->nodes.size();
    out.edges = this->edges.size();

    for (const VWSEdge &edge : this->edges) {
        if (edge.from >= this->nodes.size() || edge.to >= this->nodes.size())
            continue;

        switch (edge.role) {
        case VWSEdgeRole::RootTrunk:
        case VWSEdgeRole::MainVein:
            ++ out.main_veins;
            break;
        case VWSEdgeRole::SecondaryVein:
        case VWSEdgeRole::WebLink:
        case VWSEdgeRole::ContactNeck:
            ++ out.secondary_veins;
            break;
        case VWSEdgeRole::CrossLink:
            ++ out.cross_links;
            break;
        }

        out.total_edge_length_mm += (this->nodes[edge.to].position - this->nodes[edge.from].position).norm();
    }

    return out;
}

std::string VWSNetwork::summary() const
{
    const VWSNetworkStats s = this->stats();
    std::ostringstream out;
    out << "roots=" << s.roots
        << " contacts=" << s.contacts
        << " nodes=" << s.nodes
        << " edges=" << s.edges
        << " main=" << s.main_veins
        << " secondary=" << s.secondary_veins
        << " cross=" << s.cross_links
        << " length_mm=" << s.total_edge_length_mm;
    return out.str();
}

VWSNetwork make_placeholder_network(const VWSConfig &config)
{
    VWSNetwork network;

    const double root_pad = 2.0 + 1.6 * config.root_strength;
    const double main_radius = 0.45 + 0.45 * config.root_strength;
    const double secondary_radius = 0.28 + 0.32 * config.web_density;
    const double contact_radius = std::max(0.18, config.contact_size_mm * 0.5);

    network.roots.push_back({ Vec3d(-12.0, -8.0, 0.0), root_pad, config.root_strength, false });
    network.roots.push_back({ Vec3d( 12.0, -8.0, 0.0), root_pad, config.root_strength, false });
    network.contacts.push_back({ Vec3d(-10.0, 7.0, 18.0), 0.65, contact_radius, false });
    network.contacts.push_back({ Vec3d(  0.0, 9.0, 20.0), 0.85, contact_radius, false });
    network.contacts.push_back({ Vec3d( 10.0, 7.0, 18.0), 0.65, contact_radius, false });

    const size_t r0 = network.add_node(network.roots[0].position, VWSNodeRole::Root, main_radius, 0.0);
    const size_t r1 = network.add_node(network.roots[1].position, VWSNodeRole::Root, main_radius, 0.0);
    const size_t j0 = network.add_node(Vec3d(-7.0, -1.0, 8.0), VWSNodeRole::MainVein, main_radius, 0.35);
    const size_t j1 = network.add_node(Vec3d( 7.0, -1.0, 8.0), VWSNodeRole::MainVein, main_radius, 0.35);
    const size_t hub = network.add_node(Vec3d(0.0, 3.5, 13.5), VWSNodeRole::Web, secondary_radius, 0.65);
    const size_t c0 = network.add_node(network.contacts[0].position, VWSNodeRole::Contact, contact_radius, network.contacts[0].risk);
    const size_t c1 = network.add_node(network.contacts[1].position, VWSNodeRole::Contact, contact_radius, network.contacts[1].risk);
    const size_t c2 = network.add_node(network.contacts[2].position, VWSNodeRole::Contact, contact_radius, network.contacts[2].risk);

    network.add_edge(r0, j0, VWSEdgeRole::RootTrunk, main_radius, 1.0);
    network.add_edge(r1, j1, VWSEdgeRole::RootTrunk, main_radius, 1.0);
    network.add_edge(j0, hub, VWSEdgeRole::MainVein, main_radius * 0.82, 0.8);
    network.add_edge(j1, hub, VWSEdgeRole::MainVein, main_radius * 0.82, 0.8);
    network.add_edge(j0, j1, VWSEdgeRole::CrossLink, secondary_radius, 0.55);
    network.add_edge(hub, c0, VWSEdgeRole::SecondaryVein, secondary_radius, 0.65);
    network.add_edge(hub, c1, VWSEdgeRole::SecondaryVein, secondary_radius, 0.85);
    network.add_edge(hub, c2, VWSEdgeRole::SecondaryVein, secondary_radius, 0.65);
    network.add_edge(c0, c1, VWSEdgeRole::WebLink, secondary_radius * 0.72, 0.35);
    network.add_edge(c1, c2, VWSEdgeRole::WebLink, secondary_radius * 0.72, 0.35);

    return network;
}

VWSNetwork build_network_from_contacts(const std::vector<VWSContactPoint> &contacts, const VWSConfig &config)
{
    if (contacts.empty())
        return make_placeholder_network(config);

    VWSNetwork network;

    std::vector<VWSContactPoint> selected = contacts;
    std::stable_sort(selected.begin(), selected.end(), [](const VWSContactPoint &a, const VWSContactPoint &b) {
        if (std::abs(a.risk - b.risk) > EPSILON)
            return a.risk > b.risk;
        return a.position.z() < b.position.z();
    });
    std::stable_sort(selected.begin(), selected.end(), [](const VWSContactPoint &a, const VWSContactPoint &b) {
        if (std::abs(a.position.x() - b.position.x()) > EPSILON)
            return a.position.x() < b.position.x();
        if (std::abs(a.position.y() - b.position.y()) > EPSILON)
            return a.position.y() < b.position.y();
        return a.position.z() < b.position.z();
    });

    network.contacts = selected;

    Vec3d minp = selected.front().position;
    Vec3d maxp = selected.front().position;
    double risk_sum = 0.0;
    for (const VWSContactPoint &contact : selected) {
        minp = minp.cwiseMin(contact.position);
        maxp = maxp.cwiseMax(contact.position);
        risk_sum += contact.risk;
    }

    const double avg_risk = risk_sum / double(selected.size());
    const double span_x = std::max(1.0, maxp.x() - minp.x());
    const double span_y = std::max(1.0, maxp.y() - minp.y());
    const Vec2d footprint_center(0.5 * (minp.x() + maxp.x()), 0.5 * (minp.y() + maxp.y()));
    const double root_z = 0.0;
    const double root_pad = 3.0 + 2.6 * config.root_strength + avg_risk;
    const double main_radius = 0.78 + 0.62 * config.root_strength + 0.24 * avg_risk;
    const double secondary_radius = 0.24 + 0.28 * config.web_density + 0.16 * avg_risk;
    const double bridge_min_radius = std::max(0.46, secondary_radius * 0.98);
    const double web_radius = std::max(bridge_min_radius, secondary_radius * 0.90);
    const double max_xy_per_z = 1.10 + 0.55 * std::clamp(config.root_strength, 0.0, 1.0);
    const double support_height = std::max(2.4, maxp.z() - root_z);
    auto level_z = [&](double fraction, double min_above_root, double top_clearance) {
        const double wanted = root_z + support_height * fraction;
        const double lo = root_z + min_above_root;
        const double hi = std::max(lo, maxp.z() - top_clearance);
        return std::clamp(wanted, lo, hi);
    };
    const double level1_z = level_z(0.22, 1.0, 3.8);
    const double level2_z = std::max(level1_z + 0.95, level_z(0.48, 2.1, 2.0));
    const double level3_z = std::max(level2_z + 0.75, level_z(0.84, 3.0, 0.58));
    const double max_top_bridge_mm = std::clamp(3.6 + 2.4 * config.web_density, 3.6, 6.0);

    const double root_pitch = std::clamp(24.0 - 7.0 * config.root_strength, 16.0, 26.0);
    const double support_area_estimate = span_x * span_y * 0.72;
    const size_t roots_by_area = size_t(std::ceil(support_area_estimate / (root_pitch * root_pitch * 1.15)));
    const size_t roots_by_span = size_t(std::ceil(std::max(span_x, span_y) / (root_pitch * 1.35)));
    const size_t computed_root_count = std::max<size_t>(
        size_t(std::max(span_x, span_y) > root_pitch * 1.35 ? 4 : 3),
        std::max(roots_by_area, roots_by_span));
    const size_t root_count = std::min<size_t>(std::max<size_t>(1, selected.size()), computed_root_count);
    std::vector<size_t> root_nodes;
    std::vector<size_t> trunk_nodes;
    std::vector<size_t> hub_nodes;
    root_nodes.reserve(root_count);
    trunk_nodes.reserve(root_count);
    hub_nodes.reserve(root_count);

    std::vector<Vec3d> root_seeds;
    root_seeds.reserve(root_count);
    const auto first_seed = std::max_element(selected.begin(), selected.end(), [](const VWSContactPoint &a, const VWSContactPoint &b) {
        return a.risk < b.risk;
    });
    root_seeds.push_back(first_seed != selected.end() ? first_seed->position : selected.front().position);
    while (root_seeds.size() < root_count) {
        size_t best_contact_id = 0;
        double best_score = -1.0;
        for (size_t contact_id = 0; contact_id < selected.size(); ++ contact_id) {
            double nearest2 = std::numeric_limits<double>::max();
            for (const Vec3d &seed : root_seeds) {
                const double d2 = (selected[contact_id].position.head<2>() - seed.head<2>()).squaredNorm();
                nearest2 = std::min(nearest2, d2);
            }
            const double score = nearest2 * (0.65 + selected[contact_id].risk);
            if (score > best_score) {
                best_score = score;
                best_contact_id = contact_id;
            }
        }
        root_seeds.push_back(selected[best_contact_id].position);
    }

    std::vector<std::vector<size_t>> clusters(root_count);
    std::vector<size_t> contact_cluster_ids(selected.size(), 0);
    for (size_t contact_id = 0; contact_id < selected.size(); ++ contact_id) {
        size_t cluster_id = 0;
        double best_dist2 = std::numeric_limits<double>::max();
        for (size_t root_id = 0; root_id < root_seeds.size(); ++ root_id) {
            const double d2 = (selected[contact_id].position.head<2>() - root_seeds[root_id].head<2>()).squaredNorm();
            if (d2 < best_dist2) {
                best_dist2 = d2;
                cluster_id = root_id;
            }
        }
        contact_cluster_ids[contact_id] = cluster_id;
        clusters[cluster_id].push_back(contact_id);
    }

    for (size_t cluster_id = 0; cluster_id < root_count; ++ cluster_id) {
        Vec3d root_pos(root_seeds[cluster_id].x(), root_seeds[cluster_id].y(), root_z);
        if (! clusters[cluster_id].empty()) {
            root_pos = Vec3d::Zero();
            for (size_t contact_id : clusters[cluster_id])
                root_pos += selected[contact_id].position;
            root_pos /= double(clusters[cluster_id].size());
            root_pos.z() = root_z;
        }
        network.roots.push_back({ root_pos, root_pad, config.root_strength, false });
        root_nodes.push_back(network.add_node(root_pos, VWSNodeRole::Root, main_radius, 0.0));

        Vec3d trunk_pos = root_pos;
        const Vec2d root_to_center = footprint_center - root_pos.head<2>();
        const double root_center_xy = root_to_center.norm();
        const double trunk_z = level1_z;
        if (root_center_xy > EPSILON) {
            const double desired_pull = root_center_xy * std::clamp(0.24 + 0.16 * (1.0 - config.root_strength), 0.20, 0.36);
            const double printable_pull = std::max(0.0, max_xy_per_z * (trunk_z - root_z) - 0.25);
            const double pull = std::min(desired_pull, printable_pull);
            const Vec2d offset = root_to_center * (pull / root_center_xy);
            trunk_pos.x() += offset.x();
            trunk_pos.y() += offset.y();
        }
        trunk_pos.z() = trunk_z;
        const size_t trunk_node = network.add_node(trunk_pos, VWSNodeRole::MainVein, main_radius * 0.94, avg_risk);
        trunk_nodes.push_back(trunk_node);
        network.add_edge(root_nodes[cluster_id], trunk_node, VWSEdgeRole::RootTrunk, main_radius, 1.0);

        Vec3d hub_pos = root_pos;
        double hub_risk = avg_risk;
        if (! clusters[cluster_id].empty()) {
            hub_pos = Vec3d::Zero();
            hub_risk = 0.0;
            for (size_t contact_id : clusters[cluster_id]) {
                hub_pos += selected[contact_id].position;
                hub_risk += selected[contact_id].risk;
            }
            hub_pos /= double(clusters[cluster_id].size());
            hub_risk /= double(clusters[cluster_id].size());
        }
        hub_pos.z() = level2_z;

        const size_t hub_node = network.add_node(hub_pos, VWSNodeRole::MainVein, main_radius, hub_risk);
        hub_nodes.push_back(hub_node);
        network.add_edge(trunk_node, hub_node, VWSEdgeRole::MainVein, main_radius * 0.86, hub_risk);
    }

    std::vector<size_t> cluster_order;
    cluster_order.reserve(root_count);
    for (size_t cluster_id = 0; cluster_id < root_count; ++ cluster_id)
        cluster_order.push_back(cluster_id);
    std::sort(cluster_order.begin(), cluster_order.end(), [&network, &root_nodes, &footprint_center](size_t a, size_t b) {
        const Vec2d da = network.nodes[root_nodes[a]].position.head<2>() - footprint_center;
        const Vec2d db = network.nodes[root_nodes[b]].position.head<2>() - footprint_center;
        return std::atan2(da.y(), da.x()) < std::atan2(db.y(), db.x());
    });

    auto add_load_arch = [&](const size_t cluster_a, const size_t cluster_b) {
        const size_t a_id = trunk_nodes[cluster_a];
        const size_t b_id = trunk_nodes[cluster_b];
        const Vec3d &a = network.nodes[a_id].position;
        const Vec3d &b = network.nodes[b_id].position;
        const double xy = (b.head<2>() - a.head<2>()).norm();
        if (xy < 4.5)
            return;

        Vec3d apex = 0.5 * (a + b);
        const double base_z = std::max(a.z(), b.z());
        const double required_rise = xy / (2.0 * max_xy_per_z) + 0.45;
        apex.z() = std::min(level2_z - 0.25, std::max(base_z + 0.55, base_z + required_rise));
        if (apex.z() <= base_z + 0.20)
            return;

        const size_t apex_node = network.add_node(apex, VWSNodeRole::MainVein, main_radius * 0.78, avg_risk);
        network.add_edge(a_id, apex_node, VWSEdgeRole::MainVein, main_radius * 0.78, 0.82);
        network.add_edge(b_id, apex_node, VWSEdgeRole::MainVein, main_radius * 0.78, 0.82);
    };

    if (cluster_order.size() > 1) {
        for (size_t i = 1; i < cluster_order.size(); ++ i)
            add_load_arch(cluster_order[i - 1], cluster_order[i]);
        if (cluster_order.size() > 2)
            add_load_arch(cluster_order.back(), cluster_order.front());
    }

    for (size_t i = 1; i < cluster_order.size(); ++ i) {
        const size_t a = hub_nodes[cluster_order[i - 1]];
        const size_t b = hub_nodes[cluster_order[i]];
        const double xy = (network.nodes[b].position.head<2>() - network.nodes[a].position.head<2>()).norm();
        if (xy <= 7.0)
            network.add_edge(a, b, VWSEdgeRole::CrossLink, secondary_radius * 1.15, avg_risk);
    }
    if (cluster_order.size() > 2) {
        const size_t a = hub_nodes[cluster_order.back()];
        const size_t b = hub_nodes[cluster_order.front()];
        const double xy = (network.nodes[b].position.head<2>() - network.nodes[a].position.head<2>()).norm();
        if (xy <= 7.0)
            network.add_edge(a, b, VWSEdgeRole::CrossLink, secondary_radius * 1.15, avg_risk);
    }

    auto add_distributor_arch = [&](const size_t cluster_a, const size_t cluster_b) {
        const size_t a_id = hub_nodes[cluster_a];
        const size_t b_id = hub_nodes[cluster_b];
        const Vec3d &a = network.nodes[a_id].position;
        const Vec3d &b = network.nodes[b_id].position;
        const double xy = (b.head<2>() - a.head<2>()).norm();
        if (xy < 5.0)
            return;

        Vec3d apex = 0.5 * (a + b);
        const double required_rise = xy / (2.0 * max_xy_per_z) + 0.35;
        apex.z() = std::min(level3_z - 0.30, level2_z + required_rise);
        if (apex.z() <= level2_z + 0.25)
            return;

        const size_t apex_node = network.add_node(apex, VWSNodeRole::MainVein, secondary_radius * 1.42, avg_risk);
        network.add_edge(a_id, apex_node, VWSEdgeRole::MainVein, secondary_radius * 1.42, avg_risk);
        network.add_edge(b_id, apex_node, VWSEdgeRole::MainVein, secondary_radius * 1.42, avg_risk);
    };

    if (cluster_order.size() > 1) {
        for (size_t i = 1; i < cluster_order.size(); ++ i)
            add_distributor_arch(cluster_order[i - 1], cluster_order[i]);
        if (cluster_order.size() > 2)
            add_distributor_arch(cluster_order.back(), cluster_order.front());
    }

    std::vector<std::vector<size_t>> level3_anchor_nodes(root_count);
    std::vector<size_t> all_level3_anchor_nodes;
    all_level3_anchor_nodes.reserve(std::max<size_t>(root_count * 2, selected.size() / 4));

    auto has_edge = [&network](size_t a, size_t b) {
        return std::any_of(network.edges.begin(), network.edges.end(), [a, b](const VWSEdge &edge) {
            return (edge.from == a && edge.to == b) || (edge.from == b && edge.to == a);
        });
    };

    std::vector<std::pair<size_t, size_t>> level3_bridge_pairs;
    auto add_level3_bridge = [&](const size_t a_id, const size_t b_id) {
        const std::pair<size_t, size_t> bridge_pair = std::minmax(a_id, b_id);
        if (a_id == b_id || has_edge(a_id, b_id) ||
            std::find(level3_bridge_pairs.begin(), level3_bridge_pairs.end(), bridge_pair) != level3_bridge_pairs.end())
            return;

        const Vec3d &a = network.nodes[a_id].position;
        const Vec3d &b = network.nodes[b_id].position;
        const double xy = (b.head<2>() - a.head<2>()).norm();
        if (xy < 1.8 || xy > max_top_bridge_mm)
            return;

        if (std::abs(a.z() - b.z()) > 0.95)
            return;

        level3_bridge_pairs.push_back(bridge_pair);
        network.add_edge(a_id, b_id, VWSEdgeRole::CrossLink, std::max(bridge_min_radius, web_radius * 1.20), 0.48);
    };

    std::vector<std::pair<size_t, size_t>> row_bridge_pairs;
    auto add_row_bridge = [&](const size_t a_id, const size_t b_id, const double max_span, const double radius) {
        const std::pair<size_t, size_t> bridge_pair = std::minmax(a_id, b_id);
        if (a_id == b_id || has_edge(a_id, b_id) ||
            std::find(row_bridge_pairs.begin(), row_bridge_pairs.end(), bridge_pair) != row_bridge_pairs.end())
            return;

        const Vec3d &a = network.nodes[a_id].position;
        const Vec3d &b = network.nodes[b_id].position;
        const double xy = (b.head<2>() - a.head<2>()).norm();
        if (xy < 1.6 || xy > max_span || std::abs(a.z() - b.z()) > 0.95)
            return;

        row_bridge_pairs.push_back(bridge_pair);
        network.add_edge(a_id, b_id, VWSEdgeRole::CrossLink, std::max(bridge_min_radius, radius), 0.46);
    };

    for (size_t cluster_id = 0; cluster_id < root_count; ++ cluster_id) {
        const std::vector<size_t> &cluster_contacts = clusters[cluster_id];
        if (cluster_contacts.empty())
            continue;

        Vec2d cluster_center = Vec2d::Zero();
        for (size_t contact_id : cluster_contacts)
            cluster_center += selected[contact_id].position.head<2>();
        cluster_center /= double(cluster_contacts.size());

        const size_t target_anchor_count = std::min<size_t>(
            cluster_contacts.size(),
            std::max<size_t>(
                cluster_contacts.size() > 1 ? size_t(3) : size_t(1),
                size_t(std::ceil(std::sqrt(double(cluster_contacts.size())) * (1.20 + 0.55 * config.web_density)))));

        std::vector<size_t> seed_contacts;
        seed_contacts.reserve(target_anchor_count);
        size_t first_seed = cluster_contacts.front();
        double first_score = -1.0;
        for (size_t contact_id : cluster_contacts) {
            const double center_dist2 = (selected[contact_id].position.head<2>() - cluster_center).squaredNorm();
            const double score = selected[contact_id].risk * 8.0 + center_dist2 * 0.015;
            if (score > first_score) {
                first_score = score;
                first_seed = contact_id;
            }
        }
        seed_contacts.push_back(first_seed);

        while (seed_contacts.size() < target_anchor_count) {
            size_t best_contact_id = cluster_contacts.front();
            double best_score = -1.0;
            for (size_t contact_id : cluster_contacts) {
                double nearest2 = std::numeric_limits<double>::max();
                for (size_t seed_id : seed_contacts)
                    nearest2 = std::min(nearest2, (selected[contact_id].position.head<2>() - selected[seed_id].position.head<2>()).squaredNorm());
                const double score = nearest2 * (0.75 + selected[contact_id].risk);
                if (score > best_score) {
                    best_score = score;
                    best_contact_id = contact_id;
                }
            }
            seed_contacts.push_back(best_contact_id);
        }

        std::vector<Vec3d> anchor_sums(seed_contacts.size(), Vec3d::Zero());
        std::vector<double> anchor_risks(seed_contacts.size(), 0.0);
        std::vector<size_t> anchor_counts(seed_contacts.size(), 0);
        for (size_t contact_id : cluster_contacts) {
            size_t best_seed = 0;
            double best_dist2 = std::numeric_limits<double>::max();
            for (size_t seed_idx = 0; seed_idx < seed_contacts.size(); ++ seed_idx) {
                const double dist2 = (selected[contact_id].position.head<2>() - selected[seed_contacts[seed_idx]].position.head<2>()).squaredNorm();
                if (dist2 < best_dist2) {
                    best_dist2 = dist2;
                    best_seed = seed_idx;
                }
            }
            anchor_sums[best_seed] += selected[contact_id].position;
            anchor_risks[best_seed] += selected[contact_id].risk;
            ++ anchor_counts[best_seed];
        }

        const Vec3d &hub_pos = network.nodes[hub_nodes[cluster_id]].position;
        for (size_t anchor_idx = 0; anchor_idx < seed_contacts.size(); ++ anchor_idx) {
            if (anchor_counts[anchor_idx] == 0)
                continue;

            Vec3d anchor_pos = anchor_sums[anchor_idx] / double(anchor_counts[anchor_idx]);
            const double anchor_risk = anchor_risks[anchor_idx] / double(anchor_counts[anchor_idx]);
            const double anchor_clearance = std::clamp(0.70 + 0.22 * (1.0 - config.web_density) - 0.10 * anchor_risk, 0.52, 0.95);
            const double avg_contact_z = anchor_pos.z();
            const double min_anchor_z = hub_pos.z() + 0.85;
            const double max_anchor_z = std::max(min_anchor_z, avg_contact_z - 0.28);
            anchor_pos.z() = std::clamp(std::max(level3_z, avg_contact_z - anchor_clearance), min_anchor_z, max_anchor_z);

            const size_t anchor_node = network.add_node(anchor_pos, VWSNodeRole::MainVein, secondary_radius * 1.08, anchor_risk);
            level3_anchor_nodes[cluster_id].push_back(anchor_node);
            all_level3_anchor_nodes.push_back(anchor_node);
        }

        if (! level3_anchor_nodes[cluster_id].empty()) {
            double avg_anchor_z = 0.0;
            for (const size_t anchor_node : level3_anchor_nodes[cluster_id])
                avg_anchor_z += network.nodes[anchor_node].position.z();
            avg_anchor_z /= double(level3_anchor_nodes[cluster_id].size());

            const double vertical_gap = std::max(0.4, avg_anchor_z - hub_pos.z());
            const size_t bridge_row_count = std::clamp<size_t>(
                size_t(std::ceil(vertical_gap / 1.35)),
                size_t(2),
                size_t(7));
            std::vector<std::vector<size_t>> bridge_rows(bridge_row_count);
            for (const size_t anchor_node : level3_anchor_nodes[cluster_id]) {
                const Vec3d &anchor_pos = network.nodes[anchor_node].position;
                size_t previous_node = hub_nodes[cluster_id];
                for (size_t row_id = 0; row_id < bridge_row_count; ++ row_id) {
                    const double t = double(row_id + 1) / double(bridge_row_count + 1);
                    Vec3d row_pos = hub_pos + t * (anchor_pos - hub_pos);
                    row_pos.z() = hub_pos.z() + t * (anchor_pos.z() - hub_pos.z());
                    const double row_radius = std::max(
                        bridge_min_radius,
                        std::max(
                            web_radius * 1.20,
                            secondary_radius * std::clamp(1.18 - 0.08 * double(row_id), 0.78, 1.18)));
                    const size_t row_node = network.add_node(row_pos, VWSNodeRole::MainVein, row_radius, network.nodes[anchor_node].risk);
                    bridge_rows[row_id].push_back(row_node);
                    network.add_edge(previous_node, row_node, VWSEdgeRole::MainVein, row_radius, network.nodes[anchor_node].risk);
                    previous_node = row_node;
                }
                network.add_edge(previous_node, anchor_node, VWSEdgeRole::MainVein, std::max(bridge_min_radius, secondary_radius * 0.90), network.nodes[anchor_node].risk);
            }

            for (size_t row_id = 0; row_id < bridge_rows.size(); ++ row_id) {
                const double row_span = max_top_bridge_mm * (1.55 - 0.08 * double(std::min<size_t>(row_id, 4)));
                const double row_radius = std::max(
                    bridge_min_radius,
                    std::max(web_radius * 1.15, secondary_radius * (0.94 - 0.04 * double(std::min<size_t>(row_id, 4)))));
                for (size_t i = 0; i < bridge_rows[row_id].size(); ++ i) {
                    std::vector<std::pair<double, size_t>> neighbors;
                    const Vec3d &p = network.nodes[bridge_rows[row_id][i]].position;
                    for (size_t j = 0; j < bridge_rows[row_id].size(); ++ j) {
                        if (i == j)
                            continue;
                        const Vec3d &q = network.nodes[bridge_rows[row_id][j]].position;
                        const double xy = (q.head<2>() - p.head<2>()).norm();
                        if (xy >= 1.6 && xy <= row_span)
                            neighbors.emplace_back(xy, bridge_rows[row_id][j]);
                    }
                    std::sort(neighbors.begin(), neighbors.end());
                    for (size_t n = 0; n < std::min<size_t>(3, neighbors.size()); ++ n)
                        add_row_bridge(bridge_rows[row_id][i], neighbors[n].second, row_span, row_radius);
                }
            }
        }

        for (size_t i = 0; i < level3_anchor_nodes[cluster_id].size(); ++ i) {
            std::vector<std::pair<double, size_t>> neighbors;
            const Vec3d &p = network.nodes[level3_anchor_nodes[cluster_id][i]].position;
            for (size_t j = 0; j < level3_anchor_nodes[cluster_id].size(); ++ j) {
                if (i == j)
                    continue;
                const Vec3d &q = network.nodes[level3_anchor_nodes[cluster_id][j]].position;
                const double xy = (q.head<2>() - p.head<2>()).norm();
                if (xy >= 1.8 && xy <= max_top_bridge_mm)
                    neighbors.emplace_back(xy, level3_anchor_nodes[cluster_id][j]);
            }
            std::sort(neighbors.begin(), neighbors.end());
            for (size_t n = 0; n < std::min<size_t>(3, neighbors.size()); ++ n)
                add_level3_bridge(level3_anchor_nodes[cluster_id][i], neighbors[n].second);
        }
    }

    if (cluster_order.size() > 1) {
        auto closest_level3_pair = [&](size_t cluster_a, size_t cluster_b) {
            std::pair<size_t, size_t> out { size_t(-1), size_t(-1) };
            double best_dist2 = std::numeric_limits<double>::max();
            for (size_t a_id : level3_anchor_nodes[cluster_a]) {
                for (size_t b_id : level3_anchor_nodes[cluster_b]) {
                    const double dist2 = (network.nodes[a_id].position.head<2>() - network.nodes[b_id].position.head<2>()).squaredNorm();
                    if (dist2 < best_dist2) {
                        best_dist2 = dist2;
                        out = { a_id, b_id };
                    }
                }
            }
            return out;
        };

        for (size_t i = 1; i < cluster_order.size(); ++ i) {
            const auto pair = closest_level3_pair(cluster_order[i - 1], cluster_order[i]);
            if (pair.first != size_t(-1))
                add_level3_bridge(pair.first, pair.second);
        }
        if (cluster_order.size() > 2) {
            const auto pair = closest_level3_pair(cluster_order.back(), cluster_order.front());
            if (pair.first != size_t(-1))
                add_level3_bridge(pair.first, pair.second);
        }
    }

    for (size_t i = 0; i < all_level3_anchor_nodes.size(); ++ i) {
        std::vector<std::pair<double, size_t>> neighbors;
        const Vec3d &p = network.nodes[all_level3_anchor_nodes[i]].position;
        for (size_t j = 0; j < all_level3_anchor_nodes.size(); ++ j) {
            if (i == j)
                continue;
            const Vec3d &q = network.nodes[all_level3_anchor_nodes[j]].position;
            if (std::abs(p.z() - q.z()) > 0.80)
                continue;
            const double xy = (q.head<2>() - p.head<2>()).norm();
            if (xy >= 1.8 && xy <= max_top_bridge_mm)
                neighbors.emplace_back(xy, all_level3_anchor_nodes[j]);
        }
        std::sort(neighbors.begin(), neighbors.end());
        for (size_t n = 0; n < std::min<size_t>(2, neighbors.size()); ++ n)
            add_level3_bridge(all_level3_anchor_nodes[i], neighbors[n].second);
    }

    std::vector<size_t> contact_nodes;
    std::vector<size_t> web_nodes;
    contact_nodes.reserve(selected.size());
    web_nodes.reserve(selected.size());
    for (size_t contact_id = 0; contact_id < selected.size(); ++ contact_id) {
        const VWSContactPoint &contact = selected[contact_id];
        const size_t cluster_id = contact_cluster_ids[contact_id];

        std::vector<std::pair<double, size_t>> nearest_anchors;
        const std::vector<size_t> &cluster_anchors = level3_anchor_nodes[cluster_id].empty() ? all_level3_anchor_nodes : level3_anchor_nodes[cluster_id];
        for (size_t anchor_node : cluster_anchors) {
            const Vec3d &anchor = network.nodes[anchor_node].position;
            const double dz = std::max(0.15, contact.position.z() - anchor.z());
            const double xy = (contact.position.head<2>() - anchor.head<2>()).norm();
            nearest_anchors.emplace_back(xy + dz * 0.22, anchor_node);
        }
        std::sort(nearest_anchors.begin(), nearest_anchors.end());

        const double neck_radius = std::max(bridge_min_radius, std::max(contact.contact_radius_mm * 0.75, web_radius));
        const size_t contact_node = network.add_node(contact.position, VWSNodeRole::Contact, contact.contact_radius_mm, contact.risk);
        contact_nodes.push_back(contact_node);

        Vec3d web_pos = contact.position;
        if (! nearest_anchors.empty()) {
            const Vec3d &anchor = network.nodes[nearest_anchors.front().second].position;
            web_pos.x() = 0.88 * contact.position.x() + 0.12 * anchor.x();
            web_pos.y() = 0.88 * contact.position.y() + 0.12 * anchor.y();
            const double branch_gap = std::clamp(0.58 + 0.36 * (1.0 - contact.risk), 0.46, 1.05);
            const double min_web_z = anchor.z() + 0.22;
            const double max_web_z = contact.position.z() - 0.16;
            if (max_web_z > min_web_z)
                web_pos.z() = std::clamp(contact.position.z() - branch_gap, min_web_z, max_web_z);
            else
                web_pos.z() = 0.5 * (anchor.z() + contact.position.z());
        } else {
            web_pos.z() = std::max(level3_z + 0.25, contact.position.z() - 0.75);
        }

        const size_t web_node = network.add_node(web_pos, VWSNodeRole::Web, std::max(bridge_min_radius, secondary_radius), contact.risk);
        web_nodes.push_back(web_node);

        const size_t parent_count = contact.risk > 0.68 && nearest_anchors.size() > 1 ? size_t(2) : size_t(1);
        for (size_t parent_id = 0; parent_id < std::min(parent_count, nearest_anchors.size()); ++ parent_id)
            network.add_edge(nearest_anchors[parent_id].second, web_node, VWSEdgeRole::SecondaryVein, std::max(bridge_min_radius, secondary_radius * 0.84), contact.risk);
        network.add_edge(web_node, contact_node, VWSEdgeRole::ContactNeck, neck_radius, contact.risk);
    }

    for (size_t cluster_id = 0; cluster_id < root_count; ++ cluster_id) {
        std::vector<size_t> cluster_contacts = clusters[cluster_id];
        std::stable_sort(cluster_contacts.begin(), cluster_contacts.end(), [&network, &web_nodes](size_t a, size_t b) {
            const Vec3d &pa = network.nodes[web_nodes[a]].position;
            const Vec3d &pb = network.nodes[web_nodes[b]].position;
            if (std::abs(pa.y() - pb.y()) > EPSILON)
                return pa.y() < pb.y();
            if (std::abs(pa.x() - pb.x()) > EPSILON)
                return pa.x() < pb.x();
            return pa.z() < pb.z();
        });

        for (size_t local_id = 0; local_id < cluster_contacts.size(); ++ local_id) {
            const size_t i = cluster_contacts[local_id];
            const Vec3d &pi = network.nodes[web_nodes[i]].position;
            size_t best_j = selected.size();
            double best_dist2 = std::numeric_limits<double>::max();
            for (size_t next_id = local_id + 1; next_id < cluster_contacts.size(); ++ next_id) {
                const size_t j = cluster_contacts[next_id];
                const Vec3d &pj = network.nodes[web_nodes[j]].position;
                if (std::abs(pi.z() - pj.z()) > 1.3)
                    continue;
                const double dist2 = (pj - pi).squaredNorm();
                if (dist2 < 9.0 || dist2 > 49.0 || dist2 >= best_dist2)
                    continue;
                best_j = j;
                best_dist2 = dist2;
            }
            if (best_j != selected.size())
                network.add_edge(web_nodes[i], web_nodes[best_j], VWSEdgeRole::WebLink, std::max(bridge_min_radius, web_radius), 0.35);
        }

        if (cluster_contacts.size() > 2) {
            for (size_t local_id = 1; local_id < cluster_contacts.size(); ++ local_id) {
                const size_t prev = cluster_contacts[local_id - 1];
                const size_t curr = cluster_contacts[local_id];
                const double xy = (network.nodes[web_nodes[curr]].position.head<2>() - network.nodes[web_nodes[prev]].position.head<2>()).norm();
                if (xy >= 2.4 && xy <= 7.2)
                    network.add_edge(web_nodes[prev], web_nodes[curr], VWSEdgeRole::WebLink, std::max(bridge_min_radius, web_radius), 0.35);
            }
        }
    }

    for (size_t i = 0; i < web_nodes.size(); ++ i) {
        const Vec3d &pi = network.nodes[web_nodes[i]].position;
        size_t best_j = selected.size();
        double best_dist2 = std::numeric_limits<double>::max();
        for (size_t j = i + 1; j < web_nodes.size(); ++ j) {
            const Vec3d &pj = network.nodes[web_nodes[j]].position;
            if (std::abs(pi.z() - pj.z()) > 1.0)
                continue;
            const double dist2 = (pj - pi).squaredNorm();
            if (dist2 < 9.0 || dist2 > 49.0 || dist2 >= best_dist2)
                continue;
            best_j = j;
            best_dist2 = dist2;
        }
        if (best_j != selected.size())
            network.add_edge(web_nodes[i], web_nodes[best_j], VWSEdgeRole::CrossLink, std::max(bridge_min_radius, web_radius * 0.85), 0.28);
    }

    return network;
}

std::vector<size_t> printable_edge_indices(const VWSNetwork &network, const VWSConfig &config)
{
    std::vector<size_t> out;
    if (network.nodes.empty() || network.edges.empty())
        return out;

    std::vector<unsigned char> supported(network.nodes.size(), 0);
    for (size_t node_id = 0; node_id < network.nodes.size(); ++ node_id)
        if (network.nodes[node_id].role == VWSNodeRole::Root || network.nodes[node_id].position.z() <= 0.35)
            supported[node_id] = 1;

    std::vector<unsigned char> accepted(network.edges.size(), 0);
    const double max_xy_per_z = 1.10 + 0.55 * std::clamp(config.root_strength, 0.0, 1.0);
    const double max_bridge_mm = 4.0 + 3.0 * std::clamp(config.web_density, 0.0, 1.0);

    auto edge_is_printable_from = [&](const VWSEdge &edge, const size_t from_id, const size_t to_id) {
        const Vec3d &from = network.nodes[from_id].position;
        const Vec3d &to = network.nodes[to_id].position;
        const double dz = to.z() - from.z();
        const double xy = (to.head<2>() - from.head<2>()).norm();

        if (edge.role == VWSEdgeRole::CrossLink || edge.role == VWSEdgeRole::WebLink) {
            if (std::abs(dz) > 1.4 || xy > max_bridge_mm)
                return false;
            if (edge.role == VWSEdgeRole::CrossLink)
                return supported[from_id] && supported[to_id];
            return supported[from_id] && dz >= -0.35;
        }

        if (! supported[from_id])
            return false;
        if (dz < -0.35)
            return false;
        if (dz <= 0.35)
            return supported[to_id] && xy <= max_bridge_mm;

        return xy / dz <= max_xy_per_z;
    };

    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t edge_id = 0; edge_id < network.edges.size(); ++ edge_id) {
            if (accepted[edge_id])
                continue;

            const VWSEdge &edge = network.edges[edge_id];
            if (edge.from >= network.nodes.size() || edge.to >= network.nodes.size())
                continue;

            const bool forward = edge_is_printable_from(edge, edge.from, edge.to);
            const bool reverse = edge_is_printable_from(edge, edge.to, edge.from);
            if (! forward && ! reverse)
                continue;

            accepted[edge_id] = 1;
            supported[edge.from] = 1;
            supported[edge.to] = 1;
            changed = true;
        }
    }

    out.reserve(network.edges.size());
    for (size_t edge_id = 0; edge_id < network.edges.size(); ++ edge_id)
        if (accepted[edge_id])
            out.push_back(edge_id);
    return out;
}

std::vector<Vec3d> printable_polyline_for_edge(const VWSNetwork &network, const VWSEdge &edge, const VWSConfig &config)
{
    std::vector<Vec3d> points;
    if (edge.from >= network.nodes.size() || edge.to >= network.nodes.size())
        return points;

    Vec3d a = network.nodes[edge.from].position;
    Vec3d b = network.nodes[edge.to].position;
    if (a.z() > b.z() || (std::abs(a.z() - b.z()) < EPSILON && network.nodes[edge.to].role == VWSNodeRole::Root))
        std::swap(a, b);

    const double dz = b.z() - a.z();
    const double xy = (b.head<2>() - a.head<2>()).norm();
    const double max_xy_per_z = 1.10 + 0.55 * std::clamp(config.root_strength, 0.0, 1.0);

    if (edge.role == VWSEdgeRole::CrossLink || edge.role == VWSEdgeRole::WebLink || dz <= 0.35) {
        points.push_back(a);
        Vec3d mid = 0.5 * (a + b);
        mid.z() = std::max(a.z(), b.z()) + std::clamp(xy * 0.035, 0.18, 0.55);
        points.push_back(mid);
        points.push_back(b);
        return points;
    }

    const double target_step_z = edge.role == VWSEdgeRole::ContactNeck ? 1.20 : 1.85;
    const double xy_limited_step_z = std::max(0.75, xy / std::max(1.0, max_xy_per_z * 2.2));
    const size_t steps = std::max<size_t>(
        2,
        size_t(std::ceil(std::max(dz / target_step_z, dz / xy_limited_step_z))));

    points.reserve(steps + 1);
    points.push_back(a);
    Vec2d lateral = Vec2d::Zero();
    if (xy > EPSILON) {
        const Vec2d dir = (b.head<2>() - a.head<2>()) / xy;
        lateral = Vec2d(-dir.y(), dir.x());
    } else {
        Vec2d radial = 0.5 * (a.head<2>() + b.head<2>());
        const double radial_len = radial.norm();
        if (radial_len > EPSILON) {
            radial /= radial_len;
            lateral = Vec2d(-radial.y(), radial.x());
        } else
            lateral = Vec2d(1.0, 0.0);
    }
    for (size_t i = 1; i < steps; ++ i) {
        const double t = double(i) / double(steps);
        const double smooth_t = t * t * (3.0 - 2.0 * t);
        Vec3d p = a + smooth_t * (b - a);

        if (edge.role == VWSEdgeRole::RootTrunk || edge.role == VWSEdgeRole::MainVein || edge.role == VWSEdgeRole::SecondaryVein) {
            const double arch_strength = edge.role == VWSEdgeRole::RootTrunk ?
                std::min(3.2, 0.10 * xy + 0.025 * dz) :
                edge.role == VWSEdgeRole::MainVein ?
                    std::min(4.4, 0.16 * xy + 0.045 * dz) :
                    std::min(2.2, 0.11 * xy + 0.035 * dz);
            const double arch = std::sin(t * M_PI) * arch_strength;
            p.z() = std::min(b.z() - 0.10, std::max(a.z() + 0.10, p.z() + arch));
            if (dz > 1.0) {
                const double vertical_bow = xy < 3.0 ? 0.055 * dz : 0.0;
                const double side_strength = edge.role == VWSEdgeRole::RootTrunk ?
                    std::min(1.7, 0.06 * xy + vertical_bow) :
                    edge.role == VWSEdgeRole::MainVein ?
                        std::min(2.6, 0.09 * xy + vertical_bow) :
                        std::min(1.6, 0.055 * xy + vertical_bow);
                const double side = std::sin(t * M_PI) * side_strength;
                p.x() += lateral.x() * side;
                p.y() += lateral.y() * side;
            }
        }

        if (edge.role == VWSEdgeRole::ContactNeck && i + 1 == steps) {
            p.x() = 0.35 * p.x() + 0.65 * b.x();
            p.y() = 0.35 * p.y() + 0.65 * b.y();
            p.z() = std::min(b.z() - 0.20, std::max(p.z(), b.z() - 1.10));
        }

        points.push_back(p);
    }
    points.push_back(b);
    return points;
}

const char* node_role_name(VWSNodeRole role)
{
    switch (role) {
    case VWSNodeRole::Root:          return "root";
    case VWSNodeRole::MainVein:      return "main-vein";
    case VWSNodeRole::SecondaryVein: return "secondary-vein";
    case VWSNodeRole::Web:           return "web";
    case VWSNodeRole::Contact:       return "contact";
    }
    return "unknown";
}

const char* edge_role_name(VWSEdgeRole role)
{
    switch (role) {
    case VWSEdgeRole::RootTrunk:     return "root-trunk";
    case VWSEdgeRole::MainVein:      return "main-vein";
    case VWSEdgeRole::SecondaryVein: return "secondary-vein";
    case VWSEdgeRole::CrossLink:     return "cross-link";
    case VWSEdgeRole::WebLink:       return "web-link";
    case VWSEdgeRole::ContactNeck:   return "contact-neck";
    }
    return "unknown";
}

} // namespace Slic3r::VWSSupport
