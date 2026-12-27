#ifndef slic3r_Rainbow16FullSpectrum_hpp_
#define slic3r_Rainbow16FullSpectrum_hpp_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r {

namespace Rainbow16FullSpectrum {

static constexpr int physical_slot_count = 16;
static constexpr int head_count = 4;
static constexpr int slots_per_head = 4;

bool is_valid_slot(int one_based_slot);
int head_for_slot(int one_based_slot);
int first_hidden_tool_id(int physical_slots = physical_slot_count);
bool is_hidden_tool_id(int tool_id, int physical_slots = physical_slot_count);

struct Component
{
    int slot = 1; // 1-based Rainbow16 physical slot.
    int weight = 1;
};

struct Recipe
{
    uint64_t stable_id = 0;
    std::string key;
    std::string display_name;
    std::string preview_color;
    std::vector<Component> components;
    // 0 = inherit project mode, 1 = force Full Spectrum 1.0, 2 = force Full Spectrum 2.0.
    int mixing_mode = 0;
    // Full Spectrum 2.0 wall stack, front-to-back. Empty means derive from components.
    std::vector<int> fs2_wall_slots;
    // Full Spectrum 2.0 optical outer wall width. 0 means use the current nominal wall width.
    double fs2_outer_wall_width_mm = 0.0;
    // Explicit, front-to-back material bands for the designed PETG CMY + W profile.
    // Empty preserves the existing Full Spectrum recipe format and behavior.
    std::vector<double> fs2_wall_widths_mm;
    std::string optical_profile;
    bool compensate_backing = false;
    bool enabled = true;
    bool deleted = false;
};

struct ValidationResult
{
    bool ok = true;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
};

struct ResolvedLayerSlot
{
    int slot = 0;
    int head = 0;
};

struct SlotColor
{
    int slot = 1;
    std::string color;
    int head = 0; // 1-based when known. Zero uses the legacy Rainbow16 grouping.
    int effective_head() const { return head == 0 ? head_for_slot(slot) : head; }
};

enum class RecipeSuggestionMode
{
    FullSpectrum1,
    FullSpectrum2
};

struct TdSample
{
    std::string id;
    std::string manufacturer;
    std::string color_name;
    std::string hex_color;
    double lab_l = 0.0;
    double lab_a = 0.0;
    double lab_b = 0.0;
    double td = 0.0;
};

struct MixSuggestion
{
    Recipe recipe;
    std::string mixed_color;
    double error = 0.0;
    double vertical_error = 0.0;
    double wall_error = 0.0;
    double wall_width_mm = 0.0;
    double nominal_wall_width_mm = 0.0;
    std::string wall_color;
};

std::string make_recipe_key(uint64_t stable_id);
void normalize_recipe(Recipe &recipe);
ValidationResult validate_recipe(const Recipe &recipe);
std::vector<MixSuggestion> suggest_recipes_for_color(const std::string &target_color,
                                                     const std::vector<SlotColor> &slot_colors,
                                                     size_t max_results = 4,
                                                     bool limit_to_one_slot_per_head = false,
                                                     RecipeSuggestionMode mode = RecipeSuggestionMode::FullSpectrum1,
                                                     const std::vector<TdSample> &td_samples = {},
                                                     double nominal_wall_width_mm = 0.42,
                                                     double min_wall_width_mm = 0.0,
                                                     double max_wall_width_mm = 0.0);

std::vector<TdSample> load_filamentcolors_xyz_td_cache(const std::string &path = {});
std::optional<double> estimate_td_for_color(const std::string &color, const std::vector<TdSample> &td_samples);
std::string predict_wall_stack_color(const std::vector<std::string> &front_to_back_colors,
                                     const std::vector<TdSample> &td_samples,
                                     double wall_width_mm = 0.42);

// Zero means the requested walls already fill the stack. A missing value
// means a single extra bead would be outside the nozzle's printable range.
std::optional<double> compensation_width_mm(double missing_mm, double layer_height_mm,
                                             double min_width_mm, double max_width_mm);

struct WallWidthLimits
{
    double min_mm;
    double max_mm;
    bool contains(double width) const { return width >= min_mm - 1e-6 && width <= max_mm + 1e-6; }
};

WallWidthLimits wall_width_limits(double nozzle_mm, double nominal_mm);

struct DesignConstraints
{
    std::vector<SlotColor> inventory;
    bool compensate = false;
    double nominal_width_mm = 0.42;
    double layer_height_mm = 0.20;
    std::vector<double> nozzle_diameters_mm; // indexed by physical head, not global slot
};

// Slot roles are explicitly assigned by the user, never inferred from RGB or head number.
// Slots are ordered C, M, Y, W. Spectra are unmeasured design targets.
std::vector<MixSuggestion> suggest_designed_cmy_recipes(const std::string &target_color,
    const std::vector<int> &cmyw_slots, double min_width_mm, double max_width_mm,
    double white_width_mm, bool limit_to_one_slot_per_head, size_t max_results = 4,
    const DesignConstraints &constraints = {});

class RecipeBook
{
public:
    Recipe &create_recipe(std::string display_name, std::vector<Component> components);
    void clear();

    Recipe *find_by_key(const std::string &key);
    const Recipe *find_by_key(const std::string &key) const;
    Recipe *find_by_stable_id(uint64_t stable_id);
    const Recipe *find_by_stable_id(uint64_t stable_id) const;

    int hidden_tool_id_for_key(const std::string &key, int physical_slots = physical_slot_count) const;
    Recipe *recipe_from_hidden_tool_id(int tool_id, int physical_slots = physical_slot_count);
    const Recipe *recipe_from_hidden_tool_id(int tool_id, int physical_slots = physical_slot_count) const;

    std::optional<ResolvedLayerSlot> resolve_layer_slot(int tool_id, int layer_index, int physical_slots = physical_slot_count) const;
    std::optional<ResolvedLayerSlot> resolve_visible_surface_slot(int tool_id,
                                                                  const std::vector<SlotColor> &slot_colors = {},
                                                                  int physical_slots = physical_slot_count) const;
    std::vector<ResolvedLayerSlot> resolve_wall_slots(int tool_id,
                                                      int layer_index,
                                                      const std::vector<SlotColor> &slot_colors = {},
                                                      const std::vector<TdSample> &td_samples = {},
                                                      double wall_width_mm = 0.42,
                                                      int wall_count = 3,
                                                      int physical_slots = physical_slot_count) const;
    void replace_recipes(std::vector<Recipe> recipes);

    const std::vector<Recipe> &recipes() const { return m_recipes; }
    std::vector<Recipe> &recipes() { return m_recipes; }

private:
    uint64_t next_stable_id();
    std::vector<size_t> enabled_recipe_indexes() const;

private:
    std::vector<Recipe> m_recipes;
    uint64_t m_next_stable_id = 1;
};

std::string serialize_recipe_book(RecipeBook &book);
bool deserialize_recipe_book(const std::string &serialized, RecipeBook &book, std::vector<std::string> *warnings = nullptr);

} // namespace Rainbow16FullSpectrum

} // namespace Slic3r

#endif // slic3r_Rainbow16FullSpectrum_hpp_
