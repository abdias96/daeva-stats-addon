#include "app/shop_reader.hpp"

#include "game/pet_names.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <numbers>
#include <string_view>

namespace aion2::app {

namespace {

/// The shortest name one wrong letter is let through in.
constexpr size_t kFuzzyLetters = 8;
/// The fewest letters of a name cut short that are looked up.
constexpr size_t kCutLetters = 5;
/// The most pieces a title is put together from.
constexpr int kTitlePieces = 4;
/// How wide the dots of a name cut short are, in heights of its letters.
constexpr float kDotsWidth = 1.5f;
/// Names lined up that make a list without the word "soul".
constexpr size_t kListNames = 3;
/// Readings in a row a card is kept through, and with no card read at all.
constexpr uint16_t kMaxUnread = 8;
constexpr uint16_t kEmptyKept = 1;
/// The most words of a line of a dialog: a title or a button.
constexpr size_t kDialogWords = 3;
/// Lines with the same word that make a button of each card.
constexpr long kPageButtons = 3;
/// How far apart two words of one dialog may be, in lines: its title and its buttons.
constexpr float kDialogReach = 25.0f;
/// Readings in a row without its words that close a dialog: one a scale of the picture.
constexpr uint16_t kDialogUnread = 3;
/// Readings in a row with no card that forget the page under a dialog, some half a minute:
/// the words are another window's, and the shop is long closed.
constexpr uint16_t kNoCard = 60;
/// How far below its title a card's count is drawn, in heights of the title, and its
/// own height (pets_view's kCardDrop).
constexpr float kCountBelow = 3.2f;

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

/// A card's title after "Pet:".
struct Title {
    std::string letters;
    TextRect rect;
    bool cut{false};
    /// As wide as the titles cut on the page: its dots may have gone unread.
    bool full{false};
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

bool is_pet_word(std::string_view w) {
    constexpr std::array<std::string_view, 2> kWords{"pet", "mascota"};
    return any_of_words(w, kWords);
}

/// Whether a word ends in the dots of a name cut short. They are read as "...", "..,",
/// or with an ellipsis or a low quote (E2 80 A6, E2 80 9E).
bool ends_cut(std::string_view word) {
    return word.ends_with('.') || word.ends_with(',') || word.ends_with("\xE2\x80\xA6") ||
           word.ends_with("\xE2\x80\x9E");
}

/// Adds the words from line[at] that read on from the title. False when it stops before
/// the line's end.
bool extend(Title& title, const TextLine& line, size_t at) {
    for (size_t i = at; i < line.size(); ++i) {
        const TextRect& r = line[i].rect;
        if (title.cut || r.x - title.rect.right() > 1.5f * std::max(r.h, title.rect.h)) return false;
        title.letters += without_spaces(game::fold_name(line[i].text));
        title.rect = joined(title.rect, r);
        title.cut = ends_cut(line[i].text);
    }
    return !title.cut;
}

/// The line that starts right after the title, or nullptr. The recognition splits a
/// title where the edge of a window over it crosses it.
const TextLine* line_after(const Title& title, std::span<const TextLine> lines) {
    for (const TextLine& line : lines) {
        if (line.empty()) continue;
        const TextRect& r = line.front().rect;
        const float h = std::max(r.h, title.rect.h);
        const float gap = r.x - title.rect.right();
        const float off = (r.y + r.h * 0.5f) - (title.rect.y + title.rect.h * 0.5f);
        if (gap > -0.3f * h && gap < 1.5f * h && std::abs(off) < 0.5f * h) return &line;
    }
    return nullptr;
}

/// The title that starts at line[at], a "Pet:", up to the next card's. No letters if
/// nothing follows.
Title title_at(std::span<const TextLine> lines, const TextLine& line, size_t at) {
    Title title;
    title.rect = line[at].rect;
    // "Pet:Klaw" may come as one word.
    const std::string first = game::fold_name(line[at].text);
    if (const size_t space = first.find(' '); space != std::string::npos) {
        title.letters = without_spaces(first.substr(space + 1));
        title.cut = ends_cut(line[at].text);
    }
    bool open = extend(title, line, at + 1);
    for (int pieces = 1; open && pieces < kTitlePieces; ++pieces) {
        const TextLine* rest = line_after(title, lines);
        open = rest != nullptr && extend(title, *rest, 0);
    }
    return title;
}

/// Whether a letter is so thin that the game would have shown it before the dots: it
/// cuts "Ultimate Wind Spirit" to "Ultimate Wi..." and the Water one to "Ultimate W...".
bool is_thin(char c) { return c == 'i' || c == 'l' || c == 'j'; }

/// `whole` and the pets whose longer names start with the letters too; none if over two.
std::vector<uint32_t> pets_starting(std::string_view letters, uint32_t whole) {
    std::vector<uint32_t> pets{whole};
    for (const Wanted& name : wanted_names()) {
        if (name.letters.size() <= letters.size() || !name.letters.starts_with(letters)) continue;
        if (std::find(pets.begin(), pets.end(), name.pet_id) == pets.end()) pets.push_back(name.pet_id);
    }
    if (pets.size() > 2) pets.clear();
    return pets;
}

/// The pets a title may be, two at most; none if more. Whole names go first, then names
/// that start so, then both with one letter misread.
std::vector<uint32_t> pets_titled(const Title& title) {
    const std::string& read = title.letters;
    for (const bool fuzzy : {false, true}) {
        if (fuzzy && read.size() < kFuzzyLetters) break;
        if (!title.cut) {
            for (const Wanted& name : wanted_names()) {
                if (!(fuzzy ? one_letter_apart(read, name.letters) : read == name.letters)) continue;
                return title.full ? pets_starting(read, name.pet_id) : std::vector<uint32_t>{name.pet_id};
            }
        }
        // The dots may be missed, or the rest covered: then too the start may be enough.
        if (read.size() < kCutLetters) continue;
        std::vector<uint32_t> pets;
        std::vector<uint32_t> thin;
        for (const Wanted& name : wanted_names()) {
            if (name.letters.size() <= read.size()) continue;
            const std::string_view start = std::string_view(name.letters).substr(0, read.size());
            if (!(fuzzy ? one_letter_apart(read, start) : read == start)) continue;
            std::vector<uint32_t>& to = title.cut && !fuzzy && is_thin(name.letters[read.size()]) ? thin : pets;
            if (std::find(to.begin(), to.end(), name.pet_id) == to.end()) to.push_back(name.pet_id);
        }
        if (pets.empty()) pets = std::move(thin);
        if (pets.size() > 2) return {};
        if (!pets.empty()) return pets;
    }
    return {};
}

/// The cards of the game's shop.
std::vector<ShopMatch> find_cards(std::span<const TextLine> lines) {
    std::vector<Title> titles;
    for (const TextLine& line : lines) {
        for (size_t i = 0; i < line.size(); ++i) {
            const std::string folded = game::fold_name(line[i].text);
            if (is_loot_word(folded)) break; // the chat: "Obtained Pet: Klaw"
            if (!is_pet_word(std::string_view(folded).substr(0, folded.find(' ')))) continue;
            titles.push_back(title_at(lines, line, i));
        }
    }
    float widest = 0.0f;
    for (const Title& title : titles) {
        if (title.cut) widest = std::max(widest, title.rect.w);
    }
    std::vector<ShopMatch> cards;
    for (Title& title : titles) {
        title.full = !title.cut && widest > 0.0f && title.rect.w + kDotsWidth * title.rect.h > 0.9f * widest;
        const std::vector<uint32_t> pets = pets_titled(title);
        if (!pets.empty()) cards.push_back({pets[0], title.rect, pets.size() > 1 ? pets[1] : 0, true});
    }
    return cards;
}

/// Whether the gap between the two is under `reach`, across and down.
bool within(const TextRect& a, const TextRect& b, float reach) {
    return std::max(a.x, b.x) - std::min(a.right(), b.right()) < reach &&
           std::max(a.y, b.y) - std::min(a.bottom(), b.bottom()) < reach;
}

/// The same title's box varies by a letter or two between readings.
bool same_place(const ShopMatch& a, const ShopMatch& b) {
    const float ax = a.rect.x + a.rect.w * 0.5f;
    const float bx = b.rect.x + b.rect.w * 0.5f;
    return std::fabs(ax - bx) < 3.0f * a.rect.h && std::fabs(a.rect.y - b.rect.y) < a.rect.h;
}

bool near_line(const TextRect& a, const TextRect& b) {
    const float h = std::max(a.h, b.h);
    const float gap_y = std::max(a.y, b.y) - std::min(a.bottom(), b.bottom());
    const float gap_x = std::max(a.x, b.x) - std::min(a.right(), b.right());
    return gap_y < 1.2f * h && gap_x < 2.5f * h;
}

} // namespace

std::vector<ShopMatch> find_shop_rows(std::span<const TextLine> lines) {
    if (std::vector<ShopMatch> cards = find_cards(lines); !cards.empty()) return cards;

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
            Found f{{pet_id, tokens[i].rect, 0, false}, false, false};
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

void turn_back(std::span<TextLine> lines, float angle, float width, float height) {
    const float radians = angle * std::numbers::pi_v<float> / 180.0f;
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    for (TextLine& line : lines) {
        for (TextWord& word : line) {
            TextRect& r = word.rect;
            const float x = r.x + (r.w - width) * 0.5f;
            const float y = r.y + (r.h - height) * 0.5f;
            r.x = x * c - y * s + (width - r.w) * 0.5f;
            r.y = x * s + y * c + (height - r.h) * 0.5f;
        }
    }
}

std::vector<ShopMatch> keep_unread_cards(const std::vector<ShopMatch>& previous, std::vector<ShopMatch> next) {
    const auto aged = [](ShopMatch m) {
        ++m.unread;
        return m;
    };
    if (previous.empty() || !std::all_of(previous.begin(), previous.end(), [](const ShopMatch& m) { return m.card; })) {
        return next;
    }
    if (next.empty()) {
        // A whole reading missed: once. Twice is a closed shop.
        if (std::any_of(previous.begin(), previous.end(), [](const ShopMatch& m) { return m.unread >= kEmptyKept; })) {
            return next;
        }
        for (const ShopMatch& old : previous) next.push_back(aged(old));
        return next;
    }
    std::vector<ShopMatch> missing;
    std::vector<ShopMatch> disputed;
    size_t again = 0;
    for (const ShopMatch& old : previous) {
        const auto at = std::find_if(next.begin(), next.end(), [&](const ShopMatch& m) { return same_place(old, m); });
        if (at == next.end()) {
            if (old.unread < kMaxUnread) missing.push_back(aged(old));
        } else if (at->pet_id == old.pet_id) {
            ++again;
        } else if (at->pet_id != old.or_pet_id && at->or_pet_id != old.pet_id) {
            disputed.push_back(*at);
        }
    }
    // Another page puts other pets where these were.
    if (again == 0 || again <= disputed.size()) return next;
    // Same page, another pet on the same card: one of the two readings is wrong.
    std::erase_if(next, [&](const ShopMatch& m) {
        return std::any_of(disputed.begin(), disputed.end(), [&](const ShopMatch& d) { return same_place(d, m); });
    });
    next.insert(next.end(), missing.begin(), missing.end());
    return next;
}

TextRect find_shop_dialog(std::span<const TextLine> lines) {
    constexpr std::array<std::string_view, 12> kWords{"purchase", "buy",      "quantity", "cancel",
                                                      "confirm",  "comprar",  "compra",   "cantidad",
                                                      "cancelar", "confirmar", "adquirir", "purchased"};
    // What tells a notice, or the button of the purchase log, from a dialog's own words.
    constexpr std::array<std::string_view, 13> kNotices{"complete",   "completed",  "completada", "completado", "available",
                                                        "unavailable", "disponible", "registrar",  "registro",   "history",
                                                        "historial",  "failed",     "cancelado"};
    struct Said {
        std::string word;
        TextRect rect;
    };
    std::vector<Said> said;
    for (const TextLine& line : lines) {
        if (line.empty() || line.size() > kDialogWords) continue; // a sentence: the chat, a tip
        TextRect rect = line.front().rect;
        std::string word;
        bool notice = false;
        for (const TextWord& w : line) {
            rect = joined(rect, w.rect);
            const std::string folded = game::fold_name(w.text);
            for (size_t from = 0; from < folded.size();) {
                const size_t to = std::min(folded.find(' ', from), folded.size());
                const std::string_view part = std::string_view(folded).substr(from, to - from);
                notice = notice || any_of_words(part, kNotices);
                if (word.empty() && any_of_words(part, kWords)) word = part;
                from = to + 1;
            }
        }
        if (!word.empty() && !notice) said.push_back({word, rect});
    }
    const std::vector<Said> all = said;
    std::erase_if(said, [&](const Said& s) {
        return std::count_if(all.begin(), all.end(), [&](const Said& o) { return o.word == s.word; }) >= kPageButtons;
    });
    TextRect dialog;
    float line_h = 0.0f;
    size_t most = 0;
    while (!said.empty()) {
        // A group: every word within reach of another of it.
        std::vector<Said> group{said.back()};
        said.pop_back();
        for (size_t i = 0; i < group.size(); ++i) {
            const TextRect from = group[i].rect;
            for (size_t k = said.size(); k-- > 0;) {
                if (!within(from, said[k].rect, kDialogReach * std::max(from.h, said[k].rect.h))) continue;
                group.push_back(said[k]);
                said.erase(said.begin() + static_cast<std::ptrdiff_t>(k));
            }
        }
        if (group.size() <= most) continue;
        most = group.size();
        dialog = group.front().rect;
        line_h = 0.0f;
        for (const Said& s : group) {
            dialog = joined(dialog, s.rect);
            line_h = std::max(line_h, s.rect.h);
        }
    }
    // The dialog's edge lies beyond its words.
    if (dialog.w > 0.0f) dialog = {dialog.x - line_h, dialog.y - line_h, dialog.w + 2.0f * line_h, dialog.h + 2.0f * line_h};
    return dialog;
}

std::vector<ShopMatch> clear_of(std::vector<ShopMatch> rows, const TextRect& dialog) {
    if (dialog.w <= 0.0f) return rows;
    // The count is drawn below its card's title.
    const TextRect& around = dialog;
    std::erase_if(rows, [&](const ShopMatch& row) {
        const TextRect spot = row.card ? TextRect{row.rect.x - 2.0f * row.rect.h, row.rect.y,
                                                  row.rect.w + 4.0f * row.rect.h, (kCountBelow + 1.0f) * row.rect.h}
                                       : row.rect;
        return spot.x < around.right() && around.x < spot.right() && spot.y < around.bottom() &&
               around.y < spot.bottom();
    });
    return rows;
}

void ShopPage::clear() { *this = {}; }

const std::vector<ShopMatch>& ShopPage::read(std::vector<ShopMatch> next, const TextRect& dialog) {
    const auto over = [](const std::vector<ShopMatch>& rows, const TextRect& d) {
        return clear_of(rows, d).size() < rows.size();
    };
    if (!dialog_open()) {
        std::vector<ShopMatch> rows = keep_unread_cards(m_shown, next);
        if (!over(rows, dialog)) {
            m_shown = std::move(rows);
            return m_shown;
        }
        // What this reading gave may be the dialog's own line: the page is the one before it.
        m_page = m_shown.empty() ? std::move(rows) : m_shown;
        m_dialog = dialog;
        m_dialog_unread = m_no_card = 0;
    } else {
        m_no_card = next.empty() ? static_cast<uint16_t>(m_no_card + 1) : uint16_t{0};
        const bool seen = over(m_page, dialog) || over(next, dialog);
        m_dialog_unread = seen ? uint16_t{0} : static_cast<uint16_t>(m_dialog_unread + 1);
        // A scale may read only some of its words: it is no smaller for that.
        if (seen) m_dialog = within(m_dialog, dialog, 0.0f) ? joined(m_dialog, dialog) : dialog;
        const bool uncovered = !seen && std::any_of(m_page.begin(), m_page.end(), [&](const ShopMatch& old) {
            return clear_of({old}, m_dialog).empty() && std::any_of(next.begin(), next.end(), [&](const ShopMatch& m) {
                return m.pet_id == old.pet_id && same_place(old, m);
            });
        });
        if (uncovered || m_dialog_unread >= kDialogUnread || m_no_card >= kNoCard) {
            const std::vector<ShopMatch> page = std::move(m_page);
            clear();
            // No card in sight: the shop closed with its dialog.
            if (!next.empty()) m_shown = keep_unread_cards(page, std::move(next));
            return m_shown;
        }
    }
    m_shown = clear_of(keep_unread_cards(clear_of(std::move(m_shown), m_dialog), clear_of(std::move(next), m_dialog)), m_dialog);
    return m_shown;
}

} // namespace aion2::app
