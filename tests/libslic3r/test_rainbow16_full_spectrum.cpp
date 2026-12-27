#include <catch2/catch_all.hpp>

#include "libslic3r/Rainbow16FullSpectrum.hpp"
#include "libslic3r/prusa_fdm_mixer.hpp"

#include "libslic3r/PrismFlowSlots.hpp"

#include <locale>
#include <map>
#include <set>

using namespace Slic3r::Rainbow16FullSpectrum;

TEST_CASE("Rainbow16 Full Spectrum keeps physical slots and hidden recipes separate", "[Rainbow16FullSpectrum]")
{
    REQUIRE(physical_slot_count == 16);
    REQUIRE(first_hidden_tool_id() == 17);
    REQUIRE_FALSE(is_hidden_tool_id(16));
    REQUIRE(is_hidden_tool_id(17));
}

TEST_CASE("Rainbow16 Full Spectrum maps slots to four heads", "[Rainbow16FullSpectrum]")
{
    REQUIRE(head_for_slot(1) == 1);
    REQUIRE(head_for_slot(4) == 1);
    REQUIRE(head_for_slot(5) == 2);
    REQUIRE(head_for_slot(8) == 2);
    REQUIRE(head_for_slot(9) == 3);
    REQUIRE(head_for_slot(12) == 3);
    REQUIRE(head_for_slot(13) == 4);
    REQUIRE(head_for_slot(16) == 4);
    REQUIRE(head_for_slot(0) == 0);
    REQUIRE(head_for_slot(17) == 0);
}

TEST_CASE("Rainbow16 Full Spectrum resolves hidden recipes to balanced real slots per layer", "[Rainbow16FullSpectrum]")
{
    RecipeBook book;
    Recipe &recipe = book.create_recipe("Warm orange", { { 1, 2 }, { 6, 1 } });

    const ValidationResult validation = validate_recipe(recipe);
    REQUIRE(validation.ok);

    const int hidden_tool = book.hidden_tool_id_for_key(recipe.key);
    REQUIRE(hidden_tool == 17);

    const auto layer0 = book.resolve_layer_slot(hidden_tool, 0);
    const auto layer1 = book.resolve_layer_slot(hidden_tool, 1);
    const auto layer2 = book.resolve_layer_slot(hidden_tool, 2);
    const auto layer3 = book.resolve_layer_slot(hidden_tool, 3);

    REQUIRE(layer0.has_value());
    REQUIRE(layer1.has_value());
    REQUIRE(layer2.has_value());
    REQUIRE(layer3.has_value());

    REQUIRE(layer0->slot == 1);
    REQUIRE(layer1->slot == 6);
    REQUIRE(layer2->slot == 1);
    REQUIRE(layer3->slot == 1);

    REQUIRE(layer0->head == 1);
    REQUIRE(layer1->head == 2);
}

TEST_CASE("Rainbow16 Full Spectrum balanced cadence avoids equal-weight color blocks", "[Rainbow16FullSpectrum]")
{
    RecipeBook book;
    Recipe &recipe = book.create_recipe("Pink violet", { { 2, 3 }, { 7, 3 } });

    const int hidden_tool = book.hidden_tool_id_for_key(recipe.key);

    REQUIRE(book.resolve_layer_slot(hidden_tool, 0)->slot == 2);
    REQUIRE(book.resolve_layer_slot(hidden_tool, 1)->slot == 7);
    REQUIRE(book.resolve_layer_slot(hidden_tool, 2)->slot == 2);
    REQUIRE(book.resolve_layer_slot(hidden_tool, 3)->slot == 7);
    REQUIRE(book.resolve_layer_slot(hidden_tool, 4)->slot == 2);
    REQUIRE(book.resolve_layer_slot(hidden_tool, 5)->slot == 7);
}

