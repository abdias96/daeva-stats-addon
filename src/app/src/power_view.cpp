#include "app/power_view.hpp"

#include "app/display_format.hpp"
#include "app/imgui_guard.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>

namespace aion2::app {

std::string format_power(uint32_t combat_power) {
    if (combat_power == 0) return "-";
    std::string digits = std::to_string(combat_power);
    for (size_t at = digits.size(); at > 3;) {
        at -= 3;
        digits.insert(at, ",");
    }
    return digits;
}

std::string format_power_short(uint32_t combat_power) {
    if (combat_power == 0) return "-";
    if (combat_power < 1000) return std::to_string(combat_power);
    // Three figures, the decimals chosen by how the value rounds: 9,996 reads 10.0k,
    // and 999,600 reads 1.00M, never 10.00k or 1000k.
    const auto three = [](double v, const char* unit) -> std::string {
        char buf[16];
        if (std::round(v * 100.0) < 1000.0) std::snprintf(buf, sizeof(buf), "%.2f%s", v, unit);
        else if (std::round(v * 10.0) < 1000.0) std::snprintf(buf, sizeof(buf), "%.1f%s", v, unit);
        else std::snprintf(buf, sizeof(buf), "%.0f%s", v, unit);
        return buf;
    };
    const double thousands = static_cast<double>(combat_power) / 1e3;
    if (std::round(thousands) < 1000.0) return three(thousands, "k");
    return three(static_cast<double>(combat_power) / 1e6, "M");
}

std::string format_distance(float metres) {
    if (metres < 0.0f) return "-";
    // Whole metres; in the thousands, grouped as the combat power is.
    const auto whole = static_cast<uint32_t>(std::min(std::lround(metres), 9'999'999L));
    return (whole == 0 ? std::string("0") : format_power(whole)) + " m";
}

std::string format_gear_score(uint32_t item_level) {
    return item_level == 0 ? std::string() : format_power(item_level) + " GS";
}

RowExtras RowExtras::fit(const std::vector<RowWidths>& rows, float gap, float least_rank) {
    RowExtras out;
    float column = 0.0f;
    // A transformed player's badge is never left out: it takes its room first.
    const auto room_of = [&](const RowWidths& r) { return r.room - (r.badge > 0.0f ? r.badge + gap : 0.0f); };
    for (const RowWidths& r : rows) column = std::max(column, r.gear_score);
    out.gear_scores = column > 0.0f && std::all_of(rows.begin(), rows.end(), [&](const RowWidths& r) {
        return r.gear_score <= 0.0f || r.name + (r.rank > 0.0f ? gap + r.rank : 0.0f) + gap + column <= room_of(r);
    });
    out.ranks.reserve(rows.size());
    for (const RowWidths& r : rows) {
        // Up to the column, whether this row has a gear score in it or not.
        const float room = room_of(r) - r.name - gap - (out.gear_scores ? column + gap : 0.0f);
        out.ranks.push_back(r.rank > 0.0f && room > least_rank ? std::min(r.rank, room) : 0.0f);
    }
    return out;
}

PowerLayout power_layout(const combat_power::PowerSnapshot& power, const PowerSettings& settings) {
    PowerLayout layout;
    layout.rank_and_gear_score = settings.show_rank_and_gear_score;
    layout.distances = settings.sort_by_distance && power.has_local_position;
    layout.stale = layout.distances && power.local_position_stale;
    // An order by distance from where the local player stood a while ago is no
    // order: the rows carry no distance then, and come strongest first.
    const combat_power::ListOrder order{layout.distances && !layout.stale, settings.enemies_first};
    if (settings.show_list) {
        // The snapshot's own cut, for whichever order: the first rows of every
        // order are in it, and only there are they known to be the first.
        layout.rows = power.list(settings.only_enemies, order, static_cast<size_t>(std::max(settings.list_max_players, 0)));
        const uint32_t all = settings.only_enemies ? power.enemies_in_view : power.in_view;
        const auto shown = static_cast<uint32_t>(layout.rows.size());
        layout.more = all > shown ? all - shown : 0;
    }
    const bool listed = std::any_of(layout.rows.begin(), layout.rows.end(),
                                    [&](const combat_power::PowerRow& row) { return row.id == power.target.id; });
    if (listed) layout.target = power.target.id;
    else layout.target_line = power.target;
    layout.transformed_threats = power.transformed_threats;
    // The bars stay combat power, against the strongest drawn, whatever the order.
    layout.top = layout.target_line.combat_power;
    for (const combat_power::PowerRow& row : layout.rows) layout.top = std::max(layout.top, row.combat_power);
    return layout;
}

} // namespace aion2::app

#ifdef HAVE_IMGUI

