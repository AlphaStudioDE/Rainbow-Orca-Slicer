#include "Rainbow16FullSpectrum.hpp"
#include "prusa_fdm_mixer.hpp"
#include "Utils.hpp"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <array>
#include <iomanip>
#include <cctype>
#include <cmath>
#include <fstream>
#include <functional>
#include <limits>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <boost/filesystem.hpp>

namespace Slic3r {

namespace Rainbow16FullSpectrum {

namespace {

std::string hex_encode(const std::string &value)
{
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 2);
    for (unsigned char ch : value) {
        out.push_back(hex[(ch >> 4) & 0x0F]);
        out.push_back(hex[ch & 0x0F]);
    }
    return out;
}

int hex_value(char ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

bool hex_decode(const std::string &encoded, std::string &out)
{
    if (encoded.size() % 2 != 0)
        return false;

    out.clear();
    out.reserve(encoded.size() / 2);
    for (size_t i = 0; i < encoded.size(); i += 2) {
        const int hi = hex_value(encoded[i]);
        const int lo = hex_value(encoded[i + 1]);
        if (hi < 0 || lo < 0)
            return false;
        out.push_back(char((hi << 4) | lo));
    }
    return true;
}

std::vector<std::string> split(const std::string &text, char delimiter)
{
    std::vector<std::string> out;
    std::string token;
    std::istringstream ss(text);
    while (std::getline(ss, token, delimiter))
        out.push_back(token);
    return out;
}

int parse_int_or(const std::string &value, int fallback)
{
    try {
        size_t parsed = 0;
        const int out = std::stoi(value, &parsed);
        return parsed == value.size() ? out : fallback;
    } catch (...) {
        return fallback;
    }
}

double parse_double_or(const std::string &value, double fallback)
{
    // Recipe fields are comma-separated even on systems using decimal commas.
    std::istringstream input(value);
    input.imbue(std::locale::classic());
    double out = 0.;
    return (input >> out) && input.eof() && std::isfinite(out) ? out : fallback;
}

struct Rgb
{
    int r = 0;
    int g = 0;
    int b = 0;
};

bool parse_html_color(const std::string &color, Rgb &rgb)
{
    if (color.size() != 7 || color[0] != '#')
        return false;

    const int r0 = hex_value(color[1]);
    const int r1 = hex_value(color[2]);
    const int g0 = hex_value(color[3]);
    const int g1 = hex_value(color[4]);
    const int b0 = hex_value(color[5]);
    const int b1 = hex_value(color[6]);
    if (r0 < 0 || r1 < 0 || g0 < 0 || g1 < 0 || b0 < 0 || b1 < 0)
        return false;

    rgb.r = (r0 << 4) | r1;
    rgb.g = (g0 << 4) | g1;
    rgb.b = (b0 << 4) | b1;
    return true;
}

std::string component_key(const std::vector<Component> &components)
{
    std::ostringstream ss;
    for (size_t i = 0; i < components.size(); ++i) {
        if (i > 0)
            ss << '|';
        ss << components[i].slot << ':' << components[i].weight;
    }
    return ss.str();
}

std::string slot_sequence_key(const std::vector<int> &slots)
{
    std::ostringstream ss;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (i > 0)
            ss << '>';
        ss << slots[i];
    }
    return ss.str();
}

std::string to_upper_html_color(std::string color)
{
    for (char &ch : color)
        ch = char(std::toupper(static_cast<unsigned char>(ch)));
    return color;
}

std::string default_td_cache_path()
{
    const std::string &root = Slic3r::resources_dir();
    if (root.empty())
        return {};
    return (boost::filesystem::path(root) / "data" / "filamentcolors_xyz" / "td_cache.json").make_preferred().string();
}

prusa_fdm_mixer::LAB lab_from_color_or_throw(const std::string &color)
{
    return prusa_fdm_mixer::rgb_to_lab(prusa_fdm_mixer::hex_to_rgb(color));
}

prusa_fdm_mixer::LAB lab_lerp(const prusa_fdm_mixer::LAB &front,
                              const prusa_fdm_mixer::LAB &back,
                              double front_alpha)
{
    front_alpha = std::clamp(front_alpha, 0.0, 1.0);
    const double back_alpha = 1.0 - front_alpha;
    return {
        front.L * front_alpha + back.L * back_alpha,
        front.a * front_alpha + back.a * back_alpha,
        front.b * front_alpha + back.b * back_alpha
    };
}

double lab_chroma(const prusa_fdm_mixer::LAB &lab)
{
    return std::sqrt(lab.a * lab.a + lab.b * lab.b);
}

std::string lab_to_upper_hex(const prusa_fdm_mixer::LAB &lab)
{
    return to_upper_html_color(prusa_fdm_mixer::rgb_to_hex(prusa_fdm_mixer::lab_to_rgb(lab)));
}

double clamp_td_mm(double td)
{
    // TD values from FilamentColors.xyz are measured in millimeters. Keep the
    // model stable for missing/very small values while still letting opaque
    // materials block almost all rear-wall contribution.
    return std::clamp(td, 0.05, 25.0);
}

double transmission_for_wall(double td_mm, double wall_width_mm)
{
    wall_width_mm = std::clamp(wall_width_mm, 0.05, 2.0);
    return std::exp(-wall_width_mm / clamp_td_mm(td_mm));
}

std::optional<double> estimate_td_for_lab(const prusa_fdm_mixer::LAB &target_lab,
                                          const std::vector<TdSample> &td_samples)
{
    const TdSample *best = nullptr;
    double best_error = std::numeric_limits<double>::max();

    for (const TdSample &sample : td_samples) {
        if (sample.td <= 0.0)
            continue;

        const prusa_fdm_mixer::LAB sample_lab { sample.lab_l, sample.lab_a, sample.lab_b };
        const double error = prusa_fdm_mixer::delta_e_2000(target_lab, sample_lab);
        if (error < best_error) {
            best_error = error;
            best = &sample;
        }
    }

    if (best == nullptr)
        return std::nullopt;
    return best->td;
}

std::optional<double> estimate_td_for_color_internal(const std::string &color,
                                                     const std::vector<TdSample> &td_samples)
{
    if (td_samples.empty())
        return std::nullopt;

    try {
        return estimate_td_for_lab(lab_from_color_or_throw(color), td_samples);
    } catch (...) {
        return std::nullopt;
    }
}

prusa_fdm_mixer::LAB predict_wall_stack_lab(const std::vector<std::string> &front_to_back_colors,
                                            const std::vector<TdSample> &td_samples,
                                            double wall_width_mm)
{
    if (front_to_back_colors.empty())
        throw std::invalid_argument("Rainbow16 Full Spectrum wall stack is empty.");

    std::vector<prusa_fdm_mixer::LAB> labs;
    labs.reserve(front_to_back_colors.size());
    for (const std::string &color : front_to_back_colors)
        labs.push_back(lab_from_color_or_throw(color));

    prusa_fdm_mixer::LAB result = labs.back();
    for (int idx = int(labs.size()) - 2; idx >= 0; --idx) {
        const std::optional<double> td = estimate_td_for_lab(labs[size_t(idx)], td_samples);
        const double transmission = transmission_for_wall(td.value_or(0.45), wall_width_mm);
        result = lab_lerp(labs[size_t(idx)], result, 1.0 - transmission);
    }

    return result;
}

prusa_fdm_mixer::LAB predict_wall_stack_lab_cached(const std::vector<std::pair<prusa_fdm_mixer::LAB, double>> &front_to_back,
                                                   double wall_width_mm)
{
    if (front_to_back.empty())
        throw std::invalid_argument("Rainbow16 Full Spectrum wall stack is empty.");

    prusa_fdm_mixer::LAB result = front_to_back.back().first;
    for (int idx = int(front_to_back.size()) - 2; idx >= 0; --idx) {
        const double transmission = transmission_for_wall(front_to_back[size_t(idx)].second, wall_width_mm);
        result = lab_lerp(front_to_back[size_t(idx)].first, result, 1.0 - transmission);
    }

    return result;
}

struct WallOpticLayer
{
    prusa_fdm_mixer::LAB lab {};
    double td = 0.45;
    double width_mm = 0.42;
};

prusa_fdm_mixer::LAB predict_wall_stack_lab_variable(const std::vector<WallOpticLayer> &front_to_back)
{
    if (front_to_back.empty())
        throw std::invalid_argument("Rainbow16 Full Spectrum variable wall stack is empty.");

    prusa_fdm_mixer::LAB result = front_to_back.back().lab;
    for (int idx = int(front_to_back.size()) - 2; idx >= 0; --idx) {
        const WallOpticLayer &layer = front_to_back[size_t(idx)];
        const double transmission = transmission_for_wall(layer.td, layer.width_mm);
        result = lab_lerp(layer.lab, result, 1.0 - transmission);
    }

    return result;
}

struct WallOpticSlot
{
    int slot = 0;
    prusa_fdm_mixer::LAB lab {};
    double td = 0.45;
    int weight = 1;
};

std::vector<WallOpticSlot> light_to_dark_wall_stack(std::vector<WallOpticSlot> slots, int wall_count)
{
    slots.erase(std::remove_if(slots.begin(), slots.end(), [](const WallOpticSlot &slot) {
        return !is_valid_slot(slot.slot) || slot.weight <= 0;
    }), slots.end());
    if (slots.empty())
        return {};

    std::vector<WallOpticSlot> expanded;
    for (const WallOpticSlot &slot : slots) {
        const int repeats = std::max(1, std::min(16, slot.weight));
        for (int i = 0; i < repeats; ++i)
            expanded.push_back(slot);
    }

    std::sort(expanded.begin(), expanded.end(), [](const WallOpticSlot &a, const WallOpticSlot &b) {
        if (std::abs(a.lab.L - b.lab.L) > 1e-9)
            return a.lab.L > b.lab.L;
        return a.slot < b.slot;
    });

    wall_count = std::max(1, std::min(3, wall_count));
    const size_t selected_count = std::min<size_t>(size_t(wall_count), expanded.size());
    if (selected_count == expanded.size())
        return expanded;

    std::vector<WallOpticSlot> out;
    out.reserve(selected_count);
    if (selected_count == 1) {
        out.push_back(expanded.front());
        return out;
    }

    const double last = double(expanded.size() - 1);
    const double denom = double(selected_count - 1);
    for (size_t idx = 0; idx < selected_count; ++idx) {
        const size_t source_idx = size_t(std::lround(double(idx) * last / denom));
        out.push_back(expanded[std::min(source_idx, expanded.size() - 1)]);
    }

    return out;
}

uint64_t parse_uint64_or(const std::string &value, uint64_t fallback)
{
    try {
        size_t parsed = 0;
        const uint64_t out = std::stoull(value, &parsed);
        return parsed == value.size() ? out : fallback;
    } catch (...) {
        return fallback;
    }
}

int strongest_component_slot(const Recipe &recipe)
{
    int best_slot = 0;
    int best_weight = -1;
    for (const Component &component : recipe.components) {
        if (!is_valid_slot(component.slot) || component.weight <= 0)
            continue;
        if (component.weight > best_weight || (component.weight == best_weight && (best_slot == 0 || component.slot < best_slot))) {
            best_slot = component.slot;
            best_weight = component.weight;
        }
    }
    return best_slot;
}

int visible_surface_component_slot(const Recipe &recipe, const std::vector<SlotColor> &slot_colors)
{
    const int fallback_slot = strongest_component_slot(recipe);
    Rgb target;
    if (fallback_slot == 0 || slot_colors.empty() || !parse_html_color(recipe.preview_color, target))
        return fallback_slot;

    prusa_fdm_mixer::LAB target_lab;
    try {
        target_lab = prusa_fdm_mixer::rgb_to_lab(prusa_fdm_mixer::hex_to_rgb(recipe.preview_color));
    } catch (...) {
        return fallback_slot;
    }

    int best_slot = 0;
    int best_weight = -1;
    double best_error = std::numeric_limits<double>::max();

    for (const Component &component : recipe.components) {
        if (!is_valid_slot(component.slot) || component.weight <= 0)
            continue;

        auto slot_color_it = std::find_if(slot_colors.begin(), slot_colors.end(), [&](const SlotColor &slot_color) {
            return slot_color.slot == component.slot;
        });
        if (slot_color_it == slot_colors.end())
            continue;

        Rgb component_rgb;
        if (!parse_html_color(slot_color_it->color, component_rgb))
            continue;

        double error = std::numeric_limits<double>::max();
        try {
            error = prusa_fdm_mixer::delta_e_2000(
                target_lab,
                prusa_fdm_mixer::rgb_to_lab(prusa_fdm_mixer::hex_to_rgb(slot_color_it->color)));
        } catch (...) {
            continue;
        }

        const bool better_error = error + 1e-9 < best_error;
        const bool same_error = std::abs(error - best_error) <= 1e-9;
        if (better_error ||
            (same_error && (component.weight > best_weight ||
                            (component.weight == best_weight && (best_slot == 0 || component.slot < best_slot))))) {
            best_slot = component.slot;
            best_weight = component.weight;
            best_error = error;
        }
    }

    return best_slot != 0 ? best_slot : fallback_slot;
}

// Only materialize the requested window. Weights can be much larger than
// the number of printed layers, especially for explicit optical widths.
std::vector<int> balanced_cadence_slots(const Recipe &recipe, int layer_index, int count)
{
    struct Entry
    {
        int slot = 0;
        int weight = 0;
        int64_t deficit = 0;
    };

    std::vector<Entry> entries;
    int64_t total_weight = 0;
    for (const Component &component : recipe.components) {
        if (!is_valid_slot(component.slot) || component.weight <= 0)
            continue;
        entries.push_back({ component.slot, component.weight, 0 });
        total_weight += component.weight;
    }

    if (entries.empty() || total_weight <= 0)
        return {};

    std::vector<int> cadence;
    const int64_t start = std::max(0, layer_index) % total_weight;
    const int64_t end = start + std::min<int64_t>(count, total_weight);
    for (int64_t step = 0; step < end; ++step) {
        if (step == total_weight)
            for (Entry &entry : entries)
                entry.deficit = 0;
        int best_idx = -1;
        for (int idx = 0; idx < int(entries.size()); ++idx) {
            entries[size_t(idx)].deficit += entries[size_t(idx)].weight;
            if (best_idx < 0 ||
                entries[size_t(idx)].deficit > entries[size_t(best_idx)].deficit ||
                (entries[size_t(idx)].deficit == entries[size_t(best_idx)].deficit &&
                 entries[size_t(idx)].slot < entries[size_t(best_idx)].slot)) {
                best_idx = idx;
            }
        }

        Entry &chosen = entries[size_t(best_idx)];
        if (step >= start)
            cadence.push_back(chosen.slot);
        chosen.deficit -= total_weight;
    }

    return cadence;
}

} // namespace

bool is_valid_slot(int one_based_slot)
{
    return one_based_slot >= 1 && one_based_slot <= physical_slot_count;
}

int head_for_slot(int one_based_slot)
{
    if (!is_valid_slot(one_based_slot))
        return 0;
    return (one_based_slot - 1) / slots_per_head + 1;
}

int first_hidden_tool_id(int physical_slots)
{
    return std::max(0, physical_slots) + 1;
}

bool is_hidden_tool_id(int tool_id, int physical_slots)
{
    return tool_id >= first_hidden_tool_id(physical_slots);
}

std::string make_recipe_key(uint64_t stable_id)
{
    std::ostringstream ss;
    ss.imbue(std::locale::classic());
    ss << "fs_" << stable_id;
    return ss.str();
}

void normalize_recipe(Recipe &recipe)
{
    if (recipe.stable_id != 0 && recipe.key.empty())
        recipe.key = make_recipe_key(recipe.stable_id);

    if (recipe.display_name.empty())
        recipe.display_name = "Full Spectrum";
    if (recipe.mixing_mode < 0 || recipe.mixing_mode > 2)
        recipe.mixing_mode = 0;
    if (!std::isfinite(recipe.fs2_outer_wall_width_mm) || recipe.fs2_outer_wall_width_mm < 0.0)
        recipe.fs2_outer_wall_width_mm = 0.0;

    std::map<int, int> slot_weights;
    for (const Component &component : recipe.components) {
        if (!is_valid_slot(component.slot))
            continue;
        const int weight = std::max(0, component.weight);
        if (weight > 0)
            slot_weights[component.slot] = int(std::min<int64_t>(
                int64_t(slot_weights[component.slot]) + weight, std::numeric_limits<int>::max()));
    }

    recipe.components.clear();
    recipe.components.reserve(slot_weights.size());
    for (const auto &[slot, weight] : slot_weights)
        recipe.components.push_back({ slot, weight });

    // Explicit bands may repeat a material and include a fourth white backing.
    // Validate them as a unit rather than silently dropping a slot or its width.
    if (!recipe.optical_profile.empty())
        return;

    std::vector<int> wall_slots;
    wall_slots.reserve(recipe.fs2_wall_slots.size());
    std::set<int> seen_wall_slots;
    for (const int slot : recipe.fs2_wall_slots) {
        if (!is_valid_slot(slot) || seen_wall_slots.count(slot) != 0)
            continue;
        wall_slots.push_back(slot);
        seen_wall_slots.insert(slot);
        if (wall_slots.size() >= 3)
            break;
    }
    recipe.fs2_wall_slots = std::move(wall_slots);
}

ValidationResult validate_recipe(const Recipe &recipe)
{
    ValidationResult result;

    if (recipe.stable_id == 0) {
        result.ok = false;
        result.errors.emplace_back("Recipe stable_id is zero.");
    }
    if (recipe.key.empty()) {
        result.ok = false;
        result.errors.emplace_back("Recipe key is empty.");
    }
    if (recipe.components.size() < 2) {
        result.ok = false;
        result.errors.emplace_back("Full Spectrum recipe needs at least two physical slots.");
    }

    for (const Component &component : recipe.components) {
        if (!is_valid_slot(component.slot)) {
            result.ok = false;
            result.errors.emplace_back("Component slot is outside Rainbow16 physical slot range 1-16.");
        }
        if (component.weight <= 0) {
            result.ok = false;
            result.errors.emplace_back("Component weight must be positive.");
        }
    }

    if (recipe.components.size() > 4)
        result.warnings.emplace_back("More than four components are stored but the first runtime milestone will use simpler recipes first.");

    if (!recipe.optical_profile.empty() || !recipe.fs2_wall_widths_mm.empty()) {
        bool valid_bands = recipe.optical_profile == "petg-cmyw-design-v1" && recipe.mixing_mode == 2 &&
            recipe.fs2_wall_slots.size() >= 2 && recipe.fs2_wall_slots.size() <= 4 &&
            recipe.fs2_wall_slots.size() == recipe.fs2_wall_widths_mm.size();
        for (size_t i = 0; i < recipe.fs2_wall_widths_mm.size(); ++i) {
            const double width = recipe.fs2_wall_widths_mm[i];
            valid_bands = valid_bands && std::isfinite(width) && width >= 0.05 && width <= 2.0;
        }
        for (int slot : recipe.fs2_wall_slots) {
            valid_bands = valid_bands && is_valid_slot(slot) &&
                std::any_of(recipe.components.begin(), recipe.components.end(),
                    [slot](const Component &component) { return component.slot == slot; });
        }
        if (!valid_bands) {
            result.ok = false;
            result.errors.emplace_back("Designed CMY wall slots and widths are invalid or the profile is unsupported.");
        }
    }

    return result;
}


WallWidthLimits wall_width_limits(double nozzle_mm, double nominal_mm)
{
    if (!std::isfinite(nozzle_mm) || nozzle_mm <= 0.) nozzle_mm = 0.4;
    return {std::max(0.20, 0.60 * nozzle_mm), std::min(2., std::max(nominal_mm, 1.50 * nozzle_mm))};
}

std::optional<double> compensation_width_mm(double missing_mm, double layer_height_mm,
                                             double min_width_mm, double max_width_mm)
{
    if (!std::isfinite(missing_mm) || !std::isfinite(layer_height_mm) || layer_height_mm <= 0. ||
        !(min_width_mm > 0. && min_width_mm <= max_width_mm))
        return std::nullopt;
    if (missing_mm <= 1e-6)
        return 0.;
    // An additional rounded bead occupies its spacing, not its full width.
    const double width = missing_mm + layer_height_mm * (1. - std::acos(-1.) / 4.);
    if (width < min_width_mm - 1e-6 || width > max_width_mm + 1e-6)
        return std::nullopt;
    return width;
}

std::vector<MixSuggestion> suggest_designed_cmy_recipes(const std::string &target,
    const std::vector<int> &slots, double lo, double hi, double white, bool distinct_heads, size_t count,
    const DesignConstraints &constraints)
{
    if (slots.size()!=4 || std::set<int>(slots.begin(),slots.end()).size()!=4 ||
        !(lo >= 0.05 && lo <= hi && hi <= 2.) || !count)
        return {};
    std::array<int, 4> physical_heads{};
    std::array<WallWidthLimits, 4> limits{};
    const auto &nozzles = constraints.nozzle_diameters_mm;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (!is_valid_slot(slots[i])) return {};
        physical_heads[i] = head_for_slot(slots[i]);
        if (!constraints.inventory.empty()) {
            auto it = std::find_if(constraints.inventory.begin(), constraints.inventory.end(),
                                   [&](const SlotColor &s) { return s.slot == slots[i]; });
            if (it == constraints.inventory.end()) return {};
            physical_heads[i] = it->effective_head();
        }
        if (physical_heads[i] < 1 || physical_heads[i] > head_count) return {};
        limits[i] = {lo, hi};
        if (!nozzles.empty()) {
            const size_t head = nozzles.size() == 1 ? 0 : size_t(physical_heads[i] - 1);
            if (head >= nozzles.size()) return {};
            limits[i] = wall_width_limits(nozzles[head], constraints.nominal_width_mm);
        }
    }
    if (!limits[3].contains(white)) return {};
    prusa_fdm_mixer::LAB goal;
    try { goal=lab_from_color_or_throw(target); } catch (const std::exception &) { return {}; }