TEST_CASE("Rainbow16 Full Spectrum resolves visible surfaces to the component closest to the target", "[Rainbow16FullSpectrum]")
{
    RecipeBook book;
    Recipe &recipe = book.create_recipe("Light orange", { { 2, 3 }, { 5, 1 } });
    recipe.preview_color = "#F28C28";

    const int hidden_tool = book.hidden_tool_id_for_key(recipe.key);
    const auto cadence_tint_layer = book.resolve_layer_slot(hidden_tool, 2);
    const auto visible_surface = book.resolve_visible_surface_slot(hidden_tool, {
        { 2, "#F28C28" },
        { 5, "#FFFF00" }
    });

    REQUIRE(cadence_tint_layer.has_value());
    REQUIRE(cadence_tint_layer->slot == 5);

    REQUIRE(visible_surface.has_value());
    REQUIRE(visible_surface->slot == 2);
    REQUIRE(visible_surface->head == 1);
}

TEST_CASE("Rainbow16 Full Spectrum visible surface fallback uses the strongest component", "[Rainbow16FullSpectrum]")
{
    RecipeBook book;
    Recipe &recipe = book.create_recipe("Fallback visible color", { { 3, 1 }, { 8, 4 } });

    const int hidden_tool = book.hidden_tool_id_for_key(recipe.key);
    const auto visible_surface = book.resolve_visible_surface_slot(hidden_tool);

    REQUIRE(visible_surface.has_value());
    REQUIRE(visible_surface->slot == 8);
    REQUIRE(visible_surface->head == 2);
}

TEST_CASE("Rainbow16 Full Spectrum normalizes duplicate components without leaving invalid slots", "[Rainbow16FullSpectrum]")
{
    Recipe recipe;
    recipe.stable_id = 42;
    recipe.components = { { 3, 1 }, { 3, 2 }, { 99, 7 }, { 10, 0 }, { 12, 1 } };

    normalize_recipe(recipe);

    REQUIRE(recipe.key == "fs_42");
    REQUIRE(recipe.components.size() == 2);
    REQUIRE(recipe.components[0].slot == 3);
    REQUIRE(recipe.components[0].weight == 3);
    REQUIRE(recipe.components[1].slot == 12);
    REQUIRE(recipe.components[1].weight == 1);
    REQUIRE(validate_recipe(recipe).ok);
}

TEST_CASE("Rainbow16 Full Spectrum rejects single-slot recipes", "[Rainbow16FullSpectrum]")
{
    Recipe recipe;
    recipe.stable_id = 9;
    recipe.components = { { 4, 1 } };
    normalize_recipe(recipe);

    const ValidationResult validation = validate_recipe(recipe);
    REQUIRE_FALSE(validation.ok);
    REQUIRE_FALSE(validation.errors.empty());
}

TEST_CASE("Rainbow16 Full Spectrum serializes recipes without exposing hidden tool IDs", "[Rainbow16FullSpectrum]")
{
    RecipeBook book;
    Recipe &recipe = book.create_recipe("V02 Warm Orange", { { 2, 1 }, { 4, 2 } });
    recipe.preview_color = "#F57C00";

    std::string serialized = serialize_recipe_book(book);
    REQUIRE_FALSE(serialized.empty());
    // Encoded names can contain the digits 17. Check the physical slot fields.
    REQUIRE(serialized.find(",s,c2:1|4:2") != std::string::npos);

    RecipeBook loaded;
    std::vector<std::string> warnings;
    REQUIRE(deserialize_recipe_book(serialized, loaded, &warnings));
    REQUIRE(warnings.empty());
    REQUIRE(loaded.recipes().size() == 1);

    const Recipe &loaded_recipe = loaded.recipes().front();
    REQUIRE(loaded_recipe.stable_id == recipe.stable_id);
    REQUIRE(loaded_recipe.key == recipe.key);
    REQUIRE(loaded_recipe.display_name == "V02 Warm Orange");
    REQUIRE(loaded_recipe.preview_color == "#F57C00");
    REQUIRE(loaded_recipe.components.size() == 2);
    REQUIRE(loaded_recipe.components[0].slot == 2);
    REQUIRE(loaded_recipe.components[0].weight == 1);
    REQUIRE(loaded_recipe.components[1].slot == 4);
    REQUIRE(loaded_recipe.components[1].weight == 2);
}

