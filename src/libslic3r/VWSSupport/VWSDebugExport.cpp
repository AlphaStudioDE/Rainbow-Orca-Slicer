#include "VWSDebugExport.hpp"

#include <boost/log/trivial.hpp>

#include <cstdlib>
#include <fstream>
#include <string>

namespace Slic3r::VWSSupport {

static std::string vws_debug_dir()
{
    if (const char *tmp = std::getenv("TEMP"); tmp != nullptr && tmp[0] != '\0')
        return std::string(tmp);
    if (const char *tmp = std::getenv("TMP"); tmp != nullptr && tmp[0] != '\0')
        return std::string(tmp);
    return ".";
}

void export_debug_network_csv(const VWSAnalysisResult &analysis, const VWSNetwork &network, const std::string &tag)
{
    const std::string base = vws_debug_dir() + "\\orcaslicer_vws_" + tag;

    {
        std::ofstream out(base + "_contacts.csv");
        out << "id,x,y,z,risk,contact_radius_mm,forced\n";
        for (size_t i = 0; i < analysis.contacts.size(); ++ i) {
            const VWSContactPoint &contact = analysis.contacts[i];
            out << i << ','
                << contact.position.x() << ','
                << contact.position.y() << ','
                << contact.position.z() << ','
                << contact.risk << ','
                << contact.contact_radius_mm << ','
                << int(contact.forced) << '\n';
        }
    }

    {
        std::ofstream out(base + "_nodes.csv");
        out << "id,x,y,z,role,radius_mm,risk\n";
        for (size_t i = 0; i < network.nodes.size(); ++ i) {
            const VWSNode &node = network.nodes[i];
            out << i << ','
                << node.position.x() << ','
                << node.position.y() << ','
                << node.position.z() << ','
                << node_role_name(node.role) << ','
                << node.radius_mm << ','
                << node.risk << '\n';
        }
    }

    {
        std::ofstream out(base + "_edges.csv");
        out << "id,from,to,role,radius_mm,load,length_mm\n";
        for (size_t i = 0; i < network.edges.size(); ++ i) {
            const VWSEdge &edge = network.edges[i];
            const double len = edge.from < network.nodes.size() && edge.to < network.nodes.size() ?
                (network.nodes[edge.to].position - network.nodes[edge.from].position).norm() : 0.0;
            out << i << ','
                << edge.from << ','
                << edge.to << ','
                << edge_role_name(edge.role) << ','
                << edge.radius_mm << ','
                << edge.load << ','
                << len << '\n';
        }
    }

    BOOST_LOG_TRIVIAL(warning) << "VWS debug export written: " << base << "_contacts.csv, "
                               << base << "_nodes.csv, " << base << "_edges.csv";
}

} // namespace Slic3r::VWSSupport
