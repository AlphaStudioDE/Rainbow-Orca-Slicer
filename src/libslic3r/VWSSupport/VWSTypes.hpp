#ifndef slic3r_VWSTypes_hpp_
#define slic3r_VWSTypes_hpp_

#include "PrintConfig.hpp"

namespace Slic3r {

struct PrintObjectConfig;

namespace VWSSupport {

enum class VWSMode {
    MinimalMaterial,
    Balanced,
    SafePrint,
    Figurine,
    Technical,
    SolubleInterface,
    PETGSafe
};

struct VWSConfig {
    VWSMode mode = VWSMode::Balanced;
    double  aggressiveness = 0.50;
    double  safety_margin = 0.50;
    double  contact_size_mm = 0.60;
    double  web_density = 0.50;
    double  root_strength = 0.60;
    bool    micro_contacts = true;
    bool    dense_roof_interface = false;
    bool    respect_support_painting = true;
    bool    debug_export = false;

    static VWSConfig from_object_config(const PrintObjectConfig &config);
};

struct VWSOrganicAdapterSettings {
    double branch_distance_mm = 8.00;
    double branch_diameter_mm = 1.45;
    double tip_diameter_mm = 0.55;
    double branch_angle_deg = 54.0;
    double preferred_angle_deg = 24.0;
    double diameter_angle_deg = 3.0;
    int    top_rate_percent = 8;
    bool   dense_roof_interface = false;
};

VWSOrganicAdapterSettings organic_adapter_settings(
    const VWSConfig &vws_config,
    const PrintObjectConfig &object_config);

const char* mode_name(VWSMode mode);

} // namespace VWSSupport
} // namespace Slic3r

#endif
