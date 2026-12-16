#include "app/pets_view.hpp"

#include "app/imgui_guard.hpp"
#include "game/pet_names.hpp"

#include <algorithm>
#include <cstddef>

namespace aion2::app {

std::string pet_name(uint32_t pet_id, bool spanish) {
    const game::PetName* pet = game::find_pet(pet_id);
    return spanish && pet != nullptr ? std::string(pet->spanish) : game::pet_label(pet_id);
}

std::string pet_level_text(const pets::PetProgress& p) {
    return p.maxed() ? std::string("MAX") : "Lv " + std::to_string(p.level);
}

std::string pet_souls_text(const pets::PetProgress& p) {
    return p.maxed() ? std::string() : std::to_string(p.souls) + "/" + std::to_string(p.level_cost());
}

float pet_fraction(const pets::PetProgress& p) noexcept {
    if (p.maxed()) return 1.0f;
    return std::clamp(static_cast<float>(p.souls) / static_cast<float>(p.level_cost()), 0.0f, 1.0f);
}

std::string shop_count_text(const pets::PetProgress& p) {
    if (p.maxed()) return "MAX";
    return pet_level_text(p) + "  " + pet_souls_text(p) + "  " + std::to_string(p.to_max()) + " to MAX";
}

std::string card_count_text(const ShopMatch& card, const pets::PetBook& book) {
    const auto souls = [](const pets::PetProgress& p) { return p.maxed() ? std::string("MAX") : pet_souls_text(p); };
    const pets::PetProgress first = pets::progress_of(book, card.pet_id);
    if (card.or_pet_id != 0) {
        const pets::PetProgress second = pets::progress_of(book, card.or_pet_id);
        if (second.level != first.level || second.souls != first.souls) return souls(first) + " or " + souls(second);
    }
    return first.maxed() ? "MAX" : souls(first) + "  " + std::to_string(first.to_max()) + " left";
}

PetLayout pet_layout(const pets::PetSnapshot& pets, const PetSettings& s) {
    PetLayout layout;
    layout.known = pets.known;
    const size_t most = static_cast<size_t>(std::max(s.rows, 0));
    for (const pets::SoulGain& gain : pets.gains) {
        if (layout.rows.size() >= most) break;
        const bool listed = std::any_of(layout.rows.begin(), layout.rows.end(),
                                        [&](const PetLayout::Row& r) { return r.pet_id == gain.pet_id; });
        if (listed) continue;
        const pets::PetProgress progress = pets::progress_of(pets.book, gain.pet_id);
        // The soul that finished a pet is shown: it is news.
        if (s.hide_maxed && progress.maxed() && !gain.level_up) continue;
        layout.rows.push_back({gain.pet_id, progress, gain.amount, gain.level_up});
    }
    return layout;
}

} // namespace aion2::app

#ifdef HAVE_IMGUI

#include "app/overlay_chrome.hpp"

namespace aion2::app {

using chrome::rgba;
using chrome::u32;

namespace {

float pet_row_height(float scale) { return 2.0f * ImGui::GetTextLineHeight() + 11.0f * scale; }

/// One pet, two lines over a bar: its name and the souls just got, its level at the
/// right edge; then the souls in hand and those left for the last level.
void draw_pet(const PetLayout::Row& r, const PetLayout& layout, const PetSettings& s, float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float line = ImGui::GetTextLineHeight();
    const float bar_h = 4.0f * scale;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(width, pet_row_height(scale)));
    if (width <= 0.0f) return;

    const float right = origin.x + width;
    const float gap = 6.0f * scale;
    const std::string gained = "+" + std::to_string(r.amount);
    const std::string level = layout.known ? pet_level_text(r.progress) : std::string();
    {
        const chrome::BoldScope bold;
        float end = right;
        if (!level.empty()) {
            chrome::text_right(dl, right, origin.y, u32(r.level_up || r.progress.maxed() ? colors::Good : colors::Text),
                               level);
            end -= ImGui::CalcTextSize(level.c_str()).x + gap;
        }
        const float gained_w = ImGui::CalcTextSize(gained.c_str()).x;
        const std::string name =
            chrome::fit(pet_name(r.pet_id, s.spanish_names), std::max(end - origin.x - gained_w - gap, 0.0f));
        dl->AddText(origin, u32(colors::Text), name.c_str());
        dl->AddText(ImVec2(origin.x + ImGui::CalcTextSize(name.c_str()).x + gap, origin.y), u32(colors::Good),
                    gained.c_str());
    }
    if (!layout.known) {
        dl->AddText(ImVec2(origin.x, origin.y + line), u32(colors::TextDim),
                    chrome::fit("Total unknown until you re-enter the world", width).c_str());
        return;
    }
    const float y2 = origin.y + line;
    if (r.progress.maxed()) {
        dl->AddText(ImVec2(origin.x, y2), u32(colors::TextDim), "Nothing left to collect");
    } else {
        const std::string souls = pet_souls_text(r.progress) + " souls";
        dl->AddText(ImVec2(origin.x, y2), u32(colors::Text), souls.c_str());
        chrome::text_right(dl, right, y2, u32(colors::TextDim), std::to_string(r.progress.to_max()) + " to MAX");
    }
    const ImVec2 b0(origin.x, y2 + line + 2.0f * scale);
    const ImVec2 b1(right, b0.y + bar_h);
    dl->AddRectFilled(b0, b1, u32(colors::Text, 0.10f), bar_h * 0.5f);
    const float fraction = pet_fraction(r.progress);
    if (fraction > 0.0f) {
        dl->AddRectFilled(b0, ImVec2(std::max(b0.x + bar_h, b0.x + width * fraction), b1.y),
                          u32(r.progress.maxed() ? colors::Good : colors::Accent, 0.90f), bar_h * 0.5f);
    }
}

} // namespace