TEST_CASE("Rainbow16 Full Spectrum rejects serialized recipes using slots outside 1-16", "[Rainbow16FullSpectrum]")
{
    RecipeBook loaded;
    std::vector<std::string> warnings;

    REQUIRE_FALSE(deserialize_recipe_book("u1,e1,d0,n426164,p234646464646,c1:1|17:1", loaded, &warnings));
    REQUIRE(loaded.recipes().empty());
    REQUIRE_FALSE(warnings.empty());
}

TEST_CASE("Rainbow16 Full Spectrum suggestions can limit mixes to one slot per head", "[Rainbow16FullSpectrum]")
{
    const std::vector<SlotColor> colors = {
        { 1, "#FF0000" }, { 2, "#00FF00" }, { 5, "#0000FF" }, { 9, "#FFFF00" }
    };

    const std::vector<MixSuggestion> suggestions = suggest_recipes_for_color("#808000", colors, 8, true);
    REQUIRE_FALSE(suggestions.empty());

    for (const MixSuggestion &suggestion : suggestions) {
        std::set<int> heads;
        for (const Component &component : suggestion.recipe.components)
            REQUIRE(heads.insert(head_for_slot(component.slot)).second);
    }
}

TEST_CASE("Rainbow16 Full Spectrum suggestions use calibrated FDM color mixing", "[Rainbow16FullSpectrum]")
{
    const std::vector<SlotColor> colors = {
        { 1, "#009BC3" },
        { 5, "#F6B921" }
    };

    const std::vector<MixSuggestion> suggestions = suggest_recipes_for_color("#519E5F", colors, 1, true);

    REQUIRE(suggestions.size() == 1);
    REQUIRE(suggestions.front().mixed_color == "#519E5F");
    REQUIRE(suggestions.front().error < 1.0);
    REQUIRE(suggestions.front().recipe.components.size() == 2);
    REQUIRE(suggestions.front().recipe.components[0].slot == 1);
    REQUIRE(suggestions.front().recipe.components[0].weight == 1);
    REQUIRE(suggestions.front().recipe.components[1].slot == 5);
    REQUIRE(suggestions.front().recipe.components[1].weight == 1);
}

TEST_CASE("Rainbow16 Full Spectrum 2.0 wall prediction uses TD as rear color transmission", "[Rainbow16FullSpectrum]")
{
    const std::vector<TdSample> opaque_front = {
        { "white", "", "", "#FFFFFF", 100.0, 0.0, 0.0, 0.20 },
        { "black", "", "", "#000000",   0.0, 0.0, 0.0, 0.20 }
    };
    const std::vector<TdSample> translucent_front = {
        { "white", "", "", "#FFFFFF", 100.0, 0.0, 0.0, 10.0 },
        { "black", "", "", "#000000",   0.0, 0.0, 0.0, 0.20 }
    };

    const std::string opaque_prediction = predict_wall_stack_color({ "#FFFFFF", "#000000" }, opaque_front, 0.42);
    const std::string translucent_prediction = predict_wall_stack_color({ "#FFFFFF", "#000000" }, translucent_front, 0.42);

    REQUIRE_FALSE(opaque_prediction.empty());
    REQUIRE_FALSE(translucent_prediction.empty());

    const double opaque_l = prusa_fdm_mixer::rgb_to_lab(prusa_fdm_mixer::hex_to_rgb(opaque_prediction)).L;
    const double translucent_l = prusa_fdm_mixer::rgb_to_lab(prusa_fdm_mixer::hex_to_rgb(translucent_prediction)).L;

    REQUIRE(translucent_l < opaque_l);
}

TEST_CASE("Rainbow16 Full Spectrum 2.0 suggestions expose wall-depth score", "[Rainbow16FullSpectrum]")
{
    const std::vector<SlotColor> colors = {
        { 1, "#FFFFFF" },
        { 5, "#000000" }
    };
    const std::vector<TdSample> td_samples = {
        { "white", "", "", "#FFFFFF", 100.0, 0.0, 0.0, 8.0 },
        { "black", "", "", "#000000",   0.0, 0.0, 0.0, 0.20 }
    };

    const std::vector<MixSuggestion> suggestions = suggest_recipes_for_color(
        "#808080", colors, 1, true, RecipeSuggestionMode::FullSpectrum2, td_samples);

    REQUIRE(suggestions.size() == 1);
    REQUIRE_FALSE(suggestions.front().wall_color.empty());
    REQUIRE(suggestions.front().wall_error > 0.0);
    REQUIRE(suggestions.front().vertical_error > 0.0);
}

