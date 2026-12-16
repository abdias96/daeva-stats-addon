#pragma once

#include "common/micros.hpp"
#include "game/plugin.hpp"
#include "pets/pet_book.hpp"
#include "protocol/events.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace aion2::pets {

/// Souls that came in for one pet, for the overlay's feed.
struct SoulGain {
    Micros ts{0};
    uint32_t pet_id{0};
    uint32_t amount{0};
    /// Where they left the pet.
    PetProgress after;
    bool level_up{false};
};

/// What the page and the overlay draw.
struct PetSnapshot {
    /// The character whose pets these are. Empty until the game names them.
    std::string character;
    PetBook book;
    /// Whether the game has sent this character's pets, in this session or one saved.
    /// Without it an empty book says nothing.
    bool known{false};
    /// The same, in this session: the book is what the server has now.
    bool current{false};
    /// Newest first.
    std::vector<SoulGain> gains;
    /// Souls got this session.
    uint64_t souls_gained{0};
    /// Changes whenever the book does.
    uint64_t revision{0};
};

/// Every character's book, by name: what is saved between sessions.
using PetLibrary = std::map<std::string, PetBook>;

/**
 * @brief The Pets plugin: each pet's level and souls.
 *
 * The game sends the list once, as a character enters the world, and afterwards only
 * the souls that come in. So the plugin keeps each character's book: started in the
 * middle of a session, the meter shows the last one saved until the next list. The
 * name comes at that same moment only, so until then the character is taken to be the
 * one last played.
 *
 * The list does not say whose it is. It goes to the character named within
 * kSameEntry of it, before or after: changing characters sends both together.
 */
class PetPlugin final : public game::Plugin {
public:
    static constexpr size_t kMaxGains = 20;
    static constexpr Micros kSameEntry = 20 * kMicrosPerSecond;

    void on_event(const proto::ParsedEvent& event) override;
    void tick(Micros now) override;

    /// The books saved in earlier sessions, and whose was the last in use. Without that
    /// name, a library of one character says it.
    void load(PetLibrary library, std::string last = {});
    /// The character last named by the game, to save with the library.
    [[nodiscard]] const std::string& last_character() const noexcept { return m_last; }
    [[nodiscard]] const PetLibrary& library() const noexcept { return m_library; }
    /// Changes whenever the library does.
    [[nodiscard]] uint64_t library_revision() const noexcept { return m_library_revision; }

    [[nodiscard]] PetSnapshot snapshot() const;

private:
    void on_character(const std::string& name, Micros ts);
    /// The game named `name`.
    void named(const std::string& name);
    void on_list(const proto::PetList& list, Micros ts);
    void on_souls(const proto::PetSouls& souls, Micros ts);
    /// The list waiting for its character is the current one's.
    void settle();
    void store();

    PetLibrary m_library;
    uint64_t m_library_revision{0};
    std::string m_last;
    std::string m_character;
    /// m_character is the last session's: the game has named no one yet.
    bool m_assumed{false};
    Micros m_character_ts{0};
    PetBook m_book;
    bool m_known{false};
    bool m_current{false};
    /// A list came, and no character has been named near it yet.
    bool m_waiting{false};
    Micros m_list_ts{0};
    std::vector<SoulGain> m_gains;
    uint64_t m_souls_gained{0};
    uint64_t m_revision{0};
};

} // namespace aion2::pets