    // Approximate CIE 1931 2 degree observer and D65, 400..700 nm at 20 nm.
    static constexpr double samples[][4]={
        {.01431,.000396,.06785,82.75},{.13438,.004,.6456,93.43},
        {.34828,.023,1.7471,104.87},{.2908,.06,1.6692,117.81},
        {.09564,.13902,.813,115.92},{.0049,.323,.272,109.35},
        {.06327,.71,.07825,104.79},{.2904,.954,.0203,104.41},
        {.5945,.995,.0039,100},{.9163,.87,.00165,95.79},
        {1.0622,.631,.0008,90.01},{.85445,.381,.00019,87.70},
        {.4479,.175,0,83.70},{.1649,.061,0,80.21},
        {.04677,.017,0,78.28},{.01136,.0041,0,71.61}};
    const double dye[][4]={{620,50,90,.58},{530,45,45,.52},{440,100,55,.49}};
    // Every color can be omitted. Each included color uses the limits of
    // the nozzle feeding that slot, including on mixed 0.4/0.6 mm printers.
    std::array<std::vector<double>, 3> widths;
    for (size_t j = 0; j < widths.size(); ++j) {
        const auto bounds = limits[j];
        widths[j] = {0.};
        if (bounds.min_mm > bounds.max_mm) continue;
        widths[j].push_back(bounds.min_mm);
        for (double w = bounds.min_mm + .02; w < bounds.max_mm - 1e-8; w += .02)
            widths[j].push_back(w);
        if (bounds.max_mm > bounds.min_mm + 1e-8)
            widths[j].push_back(bounds.max_mm);
    }
    using Spectrum=std::array<double,16>;
    std::vector<Spectrum> transmission[3];
    double reference[3]={};
    for(auto &s:samples) for(int k=0;k<3;++k) reference[k]+=s[k]*s[3];
    for(int j=0;j<3;++j) for(double w:widths[j]) {
        Spectrum t{};
        const auto &d=dye[j];
        for(int i=0;i<16;++i) {
            const double delta=400+20*i-d[0], x=std::abs(delta)/d[delta<0?1:2];
            const double shape=x<=1?1-1.5*x*x+.75*x*x*x:x<2?std::pow(2-x,3)/4:0;
            t[i]=std::pow(.97*std::pow(d[3]/.97,shape),2*w/.24);
        }
        transmission[j].push_back(t);
    }
    std::vector<MixSuggestion> best;
    for(size_t c=0;c<widths[0].size();++c)
    for(size_t m=0;m<widths[1].size();++m)
    for(size_t y=0;y<widths[2].size();++y) {
        if(!(c||m||y)) continue;
        const size_t idx[]={c,m,y};
        unsigned heads=1u << physical_heads[3];
        bool conflict=false;
        for(int j=0;j<3;++j) if(idx[j]) {
            unsigned bit=1u << physical_heads[j];
            conflict |= (heads & bit)!=0;
            heads |= bit;
        }
        if(distinct_heads && conflict) continue;
        if (constraints.compensate) {
            double missing = constraints.nominal_width_mm - white;
            for (size_t j = 0; j < widths.size(); ++j)
                if (idx[j] != 0) missing += constraints.nominal_width_mm - widths[j][idx[j]];
            if (!compensation_width_mm(missing, constraints.layer_height_mm, limits[3].min_mm, limits[3].max_mm))
                continue;
        }
        double xyz[3]={};
        for(int i=0;i<16;++i) {
            const double power=samples[i][3]*transmission[0][c][i]*transmission[1][m][i]*transmission[2][y][i];
            for(int k=0;k<3;++k) xyz[k]+=samples[i][k]*power;
        }
        for(int k=0;k<3;++k) {
            double v=xyz[k]/reference[k];
            xyz[k]=v>216./24389?std::cbrt(v):(841./108)*v+4./29;
        }
        const prusa_fdm_mixer::LAB lab{116*xyz[1]-16,500*(xyz[0]-xyz[1]),200*(xyz[1]-xyz[2])};
        const double error=prusa_fdm_mixer::delta_e_2000(goal,lab);
        if(best.size()==count && error>=best.back().error) continue;
        MixSuggestion a;
        auto &r=a.recipe;
        r.optical_profile="petg-cmyw-design-v1";
        r.mixing_mode=2;
        for(int j=0;j<4;++j) {
            double w=j==3?white:widths[j][idx[j]];
            if(!w) continue;
            r.components.push_back({slots[j],int(std::lround(w*1000))});
            r.fs2_wall_slots.push_back(slots[j]);
            r.fs2_wall_widths_mm.push_back(w);
        }
        a.wall_width_mm=r.fs2_outer_wall_width_mm=r.fs2_wall_widths_mm.front();
        r.compensate_backing = constraints.compensate;
        a.nominal_wall_width_mm = constraints.nominal_width_mm;
        a.mixed_color=a.wall_color=r.preview_color=lab_to_upper_hex(lab);
        a.error=a.wall_error=error;
        best.insert(std::upper_bound(best.begin(),best.end(),error,
            [](double e,const MixSuggestion &b){return e<b.error;}),a);
        if(best.size()>count) best.pop_back();
    }
    return best;
}