#include "app/game_icons.hpp"
#include "app/overlay_chrome.hpp"
#include "game/abyss_ranks.hpp"
#include "game/classes.hpp"

namespace aion2::app {

using chrome::rgba;
using chrome::u32;

namespace {

/// A row laid out across the content width, from its left edge, before anything is
/// drawn: every row is, so the gear scores make one column or none (RowExtras::fit).
struct RowPlan {
    const combat_power::PowerRow* row{nullptr};
    bool target{false};
    /// The name as drawn: a class with no emblem keeps its letters.
    std::string label;
    /// Their rank's name and gear score; "" for one not known, or with the layout's
    /// rank_and_gear_score off.
    std::string rank;
    std::string gear_score;
    std::string power;
    /// The distance's badge, right of the bar; "" for none.
    std::string distance;
    /// A transformed player's badge after the name (transform_badge); "" for none.
    std::string badge;
    int icon{kNoIcon};
    /// The bar's width: the row's, less the distance's column and its gap.
    float bar{0.0f};
    float name_x{0.0f};
    /// The whole name in the font it is drawn in (the target's bold), the rank in the
    /// caption font, the gear score and the combat power (bold).
    float label_w{0.0f};
    float rank_w{0.0f};
    float gear_score_w{0.0f};
    float power_w{0.0f};
    float badge_w{0.0f};
};

/// The bounds a row's text is laid out in, in pixels at `scale`.
struct RowMetrics {
    float line;
    float row_h;
    float pad;
    float gap;
    float emblem;

    explicit RowMetrics(float scale)
        : line(ImGui::GetTextLineHeight()), row_h(line + 8.0f * scale), pad(6.0f * scale), gap(6.0f * scale),
          emblem(line + 2.0f * scale) {}
};

RowPlan plan_row(const combat_power::PowerRow& row, const PowerLayout& layout, bool target, float width,
                 float scale) {
    const RowMetrics m(scale);
    RowPlan plan;
    plan.row = &row;
    plan.target = target;
    // The distance has a column of its own, right of the bar, on the window's dark
    // ground where it reads plainly: as wide as a town's farthest, so the rows line
    // up. A "?", faded, while the local player's position is too old to measure
    // from: a number there would be a guess drawn as a fact.
    plan.bar = width;
    if (layout.distances) {
        const std::string distance = layout.stale ? std::string("?") : format_distance(row.distance_m);
        const float inner = 6.0f * scale;
        const float column =
            std::max(ImGui::CalcTextSize("999 m").x, ImGui::CalcTextSize(distance.c_str()).x) + 2.0f * inner;
        if (width - column - m.gap > 8.0f * m.line) {
            plan.bar = width - column - m.gap;
            plan.distance = distance;
        }
    }
    plan.icon = class_icon(row.cls);
    plan.name_x = plan.icon != kNoIcon ? m.pad + m.emblem + m.pad : m.pad;
    plan.label = row.name;
    if (plan.icon == kNoIcon && row.cls != game::AionClass::Unknown) {
        plan.label = std::string(game::class_short(row.cls)) + " " + plan.label;
    }
    plan.label_w = target ? chrome::bold_text_width(plan.label) : ImGui::CalcTextSize(plan.label.c_str()).x;
    plan.power = format_power_short(row.combat_power);
    plan.power_w = chrome::bold_text_width(plan.power);
    if (row.transformed) {
        plan.badge = transform_badge(row.transform_tier);
        plan.badge_w = chrome::bold_text_width(plan.badge);
    }
    if (layout.rank_and_gear_score) {
        plan.rank = std::string(game::abyss_rank_name(row.abyss_rank));
        plan.gear_score = format_gear_score(row.item_level);
        if (!plan.rank.empty()) {
            const chrome::CaptionScope caption;
            plan.rank_w = ImGui::CalcTextSize(plan.rank.c_str()).x;
        }
        if (!plan.gear_score.empty()) plan.gear_score_w = ImGui::CalcTextSize(plan.gear_score.c_str()).x;
    }
    return plan;
}

/// The widths the rows share, so their figures line up: the widest combat power,
/// and the column of gear scores left of it (RowExtras::fit), from the rows' plans.
struct RowColumns {
    float power{0.0f};
    float gear_score{0.0f};
    RowExtras extras;
};

RowColumns row_columns(const std::vector<RowPlan>& plans, float scale) {
    const RowMetrics m(scale);
    RowColumns c;
    for (const RowPlan& plan : plans) c.power = std::max(c.power, plan.power_w);
    std::vector<RowWidths> widths;
    widths.reserve(plans.size());
    for (const RowPlan& plan : plans) {
        // From the name to the gap before the combat power's column.
        const float room = plan.bar - m.pad - c.power - m.pad - plan.name_x;
        widths.push_back(RowWidths{room, plan.label_w, plan.rank_w, plan.gear_score_w, plan.badge_w});
        c.gear_score = std::max(c.gear_score, plan.gear_score_w);
    }
    float least_rank = 0.0f;
    {
        const chrome::CaptionScope caption;
        least_rank = 4.0f * ImGui::CalcTextSize("...").x;
    }
    c.extras = RowExtras::fit(widths, m.gap, least_rank);
    return c;
}

/// One player's row across the content width, as planned: a bar against the
/// strongest, the class emblem, the name and their Abyss rank, their gear score and
/// their combat power at the right edge, and the distance's badge right of the bar.
/// `rank` is the width the rank is cut to (0 for none).
void draw_row(const RowPlan& plan, const PowerLayout& layout, const RowColumns& cols, float rank, float scale) {
    const combat_power::PowerRow& row = *plan.row;
    const RowMetrics m(scale);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(width, m.row_h));
    if (width <= 0.0f) return;

