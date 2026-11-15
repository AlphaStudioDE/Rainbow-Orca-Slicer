#include "VWSMaterialProfile.hpp"

#include "Print.hpp"

#include <algorithm>
#include <cctype>

namespace Slic3r::VWSSupport {

static std::string normalized_material(std::string type)
{
    std::transform(type.begin(), type.end(), type.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    return type;
}

VWSMaterialProfile material_profile_for_type(const std::string &type)
{
    const std::string t = normalized_material(type);
    VWSMaterialProfile p;
    p.type = t.empty() ? "PLA" : t;

    if (t.find("PETG") != std::string::npos) {
        p.bridge_capacity = 0.42;
        p.overhang_capacity = 0.46;
        p.adhesion_risk = 0.78;
        p.scarring_risk = 0.70;
    } else if (t.find("ABS") != std::string::npos || t.find("ASA") != std::string::npos) {
        p.bridge_capacity = 0.44;
        p.overhang_capacity = 0.48;
        p.adhesion_risk = 0.62;
        p.scarring_risk = 0.58;
    } else if (t.find("TPU") != std::string::npos) {
        p.bridge_capacity = 0.30;
        p.overhang_capacity = 0.36;
        p.adhesion_risk = 0.72;
        p.scarring_risk = 0.66;
    } else if (t.find("PVA") != std::string::npos || t.find("BVOH") != std::string::npos || t.find("HIPS") != std::string::npos) {
        p.bridge_capacity = 0.38;
        p.overhang_capacity = 0.46;
        p.adhesion_risk = 0.25;
        p.scarring_risk = 0.20;
        p.soluble = true;
    }

    return p;
}

VWSMaterialPairProfile material_pair_profile_for_object(const PrintObject &print_object)
{
    const PrintConfig &print_config = print_object.print()->config();
    const PrintObjectConfig &object_config = print_object.config();

    auto filament_at = [&print_config](int idx) -> std::string {
        return idx >= 0 && idx < int(print_config.filament_type.size()) ? print_config.filament_type.get_at(idx) : std::string("PLA");
    };

    const int model_idx = 0;
    const int support_idx = object_config.support_filament > 0 ? object_config.support_filament - 1 : model_idx;
    const int interface_idx = object_config.support_interface_filament > 0 ? object_config.support_interface_filament - 1 : support_idx;

    VWSMaterialPairProfile pair;
    pair.model = material_profile_for_type(filament_at(model_idx));
    pair.support = material_profile_for_type(filament_at(support_idx));
    pair.interface_material = material_profile_for_type(filament_at(interface_idx));
    pair.soluble_interface = pair.interface_material.soluble;

    pair.adhesion_strength = pair.model.type == pair.support.type ? 0.74 : 0.42;
    if (pair.model.type.find("PLA") != std::string::npos && pair.support.type.find("PETG") != std::string::npos)
        pair.adhesion_strength = 0.30;
    if (pair.model.type.find("PETG") != std::string::npos && pair.support.type.find("PETG") != std::string::npos)
        pair.adhesion_strength = 0.88;
    if (pair.soluble_interface)
        pair.adhesion_strength = 0.20;

    pair.removal_force = std::clamp(0.25 + pair.adhesion_strength * 0.75, 0.10, 1.0);
    pair.surface_damage_risk = std::clamp(0.5 * pair.model.scarring_risk + 0.5 * pair.adhesion_strength, 0.05, 1.0);
    return pair;
}

void apply_material_pair_to_config(VWSConfig &config, const VWSMaterialPairProfile &pair)
{
    if (pair.soluble_interface) {
        config.mode = VWSMode::SolubleInterface;
        config.contact_size_mm = std::max(config.contact_size_mm, 0.72);
        config.web_density = std::max(config.web_density, 0.62);
        config.root_strength = std::max(config.root_strength, 0.70);
        config.dense_roof_interface = true;
        return;
    }

    if (pair.model.type.find("PETG") != std::string::npos || pair.support.type.find("PETG") != std::string::npos) {
        config.mode = VWSMode::PETGSafe;
        config.contact_size_mm = std::min(config.contact_size_mm, 0.54);
        config.web_density = std::max(config.web_density, 0.58);
        config.root_strength = std::max(config.root_strength, 0.68);
    }

    if (pair.adhesion_strength < 0.36) {
        config.contact_size_mm = std::max(config.contact_size_mm, 0.62);
        config.root_strength = std::max(config.root_strength, 0.66);
    } else if (pair.surface_damage_risk > 0.65) {
        config.contact_size_mm = std::min(config.contact_size_mm, 0.52);
        config.web_density = std::max(config.web_density, 0.60);
    }
}

} // namespace Slic3r::VWSSupport
