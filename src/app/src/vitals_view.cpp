#include "app/vitals_view.hpp"

#include "app/display_format.hpp"
#include "app/imgui_guard.hpp"
#include "app/overlay_chrome.hpp"
#include "game/npc_names.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>

namespace aion2::app {

std::string gauge_amounts(const vitals::Gauge& g) {
    if (!g.known()) return "-";
    if (!g.max) return format_amount(*g.current);
    return format_amount(*g.current) + " / " + format_amount(*g.max);
}

std::string gauge_percent(const vitals::Gauge& g) {
    if (!g.known()) return "-";
    const std::optional<float> fraction = g.fraction();
    if (!fraction) return format_amount(*g.current);
    // Never "0%" with something left, nor "100%" with something gone.
    int percent = static_cast<int>(*fraction * 100.0f + 0.5f);
    if (*fraction > 0.0f) percent = std::max(percent, 1);
    if (*fraction < 1.0f) percent = std::min(percent, 99);
    return std::to_string(percent) + "%";
}

std::string distance_text(float metres) {
    if (metres < 0.0f) return {};
    char buf[32];
    std::snprintf(buf, sizeof(buf), metres < 10.0f ? "%.1f m" : "%.0f m", static_cast<double>(metres));
    return buf;
}

bool vitals_empty(const vitals::VitalsSnapshot& v, const VitalsSettings& s) noexcept {
    if (s.show_own && (v.hp.known() || v.mp.known() || v.stamina.known() || v.flight.known())) return false;
    if (s.show_target && v.target) return false;
    return !(s.show_party && !v.party.empty());
}

} // namespace aion2::app

#ifdef HAVE_IMGUI

namespace aion2::app {

namespace {

using chrome::rgba;
using chrome::u32;

constexpr Rgb kFlight{0.40f, 0.72f, 0.92f};
/// Under this much HP, its bar turns red.
constexpr float kLowHp = 0.3f;

struct Bar {
    std::string label;
    std::string value;
    /// Nothing while the maximum is not known: the track alone.
    std::optional<float> fraction;
    Rgb color{};
};

void draw_gauge(const Bar& bar, ImVec2 min, ImVec2 max, float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float pad = 6.0f * scale;
    const float value_w = ImGui::CalcTextSize(bar.value.c_str()).x;
    const std::string label = chrome::fit(bar.label, std::max(0.0f, max.x - min.x - value_w - 3.0f * pad));
    const float label_w = ImGui::CalcTextSize(label.c_str()).x;
    const chrome::BarText text[] = {{min.x + pad, min.x + pad + label_w}, {max.x - pad - value_w, max.x - pad}};
    chrome::draw_bar(dl, min, max, bar.fraction.value_or(0.0f), bar.color, scale, {}, text);
    const float y = min.y + (max.y - min.y - ImGui::GetTextLineHeight()) * 0.5f;
    chrome::shadowed_text(dl, ImVec2(min.x + pad, y), label, scale);
    chrome::shadowed_text(dl, ImVec2(max.x - pad - value_w, y), bar.value, scale);
}

/// Rows from the top of the panel down, until one does not fit.
class Rows {
public:
    Rows(float width, float bottom, float scale)
        : m_width(width), m_bottom(bottom), m_scale(scale), m_gap(3.0f * scale),
          m_height(ImGui::GetTextLineHeight() + 5.0f * scale) {}

    bool bar(const Bar& b) {
        const std::optional<ImVec2> at = take(m_height);
        if (at) draw_gauge(b, *at, ImVec2(at->x + m_width, at->y + m_height), m_scale);
        return at.has_value();
    }
    void pair(const Bar& a, const Bar& b) {
        const std::optional<ImVec2> at = take(m_height);
        if (!at) return;
        const float half = (m_width - m_gap) * 0.5f;
        draw_gauge(a, *at, ImVec2(at->x + half, at->y + m_height), m_scale);
        draw_gauge(b, ImVec2(at->x + half + m_gap, at->y), ImVec2(at->x + m_width, at->y + m_height), m_scale);
    }
    /// One line of text: `left`, cut to what `right` leaves it.
    void line(const std::string& left, Rgb left_color, const std::string& right, Rgb right_color) {
        const std::optional<ImVec2> at = take(ImGui::GetTextLineHeight());
        if (!at) return;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float right_w = right.empty() ? 0.0f : ImGui::CalcTextSize(right.c_str()).x + 8.0f * m_scale;
        const std::string cut = chrome::fit(left, std::max(0.0f, m_width - right_w));
        dl->AddText(*at, u32(left_color), cut.c_str());
        if (!right.empty()) chrome::text_right(dl, at->x + m_width, at->y, u32(right_color), right);
    }
    void gap() {
        if (m_any) ImGui::Dummy(ImVec2(0.0f, 4.0f * m_scale));
    }

private:
    std::optional<ImVec2> take(float height) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (m_full || at.y + height > m_bottom) {
            m_full = true;
            return std::nullopt;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, m_gap));
        ImGui::Dummy(ImVec2(m_width, height));
        ImGui::PopStyleVar();
        m_any = true;
        return at;
    }

    float m_width;
    float m_bottom;
    float m_scale;
    float m_gap;
    float m_height;
    bool m_any{false};
    bool m_full{false};
};