OverlayActions draw_pets(const PetFrameInput& in) {
    OverlayActions out;
    const PetSettings defaults{};
    const PetSettings& s = in.settings != nullptr ? *in.settings : defaults;
    const float scale = in.scale;
    const bool interactive = !s.locked;

    if (chrome::begin("##aion2pets", s.background_opacity, scale, interactive)) {
        if (interactive) {
            ImGui::TextColored(rgba(colors::TextDim), "PETS");
            chrome::HeaderButtons buttons;
            buttons.scale = scale;
            buttons.app_tooltip = "Open the app: the whole collection and the overlay's settings are on the Pets page.";
            buttons.lock_tooltip = "Click-through and fixed in place. Unlock it in the app.";
            chrome::finish_header(buttons, out);
        }
        const pets::PetSnapshot none{};
        const PetLayout layout = pet_layout(in.snapshot != nullptr ? in.snapshot->pets : none, s);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(chrome::item_spacing(scale).x, 4.0f * scale));
        for (const PetLayout::Row& r : layout.rows) {
            if (ImGui::GetContentRegionAvail().y < pet_row_height(scale)) break;
            draw_pet(r, layout, s, scale);
        }
        ImGui::PopStyleVar();
        if (layout.rows.empty() && interactive) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(rgba(colors::TextDim), "Pets show here as you get their souls.");
            ImGui::PopTextWrapPos();
        }
        if (interactive) out.resize_grip = chrome::resize_grip(scale);
    }
    chrome::end();
    return out;
}

namespace {

/// Where a card's count goes, in heights of its title below it: on the picture, clear
/// of "Owned" above and "Sold Out" below.
constexpr float kCardDrop = 2.1f;

/// Returns the box it drew.
TextRect label_box(ImDrawList* dl, ImVec2 at, ImVec2 size, float pad, float rounding) {
    dl->AddRectFilled(ImVec2(at.x - pad, at.y - pad * 0.5f), ImVec2(at.x + size.x + pad, at.y + size.y + pad * 0.5f),
                      IM_COL32(10, 12, 18, 235), rounding);
    return {at.x - pad, at.y - pad * 0.5f, size.x + 2.0f * pad, size.y + pad};
}

TextRect draw_card_count(ImDrawList* dl, const ShopMatch& card, const pets::PetBook& book, ImVec2 origin) {
    const std::string text = card_count_text(card, book);
    const ImVec2 size = ImGui::CalcTextSize(text.c_str());
    const ImVec2 at(card.rect.x + card.rect.w * 0.5f - origin.x - size.x * 0.5f,
                    card.rect.bottom() - origin.y + kCardDrop * card.rect.h);
    const TextRect box = label_box(dl, at, size, size.y * 0.35f, size.y * 0.25f);
    dl->AddText(at, u32(text == "MAX" ? colors::TextDim : colors::Good), text.c_str());
    return box;
}

} // namespace

std::vector<TextRect> draw_shop_counts(std::span<const ShopMatch> rows, const pets::PetBook& book, float origin_x, float origin_y) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const chrome::BoldScope bold;
    std::vector<TextRect> boxes;
    const auto add = [&](const TextRect& box) {
        boxes.push_back({box.x + origin_x, box.y + origin_y, box.w, box.h});
    };
    for (const ShopMatch& row : rows) {
        if (row.card) {
            add(draw_card_count(dl, row, book, ImVec2(origin_x, origin_y)));
            continue;
        }
        const pets::PetProgress progress = pets::progress_of(book, row.pet_id);
        const std::string text = shop_count_text(progress);
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        const float pad = size.y * 0.35f;
        const ImVec2 at(row.rect.right() - origin_x + 2.0f * pad,
                        row.rect.y - origin_y + (row.rect.h - size.y) * 0.5f);
        add(label_box(dl, at, size, pad, size.y * 0.25f));
        dl->AddText(at, u32(progress.maxed() ? colors::TextDim : colors::Good), text.c_str());
    }
    return boxes;
}

} // namespace aion2::app

#else // !HAVE_IMGUI

namespace aion2::app {

OverlayActions draw_pets(const PetFrameInput&) { return {}; }
std::vector<TextRect> draw_shop_counts(std::span<const ShopMatch>, const pets::PetBook&, float, float) { return {}; }

} // namespace aion2::app

#endif