TEST_CASE("Designed PETG preserves explicit physical slots and widths", "[Rainbow16FullSpectrum]")
{
    const std::vector<int> slots{15, 2, 10, 8};
    auto mixes = suggest_designed_cmy_recipes("#262626", slots, .24, .60, .42, true);
    REQUIRE(mixes.size() == 4);
    Recipe r = mixes.front().recipe;
    REQUIRE(r.fs2_wall_slots == slots);
    REQUIRE(r.fs2_wall_widths_mm.size() == 4);
    r.stable_id = 1;
    r.key = make_recipe_key(1);
    RecipeBook book, restored;
    book.replace_recipes({r});
    REQUIRE(deserialize_recipe_book(serialize_recipe_book(book), restored));
    REQUIRE(restored.recipes().at(0).fs2_wall_widths_mm == r.fs2_wall_widths_mm);
    auto walls = restored.resolve_wall_slots(17, 0);
    REQUIRE(walls.size() == 4);
    for (size_t i=0; i<walls.size(); ++i) {
        CHECK(walls[i].slot == slots[i]);
        CHECK(walls[i].head == head_for_slot(slots[i]));
    }
    CHECK(restored.resolve_wall_slots(17,0,{{2,"#FFFFFF"}}).empty());
    CHECK(suggest_designed_cmy_recipes("#FFFFFF",{1,1,9,13},.24,.6,.42,false).empty());
    CHECK(suggest_designed_cmy_recipes("#FFFFFF",{1,2,3,4},.24,.6,.42,true).empty());
    auto light = suggest_designed_cmy_recipes("#FFFFAA",slots,.24,.6,.42,true);
    REQUIRE_FALSE(light.empty());
    CHECK(light.front().recipe.fs2_wall_slots.size() == 2);
    r.fs2_wall_widths_mm.pop_back();
    CHECK_FALSE(validate_recipe(r).ok);
}

#include "libslic3r/GCode/PrismFlowScheduler.hpp"

TEST_CASE("Designed CMY walls preserve PrismFlow sources and tower constraint", "[Rainbow16FullSpectrum][PrismFlowScheduler]")
{
    namespace PF = Slic3r::PrismFlow;
    auto mixes = suggest_designed_cmy_recipes("#262626", {15,2,10,8}, .24,.60,.42,true);
    REQUIRE_FALSE(mixes.empty());
    Recipe recipe = mixes.front().recipe;
    recipe.stable_id = 1;
    recipe.key = make_recipe_key(1);
    RecipeBook book;
    book.replace_recipes({recipe});
    std::array<std::vector<unsigned>, PF::head_count> required;
    PF::SchedulerState start;
    start.loaded_source = {1,7,9,14};
    for (const auto &wall : book.resolve_wall_slots(17,0))
        required.at(wall.head-1).push_back(unsigned(wall.slot-1));
    PF::SchedulerPlan plan;
    const std::vector<unsigned> white{7};
    REQUIRE(PF::plan_layer(start,required,{},plan,&white));
    REQUIRE(plan.order.size()==4);
    CHECK(plan.cfs_changes==0);
    CHECK(plan.order.back().source==7);
    for (const auto &step : plan.order)
        CHECK(start.loaded_source.at(step.head)==step.source);
}

TEST_CASE("Invalid rows leave all painted recipe IDs intact", "[Rainbow16FullSpectrum]")
{
    RecipeBook book;
    REQUIRE(deserialize_recipe_book("u1,c1:1|9:1;u2,c5:2|13:1", book));
    const auto saved = serialize_recipe_book(book);
    const std::string first = "u1,c1:1|9:1;";
    for (const char *bad : {"u2,c1:1|5:1|17:2", "u2,c1:1|5:1|2:0", "u2,c1:1",
                             "u2,s0|5,c1:1|5:1", "u2,wbad,c1:1|5:1", "u2,b1,c1:1|5:1",
                             "u2,m5,c1:1|9:2", "u1,c2:1|8:1", "u2,e2,c2:1|8:1"}) {
        std::vector<std::string> warnings;
        INFO(bad);
        CHECK_FALSE(deserialize_recipe_book(first + bad, book, &warnings));
        CHECK_FALSE(warnings.empty());
        CHECK(serialize_recipe_book(book) == saved);
        REQUIRE(book.recipe_from_hidden_tool_id(18) != nullptr);
        CHECK(book.recipe_from_hidden_tool_id(18)->stable_id == 2);
    }
}

