#include "pets/pet_plugin.hpp"

#include <utility>
#include <variant>

namespace aion2::pets {

void PetPlugin::on_event(const proto::ParsedEvent& event) {
    if (const auto* id = std::get_if<proto::Identity>(&event.event)) {
        if (id->own && !id->scanned && !id->name.empty()) on_character(id->name, event.ts);
    } else if (const auto* list = std::get_if<proto::PetList>(&event.event)) {
        on_list(*list, event.ts);
    } else if (const auto* souls = std::get_if<proto::PetSouls>(&event.event)) {
        on_souls(*souls, event.ts);
    }
}

void PetPlugin::tick(Micros now) {
    // No one else was named: the list is the character's already here.
    if (m_waiting && !m_character.empty() && !m_assumed && now > m_list_ts + kSameEntry) settle();
}

void PetPlugin::load(PetLibrary library, std::string last) {
    m_library = std::move(library);
    if (last.empty() && m_library.size() == 1) last = m_library.begin()->first;
    m_last = std::move(last);
    const auto it = m_library.find(m_last);
    if (it == m_library.end() || !m_character.empty() || m_known) return;
    m_character = m_last;
    m_assumed = true;
    m_book = it->second;
    m_known = true;
    ++m_revision;
}

void PetPlugin::named(const std::string& name) {
    m_assumed = false;
    if (name == m_last) return;
    m_last = name;
    ++m_library_revision;
}

void PetPlugin::on_character(const std::string& name, Micros ts) {
    m_character_ts = ts;
    named(name);
    if (m_waiting) {
        // The list that came just before is theirs.
        if (name != m_character) {
            m_gains.clear();
            m_souls_gained = 0;
        }
        m_character = name;
        settle();
        return;
    }
    if (name == m_character) return;
    const bool list_unclaimed = m_character.empty() && m_current;
    m_character = name;
    if (list_unclaimed) {
        store();
        return;
    }
    const auto it = m_library.find(name);
    m_known = it != m_library.end();
    m_book = m_known ? it->second : PetBook{};
    m_current = false;
    m_gains.clear();
    m_souls_gained = 0;
    ++m_revision;
}

void PetPlugin::on_list(const proto::PetList& list, Micros ts) {
    m_book = book_from(list);
    m_known = true;
    m_current = true;
    m_list_ts = ts;
    m_waiting = true;
    ++m_revision;
    if (!m_character.empty() && !m_assumed && ts <= m_character_ts + kSameEntry) settle();
}

void PetPlugin::on_souls(const proto::PetSouls& souls, Micros ts) {
    PetProgress& pet = m_book[souls.pet_id];
    const uint32_t before = pet.level;
    pet.add(souls.amount);
    m_gains.insert(m_gains.begin(), SoulGain{ts, souls.pet_id, souls.amount, pet, pet.level > before});
    if (m_gains.size() > kMaxGains) m_gains.resize(kMaxGains);
    m_souls_gained += souls.amount;
    ++m_revision;
    // Without a list to add to, the book is only what came in since: not worth saving.
    if (m_known && !m_waiting) store();
}

void PetPlugin::settle() {
    m_waiting = false;
    store();
}

void PetPlugin::store() {
    if (m_character.empty()) return;
    PetBook& saved = m_library[m_character];
    if (saved == m_book && !m_book.empty()) return;
    saved = m_book;
    ++m_library_revision;
}

PetSnapshot PetPlugin::snapshot() const {
    return {m_character, m_book, m_known, m_current, m_gains, m_souls_gained, m_revision};
}

} // namespace aion2::pets