std::vector<TdSample> load_filamentcolors_xyz_td_cache(const std::string &path)
{
    const std::string cache_path = path.empty() ? default_td_cache_path() : path;
    if (cache_path.empty() || !boost::filesystem::exists(cache_path))
        return {};

    std::ifstream input(cache_path, std::ios::binary);
    if (!input)
        return {};

    nlohmann::json root = nlohmann::json::parse(input, nullptr, false);
    if (root.is_discarded() || !root.is_object() || !root.contains("records") || !root["records"].is_array())
        return {};

    std::vector<TdSample> samples;
    samples.reserve(root["records"].size());

    for (const nlohmann::json &record : root["records"]) {
        const double td = record.value("td", 0.0);
        const std::string hex = to_upper_html_color(record.value("hex_color", std::string()));
        if (td <= 0.0 || hex.empty())
            continue;

        Rgb rgb;
        if (!parse_html_color(hex, rgb))
            continue;

        TdSample sample;
        sample.id = record.value("slug", std::string());
        sample.manufacturer = record.value("manufacturer", std::string());
        sample.color_name = record.value("color_name", std::string());
        sample.hex_color = hex;
        sample.lab_l = record.value("lab_l", 0.0);
        sample.lab_a = record.value("lab_a", 0.0);
        sample.lab_b = record.value("lab_b", 0.0);
        sample.td = td;

        if (sample.lab_l == 0.0 && sample.lab_a == 0.0 && sample.lab_b == 0.0) {
            try {
                const prusa_fdm_mixer::LAB lab = lab_from_color_or_throw(hex);
                sample.lab_l = lab.L;
                sample.lab_a = lab.a;
                sample.lab_b = lab.b;
            } catch (...) {
                continue;
            }
        }

        samples.push_back(std::move(sample));
    }

    return samples;
}