    // A dead player's text fades: listed until they leave view, a threat no more.
    const float fade = row.dead ? 0.45f : 1.0f;
    const float ty = origin.y + (m.row_h - m.line) * 0.5f - 0.5f * scale;
    if (!plan.distance.empty()) {
        // A yellow badge as tall as the bar: a colour of its own, apart from the
        // names (white, an enemy's red) and the figures.
        const float alpha = (layout.stale ? 0.55f : 1.0f) * fade;
        const ImVec2 box_min(origin.x + plan.bar + m.gap, origin.y);
        const ImVec2 box_max(origin.x + width, origin.y + m.row_h);
        const float rounding = 4.0f * scale;
        dl->AddRectFilled(box_min, box_max, u32(colors::Warn, 0.10f * alpha), rounding);
        dl->AddRect(box_min, box_max, u32(colors::Warn, 0.80f * alpha), rounding, 0, 1.25f * scale);
        const float text_w = ImGui::CalcTextSize(plan.distance.c_str()).x;
        dl->AddText(ImVec2(box_min.x + (box_max.x - box_min.x - text_w) * 0.5f, ty),
                    u32(chrome::lighten(colors::Warn, 0.15f), alpha), plan.distance.c_str());
    }
    const ImVec2 row_min = origin;
    const ImVec2 row_max(origin.x + plan.bar, origin.y + m.row_h);
    const float fraction = layout.top != 0 ? std::clamp(static_cast<float>(row.combat_power) /
                                                            static_cast<float>(layout.top),
                                                        0.0f, 1.0f)
                                           : 0.0f;
    // The text, laid out before the bar: its edge keeps clear of it.
    const float emblem_x = origin.x + m.pad;
    const float name_x = origin.x + plan.name_x;
    const float power_x = row_max.x - m.pad - plan.power_w;
    // The name cut to its own figure, in the font it is drawn in: the target's bold.
    // A transformed player's badge keeps its room: the name is cut for it.
    const float badge_room = plan.badge.empty() ? 0.0f : plan.badge_w + m.gap;
    const float room = power_x - m.pad - name_x - badge_room;
    std::string name;
    float name_w = 0.0f;
    if (room > 0.0f) {
        if (plan.target) {
            const chrome::BoldScope bold;
            name = chrome::fit(plan.label, room);
            name_w = ImGui::CalcTextSize(name.c_str()).x;
        } else {
            name = chrome::fit(plan.label, room);
            name_w = ImGui::CalcTextSize(name.c_str()).x;
        }
    }
    // The badge after the name, then the rank in gold caption type; the gear score
    // dim, right-aligned in the column left of the widest figure, where the rows'
    // line up.
    const float badge_x = name_x + name_w + m.gap;
    const float rank_x = badge_x + badge_room;
    const float gear_end = row_max.x - m.pad - cols.power - m.pad;
    const bool gear_score = cols.extras.gear_scores && !plan.gear_score.empty();
    const chrome::BarText text[] = {
        {emblem_x, plan.icon != kNoIcon ? emblem_x + m.emblem : emblem_x},
        {name_x, name_x + name_w},
        {badge_x, badge_x + (plan.badge.empty() ? 0.0f : plan.badge_w)},
        {rank_x, rank_x + rank},
        {gear_end - (gear_score ? plan.gear_score_w : 0.0f), gear_end},
        {power_x, row_max.x - m.pad},
    };

    chrome::draw_bar(dl, row_min, row_max, fraction, class_color(row.cls), scale, {}, text);
    // The target's row: a stripe down its left edge.
    if (plan.target) {
        dl->AddRectFilled(row_min, ImVec2(row_min.x + 3.0f * scale, row_max.y), u32(colors::Live), 3.0f * scale,
                          ImDrawFlags_RoundCornersLeft);
    }

