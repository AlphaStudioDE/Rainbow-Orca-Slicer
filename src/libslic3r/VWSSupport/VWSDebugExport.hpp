#ifndef slic3r_VWSDebugExport_hpp_
#define slic3r_VWSDebugExport_hpp_

#include "VWSAnalyzer.hpp"
#include "VWSNetwork.hpp"

#include <string>

namespace Slic3r::VWSSupport {

void export_debug_network_csv(const VWSAnalysisResult &analysis, const VWSNetwork &network, const std::string &tag);

} // namespace Slic3r::VWSSupport

#endif
