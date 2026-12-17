#pragma once

#include "game/classes.hpp"
#include <cstdint>

namespace aion2::game {

/// The class a wire class code (Identity::class_code) stands for.
///
/// The codes are not in the community notes, so the table starts empty and every
/// player shows as Unknown with the raw code beside it in aion2meter-replay
/// --events. Fill it from a capture where each class's name is known
/// (docs/procedures/after-game-patch.md).
[[nodiscard]] AionClass class_from_code(uint32_t code) noexcept;

} // namespace aion2::game
