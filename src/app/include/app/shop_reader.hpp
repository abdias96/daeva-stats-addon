#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace aion2::app {

/// A rectangle on the game's picture, in its pixels.
struct TextRect {
    float x{0.0f};
    float y{0.0f};
    float w{0.0f};
    float h{0.0f};
    [[nodiscard]] float right() const noexcept { return x + w; }
    [[nodiscard]] float bottom() const noexcept { return y + h; }
};

/// A word the text recognition found, UTF-8, and where.
struct TextWord {
    std::string text;
    TextRect rect;
};

/// The words of one line of text, left to right.
using TextLine = std::vector<TextWord>;

/// A pet's name as the soul shop lists it.
struct ShopMatch {
    uint32_t pet_id{0};
    TextRect rect;
    /// The other pet a name cut short may be, or 0.
    uint32_t or_pet_id{0};
    /// A card of the shop, "Pet: Klaw" over its picture, not a row with room beside it.
    bool card{false};
    /// Readings in a row that missed it, while it was kept.
    uint16_t unread{0};
};

/**
 * @brief The pets a soul shop lists, from the text read off the game's window.
 *
 * Found by their names, in English or Spanish. The game's shop shows cards titled
 * "Pet: Klaw", cut short when long ("Pet: Baby Odyle..."): a title that may be two
 * pets gives both, one that may be more gives none. Elsewhere a name counts when
 * something says this is a list of souls: the word "soul" ("alma") in its line or
 * next to it, or three names lined up. Lines that tell of loot ("obtained") are
 * skipped: the chat has the same names. One wrong letter in a name of eight or more is
 * let through, as is a name over two lines.
 */
[[nodiscard]] std::vector<ShopMatch> find_shop_rows(std::span<const TextLine> lines);

/// `next`, with the cards of `previous` it misses: the recognition drops a title now and
/// then, and the count would blink. Only while the page stands still, that is, while more
/// cards are read again where they were than are read as other pets there. A card the two
/// take for different pets is left out: no count is better than another pet's. A card
/// unread for many readings goes, and a reading with no card at all keeps the last ones
/// once: a whole reading is missed now and then too.
[[nodiscard]] std::vector<ShopMatch> keep_unread_cards(const std::vector<ShopMatch>& previous, std::vector<ShopMatch> next);

/**
 * @brief Where the game has opened something over its shop, to buy a pet.
 *
 * The lines of a few words that say "Purchase", "Buy", "Quantity", "Cancel" or "Confirm"
 * ("Comprar", "Cantidad", "Cancelar", "Confirmar"), joined in one rectangle; w 0 if there
 * are none. A word on three lines or more is the page's own, a button on each card, and
 * is left out.
 */
[[nodiscard]] TextRect find_shop_dialog(std::span<const TextLine> lines);

/// `rows` without the cards whose count would be drawn on `dialog` (none when its w is 0).
[[nodiscard]] std::vector<ShopMatch> clear_of(std::vector<ShopMatch> rows, const TextRect& dialog);

} // namespace aion2::app
