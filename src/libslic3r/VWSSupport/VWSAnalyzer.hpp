#ifndef slic3r_VWSAnalyzer_hpp_
#define slic3r_VWSAnalyzer_hpp_

#include "VWSNetwork.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace Slic3r {

class PrintObject;

namespace VWSSupport {

struct VWSLayerRisk {
    size_t layer_id = 0;
    double print_z = 0.0;
    double overhang_area_mm2 = 0.0;
    size_t contact_count = 0;
};

struct VWSAnalysisResult {
    std::vector<VWSContactPoint> contacts;
    std::vector<VWSLayerRisk>    layers;
    double total_overhang_area_mm2 = 0.0;

    [[nodiscard]] bool empty() const { return contacts.empty(); }
    [[nodiscard]] std::string summary() const;
};

VWSAnalysisResult analyze_model_for_contacts(const PrintObject &print_object, const VWSConfig &config);

} // namespace VWSSupport
} // namespace Slic3r

#endif
