#pragma once

#include "game/plugin.hpp"
#include "vitals/vitals_tracker.hpp"

namespace aion2::vitals {

/**
 * @brief The Vitals plugin: the local player's bars, their target's and their party's,
 * for the vitals overlay. Fed by the pipeline like the others.
 */
class VitalsPlugin final : public game::Plugin {
public:
    void on_event(const proto::ParsedEvent& event) override { m_tracker.on_event(event); }
    void tick(Micros now) override { m_tracker.tick(now); }
    /// Forgets everything: the plugin was switched off.
    void clear() { m_tracker.clear(); }

    /// What the overlay draws at `now`.
    [[nodiscard]] VitalsSnapshot snapshot(Micros now) const { return m_tracker.snapshot(now); }

private:
    VitalsTracker m_tracker;
};

} // namespace aion2::vitals
