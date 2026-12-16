// The Pets plugin's page: the character's whole collection, with each pet's level,
// its souls and those left, and what the overlay and the shop's counts show.

#include "app/ui/views.hpp"

#include "app/pets_view.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/page.hpp"
#include "app/ui/table.hpp"
#include "app/ui/widgets.hpp"

#ifdef HAVE_IMGUI
#include "game/pet_names.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>
#endif

namespace aion2::app::ui {

#ifdef HAVE_IMGUI

namespace {

struct PetRow {
    uint32_t id{0};
    std::string name;
    std::string other_name;
    pets::PetProgress progress;
};

/// Every pet the game names, and any other the character has, the closest to its last
/// level first; those at it go last.
std::vector<PetRow> collection(const pets::PetSnapshot& p, bool spanish) {
    std::vector<PetRow> rows;
    rows.reserve(game::all_pets().size());
    for (const game::PetName& pet : game::all_pets()) {
        rows.push_back({pet.id, spanish ? pet.spanish : pet.english, spanish ? pet.english : pet.spanish,
                        pets::progress_of(p.book, pet.id)});
    }
    for (const auto& [id, progress] : p.book) {
        if (game::find_pet(id) == nullptr) rows.push_back({id, pet_name(id, spanish), {}, progress});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const PetRow& a, const PetRow& b) {
        if (a.progress.maxed() != b.progress.maxed()) return b.progress.maxed();
        if (a.progress.total() != b.progress.total()) return a.progress.total() > b.progress.total();
        return a.name < b.name;
    });
    return rows;
}

bool in_filter(const pets::PetProgress& p, PetFilter filter) {
    const bool started = p.total() != 0;
    switch (filter) {
        case PetFilter::All: return true;
        case PetFilter::InProgress: return started && !p.maxed();
        case PetFilter::Maxed: return p.maxed();
        case PetFilter::NotStarted: return !started;
    }
    return true;
}

void pet_figures(const pets::PetSnapshot& p, const std::vector<PetRow>& rows) {
    size_t maxed = 0;
    size_t started = 0;
    uint64_t left = 0;
    for (const PetRow& r : rows) {
        maxed += r.progress.maxed() ? 1 : 0;
        started += in_filter(r.progress, PetFilter::InProgress) ? 1 : 0;
        left += r.progress.to_max();
    }
    const std::string maxed_text = p.known ? std::to_string(maxed) : std::string("-");
    const std::string maxed_note = "of " + std::to_string(rows.size()) + " pets";
    const std::string started_text = p.known ? std::to_string(started) : std::string("-");
    const std::string left_text = p.known ? std::to_string(left) : std::string("-");
    const std::string gained = std::to_string(p.souls_gained);
    const StatTileSpec tiles[] = {
        {"##tile_pets_max", ICON_PAW, "AT MAX LEVEL", maxed_text.c_str(), colors::TextPrimary, maxed_note.c_str(),
         colors::Success},
        {"##tile_pets_started", ICON_TRENDING, "IN PROGRESS", started_text.c_str(), colors::TextPrimary,
         "with souls, below MAX", colors::Accent},
        {"##tile_pets_left", ICON_HOURGLASS, "SOULS LEFT", left_text.c_str(), colors::TextPrimary, "to max every pet",
         colors::Gold},
        {"##tile_pets_gained", ICON_SPARKLE, "SOULS GOT", gained.c_str(), colors::TextPrimary, "this session",
         colors::Violet},
    };
    const char* const tooltips[] = {
        "Pets at level 3. Each takes 105 souls: 5, then 25, then 75.",
        "Pets with some souls that are not at level 3 yet.",
        "Every soul still missing, over all the pets.",
        "Souls that came in since you entered the world, from kills and from the shop.",
    };
    stat_tile_row(tiles, std::size(tiles), tooltips);
    ImGui::Dummy(ImVec2(0.0f, m(metrics::Gutter)));
}

void filter_row(AppViewState& state) {
    char search[64] = {};
    std::snprintf(search, sizeof(search), "%s", state.pet_search.c_str());
    ImGui::SetNextItemWidth(std::min(m(280.0f), ImGui::GetContentRegionAvail().x));
    if (ImGui::InputTextWithHint("##pets_search", ICON_SEARCH " Search by name", search, sizeof(search))) {
        state.pet_search = search;
    }
    const struct {
        const char* label;
        PetFilter filter;
    } filters[] = {{"All", PetFilter::All},
                   {"In progress", PetFilter::InProgress},
                   {"At MAX", PetFilter::Maxed},
                   {"Not started", PetFilter::NotStarted}};
    for (const auto& f : filters) {
        same_line_if_room(toggle_chip_width(f.label), m(8.0f));
        bool on = state.pet_filter == f.filter;
        if (toggle_chip(f.label, &on)) state.pet_filter = f.filter;
    }
    ImGui::Dummy(ImVec2(0.0f, m(4.0f)));
}

void collection_tab(const pets::PetSnapshot& p, const std::vector<PetRow>& all, AppViewState& state) {
    const float room = fill_h(0.0f);
    begin_card("##pets_collection", ImVec2(0.0f, room));
    begin_section_header(ICON_PAW, "COLLECTION", 0.0f, colors::Accent);
    end_section_header();
    if (!p.known) {
        empty_state(ICON_PAW, "Your pets have not been read yet",
                    "The game sends them once, as your character enters the world. With the meter open, go back to "
                    "character select and enter again.");
        end_card();
        return;
    }
    if (p.current) {
        text_dim("%s", p.character.empty() ? "Read from the game this session." : p.character.c_str());
    } else {
        text_dim("%s, as last saved. Souls from before the meter opened may be missing until you next enter the world.",
                 p.character.c_str());
    }
    filter_row(state);

    const std::string wanted = game::fold_name(state.pet_search);
    std::vector<const PetRow*> rows;
    for (const PetRow& r : all) {
        if (!in_filter(r.progress, state.pet_filter)) continue;
        if (!wanted.empty() && game::fold_name(r.name).find(wanted) == std::string::npos &&
            game::fold_name(r.other_name).find(wanted) == std::string::npos) {
            continue;
        }
        rows.push_back(&r);
    }
    if (rows.empty()) {
        empty_state(ICON_SEARCH, "No pet matches", "Clear the search, or choose All.");
        end_card();
        return;
    }
    const Column cols[] = {
        {"Pet", 0.0f, nullptr, 0},
        {"Level", 70.0f, nullptr, 0},
        {"Souls", 90.0f, "In hand, of those the next level costs.", 0},
        {"To next level", 110.0f, "Souls left for the next level.", 2},
        {"To MAX", 90.0f, "Souls left for level 3.", 1},
    };
    const float left = std::max(ImGui::GetContentRegionAvail().y, fit_table_height(2));
    if (begin_table("##PetCollection", cols, static_cast<int>(std::size(cols)),
                    std::min(fit_table_height(rows.size()), left))) {
        for (const PetRow* r : rows) {
            const pets::PetProgress& g = r->progress;
            const bool maxed = g.maxed();
            ImGui::TableNextRow();
            if (g.total() != 0) row_progress_bar(pet_fraction(g), maxed ? colors::Success : colors::Accent);
            cell(0, colors::TextPrimary, r->name);
            if (!r->other_name.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", r->other_name.c_str());
            cell(1, maxed ? colors::SuccessLight : colors::TextBody, pet_level_text(g));
            cell(2, maxed ? colors::TextDim : colors::TextBody, maxed ? std::string("-") : pet_souls_text(g));
            cell(3, colors::TextMuted, maxed ? std::string("-") : std::to_string(g.level_cost() - std::min(g.souls, g.level_cost())));
            cell(4, maxed ? colors::TextDim : colors::TextPrimary, maxed ? std::string("-") : std::to_string(g.to_max()));
        }
        ImGui::EndTable();
    }
    end_card();
}

void pets_display_card(const AppFrameInput& in, AppActions& out) {
    begin_settings_card("##pets_display", ICON_PAW, "WHAT IT SHOWS", colors::Violet);
    PetSettings& v = in.settings->pets;
    const PetSettings def{};
    setting_switch("Counts in the soul shop",
                   "Beside each soul the black market lists: that pet's level, its souls and those left for MAX. The "
                   "meter reads the names off the game's window with Windows' own text recognition, in English or "
                   "Spanish. No picture is kept or sent.",
                   &v.shop_counts, out, Applies::Overlay);
    setting_switch("Spanish names", "The pets' names as the Spanish client has them.", &v.spanish_names, out,
                   Applies::Overlay);
    setting_slider("Pets on the overlay", "The last pets that got souls, as its height allows.", &v.rows, kMinPetRows,
                   kMaxPetRows, def.rows, "%d", out, Applies::Overlay);
    setting_switch("Leave out pets at MAX", "Souls for a pet at level 3 add nothing, so the overlay skips them.",
                   &v.hide_maxed, out, Applies::Overlay);
    end_settings_card();
}

void pets_overlay_card(const AppFrameInput& in, AppActions& out) {
    PetSettings& v = in.settings->pets;
    const PetSettings def{};
    OverlayControls c;
    c.id = "##pets_overlay";
    c.locked = &v.locked;
    c.opacity = &v.opacity;
    c.default_opacity = def.opacity;
    c.background_opacity = &v.background_opacity;
    c.default_background_opacity = def.background_opacity;
    c.scale = &v.scale;
    c.hide_when_game_unfocused = &v.hide_when_game_unfocused;
    c.reset_position = &out.reset_pets_position;
    c.position_help = "Back to its spot under the PvP overlay's.";
    c.conditions = [&] {
        setting_switch("Hide until souls come in", "Hidden until the session's first soul.", &v.hide_when_empty, out);
    };
    overlay_settings_card(c, out);
}

void pets_source_card() {
    begin_settings_card("##pets_how", ICON_INFO, "WHERE IT COMES FROM", colors::Accent);
    ImGui::PushTextWrapPos(0.0f);
    text_dim("The game sends your pets as your character enters the world, and each soul as you get it. The meter "
             "keeps each character's, so the counts are there the next time too.");
    ImGui::PopTextWrapPos();
    end_settings_card();
}

void pets_settings_tab(const AppFrameInput& in, AppActions& out) {
    const SettingsSection sections[] = {
        {[&] { pets_display_card(in, out); }},
        {[&] { pets_overlay_card(in, out); }},
        {[&] { pets_source_card(); }},
    };
    render_settings_grid(sections, std::size(sections));
}

} // namespace

void render_pets_page(const AppFrameInput& in, AppViewState& state, AppActions& out) {
    render_plugin_header(in, out, plugins::PluginId::Pets, plugin_icon(plugins::PluginId::Pets),
                         "Every pet's level and souls, and what each still needs");
    if (in.settings == nullptr || render_plugin_disabled_gate(in, out, plugins::PluginId::Pets)) return;
    const pets::PetSnapshot none{};
    const pets::PetSnapshot& p = in.snapshot != nullptr ? in.snapshot->pets : none;
    const std::vector<PetRow> rows = collection(p, in.settings->pets.spanish_names);
    pet_figures(p, rows);
    const PageTab tabs[] = {
        {ICON_PAW, "Collection", [&] { collection_tab(p, rows, state); }},
        {ICON_SLIDERS, "Settings", [&] { pets_settings_tab(in, out); }},
    };
    render_tabs("##PetsTabs", tabs, std::size(tabs));
}

#endif // HAVE_IMGUI

} // namespace aion2::app::ui
