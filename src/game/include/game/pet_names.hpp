#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace aion2::game {

/// A pet the game has, from src/game/data/pets.tsv.
struct PetName {
    uint32_t id;
    /// UTF-8, as the game's English and Spanish clients name it.
    const char* english;
    const char* spanish;
};

/// Every pet named, by id.
[[nodiscard]] std::span<const PetName> all_pets() noexcept;

/// The pet's names. nullptr for an id not listed, such as one a patch added.
[[nodiscard]] const PetName* find_pet(uint32_t pet_id) noexcept;

/// The pet's English name, or "Pet #1234".
[[nodiscard]] std::string pet_label(uint32_t pet_id);

/// `text` for comparing: lower case, without accents, and anything that is neither a
/// letter nor a digit read as one space. "Dragón  Negro" is "dragon negro". Letters
/// outside Latin-1 are dropped.
[[nodiscard]] std::string fold_name(std::string_view text);

} // namespace aion2::game