std::optional<double> estimate_td_for_color(const std::string &color, const std::vector<TdSample> &td_samples)
{
    return estimate_td_for_color_internal(color, td_samples);
}

std::string predict_wall_stack_color(const std::vector<std::string> &front_to_back_colors,
                                     const std::vector<TdSample> &td_samples,
                                     double wall_width_mm)
{
    try {
        return lab_to_upper_hex(predict_wall_stack_lab(front_to_back_colors, td_samples, wall_width_mm));
    } catch (...) {
        return {};
    }
}

std::vector<MixSuggestion> suggest_recipes_for_color(const std::string &target_color,
                                                     const std::vector<SlotColor> &slot_colors,
                                                     size_t max_results,
                                                     bool limit_to_one_slot_per_head,
                                                     RecipeSuggestionMode mode,
                                                     const std::vector<TdSample> &td_samples,
                                                     double nominal_wall_width_mm,
                                                     double min_wall_width_mm,
                                                     double max_wall_width_mm)
{
    struct ParsedSlot
    {
        int slot = 0;
        int head = 0;
        std::string color;
        prusa_fdm_mixer::LAB lab {};
        double td = 0.45;
        bool has_optics = false;
    };

    Rgb target;
    if (!parse_html_color(target_color, target) || max_results == 0)
        return {};

    prusa_fdm_mixer::LAB target_lab;
    try {
        target_lab = prusa_fdm_mixer::rgb_to_lab(prusa_fdm_mixer::hex_to_rgb(target_color));
    } catch (...) {
        return {};
    }

    std::vector<ParsedSlot> parsed_slots;
    parsed_slots.reserve(slot_colors.size());
    std::set<int> seen_slots;
    for (const SlotColor &slot_color : slot_colors) {
        Rgb rgb;
        if (!is_valid_slot(slot_color.slot) || seen_slots.count(slot_color.slot) != 0 || !parse_html_color(slot_color.color, rgb))
            continue;
        ParsedSlot parsed_slot;
        parsed_slot.slot = slot_color.slot;
        parsed_slot.head = slot_color.effective_head();
        if (parsed_slot.head < 1 || parsed_slot.head > head_count)
            continue;
        parsed_slot.color = slot_color.color;
        try {
            parsed_slot.lab = lab_from_color_or_throw(slot_color.color);
            parsed_slot.td = estimate_td_for_lab(parsed_slot.lab, td_samples).value_or(0.45);
            parsed_slot.has_optics = true;
        } catch (...) {
            parsed_slot.has_optics = false;
        }

        seen_slots.insert(slot_color.slot);
        parsed_slots.push_back(std::move(parsed_slot));
    }

    if (parsed_slots.size() < 2)
        return {};

    nominal_wall_width_mm = std::clamp(nominal_wall_width_mm > 0.0 ? nominal_wall_width_mm : 0.42, 0.05, 2.0);
    if (min_wall_width_mm <= 0.0)
        min_wall_width_mm = nominal_wall_width_mm;
    if (max_wall_width_mm <= 0.0)
        max_wall_width_mm = nominal_wall_width_mm;
    min_wall_width_mm = std::clamp(min_wall_width_mm, 0.05, 2.0);
    max_wall_width_mm = std::clamp(max_wall_width_mm, 0.05, 2.0);
    if (min_wall_width_mm > max_wall_width_mm)
        std::swap(min_wall_width_mm, max_wall_width_mm);
    nominal_wall_width_mm = std::clamp(nominal_wall_width_mm, min_wall_width_mm, max_wall_width_mm);

    if (mode == RecipeSuggestionMode::FullSpectrum2 && !td_samples.empty()) {
        std::map<std::string, MixSuggestion> best_by_wall_stack;
        std::vector<int> wall_slot_indexes;
        const double target_chroma = lab_chroma(target_lab);

        auto selected_wall_slots_use_unique_heads = [&]() {
            std::set<int> seen_heads;
            for (const int slot_index : wall_slot_indexes) {
                const int head = parsed_slots[size_t(slot_index)].head;
                if (head <= 0)
                    return false;
                if (!seen_heads.insert(head).second)
                    return false;
            }
            return true;
        };

        auto add_wall_stack_candidate = [&]() {
            if (limit_to_one_slot_per_head && !selected_wall_slots_use_unique_heads())
                return;

            std::vector<const ParsedSlot*> stack;
            stack.reserve(wall_slot_indexes.size());
            for (const int slot_index : wall_slot_indexes) {
                const ParsedSlot &slot = parsed_slots[size_t(slot_index)];
                if (!slot.has_optics)
                    return;
                stack.push_back(&slot);
            }

            std::sort(stack.begin(), stack.end(), [](const ParsedSlot *a, const ParsedSlot *b) {
                if (std::abs(a->lab.L - b->lab.L) > 1e-9)
                    return a->lab.L > b->lab.L;
                return a->slot < b->slot;
            });

            double best_wall_error = std::numeric_limits<double>::max();
            double best_wall_width = nominal_wall_width_mm;
            prusa_fdm_mixer::LAB best_wall_lab {};

            static constexpr int width_steps = 12;
            for (int width_step = 0; width_step <= width_steps; ++width_step) {
                const double t = double(width_step) / double(width_steps);
                const double outer_width = min_wall_width_mm + (max_wall_width_mm - min_wall_width_mm) * t;

                std::vector<WallOpticLayer> wall_stack;
                wall_stack.reserve(stack.size() + 1);
                wall_stack.push_back({ stack.front()->lab, stack.front()->td, outer_width });
                if (outer_width + 1e-6 < nominal_wall_width_mm) {
                    const ParsedSlot *inner_slot = stack.back();
                    wall_stack.push_back({ inner_slot->lab, inner_slot->td, nominal_wall_width_mm - outer_width });
                }
                for (size_t wall_idx = 1; wall_idx < stack.size(); ++wall_idx)
                    wall_stack.push_back({ stack[wall_idx]->lab, stack[wall_idx]->td, nominal_wall_width_mm });

                const prusa_fdm_mixer::LAB wall_lab = predict_wall_stack_lab_variable(wall_stack);
                const double wall_error = prusa_fdm_mixer::delta_e_2000(target_lab, wall_lab);
                if (std::isfinite(wall_error) && wall_error < best_wall_error) {
                    best_wall_error = wall_error;
                    best_wall_width = outer_width;
                    best_wall_lab = wall_lab;
                }
            }

            if (!std::isfinite(best_wall_error))
                return;

            double score = best_wall_error;
            if (stack.size() > 2)
                score += 1.5 * double(stack.size() - 2);
            if (target_chroma > 18.0) {
                for (const ParsedSlot *slot : stack) {
                    if (lab_chroma(slot->lab) < 8.0)
                        score += 8.0;
                }
            }

            Recipe recipe;
            recipe.display_name = "Mixed color";
            recipe.preview_color = target_color;
            recipe.mixing_mode = 2;
            recipe.fs2_outer_wall_width_mm = best_wall_width;
            recipe.fs2_wall_slots.reserve(stack.size());
            recipe.components.reserve(stack.size());
            for (const ParsedSlot *slot : stack) {
                recipe.fs2_wall_slots.push_back(slot->slot);
                recipe.components.push_back({ slot->slot, 1 });
            }

            normalize_recipe(recipe);
            if (recipe.components.size() < 2 || recipe.fs2_wall_slots.size() < 2)
                return;

            MixSuggestion suggestion;
            suggestion.recipe = std::move(recipe);
            suggestion.wall_error = best_wall_error;
            suggestion.vertical_error = best_wall_error;
            suggestion.error = score;
            suggestion.wall_width_mm = best_wall_width;
            suggestion.nominal_wall_width_mm = nominal_wall_width_mm;
            suggestion.wall_color = lab_to_upper_hex(best_wall_lab);
            suggestion.mixed_color = suggestion.wall_color;

            const std::string key = slot_sequence_key(suggestion.recipe.fs2_wall_slots);
            auto it = best_by_wall_stack.find(key);
            if (it == best_by_wall_stack.end() || suggestion.error < it->second.error)
                best_by_wall_stack[key] = std::move(suggestion);
        };

        std::function<void(int, int)> generate_wall_slots = [&](int start, int choose) {
            if (choose == 0) {
                add_wall_stack_candidate();
                return;
            }
            for (int i = start; i <= int(parsed_slots.size()) - choose; ++i) {
                if (limit_to_one_slot_per_head) {
                    const int candidate_head = parsed_slots[size_t(i)].head;
                    bool duplicate_head = false;
                    for (const int selected_index : wall_slot_indexes) {
                        if (parsed_slots[size_t(selected_index)].head == candidate_head) {
                            duplicate_head = true;
                            break;
                        }
                    }
                    if (duplicate_head)
                        continue;
                }
                wall_slot_indexes.push_back(i);
                generate_wall_slots(i + 1, choose - 1);
                wall_slot_indexes.pop_back();
            }
        };

        const int max_wall_components = std::min<int>(3, int(parsed_slots.size()));
        for (int wall_components = 2; wall_components <= max_wall_components; ++wall_components)
            generate_wall_slots(0, wall_components);

        if (!best_by_wall_stack.empty()) {
            std::vector<MixSuggestion> suggestions;
            suggestions.reserve(best_by_wall_stack.size());
            for (auto &entry : best_by_wall_stack)
                suggestions.push_back(std::move(entry.second));

            std::sort(suggestions.begin(), suggestions.end(), [](const MixSuggestion &a, const MixSuggestion &b) {
                if (a.error != b.error)
                    return a.error < b.error;
                if (a.recipe.fs2_wall_slots.size() != b.recipe.fs2_wall_slots.size())
                    return a.recipe.fs2_wall_slots.size() < b.recipe.fs2_wall_slots.size();
                return slot_sequence_key(a.recipe.fs2_wall_slots) < slot_sequence_key(b.recipe.fs2_wall_slots);
            });

            if (suggestions.size() > max_results)
                suggestions.resize(max_results);
            return suggestions;
        }
    }

    std::map<std::string, MixSuggestion> best_by_components;

    auto add_candidate = [&](const std::vector<int> &slot_indexes, const std::vector<int> &weights) {
        int total_weight = 0;
        Recipe recipe;
        recipe.display_name = "Mixed color";
        recipe.preview_color = target_color;
        recipe.mixing_mode = mode == RecipeSuggestionMode::FullSpectrum2 ? 2 : 1;

        for (size_t i = 0; i < slot_indexes.size(); ++i) {
            const ParsedSlot &slot = parsed_slots[slot_indexes[i]];
            const int weight = weights[i];
            total_weight += weight;
            recipe.components.push_back({ slot.slot, weight });
        }

        if (total_weight <= 0)
            return;

        normalize_recipe(recipe);
        if (recipe.components.size() < 2)
            return;

        std::vector<prusa_fdm_mixer::Part> parts;
        parts.reserve(recipe.components.size());
        for (const Component &component : recipe.components) {
            auto it = std::find_if(parsed_slots.begin(), parsed_slots.end(), [&](const ParsedSlot &slot) {
                return slot.slot == component.slot;
            });
            if (it == parsed_slots.end())
                return;
            parts.push_back({ it->color, double(component.weight) / double(total_weight) });
        }

        MixSuggestion suggestion;
        suggestion.recipe = std::move(recipe);
        try {
            const prusa_fdm_mixer::RGB mixed_rgb = prusa_fdm_mixer::mix_rgb(parts);
            suggestion.mixed_color = to_upper_html_color(prusa_fdm_mixer::rgb_to_hex(mixed_rgb));
            suggestion.vertical_error = prusa_fdm_mixer::delta_e_2000(target_lab, prusa_fdm_mixer::rgb_to_lab(mixed_rgb));
            suggestion.error = suggestion.vertical_error;
        } catch (...) {
            return;
        }

        if (mode == RecipeSuggestionMode::FullSpectrum2 && !td_samples.empty()) {
            auto parsed_slot_for_slot = [&](int slot_id) -> const ParsedSlot* {
                auto it = std::find_if(parsed_slots.begin(), parsed_slots.end(), [&](const ParsedSlot &slot) {
                    return slot.slot == slot_id;
                });
                return it == parsed_slots.end() ? nullptr : &*it;
            };

            std::vector<WallOpticSlot> wall_candidates;
            wall_candidates.reserve(suggestion.recipe.components.size());
            for (const Component &component : suggestion.recipe.components) {
                const ParsedSlot *slot = parsed_slot_for_slot(component.slot);
                if (slot != nullptr && slot->has_optics)
                    wall_candidates.push_back({ slot->slot, slot->lab, slot->td, component.weight });
            }

            const std::vector<WallOpticSlot> selected_wall_stack = light_to_dark_wall_stack(std::move(wall_candidates), 3);
            if (!selected_wall_stack.empty()) {
                try {
                    double best_wall_error = std::numeric_limits<double>::max();
                    double best_wall_width = nominal_wall_width_mm;
                    prusa_fdm_mixer::LAB best_wall_lab {};

                    static constexpr int width_steps = 12;
                    for (int width_step = 0; width_step <= width_steps; ++width_step) {
                        const double t = double(width_step) / double(width_steps);
                        const double outer_width = min_wall_width_mm + (max_wall_width_mm - min_wall_width_mm) * t;

                        std::vector<WallOpticLayer> wall_stack;
                        wall_stack.reserve(selected_wall_stack.size() + 1);
                        wall_stack.push_back({ selected_wall_stack.front().lab, selected_wall_stack.front().td, outer_width });
                        if (outer_width + 1e-6 < nominal_wall_width_mm) {
                            const WallOpticSlot &inner_slot = selected_wall_stack.back();
                            wall_stack.push_back({ inner_slot.lab, inner_slot.td, nominal_wall_width_mm - outer_width });
                        }
                        for (size_t wall_idx = 1; wall_idx < selected_wall_stack.size(); ++wall_idx)
                            wall_stack.push_back({ selected_wall_stack[wall_idx].lab, selected_wall_stack[wall_idx].td, nominal_wall_width_mm });

                        const prusa_fdm_mixer::LAB wall_lab = predict_wall_stack_lab_variable(wall_stack);
                        const double wall_error = prusa_fdm_mixer::delta_e_2000(target_lab, wall_lab);
                        if (std::isfinite(wall_error) && wall_error < best_wall_error) {
                            best_wall_error = wall_error;
                            best_wall_width = outer_width;
                            best_wall_lab = wall_lab;
                        }
                    }

                    if (!std::isfinite(best_wall_error))
                        return;
                    suggestion.wall_error = best_wall_error;
                    suggestion.wall_width_mm = best_wall_width;
                    suggestion.nominal_wall_width_mm = nominal_wall_width_mm;
                    suggestion.wall_color = lab_to_upper_hex(best_wall_lab);
                    suggestion.recipe.fs2_outer_wall_width_mm = best_wall_width;
                    // Full Spectrum 2.0 models wall-depth mixing as a physical
                    // front-to-back stack: bright/transmissive color outside,
                    // progressively darker colors behind it. A dark front wall
                    // would hide brighter material behind it, so rotations are
                    // intentionally not considered here.
                    suggestion.error = suggestion.vertical_error * 0.60 + suggestion.wall_error * 0.40;
                    suggestion.mixed_color = suggestion.wall_color;
                } catch (...) {
                    return;
                }
            }
        }

        const std::string key = component_key(suggestion.recipe.components);
        auto it = best_by_components.find(key);
        if (it == best_by_components.end() || suggestion.error < it->second.error)
            best_by_components[key] = std::move(suggestion);
    };

    std::vector<int> slot_indexes;
    std::vector<int> weights;

    std::function<void(int, int, int)> generate_weights = [&](int remaining, int parts_left, int min_weight) {
        if (parts_left == 0) {
            if (remaining == 0)
                add_candidate(slot_indexes, weights);
            return;
        }
        for (int weight = min_weight; weight <= remaining - (parts_left - 1) * min_weight; ++weight) {
            weights.push_back(weight);
            generate_weights(remaining - weight, parts_left - 1, min_weight);
            weights.pop_back();
        }
    };

    auto selected_slots_use_unique_heads = [&]() {
        std::set<int> seen_heads;
        for (const int slot_index : slot_indexes) {
            const int head = parsed_slots[size_t(slot_index)].head;
            if (head <= 0)
                return false;
            if (!seen_heads.insert(head).second)
                return false;
        }
        return true;
    };

    std::function<void(int, int, int)> generate_slots = [&](int start, int choose, int target_count) {
        if (choose == 0) {
            if (limit_to_one_slot_per_head && !selected_slots_use_unique_heads())
                return;
            for (int total = target_count; total <= 8; ++total)
                generate_weights(total, target_count, 1);
            return;
        }
        for (int i = start; i <= int(parsed_slots.size()) - choose; ++i) {
            if (limit_to_one_slot_per_head) {
                const int candidate_head = parsed_slots[size_t(i)].head;
                bool duplicate_head = false;
                for (const int selected_index : slot_indexes) {
                    if (parsed_slots[size_t(selected_index)].head == candidate_head) {
                        duplicate_head = true;
                        break;
                    }
                }
                if (duplicate_head)
                    continue;
            }
            slot_indexes.push_back(i);
            generate_slots(i + 1, choose - 1, target_count);
            slot_indexes.pop_back();
        }
    };

    const int max_components = std::min<int>(4, int(parsed_slots.size()));
    for (int components = 2; components <= max_components; ++components)
        generate_slots(0, components, components);

    std::vector<MixSuggestion> suggestions;
    suggestions.reserve(best_by_components.size());
    for (auto &entry : best_by_components)
        suggestions.push_back(std::move(entry.second));

    std::sort(suggestions.begin(), suggestions.end(), [](const MixSuggestion &a, const MixSuggestion &b) {
        if (a.error != b.error)
            return a.error < b.error;
        if (a.recipe.components.size() != b.recipe.components.size())
            return a.recipe.components.size() < b.recipe.components.size();
        return component_key(a.recipe.components) < component_key(b.recipe.components);
    });

    if (suggestions.size() > max_results)
        suggestions.resize(max_results);

    return suggestions;
}

