#ifndef slic3r_VWSNetwork_hpp_
#define slic3r_VWSNetwork_hpp_

#include "VWSTypes.hpp"

#include "../Point.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace Slic3r::VWSSupport {

enum class VWSNodeRole {
    Root,
    MainVein,
    SecondaryVein,
    Web,
    Contact
};

enum class VWSEdgeRole {
    RootTrunk,
    MainVein,
    SecondaryVein,
    CrossLink,
    WebLink,
    ContactNeck
};

struct VWSContactPoint {
    Vec3d  position;
    double risk = 0.0;
    double contact_radius_mm = 0.0;
    bool   forced = false;
};

struct VWSRoot {
    Vec3d  position;
    double pad_radius_mm = 0.0;
    double strength = 0.0;
    bool   forced = false;
};

struct VWSNode {
    Vec3d       position;
    VWSNodeRole role = VWSNodeRole::SecondaryVein;
    double      radius_mm = 0.0;
    double      risk = 0.0;
};

struct VWSEdge {
    size_t      from = 0;
    size_t      to = 0;
    VWSEdgeRole role = VWSEdgeRole::SecondaryVein;
    double      radius_mm = 0.0;
    double      load = 0.0;
};

struct VWSNetworkStats {
    size_t roots = 0;
    size_t contacts = 0;
    size_t nodes = 0;
    size_t edges = 0;
    size_t main_veins = 0;
    size_t secondary_veins = 0;
    size_t cross_links = 0;
    double total_edge_length_mm = 0.0;
};

class VWSNetwork
{
public:
    std::vector<VWSRoot>         roots;
    std::vector<VWSContactPoint> contacts;
    std::vector<VWSNode>         nodes;
    std::vector<VWSEdge>         edges;

    size_t add_node(const Vec3d &position, VWSNodeRole role, double radius_mm, double risk = 0.0);
    void add_edge(size_t from, size_t to, VWSEdgeRole role, double radius_mm, double load = 0.0);

    [[nodiscard]] bool empty() const;
    [[nodiscard]] VWSNetworkStats stats() const;
    [[nodiscard]] std::string summary() const;
};

VWSNetwork make_placeholder_network(const VWSConfig &config);
VWSNetwork build_network_from_contacts(const std::vector<VWSContactPoint> &contacts, const VWSConfig &config);
std::vector<size_t> printable_edge_indices(const VWSNetwork &network, const VWSConfig &config);
std::vector<Vec3d> printable_polyline_for_edge(const VWSNetwork &network, const VWSEdge &edge, const VWSConfig &config);

const char* node_role_name(VWSNodeRole role);
const char* edge_role_name(VWSEdgeRole role);

} // namespace Slic3r::VWSSupport

#endif
