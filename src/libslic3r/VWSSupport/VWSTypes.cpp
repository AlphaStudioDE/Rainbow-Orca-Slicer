#include "VWSTypes.hpp"

namespace Slic3r::VWSSupport {

VWSConfig VWSConfig::from_object_config(const PrintObjectConfig & /* config */)
{
    VWSConfig cfg;
    return cfg;
}

VWSOrganicAdapterSettings organic_adapter_settings(
    const VWSConfig &vws_config,
    const PrintObjectConfig & /* object_config */)
{
    VWSOrganicAdapterSettings settings;

    switch (vws_config.mode) {
    case VWSMode::MinimalMaterial:
        settings.branch_distance_mm = 10.50;
        settings.branch_diameter_mm = 1.20;
        settings.tip_diameter_mm = 0.48;
        settings.branch_angle_deg = 58.0;
        settings.preferred_angle_deg = 26.0;
        settings.diameter_angle_deg = 2.5;
        settings.top_rate_percent = 5;
        break;
    case VWSMode::SafePrint:
        settings.branch_distance_mm = 6.00;
        settings.branch_diameter_mm = 1.70;
        settings.tip_diameter_mm = 0.65;
        settings.branch_angle_deg = 50.0;
        settings.preferred_angle_deg = 24.0;
        settings.diameter_angle_deg = 4.0;
        settings.top_rate_percent = 12;
        break;
    case VWSMode::Figurine:
        settings.branch_distance_mm = 8.80;
        settings.branch_diameter_mm = 1.25;
        settings.tip_diameter_mm = 0.50;
        settings.branch_angle_deg = 56.0;
        settings.preferred_angle_deg = 25.0;
        settings.diameter_angle_deg = 3.0;
        settings.top_rate_percent = 6;
        break;
    case VWSMode::Technical:
        settings.branch_distance_mm = 7.20;
        settings.branch_diameter_mm = 1.45;
        settings.tip_diameter_mm = 0.58;
        settings.branch_angle_deg = 52.0;
        settings.preferred_angle_deg = 24.0;
        settings.diameter_angle_deg = 3.5;
        settings.top_rate_percent = 9;
        break;
    case VWSMode::SolubleInterface:
        settings.branch_distance_mm = 7.00;
        settings.branch_diameter_mm = 1.40;
        settings.tip_diameter_mm = 0.55;
        settings.branch_angle_deg = 52.0;
        settings.preferred_angle_deg = 24.0;
        settings.diameter_angle_deg = 3.0;
        settings.top_rate_percent = 10;
        break;
    case VWSMode::PETGSafe:
        settings.branch_distance_mm = 6.80;
        settings.branch_diameter_mm = 1.55;
        settings.tip_diameter_mm = 0.62;
        settings.branch_angle_deg = 50.0;
        settings.preferred_angle_deg = 24.0;
        settings.diameter_angle_deg = 4.5;
        settings.top_rate_percent = 10;
        break;
    case VWSMode::Balanced:
        break;
    }

    return settings;
}

const char* mode_name(VWSMode mode)
{
    switch (mode) {
    case VWSMode::MinimalMaterial:   return "minimal-material";
    case VWSMode::Balanced:          return "balanced";
    case VWSMode::SafePrint:         return "safe-print";
    case VWSMode::Figurine:          return "figurine";
    case VWSMode::Technical:         return "technical";
    case VWSMode::SolubleInterface:  return "soluble-interface";
    case VWSMode::PETGSafe:          return "petg-safe";
    }
    return "balanced";
}

} // namespace Slic3r::VWSSupport
