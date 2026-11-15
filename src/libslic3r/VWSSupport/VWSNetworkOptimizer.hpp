#ifndef slic3r_VWSNetworkOptimizer_hpp_
#define slic3r_VWSNetworkOptimizer_hpp_

#include "VWSNetwork.hpp"

namespace Slic3r::VWSSupport {

VWSNetwork optimize_network_for_printability(const VWSNetwork &network, const VWSConfig &config);

} // namespace Slic3r::VWSSupport

#endif
