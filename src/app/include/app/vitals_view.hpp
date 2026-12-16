#pragma once

#include "app/app_settings.hpp"
#include "app/overlay_view.hpp"
#include "pipeline/pipeline.hpp"
#include "vitals/vitals_tracker.hpp"

#include <string>

namespace aion2::app {

/// One frame's inputs for the vitals overlay. The snapshot may be null before the first.
struct VitalsFrameInput {
    const pipeline::LiveSnapshot* snapshot{nullptr};
    const VitalsSettings* settings{nullptr};
    /// The settings' scale times the monitor's DPI scale.
    float scale{1.0f};
};

/// "31.4k / 31.4k", "31.4k" while the maximum has not been sent, "-" for neither.
[[nodiscard]] std::string gauge_amounts(const vitals::Gauge& gauge);
/// "62%", or the amount alone while the maximum has not been sent.
[[nodiscard]] std::string gauge_percent(const vitals::Gauge& gauge);
/// "3.2 m", "27 m" from ten; empty when it is not known.
[[nodiscard]] std::string distance_text(float metres);

/// Nothing the settings leave on has a figure, for hide_when_empty.
[[nodiscard]] bool vitals_empty(const vitals::VitalsSnapshot& vitals, const VitalsSettings& settings) noexcept;

/// Draws the overlay into the current ImGui frame.
OverlayActions draw_vitals(const VitalsFrameInput& in);

} // namespace aion2::app