Recipe &RecipeBook::create_recipe(std::string display_name, std::vector<Component> components)
{
    Recipe recipe;
    recipe.stable_id = this->next_stable_id();
    recipe.key = make_recipe_key(recipe.stable_id);
    recipe.display_name = std::move(display_name);
    recipe.components = std::move(components);
    normalize_recipe(recipe);
    m_recipes.emplace_back(std::move(recipe));
    return m_recipes.back();
}

void RecipeBook::clear()
{
    m_recipes.clear();
    m_next_stable_id = 1;
}

Recipe *RecipeBook::find_by_key(const std::string &key)
{
    auto it = std::find_if(m_recipes.begin(), m_recipes.end(), [&](const Recipe &recipe) {
        return recipe.key == key;
    });
    return it == m_recipes.end() ? nullptr : &*it;
}

const Recipe *RecipeBook::find_by_key(const std::string &key) const
{
    auto it = std::find_if(m_recipes.begin(), m_recipes.end(), [&](const Recipe &recipe) {
        return recipe.key == key;
    });
    return it == m_recipes.end() ? nullptr : &*it;
}

Recipe *RecipeBook::find_by_stable_id(uint64_t stable_id)
{
    auto it = std::find_if(m_recipes.begin(), m_recipes.end(), [&](const Recipe &recipe) {
        return recipe.stable_id == stable_id;
    });
    return it == m_recipes.end() ? nullptr : &*it;
}