    if (plan.icon != kNoIcon) draw_icon(dl, plan.icon, emblem_x, origin.y + (m.row_h - m.emblem) * 0.5f, m.emblem);
    {
        const chrome::BoldScope bold;
        chrome::text_right(dl, row_max.x - m.pad, ty, u32(row.combat_power != 0 ? colors::Text : colors::TextDim, fade),
                           plan.power);
    }
    if (gear_score) chrome::text_right(dl, gear_end, ty, u32(colors::Text, 0.62f * fade), plan.gear_score);
    if (rank > 0.0f) {
        const float drop = chrome::caption_drop();
        const chrome::CaptionScope caption;
        const std::string cut = chrome::fit(plan.rank, rank);
        dl->AddText(ImVec2(rank_x, ty + drop), u32(chrome::lighten(colors::Warn, 0.10f), fade), cut.c_str());
    }
    if (!plan.badge.empty() && room > 0.0f) {
        const chrome::BoldScope bold;
        dl->AddText(ImVec2(badge_x, ty), u32(chrome::lighten(colors::Transform, 0.15f), fade), plan.badge.c_str());
    }
    if (name.empty()) return;
    // An enemy's name is red, lightened to read over a class's bar.
    const Rgb name_color = row.hostile ? chrome::lighten(colors::Live, 0.25f) : colors::Text;
    if (plan.target) {
        const chrome::BoldScope bold;
        dl->AddText(ImVec2(name_x, ty), u32(name_color, fade), name.c_str());
    } else {
        dl->AddText(ImVec2(name_x, ty), u32(name_color, (row.hostile ? 1.0f : 0.90f) * fade), name.c_str());
    }
}

} // namespace

OverlayActions draw_power(const PowerFrameInput& in) {
    OverlayActions out;
    const PowerSettings defaults{};
    const PowerSettings& s = in.settings != nullptr ? *in.settings : defaults;
    const float scale = in.scale;
    const bool interactive = !s.locked;

    if (chrome::begin("##aion2power", s.background_opacity, scale, interactive)) {
        // Header, while it can be moved: a title and the buttons. Locked, the window
        // is only its rows.
        if (interactive) {
            ImGui::TextColored(rgba(colors::TextDim), "COMBAT POWER");
            chrome::HeaderButtons buttons;
            buttons.scale = scale;
            buttons.app_tooltip = "Open the app: the combat power's settings are on its page.";
            buttons.lock_tooltip = "Click-through and fixed in place. Unlock it in the app.";
            chrome::finish_header(buttons, out);
        }

        const combat_power::PowerSnapshot none{};
        const combat_power::PowerSnapshot& power = in.snapshot != nullptr ? in.snapshot->power : none;
        const PowerLayout layout = power_layout(power, s);
        // Locked or not, a transformed enemy near is said above everything else.
        if (layout.transformed_threats != 0) {
            const chrome::BoldScope bold;
            ImGui::TextColored(rgba(chrome::lighten(colors::Transform, 0.15f)), "%s",
                               transform_warning(layout.transformed_threats).c_str());
        }
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(chrome::item_spacing(scale).x, 3.0f * scale));
        // Every row planned before any is drawn: the gear scores make one column or
        // none, and the figures line up.
        const float width = ImGui::GetContentRegionAvail().x;
        std::vector<RowPlan> plans;
        plans.reserve(layout.rows.size() + 1);
        if (layout.target_line.id != 0) plans.push_back(plan_row(layout.target_line, layout, true, width, scale));
        for (const combat_power::PowerRow& row : layout.rows) {
            plans.push_back(plan_row(row, layout, row.id == layout.target, width, scale));
        }
        const RowColumns cols = row_columns(plans, scale);
        for (size_t i = 0; i < plans.size(); ++i) draw_row(plans[i], layout, cols, cols.extras.ranks[i], scale);
        ImGui::PopStyleVar();
        if (layout.more != 0) {
            ImGui::TextColored(rgba(colors::TextDim), "+%u more", layout.more);
        }
        // Nothing to show is said only while it can be moved: locked, an empty
        // overlay is out of the way.
        if (layout.empty() && interactive) {
            ImGui::PushTextWrapPos(0.0f);
            const char* const note = s.only_enemies && s.show_list ? "No enemies in view."
                                     : power.in_view == 0             ? "No players in view yet."
                                                                      : "Use a skill on a player to see their combat power.";
            ImGui::TextColored(rgba(colors::TextDim), "%s", note);
            ImGui::PopTextWrapPos();
        }

        if (interactive) out.resize_grip = chrome::resize_grip(scale);
    }
    chrome::end();
    return out;
}

} // namespace aion2::app

#else // !HAVE_IMGUI

namespace aion2::app {

OverlayActions draw_power(const PowerFrameInput&) { return {}; }

} // namespace aion2::app

#endif
