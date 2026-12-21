#include "screen_text.hpp"

#include "common/os/logger.hpp"
#include "text_recognizer.hpp"

#include <roapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <set>

namespace aion2::app::win32 {

namespace {

using namespace std::chrono_literals;

/// Between two readings with no shop on the screen, and with one.
constexpr auto kIdle = 2000ms;
constexpr auto kShop = 400ms;
/// Below this height the picture is enlarged: the recognition misses small letters.
constexpr int kSmallHeight = 1300;
/// The sizes it is read at, one per reading. Each misses a few titles the others get,
/// and those are kept from one reading to the next.
constexpr int kTinyHeight = 800;
constexpr std::array<float, 3> kTinyScales{1.75f, 3.0f, 2.25f};
constexpr std::array<float, 3> kSmallScales{1.75f, 1.25f, 2.0f};
constexpr std::array<float, 3> kLargeScales{1.0f, 1.25f, 1.5f};
/// Lines about souls or pets that go to the log, to see how the game words them.
constexpr size_t kMaxLogged = 100;
/// Times the shop's coming into view goes to the log.
constexpr int kMaxSeenLogged = 50;

/// A picture of a screen area: brightness bytes, `scale` times its size.
struct Picture {
    std::vector<uint8_t> gray;
    int width{0};
    int height{0};
    float scale{1.0f};
};

bool client_area(HWND hwnd, RECT& area) {
    POINT corner{0, 0};
    if (!IsWindow(hwnd) || IsIconic(hwnd) || !GetClientRect(hwnd, &area) || !ClientToScreen(hwnd, &corner)) return false;
    OffsetRect(&area, corner.x, corner.y);
    return area.right - area.left >= 320 && area.bottom - area.top >= 200;
}

bool take_picture(const RECT& area, const std::vector<RECT>& covered, int max_side, size_t turn,
                  Picture& out) {
    const int from_w = area.right - area.left;
    const int from_h = area.bottom - area.top;
    const float scale = picture_scale(from_w, from_h, max_side, turn);
    const int w = static_cast<int>(static_cast<float>(from_w) * scale);
    const int h = static_cast<int>(static_cast<float>(from_h) * scale);

    HDC screen = GetDC(nullptr);
    if (screen == nullptr) return false;
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = memory != nullptr ? CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    bool ok = false;
    if (bitmap != nullptr) {
        HGDIOBJ old = SelectObject(memory, bitmap);
        SetStretchBltMode(memory, HALFTONE);
        ok = scale == 1.0f ? BitBlt(memory, 0, 0, w, h, screen, area.left, area.top, SRCCOPY) != 0
                           : StretchBlt(memory, 0, 0, w, h, screen, area.left, area.top, from_w, from_h, SRCCOPY) != 0;
        for (const RECT& r : covered) {
            const RECT hole{static_cast<LONG>(static_cast<float>(r.left - area.left) * scale),
                            static_cast<LONG>(static_cast<float>(r.top - area.top) * scale),
                            static_cast<LONG>(static_cast<float>(r.right - area.left) * scale),
                            static_cast<LONG>(static_cast<float>(r.bottom - area.top) * scale)};
            FillRect(memory, &hole, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        }
        GdiFlush();
        if (ok) {
            // The brightest channel: names coloured by rarity stay bright on the dark window.
            const auto* px = static_cast<const uint8_t*>(bits);
            const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
            out.gray.resize(count);
            for (size_t i = 0; i < count; ++i) {
                out.gray[i] = std::max({px[i * 4], px[i * 4 + 1], px[i * 4 + 2]});
            }
            out.width = w;
            out.height = h;
            out.scale = scale;
        }
        SelectObject(memory, old);
        DeleteObject(bitmap);
    }
    if (memory != nullptr) DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return ok;
}

/// Logs once each card's title, and the few words of a dialog while the shop is in view, with
/// how many rows came of the picture. Not the chat nor the world: they used up the log's
/// room before the shop was opened, and the chat names players.
void log_lines(const std::vector<TextLine>& lines, size_t rows, std::set<std::string>& logged) {
    for (const TextLine& line : lines) {
        std::string text;
        for (const TextWord& word : line) text += (text.empty() ? "" : " ") + word.text;
        std::string lower = text;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        const auto has = [&](const char* word) { return lower.find(word) != std::string::npos; };
        const bool title = lower.starts_with("pet:") || lower.starts_with("mascota:");
        const bool dialog = rows > 0 && line.size() <= 3 &&
                            (has("buy") || has("purchase") || has("compra") || has("cancel") || has("confirm") ||
                             has("quantity") || has("cantidad") || has("adquirir"));
        if (!title && !dialog) continue;
        if (logged.size() >= kMaxLogged || !logged.insert(text).second) continue;
        os::Logger::info("Soul shop: read \"" + text + "\" (" + std::to_string(rows) + " rows in view)");
    }
}

} // namespace

float picture_scale(int width, int height, int max_side, size_t turn) noexcept {
    const float scale = (height < kTinyHeight    ? kTinyScales
                         : height < kSmallHeight ? kSmallScales
                                                 : kLargeScales)[turn % kSmallScales.size()];
    return std::min(scale, static_cast<float>(max_side) / static_cast<float>(std::max(width, height)));
}

ScreenText::~ScreenText() { stop(); }

void ScreenText::watch(HWND game, std::vector<RECT> covered, std::vector<RECT> own, bool cards_only) {
    const std::lock_guard lock(m_mutex);
    if (game != nullptr && !m_thread.joinable()) {
        m_stop = false;
        m_thread = std::thread([this] { run(); });
    }
    const bool changed = game != m_game;
    m_game = game;
    m_covered = std::move(covered);
    m_own = std::move(own);
    m_cards_only = cards_only;
    if (game == nullptr) {
        m_reading.rows.clear();
        m_page.clear();
    }
    if (changed) m_wake.notify_all();
}

ShopReading ScreenText::reading() const {
    const std::lock_guard lock(m_mutex);
    return m_reading;
}

std::string ScreenText::error() const {
    const std::lock_guard lock(m_mutex);
    return m_error;
}

void ScreenText::stop() {
    {
        const std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable()) m_thread.join();
}

void ScreenText::run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    const HRESULT apartment = RoInitialize(RO_INIT_MULTITHREADED);
    {
        TextRecognizer recognizer;
        std::string error;
        std::set<std::string> logged;
        size_t turn = 0;
        SIZE watched{};
        int seen = 0;
        const bool ready = recognizer.create(error);
        if (!ready) {
            os::Logger::warn(error);
            const std::lock_guard lock(m_mutex);
            m_error = error;
        }
        std::unique_lock lock(m_mutex);
        while (!m_stop && ready) {
            if (m_game == nullptr) {
                m_wake.wait(lock);
                continue;
            }
            const HWND game = m_game;
            const std::vector<RECT> covered = m_covered;
            const std::vector<RECT> own = m_own;
            const bool cards_only = m_cards_only;
            lock.unlock();

            ShopReading next;
            TextRect dialog;
            Picture picture;
            std::vector<TextLine> lines;
            if (client_area(game, next.area) && take_picture(next.area, covered, recognizer.max_side(), turn++, picture) &&
                recognizer.read(picture.gray, picture.width, picture.height, lines, error)) {
                const auto unscaled = [&](const TextRect& r) {
                    return TextRect{r.x / picture.scale, r.y / picture.scale, r.w / picture.scale, r.h / picture.scale};
                };
                next.rows = find_shop_rows(lines);
                for (ShopMatch& row : next.rows) row.rect = unscaled(row.rect);
                dialog = unscaled(find_shop_dialog(lines));
                std::erase_if(next.rows, [&](const ShopMatch& row) {
                    const POINT middle{next.area.left + static_cast<LONG>(row.rect.x + row.rect.w * 0.5f),
                                       next.area.top + static_cast<LONG>(row.rect.y + row.rect.h * 0.5f)};
                    return !row.card &&
                           (cards_only || std::any_of(own.begin(), own.end(),
                                                      [&](const RECT& r) { return PtInRect(&r, middle) != 0; }));
                });
                log_lines(lines, next.rows.size(), logged);
                const SIZE size{next.area.right - next.area.left, next.area.bottom - next.area.top};
                if (size.cx != watched.cx || size.cy != watched.cy) {
                    watched = size;
                    os::Logger::info("Soul shop: watching the game's window, " + std::to_string(size.cx) + "x" +
                                     std::to_string(size.cy));
                }
            } else if (!error.empty()) {
                os::Logger::warn(error);
                error.clear();
            }

            lock.lock();
            // Asked to stop meanwhile: what was read is of a window no longer in front.
            if (m_game != game) continue;
            if (!EqualRect(&next.area, &m_reading.area)) m_page.clear();
            const bool dialog_before = m_page.dialog_open();
            next.rows = m_page.read(std::move(next.rows), dialog);
            const bool dialog_open = m_page.dialog_open();
            if (dialog_open != dialog_before) {
                os::Logger::info(dialog_open ? "Soul shop: a dialog is open over it, " + std::to_string(next.rows.size()) +
                                                   " cards clear of it"
                                             : "Soul shop: the dialog closed, " + std::to_string(next.rows.size()) +
                                                   " cards back");
            }
            if (m_reading.rows.empty() && !next.rows.empty() && seen < kMaxSeenLogged) {
                ++seen;
                os::Logger::info("Soul shop: " + std::to_string(next.rows.size()) + " cards in view");
            }
            const auto pause = next.rows.empty() && !dialog_open ? kIdle : kShop;
            m_reading = std::move(next);
            m_wake.wait_for(lock, pause, [&] { return m_stop || m_game != game; });
        }
    }
    if (SUCCEEDED(apartment)) RoUninitialize();
}

} // namespace aion2::app::win32
