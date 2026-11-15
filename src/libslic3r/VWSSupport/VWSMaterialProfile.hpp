#ifndef slic3r_VWSMaterialProfile_hpp_
#define slic3r_VWSMaterialProfile_hpp_

#include "VWSTypes.hpp"

#include <string>

namespace Slic3r {
class PrintObject;

namespace VWSSupport {

struct VWSMaterialProfile {
    std::string type = "PLA";
    double bridge_capacity = 0.60;
    double overhang_capacity = 0.60;
    double adhesion_risk = 0.50;
    double scarring_risk = 0.45;
    bool soluble = false;
};

struct VWSMaterialPairProfile {
    VWSMaterialProfile model;
    VWSMaterialProfile support;
    VWSMaterialProfile interface_material;
    double adhesion_strength = 0.50;
    double removal_force = 0.50;
    double surface_damage_risk = 0.45;
    bool soluble_interface = false;
};

VWSMaterialProfile material_profile_for_type(const std::string &type);
VWSMaterialPairProfile material_pair_profile_for_object(const PrintObject &print_object);
void apply_material_pair_to_config(VWSConfig &config, const VWSMaterialPairProfile &pair);

} // namespace VWSSupport
} // namespace Slic3r

#endif
