#pragma once

#include <span>

namespace aion2::app {

/// A window in screen pixels.
struct SnapRect {
    int left{0};
    int top{0};
    int right{0};
    int bottom{0};
    friend bool operator==(const SnapRect&, const SnapRect&) = default;
};

/// Where a window dragged to `moving` lands: its edges pulled onto the nearest edge
/// of `screen` or of one of `others` within `reach` pixels, each axis by itself. The
/// size never changes. Another window pulls on an axis only while the two are side by
/// side on the other one, within `reach`, so one across the screen does not.
[[nodiscard]] SnapRect snap_to_edges(const SnapRect& moving, const SnapRect& screen, std::span<const SnapRect> others,
                                     int reach) noexcept;

} // namespace aion2::app
