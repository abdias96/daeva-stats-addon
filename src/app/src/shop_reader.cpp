#include "app/shop_reader.hpp"

#include "game/pet_names.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string_view>

namespace aion2::app {

namespace {

/// The shortest name one wrong letter is let through in.
constexpr size_t kFuzzyLetters = 8;
/// Names lined up that make a list without the word "soul".
constexpr size_t kListNames = 3;

/// A name to look for: its letters with no spaces, since the recognition may split or
/// join words.
struct Wanted {
    uint32_t pet_id;
    std::string letters;
};

/// A folded word of a line.
struct Token {
    std::string text;
    TextRect rect;
    size_t line;
    bool used;
};

struct Found {
    ShopMatch match;
    bool soul;
    bool loot;
};

std::string without_spaces(std::string s) {
    std::erase(s, ' ');
    return s;
}

/// Every name in both languages, the longest first, so "Elder Black Dragon" is not
/// read as "Black Dragon".
const std::vector<Wanted>& wanted_names() {
    static const std::vector<Wanted> names = [] {
        std::vector<Wanted> all;
        for (const game::PetName& pet : game::all_pets()) {
            std::string english = without_spaces(game::fold_name(pet.english));
            std::string spanish = without_spaces(game::fold_name(pet.spanish));
            if (spanish != english && !spanish.empty()) all.push_back({pet.id, std::move(spanish)});
            if (!english.empty()) all.push_back({pet.id, std::move(english)});
        }
        std::stable_sort(all.begin(), all.end(),
                         [](const Wanted& a, const Wanted& b) { return a.letters.size() > b.letters.size(); });
        return all;
    }();
    return names;
}

template <size_t N>
bool any_of_words(std::string_view word, const std::array<std::string_view, N>& words) {
    return std::find(words.begin(), words.end(), word) != words.end();
}

bool is_soul_word(std::string_view w) {
    constexpr std::array<std::string_view, 4> kWords{"soul", "souls", "alma", "almas"};
    return any_of_words(w, kWords);
}

bool is_loot_word(std::string_view w) {
    constexpr std::array<std::string_view, 12> kWords{"obtained", "acquired", "received",  "obtenido",
                                                      "obtienes", "obtuviste", "conseguido", "recibido",
                                                      "has",      "consigues", "recibes",    "adquirido"};
    return any_of_words(w, kWords);
}

/// Whether one letter changed, added or missing turns `a` into `b`.
bool one_letter_apart(std::string_view a, std::string_view b) {
    if (a.size() > b.size()) std::swap(a, b);
    if (b.size() - a.size() > 1) return false;
    size_t i = 0;
    while (i < a.size() && a[i] == b[i]) ++i;
    return a.size() == b.size() ? a.substr(std::min(i + 1, a.size())) == b.substr(std::min(i + 1, b.size()))
                                : a.substr(i) == b.substr(i + 1);
}

TextRect joined(const TextRect& a, const TextRect& b) {
    const float x = std::min(a.x, b.x);
    const float y = std::min(a.y, b.y);
    return {x, y, std::max(a.right(), b.right()) - x, std::max(a.bottom(), b.bottom()) - y};
}

/// Whether the second word reads on from the first: on its line and close, or at the
/// start of the next line of the same text.
bool reads_on(const Token& a, const Token& b, const TextRect& line_start) {
    const float h = std::max(a.rect.h, b.rect.h);
    if (a.line == b.line) return b.rect.x - a.rect.right() < 2.5f * h;
    const float drop = b.rect.y - a.rect.y;
    return drop > 0.5f * h && drop < 2.2f * h && std::abs(b.rect.x - line_start.x) < 2.0f * h;
}

/// The pet whose name starts at tokens[at], and how many tokens it takes; 0 for none.
size_t match_at(const std::vector<Token>& tokens, size_t at, bool fuzzy, uint32_t& pet_id) {
    for (const Wanted& name : wanted_names()) {
        if (fuzzy && name.letters.size() < kFuzzyLetters) break; // the longest come first
        std::string letters;
        for (size_t i = at; i < tokens.size(); ++i) {
            if (tokens[i].used || (i > at && !reads_on(tokens[i - 1], tokens[i], tokens[at].rect))) break;
            letters += tokens[i].text;
            if (letters.size() > name.letters.size() + 1) break;
            if (fuzzy ? one_letter_apart(letters, name.letters) : letters == name.letters) {
                pet_id = name.pet_id;
                return i - at + 1;
            }
        }
    }
    return 0;
}

bool near_line(const TextRect& a, const TextRect& b) {
    const float h = std::max(a.h, b.h);
    const float gap_y = std::max(a.y, b.y) - std::min(a.bottom(), b.bottom());
    const float gap_x = std::max(a.x, b.x) - std::min(a.right(), b.right());
    return gap_y < 1.2f * h && gap_x < 2.5f * h;
}

} // namespace

std::vector<ShopMatch> find_shop_rows(std::span<const TextLine> lines) {
    std::vector<Token> tokens;
    std::vector<TextRect> souls;
    std::vector<bool> loot(lines.size(), false);
    for (size_t l = 0; l < lines.size(); ++l) {
        for (const TextWord& word : lines[l]) {
            // "Soul:Klaw" folds to two words; both keep the rectangle of the one read.
            const std::string folded = game::fold_name(word.text);
            for (size_t from = 0; from < folded.size();) {
                const size_t to = std::min(folded.find(' ', from), folded.size());
                const std::string text = folded.substr(from, to - from);
                from = to + 1;
                if (text.empty()) continue;
                if (is_soul_word(text)) souls.push_back(word.rect);
                if (is_loot_word(text)) loot[l] = true;
                tokens.push_back({text, word.rect, l, false});
            }
        }
    }

    std::vector<Found> found;
    for (const bool fuzzy : {false, true}) {
        for (size_t i = 0; i < tokens.size(); ++i) {
            if (tokens[i].used) continue;
            uint32_t pet_id = 0;
            const size_t count = match_at(tokens, i, fuzzy, pet_id);
            if (count == 0) continue;
            Found f{{pet_id, tokens[i].rect}, false, false};
            for (size_t k = i; k < i + count; ++k) {
                tokens[k].used = true;
                f.match.rect = joined(f.match.rect, tokens[k].rect);
                f.loot = f.loot || loot[tokens[k].line];
            }
            f.soul = std::any_of(souls.begin(), souls.end(),
                                 [&](const TextRect& s) { return near_line(s, f.match.rect); });
            found.push_back(f);
            i += count - 1;
        }
    }
    std::erase_if(found, [](const Found& f) { return f.loot; });

    std::vector<ShopMatch> rows;
    for (const Found& f : found) {
        const auto lined_up = std::count_if(found.begin(), found.end(), [&](const Found& o) {
            return std::abs(o.match.rect.x - f.match.rect.x) < f.match.rect.h;
        });
        if (f.soul || static_cast<size_t>(lined_up) >= kListNames) rows.push_back(f.match);
    }
    std::stable_sort(rows.begin(), rows.end(),
                     [](const ShopMatch& a, const ShopMatch& b) { return a.rect.y < b.rect.y; });
    return rows;
}

} // namespace aion2::app
