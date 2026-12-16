// The Vitals plugin's page: the figures now, what its overlay shows, where each figure
// comes from, and the overlay itself.

#include "app/ui/views.hpp"

#include "app/display_format.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/page.hpp"
#include "app/ui/widgets.hpp"
#include "app/vitals_view.hpp"
#include "game/npc_names.hpp"

#ifdef HAVE_IMGUI
#include <iterator>
#include <string>
#endif

namespace aion2::app::ui {

#ifdef HAVE_IMGUI

namespace {

void figures(const AppFrameInput& in) {
    const vitals::VitalsSnapshot none{};
    const vitals::VitalsSnapshot& v = in.snapshot != nullptr ? in.snapshot->vitals : none;
    const std::string hp = gauge_percent(v.hp);
    const std::string hp_note = v.hp.known() ? gauge_amounts(v.hp) : std::string("Sent as it changes");
    const std::string flight = gauge_percent(v.flight);
    const std::string stamina_note = "Stamina " + gauge_percent(v.stamina);
    std::string target = "-";
    std::string target_note = "The last enemy you attacked";
    if (v.target) {
        target = v.target->dead ? std::string("Dead") : gauge_percent(v.target->hp);
        target_note = v.target->npc_code != 0 ? game::npc_label(v.target->npc_code) : v.target->name;
    }
    const std::string on_you = std::to_string(v.targeted_by);
    const StatTileSpec tiles[] = {
        {"##tile_hp", ICON_HEART, "HP", hp.c_str(), colors::SuccessLight, hp_note.c_str(), colors::Success},
        {"##tile_flight", ICON_BOLT, "FLIGHT", flight.c_str(), colors::TextPrimary, stamina_note.c_str(), colors::Accent},
        {"##tile_target", ICON_TARGET, "TARGET", target.c_str(), colors::TextPrimary, target_note.c_str(),
         colors::Danger},
        {"##tile_on_you", ICON_SHIELD, "ON YOU", on_you.c_str(), colors::TextPrimary, "Enemies fighting you",
         colors::Warning},
    };
    const char* const tooltips[] = {
        "Your HP as the server last sent it.",
        "Your flight and stamina as the server last sent them.",
        "The enemy you last used a skill on, or hit. The game does not send which one you only selected.",
        "Enemies the server has put on you that have used a skill on you in the last 10 seconds.",
    };
    stat_tile_row(tiles, std::size(tiles), tooltips);
    ImGui::Dummy(ImVec2(0.0f, m(metrics::Gutter)));
}

void display_card(const AppFrameInput& in, AppActions& out) {
    begin_settings_card("##vitals_display", ICON_GAUGE, "WHAT IT SHOWS", colors::Violet);
    VitalsSettings& s = in.settings->vitals;
    setting_switch("Your own figures", "HP, MP, stamina, flight, and how many enemies are on you.", &s.show_own, out,
                   Applies::Overlay);
    setting_switch("Your target", "Its name, HP and distance, whom it is on, and the time left at this rate.",
                   &s.show_target, out, Applies::Overlay);
    setting_switch("Your party", "Each member's HP, in their class's colour.", &s.show_party, out, Applies::Overlay);
    setting_switch("Hide when there is nothing to show", "While locked, the overlay goes until a figure arrives.",
                   &s.hide_when_empty, out, Applies::Overlay);
    end_settings_card();
}

void source_card() {
    begin_settings_card("##vitals_how", ICON_INFO, "WHERE IT COMES FROM", colors::Accent);
    ImGui::PushTextWrapPos(0.0f);
    text_dim("Everything here is read off what the server sends, and it sends a figure only when it changes. After "
             "opening the app mid-game a figure can be missing, or have no maximum, until you change map.");
    ImGui::Dummy(ImVec2(0.0f, m(2.0f)));
    text_dim("The server seldom sends your own MP, so it can be behind the game's own bar. Which enemy you have "
             "selected is never sent: the target here is the last one you attacked.");
    ImGui::Dummy(ImVec2(0.0f, m(2.0f)));
    text_dim("The party's figures are new and have been seen in few games: if one looks wrong, leave them off.");
    ImGui::PopTextWrapPos();
    end_settings_card();
}

void overlay_card(const AppFrameInput& in, AppActions& out) {
    VitalsSettings& s = in.settings->vitals;
    const VitalsSettings def{};
    OverlayControls c;
    c.id = "##vitals_overlay";
    c.locked = &s.locked;
    c.opacity = &s.opacity;
    c.default_opacity = def.opacity;
    c.background_opacity = &s.background_opacity;
    c.default_background_opacity = def.background_opacity;
    c.scale = &s.scale;
    c.hide_when_game_unfocused = &s.hide_when_game_unfocused;
    c.show_in_dungeons_only = &s.show_in_dungeons_only;
    c.reset_position = &out.reset_vitals_position;
    c.position_help = "Back to its spot right of the PvP overlay's.";
    overlay_settings_card(c, out);
}

} // namespace

void render_vitals_page(const AppFrameInput& in, AppViewState&, AppActions& out) {
    render_plugin_header(in, out, plugins::PluginId::Vitals, plugin_icon(plugins::PluginId::Vitals),
                         "Your figures, your target's and your party's, read off the game's traffic");
    if (in.settings == nullptr || render_plugin_disabled_gate(in, out, plugins::PluginId::Vitals)) return;
    figures(in);
    const SettingsSection sections[] = {
        {[&] { display_card(in, out); }},
        {[&] { overlay_card(in, out); }},
        {[&] { source_card(); }},
    };
    render_settings_grid(sections, std::size(sections));
}

#endif // HAVE_IMGUI

} // namespace aion2::app::ui
