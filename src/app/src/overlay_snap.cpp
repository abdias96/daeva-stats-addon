#include "app/overlay_snap.hpp"

#include <cstdlib>

namespace aion2::app {

namespace {

/// The shortest pull seen so far on one axis.
struct Pull {
    int reach;
    int by{0};
    bool any{false};

    void toward(int from, int to) noexcept {
        const int d = to - from;
        if (std::abs(d) > reach || (any && std::abs(d) >= std::abs(by))) return;
        by = d;
        any = true;
    }
};

bool near_each_other(int a0, int a1, int b0, int b1, int reach) noexcept {
    return a0 <= b1 + reach && b0 <= a1 + reach;
}

} // namespace

SnapRect snap_to_edges(const SnapRect& moving, const SnapRect& screen, std::span<const SnapRect> others,
                       int reach) noexcept {
    Pull x{reach};
    Pull y{reach};
    x.toward(moving.left, screen.left);
    x.toward(moving.right, screen.right);
    y.toward(moving.top, screen.top);
    y.toward(moving.bottom, screen.bottom);
    for (const SnapRect& o : others) {
        if (near_each_other(moving.top, moving.bottom, o.top, o.bottom, reach)) {
            x.toward(moving.left, o.left);
            x.toward(moving.right, o.right);
            x.toward(moving.left, o.right);
            x.toward(moving.right, o.left);
        }
        if (near_each_other(moving.left, moving.right, o.left, o.right, reach)) {
            y.toward(moving.top, o.top);
            y.toward(moving.bottom, o.bottom);
            y.toward(moving.top, o.bottom);
            y.toward(moving.bottom, o.top);
        }
    }
    return {moving.left + x.by, moving.top + y.by, moving.right + x.by, moving.bottom + y.by};
}

} // namespace aion2::app
