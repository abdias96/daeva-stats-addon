#include "pets/pet_store.hpp"

#include <charconv>
#include <string>

namespace aion2::pets {

config::JsonValue to_json(const PetLibrary& library, const std::string& last) {
    config::JsonValue characters;
    for (const auto& [name, book] : library) {
        config::JsonValue pets{config::JsonValue::ObjectType{}};
        for (const auto& [id, p] : book) {
            if (p == PetProgress{}) continue;
            config::JsonValue pet;
            pet["level"] = p.level;
            pet["souls"] = p.souls;
            pets[std::to_string(id)] = std::move(pet);
        }
        characters[name] = std::move(pets);
    }
    config::JsonValue root;
    root["version"] = 1;
    root["characters"] = std::move(characters);
    if (!last.empty()) root["last"] = last;
    return root;
}

std::string last_character_from(const config::JsonValue& json) { return json["last"].as_string(); }

PetLibrary library_from(const config::JsonValue& json) {
    PetLibrary library;
    const config::JsonValue& characters = json["characters"];
    if (!characters.is_object()) return library;
    for (const auto& [name, pets] : characters.as_object()) {
        if (name.empty() || !pets.is_object()) continue;
        PetBook& book = library[name];
        for (const auto& [key, pet] : pets.as_object()) {
            uint32_t id = 0;
            const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), id);
            if (error != std::errc{} || end != key.data() + key.size() || id == 0) continue;
            const int level = pet["level"].as_int(-1);
            const int souls = pet["souls"].as_int(-1);
            if (level < 0 || level > static_cast<int>(kMaxLevel) || souls < 0) continue;
            PetProgress p{static_cast<uint32_t>(level), static_cast<uint32_t>(souls)};
            if (p.maxed()) p.souls = 0;
            book[id] = p;
        }
    }
    return library;
}

} // namespace aion2::pets
