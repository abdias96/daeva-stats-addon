#pragma once

#include "app/shop_reader.hpp"

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace aion2::app::win32 {

/// The soul shop's rows as last read, in pixels of `area`, the game's client
/// rectangle on the screen when it was.
struct ShopReading {
    RECT area{};
    std::vector<ShopMatch> rows;
};

/// How much a window's picture is enlarged for the reading number `turn`.
[[nodiscard]] float picture_scale(int width, int height, int max_side, size_t turn) noexcept;

/**
 * @brief Reads the soul shop's rows off the game's window, on a thread of its own.
 *
 * It copies the window's picture from the screen, as a screenshot does, and has
 * Windows' own text recognition (Windows.Media.Ocr) read it. The picture stays in
 * memory until the next one. Nothing is read while it is not asked to: the main loop
 * asks only with the game on the screen, with the focus or not, out of a boss fight, with
 * the pets known.
 */
class ScreenText {
public:
    ScreenText() = default;
    ~ScreenText();
    ScreenText(const ScreenText&) = delete;
    ScreenText& operator=(const ScreenText&) = delete;

    /// The game's window to read, or nullptr to stop. `covered` are areas left out
    /// of the picture: other windows over the game, and what the meter itself writes about pets. `own` are its other windows:
    /// a card's title is read through them, but no list. `cards_only` leaves lists out too: in a
    /// fight, names over the monsters could pass for one. Starts the thread when first needed.
    void watch(HWND game, std::vector<RECT> covered, std::vector<RECT> own, bool cards_only);
    [[nodiscard]] ShopReading reading() const;
    /// Why nothing can be read, such as no recognition language installed. Empty while it works.
    [[nodiscard]] std::string error() const;
    void stop();

private:
    void run();

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::thread m_thread;
    HWND m_game{nullptr};
    std::vector<RECT> m_covered;
    std::vector<RECT> m_own;
    bool m_cards_only{false};
    ShopReading m_reading;
    /// The shop's cards from one reading to the next, and the dialog over them.
    ShopPage m_page;
    std::string m_error;
    bool m_stop{false};
};

} // namespace aion2::app::win32