const Recipe *RecipeBook::find_by_stable_id(uint64_t stable_id) const
{
    auto it = std::find_if(m_recipes.begin(), m_recipes.end(), [&](const Recipe &recipe) {
        return recipe.stable_id == stable_id;
    });
    return it == m_recipes.end() ? nullptr : &*it;
}

int RecipeBook::hidden_tool_id_for_key(const std::string &key, int physical_slots) const
{
    const std::vector<size_t> enabled_indexes = this->enabled_recipe_indexes();
    for (size_t i = 0; i < enabled_indexes.size(); ++i) {
        const Recipe &recipe = m_recipes[enabled_indexes[i]];
        if (recipe.key == key)
            return first_hidden_tool_id(physical_slots) + int(i);
    }
    return 0;
}

Recipe *RecipeBook::recipe_from_hidden_tool_id(int tool_id, int physical_slots)
{
    const std::vector<size_t> enabled_indexes = this->enabled_recipe_indexes();
    const int index = tool_id - first_hidden_tool_id(physical_slots);
    if (index < 0 || size_t(index) >= enabled_indexes.size())
        return nullptr;
    return &m_recipes[enabled_indexes[size_t(index)]];
}

const Recipe *RecipeBook::recipe_from_hidden_tool_id(int tool_id, int physical_slots) const
{
    const std::vector<size_t> enabled_indexes = this->enabled_recipe_indexes();
    const int index = tool_id - first_hidden_tool_id(physical_slots);
    if (index < 0 || size_t(index) >= enabled_indexes.size())
        return nullptr;
    return &m_recipes[enabled_indexes[size_t(index)]];
}