[[nodiscard]] Rgb hp_color(const vitals::Gauge& hp, Rgb normal) {
    const std::optional<float> f = hp.fraction();
    return f && *f < kLowHp ? colors::Live : normal;
}

void own_rows(const vitals::VitalsSnapshot& v, Rows& rows) {
    if (v.hp.known()) rows.bar({"HP", gauge_amounts(v.hp), v.hp.fraction(), hp_color(v.hp, colors::Good)});
    if (v.mp.known()) rows.bar({"MP", gauge_amounts(v.mp), v.mp.fraction(), colors::Accent});
    const Bar stamina{"Stamina", gauge_percent(v.stamina), v.stamina.fraction(), colors::Warn};
    const Bar flight{"Flight", gauge_percent(v.flight), v.flight.fraction(), kFlight};
    if (v.stamina.known() && v.flight.known()) {
        rows.pair(stamina, flight);
    } else if (v.stamina.known()) {
        rows.bar(stamina);
    } else if (v.flight.known()) {
        rows.bar(flight);
    }
    if (v.targeted_by > 0) {
        rows.line(std::to_string(v.targeted_by) + (v.targeted_by == 1 ? " enemy on you" : " enemies on you"),
                  colors::Warn, {}, colors::Text);
    }
}

void target_rows(const vitals::TargetRow& t, Rows& rows) {
    rows.gap();
    const std::string name = t.npc_code != 0 ? game::npc_label(t.npc_code) : t.name;
    rows.line(name.empty() ? "Target" : name, colors::Text, distance_text(t.distance_m), colors::TextDim);
    rows.bar({t.dead ? "Dead" : gauge_percent(t.hp), gauge_amounts(t.hp), t.hp.fraction(), colors::BossHp});
    if (t.dead) return;
    std::string on;
    if (t.on_you) {
        on = "On you";
    } else if (!t.on_name.empty()) {
        on = "On " + t.on_name;
    } else if (t.on != 0) {
        on = "On someone else";
    }
    const std::string left =
        t.time_left ? "~" + format_seconds(static_cast<double>(*t.time_left) / kMicrosPerSecond) + " left" : std::string{};
    if (!on.empty() || !left.empty()) rows.line(on, t.on_you ? colors::Warn : colors::TextDim, left, colors::Text);
}

void party_rows(const vitals::VitalsSnapshot& v, Rows& rows) {
    rows.gap();
    for (const vitals::PartyRow& p : v.party) {
        std::string name = p.name.empty() ? std::string("Party member") : p.name;
        if (p.targeted_by > 0) name += " (" + std::to_string(p.targeted_by) + " on them)";
        if (!rows.bar({name, gauge_percent(p.hp), p.hp.fraction(), hp_color(p.hp, class_color(p.cls))})) return;
    }
}

} // namespace

OverlayActions draw_vitals(const VitalsFrameInput& in) {
    OverlayActions out;
    const VitalsSettings defaults{};
    const VitalsSettings& s = in.settings != nullptr ? *in.settings : defaults;
    const float scale = in.scale;
    const bool interactive = !s.locked;
    const vitals::VitalsSnapshot none{};
    const vitals::VitalsSnapshot& v = in.snapshot != nullptr ? in.snapshot->vitals : none;

    // Under where the header is while unlocked, so locking moves nothing.
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 pad = chrome::window_padding(scale);
    const float header_h = chrome::header_height(scale);
    const ImVec2 body_pos(0.0f, header_h);
    const ImVec2 body_size(display.x, std::max(0.0f, display.y - header_h));

    const bool open = interactive
                          ? chrome::begin("##aion2vitals", s.background_opacity, scale, true)
                          : chrome::begin("##aion2vitals", s.background_opacity, scale, false, body_pos, body_size);
    if (open) {
        if (interactive) {
            ImGui::TextColored(rgba(colors::TextDim), "VITALS");
            chrome::HeaderButtons buttons;
            buttons.scale = scale;
            buttons.app_tooltip = "Open the app: the overlay's settings are on the Vitals page.";
            buttons.lock_tooltip = "Click-through and fixed in place. Unlock it in the app.";
            chrome::finish_header(buttons, out);
            ImGui::SetCursorPos(ImVec2(pad.x, header_h + pad.y));
        }
        Rows rows(std::max(0.0f, display.x - 2.0f * pad.x), display.y - pad.y, scale);
        if (vitals_empty(v, s)) {
            ImGui::PushTextWrapPos(display.x - pad.x);
            ImGui::TextColored(rgba(colors::TextDim), "Nothing read yet. It fills in as the game sends each figure.");
            ImGui::PopTextWrapPos();
        } else {
            if (s.show_own) own_rows(v, rows);
            if (s.show_target && v.target) target_rows(*v.target, rows);
            if (s.show_party && !v.party.empty()) party_rows(v, rows);
        }
        if (interactive) out.resize_grip = chrome::resize_grip(scale);
    }
    chrome::end();
    return out;
}

} // namespace aion2::app

#else // !HAVE_IMGUI

namespace aion2::app {

OverlayActions draw_vitals(const VitalsFrameInput&) { return {}; }

} // namespace aion2::app

#endif
