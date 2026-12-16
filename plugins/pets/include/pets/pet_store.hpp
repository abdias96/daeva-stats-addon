#pragma once

#include "common/config/json.hpp"
#include "pets/pet_plugin.hpp"

namespace aion2::pets {

/// The library as the JSON kept in pets.json: for each character, each pet's level
/// and souls by id.
[[nodiscard]] config::JsonValue to_json(const PetLibrary& library, const std::string& last = {});
/// The library in `json`. What is not a pet is left out.
[[nodiscard]] PetLibrary library_from(const config::JsonValue& json);
/// The character last played, or empty.
[[nodiscard]] std::string last_character_from(const config::JsonValue& json);

} // namespace aion2::pets
