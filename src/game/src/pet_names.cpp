#include "game/pet_names.hpp"

#include <algorithm>
#include <iterator>

namespace aion2::game {

namespace {

constexpr PetName kPets[] = {
#include "pet_table.inc"
};

/// The plain letter for a Latin-1 letter U+00C0 to U+00FF, lower case; 0 for none.
[[nodiscard]] char plain_letter(uint32_t code) noexcept {
    // U+00E0 to U+00FF; the capitals are the same 32 below.
    constexpr std::string_view kPlain = "aaaaaaaceeeeiiiidnooooo ouuuuyty";
    if (code < 0xC0 || code > 0xFF) return 0;
    if (code < 0xE0) code += 0x20;
    return kPlain[code - 0xE0];
}

} // namespace

std::span<const PetName> all_pets() noexcept { return kPets; }

const PetName* find_pet(uint32_t pet_id) noexcept {
    const auto* it = std::lower_bound(std::begin(kPets), std::end(kPets), pet_id,
                                      [](const PetName& row, uint32_t id) { return row.id < id; });
    return it != std::end(kPets) && it->id == pet_id ? it : nullptr;
}

std::string pet_label(uint32_t pet_id) {
    if (const PetName* pet = find_pet(pet_id)) return pet->english;
    return "Pet #" + std::to_string(pet_id);
}

std::string fold_name(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    const auto space = [&out] {
        if (!out.empty() && out.back() != ' ') out.push_back(' ');
    };
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<uint8_t>(text[i]);
        if (c < 0x80) {
            if (c >= 'A' && c <= 'Z') {
                out.push_back(static_cast<char>(c + ('a' - 'A')));
            } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                out.push_back(static_cast<char>(c));
            } else if (c != '\'') {
                space();  // an apostrophe joins: "Kaisinel's" is "kaisinels"
            }
            continue;
        }
        if ((c & 0xE0U) == 0xC0U && i + 1 < text.size()) {
            const uint32_t code = ((c & 0x1FU) << 6U) | (static_cast<uint8_t>(text[i + 1]) & 0x3FU);
            const char plain = plain_letter(code);
            if (plain > ' ') out.push_back(plain);
            else space();
        } else if ((c & 0xC0U) != 0x80U && (c & 0xF0U) == 0xE0U) {
            // A curly apostrophe (E2 80 99) joins as a straight one does.
            if (text.substr(i, 3) != "\xE2\x80\x99") space();
        }
        while (i + 1 < text.size() && (static_cast<uint8_t>(text[i + 1]) & 0xC0U) == 0x80U) ++i;
    }
    if (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

} // namespace aion2::game
