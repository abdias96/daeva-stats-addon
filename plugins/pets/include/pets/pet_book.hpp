#pragma once

#include "protocol/events.hpp"

#include <cstdint>
#include <map>

namespace aion2::pets {

inline constexpr uint32_t kMaxLevel = 3;
/// The souls each level costs: 5 for the first, 25 more for the second, 75 more for
/// the third.
inline constexpr uint32_t kLevelCost[kMaxLevel] = {5, 25, 75};
/// Souls from nothing to the last level.
inline constexpr uint32_t kSoulsToMax = 105;

/// How far one pet is.
struct PetProgress {
    uint32_t level{0};
    /// Souls towards the next level. 0 at the last.
    uint32_t souls{0};

    [[nodiscard]] bool maxed() const noexcept { return level >= kMaxLevel; }
    /// Souls the next level costs, in all. 0 at the last.
    [[nodiscard]] uint32_t level_cost() const noexcept { return maxed() ? 0 : kLevelCost[level]; }
    /// Every soul put in, the levels' included: 0 to kSoulsToMax.
    [[nodiscard]] uint32_t total() const noexcept;
    /// Souls still missing for the last level.
    [[nodiscard]] uint32_t to_max() const noexcept { return kSoulsToMax - total(); }
    /// Adds souls, levelling up as the game does.
    void add(uint32_t amount) noexcept;

    bool operator==(const PetProgress&) const = default;
};

/// One character's pets by id. A pet not in it has no souls.
using PetBook = std::map<uint32_t, PetProgress>;

[[nodiscard]] PetBook book_from(const proto::PetList& list);
/// `id`'s progress, or none.
[[nodiscard]] PetProgress progress_of(const PetBook& book, uint32_t id) noexcept;

} // namespace aion2::pets