TEST_CASE("Recipe decimals round-trip in a comma-decimal locale", "[Rainbow16FullSpectrum]")
{
    struct Comma : std::numpunct<char> {
        char do_decimal_point() const override { return ','; }
    };
    struct RestoreLocale {
        std::locale saved;
        ~RestoreLocale() { std::locale::global(saved); }
    } guard;
    std::locale::global(std::locale(guard.saved, new Comma));
    RecipeBook book, restored;
    auto &recipe = book.create_recipe("CMY", {{1,1}, {5,2}});
    recipe.fs2_outer_wall_width_mm = .375;
    auto text = serialize_recipe_book(book);
    CHECK(text.find("w0.375,") != std::string::npos);
    REQUIRE(deserialize_recipe_book(text, restored));
    CHECK(restored.recipes().at(0).fs2_outer_wall_width_mm == .375);
}

TEST_CASE("Cadence handles large weights without allocating a cycle", "[Rainbow16FullSpectrum]")
{
    RecipeBook book;
    REQUIRE(deserialize_recipe_book("u1,c1:2147483647|5:2147483647", book));
    for (int i = 0; i < 10; ++i) {
        auto slot = book.resolve_layer_slot(17, i);
        REQUIRE(slot);
        CHECK(slot->slot == ((i % 2) ? 5 : 1));
    }
    REQUIRE(deserialize_recipe_book("u1,c1:1|5:1|9:1", book));
    auto walls = book.resolve_wall_slots(17, 2);
    REQUIRE(walls.size() == 3);
    CHECK(walls[1].slot == 1);
    CHECK(walls[2].slot == 5);
}

TEST_CASE("Suggestions respect actual heads and available CMYW slots", "[Rainbow16FullSpectrum]")
{
    DesignConstraints opts;
    opts.inventory = {{1, "#00FFFF", 2}, {5, "#FF00FF", 2}, {9, "#FFFF00", 3}, {13, "#FFFFFF", 4}};
    for (auto mode : {RecipeSuggestionMode::FullSpectrum1, RecipeSuggestionMode::FullSpectrum2}) {
        auto mixes = suggest_recipes_for_color("#4040FF", opts.inventory, 10, true, mode);
        REQUIRE_FALSE(mixes.empty());
        for (const auto &mix : mixes) {
            std::set<int> heads;
            for (const auto &part : mix.recipe.components)
                CHECK(heads.insert(opts.inventory.at((part.slot-1)/4).head).second);
        }
    }
    auto mixes = suggest_designed_cmy_recipes("#262626", {1,5,9,13}, .24,.60,.42,true,4,opts);
    REQUIRE_FALSE(mixes.empty());
    for (const auto &mix : mixes) {
        std::set<int> heads;
        for (int slot : mix.recipe.fs2_wall_slots)
            CHECK(heads.insert(opts.inventory.at((slot-1)/4).head).second);
    }
    opts.inventory.pop_back();
    CHECK(suggest_designed_cmy_recipes("#262626", {1,5,9,13}, .24,.60,.42,false,4,opts).empty());
}