std::optional<ResolvedLayerSlot> RecipeBook::resolve_layer_slot(int tool_id, int layer_index, int physical_slots) const
{
    const Recipe *recipe = this->recipe_from_hidden_tool_id(tool_id, physical_slots);
    if (recipe == nullptr)
        return std::nullopt;

    const std::vector<int> cadence = balanced_cadence_slots(*recipe, layer_index, 1);
    if (cadence.empty())
        return std::nullopt;

    const int slot = cadence.front();
    if (slot > physical_slots)
        return std::nullopt;
    return ResolvedLayerSlot { slot, head_for_slot(slot) };
}

std::optional<ResolvedLayerSlot> RecipeBook::resolve_visible_surface_slot(int tool_id,
                                                                          const std::vector<SlotColor> &slot_colors,
                                                                          int physical_slots) const
{
    const Recipe *recipe = this->recipe_from_hidden_tool_id(tool_id, physical_slots);
    if (recipe == nullptr)
        return std::nullopt;

    const int slot = visible_surface_component_slot(*recipe, slot_colors);
    if (!is_valid_slot(slot) || slot > physical_slots)
        return std::nullopt;

    return ResolvedLayerSlot { slot, head_for_slot(slot) };
}

std::vector<ResolvedLayerSlot> RecipeBook::resolve_wall_slots(int tool_id,
                                                              int layer_index,
                                                              const std::vector<SlotColor> &slot_colors,
                                                              const std::vector<TdSample> &td_samples,
                                                              double wall_width_mm,
                                                              int wall_count,
                                                              int physical_slots) const
{
    std::vector<ResolvedLayerSlot> out;

    const Recipe *recipe = this->recipe_from_hidden_tool_id(tool_id, physical_slots);
    if (recipe == nullptr)
        return out;

    if (!recipe->optical_profile.empty()) {
        if (!validate_recipe(*recipe).ok)
            return out;
        for (int slot : recipe->fs2_wall_slots) {
            if (slot > physical_slots || (!slot_colors.empty() &&
                std::none_of(slot_colors.begin(), slot_colors.end(),
                    [slot](const SlotColor &color) { return color.slot == slot; })))
                return {};
            out.push_back({slot, head_for_slot(slot)});
        }
        return out;
    }

    (void) wall_width_mm;

    wall_count = std::max(1, std::min(3, wall_count));

    auto has_slot_color = [&](int slot_id) -> bool {
        auto it = std::find_if(slot_colors.begin(), slot_colors.end(), [&](const SlotColor &slot_color) {
            return slot_color.slot == slot_id;
        });
        return it != slot_colors.end();
    };

    if (!recipe->fs2_wall_slots.empty()) {
        out.reserve(recipe->fs2_wall_slots.size());
        for (const int slot : recipe->fs2_wall_slots) {
            if (int(out.size()) >= wall_count)
                break;
            if (is_valid_slot(slot) && slot <= physical_slots && (slot_colors.empty() || has_slot_color(slot)))
                out.push_back({ slot, head_for_slot(slot) });
        }
        if (!out.empty())
            return out;
    }

    const std::vector<int> cadence = balanced_cadence_slots(*recipe, layer_index, wall_count);
    if (cadence.empty()) {
        const int visible_slot = visible_surface_component_slot(*recipe, slot_colors);
        if (is_valid_slot(visible_slot))
            out.push_back({ visible_slot, head_for_slot(visible_slot) });
        return out;
    }

    const size_t resolved_wall_count = std::min<size_t>(size_t(wall_count), cadence.size());

    std::vector<WallOpticSlot> slot_optics;
    slot_optics.reserve(slot_colors.size());
    for (const SlotColor &slot_color : slot_colors) {
        if (!is_valid_slot(slot_color.slot))
            continue;
        try {
            const prusa_fdm_mixer::LAB lab = lab_from_color_or_throw(slot_color.color);
            slot_optics.push_back({ slot_color.slot, lab, estimate_td_for_lab(lab, td_samples).value_or(0.45), 1 });
        } catch (...) {
            continue;
        }
    }

    auto optics_for_slot = [&](int slot_id) -> const WallOpticSlot* {
        auto it = std::find_if(slot_optics.begin(), slot_optics.end(), [&](const WallOpticSlot &slot) {
            return slot.slot == slot_id;
        });
        return it == slot_optics.end() ? nullptr : &*it;
    };

    std::vector<int> selected_slots;

    if (!slot_optics.empty()) {
        std::vector<WallOpticSlot> wall_candidates;
        wall_candidates.reserve(recipe->components.size());
        for (const Component &component : recipe->components) {
            const WallOpticSlot *slot = optics_for_slot(component.slot);
            if (slot == nullptr)
                continue;
            WallOpticSlot candidate = *slot;
            candidate.weight = component.weight;
            wall_candidates.push_back(candidate);
        }

        const std::vector<WallOpticSlot> selected_wall_stack =
            light_to_dark_wall_stack(std::move(wall_candidates), int(resolved_wall_count));
        selected_slots.reserve(selected_wall_stack.size());
        for (const WallOpticSlot &slot : selected_wall_stack)
            selected_slots.push_back(slot.slot);
    }

    if (selected_slots.empty()) {
        const int visible_slot = visible_surface_component_slot(*recipe, slot_colors);
        if (is_valid_slot(visible_slot))
            selected_slots.push_back(visible_slot);

        for (size_t wall = selected_slots.empty() ? 0 : 1; wall < resolved_wall_count; ++wall) {
            const int slot = cadence[wall];
            if (is_valid_slot(slot) && (slot_colors.empty() || has_slot_color(slot)))
                selected_slots.push_back(slot);
        }

        if (selected_slots.empty()) {
            const int slot = cadence.front();
            if (is_valid_slot(slot))
                selected_slots.push_back(slot);
        }
    }

    out.reserve(selected_slots.size());
    for (int slot : selected_slots) {
        if (is_valid_slot(slot) && slot <= physical_slots)
            out.push_back({ slot, head_for_slot(slot) });
    }

    return out;
}

