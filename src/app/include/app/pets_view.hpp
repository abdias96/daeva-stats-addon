#pragma once

#include "app/app_settings.hpp"
#include "app/overlay_view.hpp"
#include "app/shop_reader.hpp"
#include "pets/pet_plugin.hpp"
#include "pipeline/pipeline.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace aion2::app {

/// One frame's inputs for the pets overlay. The snapshot may be null before the first.
struct PetFrameInput {
    const pipeline::LiveSnapshot* snapshot{nullptr};
    const PetSettings* settings{nullptr};
    /// The settings' scale times the monitor's DPI scale.
    float scale{1.0f};
};

/// The pet's name in the language chosen, or "Pet #1234".
[[nodiscard]] std::string pet_name(uint32_t pet_id, bool spanish);

/// "Lv 2", or "MAX" at the last level.
[[nodiscard]] std::string pet_level_text(const pets::PetProgress& p);

/// "67/75": the souls in hand for the next level. Empty at the last.
[[nodiscard]] std::string pet_souls_text(const pets::PetProgress& p);

/// How much of the current level is done, 0 to 1. 1 at the last level.
[[nodiscard]] float pet_fraction(const pets::PetProgress& p) noexcept;

/// What the overlay draws, as data: no ImGui here, so the tests check it on the Mac.
struct PetLayout {
    struct Row {
        uint32_t pet_id{0};
        pets::PetProgress progress;
        /// Souls of the latest gain.
        uint32_t amount{0};
        bool level_up{false};
    };
    /// Each pet once, the one that got souls last first.
    std::vector<Row> rows;
    /// Whether the levels and souls are the character's, not just what came in since
    /// the meter started.
    bool known{false};
};

[[nodiscard]] PetLayout pet_layout(const pets::PetSnapshot& pets, const PetSettings& settings);

/// "Lv 2  67/75  8 to MAX", or "MAX": what stands beside a pet's row in the soul shop.
/// What is left is for the last level, since that is how many are worth buying.
[[nodiscard]] std::string shop_count_text(const pets::PetProgress& p);

/// The same for a card, which is narrow: "67/75  8 left", what is left being for MAX.
/// The souls tell the level: 5, 25 and 75. With two pets the name may be, "67/75 or MAX".
[[nodiscard]] std::string card_count_text(const ShopMatch& card, const pets::PetBook& book);

/// Writes each row's count to the right of its name, or on the card's picture, over the
/// soul shop. `origin_x` and `origin_y` are the window's corner on the game's picture,
/// which the rows are in. Returns where the counts went on that picture, for the reader
/// to leave them out. Draws nothing where ImGui is not built.
std::vector<TextRect> draw_shop_counts(std::span<const ShopMatch> rows, const pets::PetBook& book, float origin_x, float origin_y);

/// Draws the pets overlay into the frame the caller has begun: the pets that got
/// souls last, each with its level, its souls over a bar, and those left for the last
/// level. A no-op where ImGui is not built (HAVE_IMGUI unset).
OverlayActions draw_pets(const PetFrameInput& input);

} // namespace aion2::app