TEST_CASE("Separate compensation is feasible before ranking suggestions", "[Rainbow16FullSpectrum]")
{
    const auto width = compensation_width_mm(.32, .20, .24, .60);
    REQUIRE(width);
    CHECK(*width == Catch::Approx(.3629203673));
    CHECK_FALSE(compensation_width_mm(.1, .2, .24, .60));
    CHECK_FALSE(compensation_width_mm(.6, .2, .24, .60));
    CHECK(compensation_width_mm(-.01, .2, .24, .60).value() == 0.);
    DesignConstraints opts;
    opts.compensate = true;
    opts.nominal_width_mm = .42;
    auto mixes = suggest_designed_cmy_recipes("#FFFFAA", {1,5,9,13}, .24,.60,.42,true,4,opts);
    REQUIRE(mixes.size() == 4);
    for (const auto &mix : mixes) {
        CHECK(mix.recipe.compensate_backing);
        CHECK(mix.recipe.fs2_wall_widths_mm.back() == .42);
        double missing = 0.;
        for (double width : mix.recipe.fs2_wall_widths_mm)
            missing += .42 - width;
        CHECK(compensation_width_mm(missing, .2, .24, .6).has_value());
    }
    opts.nominal_width_mm = 1.2;
    CHECK(suggest_designed_cmy_recipes("#AAAAAA", {1,5,9,13}, .24,.60,.42,true,4,opts).empty());
}

TEST_CASE("PrismFlow distinguishes missing lanes and empty trays", "[PrismFlowScheduler]")
{
    namespace PS = Slic3r::PrismSlots;
    struct Tray {
        int head;
        bool exists = true;
        bool placeholder = false;
        bool has(const std::string &) const { return true; }
        int opt_int(const std::string &) const { return head; }
        bool opt_bool(const std::string &key, unsigned) const {
            return key == "filament_exist" ? exists : placeholder;
        }
    };
    std::map<int, Tray> trays{{0,{4}}, {4,{3,false}}, {8,{2,true,true}}, {12,{1}}};
    const auto layout = PS::read(trays);
    REQUIRE(layout.complete());
    CHECK(PS::available(layout, trays, 0));
    CHECK_FALSE(PS::available(layout, trays, 1));
    CHECK_FALSE(PS::available(layout, trays, 4));
    CHECK_FALSE(PS::available(layout, trays, 8));
    CHECK(PS::available(layout, trays, 12));
    CHECK(PS::available({}, trays, 1));
    trays.at(0).head = 5;
    CHECK_FALSE(PS::read(trays).complete());
    trays.at(0).head = -1;
    CHECK_FALSE(PS::read(trays).complete());

    const std::vector<int> saved{4,4,4,4,3,3,3,3,2,2,2,2,1,1,1,1};
    CHECK(PS::routing({}, 16, saved, true) == saved);
    CHECK(PS::routing({}, 16, saved, false).at(0) == 1);
    CHECK(PS::routing(layout, 16, saved, true).at(0) == 4);
    CHECK(PS::routing({}, 16, std::vector<int>(16,1), true).at(15) == 4);
    auto invalid = saved;
    invalid[0] = 8;
    CHECK(PS::routing({}, 16, invalid, true).at(0) == 1);
}

TEST_CASE("CMYW uses the physical nozzle of each color and the extra backing bead", "[Rainbow16FullSpectrum]")
{
    DesignConstraints options;
    options.nozzle_diameters_mm = {.4, .4, .6, .6};
    const std::vector<int> slots{1,5,9,13};
    CHECK(suggest_designed_cmy_recipes("#262626", slots, .24, .60, .30, true, 4, options).empty());
    const auto mixes = suggest_designed_cmy_recipes("#262626", slots, .24, .60, .68, true, 4, options);
    REQUIRE(mixes.size() == 4);
    for (const auto &mix : mixes) {
        const auto &r = mix.recipe;
        CHECK(r.fs2_wall_widths_mm.back() == .68);
        for (size_t i = 0; i < r.fs2_wall_slots.size(); ++i) {
            const double nozzle = r.fs2_wall_slots[i] >= 9 ? .6 : .4;
            CHECK(wall_width_limits(nozzle, .42).contains(r.fs2_wall_widths_mm[i]));
        }
    }
    options.inventory = {{1, "#00FFFF", 4}, {5, "#FF00FF", 2}, {9, "#FFFF00", 3}, {13, "#FFFFFF", 1}};
    CHECK(suggest_designed_cmy_recipes("#262626", slots, .24, .6, .68, true, 4, options).empty());
    CHECK_FALSE(suggest_designed_cmy_recipes("#262626", slots, .24, .6, .30, true, 4, options).empty());
    CHECK_FALSE(compensation_width_mm(.24, .2, .36, .90));
    CHECK(compensation_width_mm(.24, .2, .24, .60).has_value());
}