void RecipeBook::replace_recipes(std::vector<Recipe> recipes)
{
    m_recipes = std::move(recipes);
    m_next_stable_id = 1;
    std::set<uint64_t> used_ids;

    for (Recipe &recipe : m_recipes) {
        if (recipe.stable_id == 0 || used_ids.count(recipe.stable_id) != 0)
            recipe.stable_id = m_next_stable_id;

        while (used_ids.count(recipe.stable_id) != 0)
            ++recipe.stable_id;

        normalize_recipe(recipe);
        used_ids.insert(recipe.stable_id);
        m_next_stable_id = std::max(m_next_stable_id, recipe.stable_id + 1);
    }
}

uint64_t RecipeBook::next_stable_id()
{
    return m_next_stable_id++;
}

std::vector<size_t> RecipeBook::enabled_recipe_indexes() const
{
    std::vector<size_t> indexes;
    for (size_t i = 0; i < m_recipes.size(); ++i) {
        const Recipe &recipe = m_recipes[i];
        if (recipe.enabled && !recipe.deleted)
            indexes.push_back(i);
    }
    return indexes;
}

std::string serialize_recipe_book(RecipeBook &book)
{
    std::ostringstream ss;
    ss.imbue(std::locale::classic());
    ss << std::setprecision(17);
    bool first = true;

    for (Recipe &recipe : book.recipes()) {
        normalize_recipe(recipe);

        if (!first)
            ss << ';';
        first = false;

        ss << 'u' << recipe.stable_id
           << ",e" << (recipe.enabled ? 1 : 0)
           << ",d" << (recipe.deleted ? 1 : 0)
           << ",m" << recipe.mixing_mode
           << ",w" << recipe.fs2_outer_wall_width_mm
           << ",n" << hex_encode(recipe.display_name)
           << ",p" << hex_encode(recipe.preview_color)
           << ",s";

        for (size_t i = 0; i < recipe.fs2_wall_slots.size(); ++i) {
            if (i > 0)
                ss << '|';
            ss << recipe.fs2_wall_slots[i];
        }

        if (!recipe.optical_profile.empty()) {
            ss << ",b" << int(recipe.compensate_backing) << ",o" << hex_encode(recipe.optical_profile) << ",x";
            for (size_t i = 0; i < recipe.fs2_wall_widths_mm.size(); ++i) {
                if (i > 0)
                    ss << '|';
                ss << recipe.fs2_wall_widths_mm[i];
            }
        }
        ss << ",c";

        for (size_t i = 0; i < recipe.components.size(); ++i) {
            if (i > 0)
                ss << '|';
            ss << recipe.components[i].slot << ':' << recipe.components[i].weight;
        }
    }

    return ss.str();
}

bool deserialize_recipe_book(const std::string &serialized, RecipeBook &book, std::vector<std::string> *warnings)
{
    std::vector<Recipe> loaded;
    if (serialized.empty()) {
        book.clear();
        return true;
    }

    bool ok = true;
    std::set<uint64_t> ids;
    auto reject = [&](const char *message) {
        ok = false;
        if (warnings) warnings->emplace_back(message);
    };
    for (const std::string &row : split(serialized, ';')) {
        if (row.empty())
            continue;

        Recipe recipe;
        std::set<char> fields;

        for (const std::string &token : split(row, ',')) {
            if (token.empty())
                continue;

            const char prefix = token.front();
            const std::string payload = token.substr(1);
            if (std::string("uedmwboxnpsc").find(prefix) != std::string::npos && !fields.insert(prefix).second)
                reject("Duplicate field in Full Spectrum recipe.");
            if ((prefix == 'e' || prefix == 'd' || prefix == 'b') && payload != "0" && payload != "1")
                reject("Invalid Full Spectrum recipe flag.");
            if (prefix == 'u') {
                recipe.stable_id = parse_uint64_or(payload, 0);
            } else if (prefix == 'e') {
                recipe.enabled = parse_int_or(payload, 1) != 0;
            } else if (prefix == 'd') {
                recipe.deleted = parse_int_or(payload, 0) != 0;
            } else if (prefix == 'm') {
                recipe.mixing_mode = parse_int_or(payload, -1);
                if (recipe.mixing_mode < 0 || recipe.mixing_mode > 2)
                    reject("Unknown Full Spectrum mixing mode.");
            } else if (prefix == 'w') {
                recipe.fs2_outer_wall_width_mm = parse_double_or(payload, -1.);
                if (recipe.fs2_outer_wall_width_mm < 0.)
                    reject("Invalid Full Spectrum outer wall width.");
            } else if (prefix == 'b') {
                recipe.compensate_backing = payload == "1";
            } else if (prefix == 'o') {
                if (!hex_decode(payload, recipe.optical_profile))
                    recipe.optical_profile = "invalid";
            } else if (prefix == 'x') {
                recipe.fs2_wall_widths_mm.clear();
                for (const auto &width : split(payload, '|'))
                    recipe.fs2_wall_widths_mm.push_back(parse_double_or(width, -1.0));
            } else if (prefix == 'n') {
                if (!hex_decode(payload, recipe.display_name)) {
                    ok = false;
                    if (warnings)
                        warnings->push_back("Full Spectrum recipe has invalid encoded display name.");
                }
            } else if (prefix == 'p') {
                if (!hex_decode(payload, recipe.preview_color)) {
                    ok = false;
                    if (warnings)
                        warnings->push_back("Full Spectrum recipe has invalid encoded preview color.");
                }
            } else if (prefix == 's') {
                recipe.fs2_wall_slots.clear();
                for (const std::string &slot_token : split(payload, '|')) {
                    const int slot = parse_int_or(slot_token, 0);
                    if (!is_valid_slot(slot)) reject("Invalid Full Spectrum wall slot.");
                    recipe.fs2_wall_slots.push_back(slot);
                }
            } else if (prefix == 'c') {
                recipe.components.clear();
                for (const std::string &component_token : split(payload, '|')) {
                    const size_t colon = component_token.find(':');
                    if (colon == std::string::npos) {
                        ok = false;
                        if (warnings)
                            warnings->push_back("Full Spectrum recipe component is missing a weight separator.");
                        continue;
                    }

                    const int slot = parse_int_or(component_token.substr(0, colon), 0);
                    const int weight = parse_int_or(component_token.substr(colon + 1), 0);
                    if (!is_valid_slot(slot) || weight <= 0)
                        reject("Invalid Full Spectrum component slot or weight.");
                    recipe.components.push_back({ slot, weight });
                }
            }
        }

        if (!ids.insert(recipe.stable_id).second)
            reject("Duplicate Full Spectrum recipe ID.");
        if ((fields.count('x') || fields.count('b') || fields.count('o')) && recipe.optical_profile.empty())
            reject("Missing Full Spectrum optical profile.");
        normalize_recipe(recipe);
        const ValidationResult validation = validate_recipe(recipe);
        if (!validation.ok) {
            ok = false;
            if (warnings) {
                for (const std::string &error : validation.errors)
                    warnings->push_back("Full Spectrum recipe rejected: " + error);
            }
            continue;
        }

        loaded.emplace_back(std::move(recipe));
    }

    // Paint states reference positions in the enabled list. Dropping even one
    // invalid row would silently recolor the rest of the painted model.
    if (!ok) return false;
    book.replace_recipes(std::move(loaded));
    return true;
}

} // namespace Rainbow16FullSpectrum

} // namespace Slic3r
