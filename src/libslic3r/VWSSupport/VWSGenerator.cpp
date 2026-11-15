#include "VWSGenerator.hpp"

#include "Print.hpp"
#include "Support/TreeSupport.hpp"
#include "Support/TreeSupport3D.hpp"
#include "VWSAnalyzer.hpp"
#include "VWSDebugExport.hpp"
#include "VWSMaterialProfile.hpp"
#include "VWSNetwork.hpp"
#include "VWSNetworkOptimizer.hpp"
#include "VWSTypes.hpp"

#include <boost/log/trivial.hpp>

namespace Slic3r::VWSSupport {

void generate_spider_vein_support(
    PrintObject &print_object,
    TreeSupport *tree_support,
    std::function<void()> throw_on_cancel)
{
    if (throw_on_cancel)
        throw_on_cancel();

    VWSConfig cfg = VWSConfig::from_object_config(print_object.config());
    const VWSMaterialPairProfile material_pair = material_pair_profile_for_object(print_object);
    apply_material_pair_to_config(cfg, material_pair);
    const VWSAnalysisResult analysis = analyze_model_for_contacts(print_object, cfg);
    const VWSNetwork seed_network = optimize_network_for_printability(build_network_from_contacts(analysis.contacts, cfg), cfg);
    const auto adapter = organic_adapter_settings(cfg, print_object.config());
    BOOST_LOG_TRIVIAL(warning)
        << "SpiderVein / VWS support generator selected: mode=" << mode_name(cfg.mode)
        << " backend=organic-adapter step=1"
        << " analysis={" << analysis.summary() << "}"
        << " network={" << seed_network.summary() << "}"
        << " material_model=" << material_pair.model.type
        << " material_support=" << material_pair.support.type
        << " material_interface=" << material_pair.interface_material.type
        << " branch_distance=" << adapter.branch_distance_mm
        << " branch_diameter=" << adapter.branch_diameter_mm
        << " tip=" << adapter.tip_diameter_mm
        << " branch_angle=" << adapter.branch_angle_deg
        << " preferred_angle=" << adapter.preferred_angle_deg
        << " top_rate=" << adapter.top_rate_percent;
    export_debug_network_csv(analysis, seed_network, "generator");

    generate_tree_support_3D(print_object, tree_support, std::move(throw_on_cancel));
}

} // namespace Slic3r::VWSSupport
