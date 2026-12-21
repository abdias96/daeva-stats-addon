/// Draws the game's shop at many window sizes, reads it the way the app does, and tells
/// how many cards came out right. Nothing of the game is needed: the cards are drawn with
/// a system font at the size the game gives its titles.
///
///   shop_sizes.exe [pages per size, 2] [font, "Segoe UI"]
///
/// Ends with 1 if over one card in 200 was read as the wrong pet, or one in 10 not read.
/// A third argument prints every line read.
#include "../../src/app/src/win32/screen_text.hpp"
#include "../../src/app/src/win32/text_recognizer.hpp"
#include "app/shop_reader.hpp"
#include "game/pet_names.hpp"

#include <windows.h>

#include <roapi.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace aion2;
using app::ShopMatch;
using app::TextLine;

namespace {

struct Size {
    int w, h;
};
constexpr std::array<Size, 12> kSizes{{{1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {1920, 1200}, {2560, 720},
                                       {2560, 1080}, {2560, 1440}, {3440, 1440}, {5120, 1440}, {2560, 1600}, {3840, 2160}}};
constexpr std::array<float, 3> kInterface{0.8f, 1.0f, 1.2f};
constexpr int kCards = 12;
/// Of a window 720 high, as measured on the game: a card and its title.
constexpr float kCardW = 114.0f;
constexpr float kCardH = 170.0f;
constexpr float kTitleW = 98.0f;
constexpr float kFont = 13.0f;

std::wstring wide(const char* text) {
    std::wstring out(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text, -1, out.data(), static_cast<int>(out.size()));
    out.pop_back();
    return out;
}
std::string narrow(const std::wstring& text) {
    std::string out(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    out.pop_back();
    return out;
}

struct Canvas {
    HDC dc{CreateCompatibleDC(nullptr)};
    HBITMAP bitmap{nullptr};
    uint8_t* px{nullptr};
    Canvas(int w, int h) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        px = static_cast<uint8_t*>(bits);
        SelectObject(dc, bitmap);
    }
    ~Canvas() {
        DeleteDC(dc);
        DeleteObject(bitmap);
    }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
};

int width_of(HDC dc, const std::wstring& text) {
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    return size.cx;
}

void text_at(HDC dc, int middle, int y, const std::wstring& text, COLORREF color) {
    SetTextColor(dc, color);
    TextOutW(dc, middle - width_of(dc, text) / 2, y, text.c_str(), static_cast<int>(text.size()));
}

/// What the title would give if every letter were read right.
std::vector<ShopMatch> ideal(const std::wstring& title) {
    TextLine line;
    const std::string text = narrow(title);
    float x = 10.0f;
    for (size_t from = 0; from < text.size();) {
        const size_t to = std::min(text.find(' ', from), text.size());
        const float w = static_cast<float>(to - from) * 8.0f;
        line.push_back({text.substr(from, to - from), {x, 10.0f, w, 14.0f}});
        x += w + 6.0f;
        from = to + 1;
    }
    return app::find_shop_rows(std::vector<TextLine>{line});
}

struct Card {
    uint32_t pet_id;
    std::wstring title;
    float x, y;
};

struct Tally {
    int cards{0}, right{0}, unread{0}, wrong{0}, nameless{0}, blinks{0};
};

} // namespace

int main(int argc, char** argv) {
    const int pages = argc > 1 ? std::atoi(argv[1]) : 2;
    const std::wstring font_name = wide(argc > 2 ? argv[2] : "Segoe UI");
    RoInitialize(RO_INIT_MULTITHREADED);
    app::win32::TextRecognizer recognizer;
    std::string error;
    if (!recognizer.create(error)) {
        std::printf("%s\n", error.c_str());
        return 2;
    }
    const auto pets = game::all_pets();
    size_t next_pet = 0;
    Tally all;
    for (const Size size : kSizes) {
        for (const float ui : kInterface) {
            for (const bool spanish : {false, true}) {
                Tally tally;
                for (int page = 0; page < pages; ++page) {
                    const float k = static_cast<float>(size.h) / 720.0f * ui;
                    Canvas canvas(size.w, size.h);
                    uint32_t noise = 7;
                    for (size_t i = 0, n = static_cast<size_t>(size.w) * static_cast<size_t>(size.h); i < n; ++i) {
                        noise = noise * 1664525u + 1013904223u;
                        canvas.px[i * 4] = canvas.px[i * 4 + 1] = static_cast<uint8_t>(8 + (noise >> 28));
                        canvas.px[i * 4 + 2] = static_cast<uint8_t>(20 + (noise >> 27));
                    }
                    HFONT font = CreateFontW(-static_cast<int>(std::lround(kFont * k)), 0, 0, 0, FW_NORMAL, 0, 0, 0,
                                             DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, font_name.c_str());
                    HFONT small_font = CreateFontW(-static_cast<int>(std::lround(9.0f * k)), 0, 0, 0, FW_BOLD, 0, 0, 0,
                                                   DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, font_name.c_str());
                    SetBkMode(canvas.dc, TRANSPARENT);
                    std::vector<Card> cards;
                    for (int i = 0; i < kCards; ++i) {
                        const game::PetName& pet = pets[next_pet];
                        next_pet = (next_pet + 37) % pets.size();
                        SelectObject(canvas.dc, font);
                        const std::wstring name = (spanish ? L"Mascota: " : L"Pet: ") + wide(spanish ? pet.spanish : pet.english);
                        std::wstring title = name;
                        for (size_t keep = name.size(); static_cast<float>(width_of(canvas.dc, title)) > kTitleW * k && keep > 1;) {
                            title = name.substr(0, --keep) + L"...";
                        }
                        // Two rows of six around the middle, each card a little lower than the next.
                        const float step = std::min(162.0f * k, static_cast<float>(size.w) / 6.0f);
                        const float x = static_cast<float>(size.w) * 0.5f + (static_cast<float>(i % 6) - 2.5f) * step;
                        const float y = (70.0f + static_cast<float>(i / 6) * 205.0f + static_cast<float>(std::min(i % 6, 5 - i % 6)) * 17.0f) * k;
                        const RECT box{static_cast<LONG>(x - kCardW * k / 2), static_cast<LONG>(y),
                                       static_cast<LONG>(x + kCardW * k / 2), static_cast<LONG>(y + kCardH * k)};
                        HBRUSH back = CreateSolidBrush(RGB(34, 34, 36));
                        FillRect(canvas.dc, &box, back);
                        DeleteObject(back);
                        const int middle = static_cast<int>(x);
                        text_at(canvas.dc, middle, static_cast<int>(y + 28 * k), title, RGB(214, 212, 205));
                        SelectObject(canvas.dc, small_font);
                        text_at(canvas.dc, middle, static_cast<int>(y + 46 * k), spanish ? L"Obtenido" : L"Owned", RGB(90, 230, 225));
                        text_at(canvas.dc, middle, static_cast<int>(y + 142 * k), L"90,000", RGB(240, 240, 240));
                        cards.push_back({pet.id, title, x, y + 28 * k});
                    }
                    GdiFlush();

                    std::vector<ShopMatch> rows;
                    std::array<std::vector<ShopMatch>, 3> reads;
                    for (size_t turn = 0; turn < 3; ++turn) {
                        const float scale = app::win32::picture_scale(size.w, size.h, recognizer.max_side(), turn);
                        const int w = static_cast<int>(static_cast<float>(size.w) * scale);
                        const int h = static_cast<int>(static_cast<float>(size.h) * scale);
                        Canvas picture(w, h);
                        SetStretchBltMode(picture.dc, HALFTONE);
                        StretchBlt(picture.dc, 0, 0, w, h, canvas.dc, 0, 0, size.w, size.h, SRCCOPY);
                        GdiFlush();
                        std::vector<uint8_t> gray(static_cast<size_t>(w) * static_cast<size_t>(h));
                        for (size_t i = 0; i < gray.size(); ++i) {
                            gray[i] = std::max({picture.px[i * 4], picture.px[i * 4 + 1], picture.px[i * 4 + 2]});
                        }
                        std::vector<TextLine> lines;
                        if (!recognizer.read(gray, w, h, lines, error)) std::printf("%s\n", error.c_str());
                        if (argc > 3) {
                            for (const TextLine& line : lines) {
                                std::printf("  %.2f", static_cast<double>(scale));
                                for (const app::TextWord& word : line) std::printf(" %s", word.text.c_str());
                                std::printf("\n");
                            }
                        }
                        std::vector<ShopMatch> read = app::find_shop_rows(lines);
                        for (ShopMatch& m : read) m.rect = {m.rect.x / scale, m.rect.y / scale, m.rect.w / scale, m.rect.h / scale};
                        reads[turn] = read;
                        rows = app::keep_unread_cards(rows, std::move(read));
                    }
                    // The same page read on and on: a count that goes out is one that blinks.
                    app::ShopPage shop;
                    size_t most = 0;
                    for (size_t turn = 0; turn < 12; ++turn) {
                        const size_t shown = shop.read(reads[turn % 3], {}).size();
                        most = std::max(most, shown);
                        if (turn >= 3) tally.blinks += static_cast<int>(most - shown);
                    }
                    for (const Card& card : cards) {
                        ++tally.cards;
                        const std::vector<ShopMatch> best = ideal(card.title);
                        const auto got = std::find_if(rows.begin(), rows.end(), [&](const ShopMatch& m) {
                            return std::fabs(m.rect.x + m.rect.w * 0.5f - card.x) < kCardW * k * 0.5f &&
                                   std::fabs(m.rect.y - card.y) < 20.0f * k;
                        });
                        if (got == rows.end()) {
                            if (best.empty()) ++tally.nameless;
                            else {
                                ++tally.unread;
                                if (argc > 3) std::printf("  unread: %s\n", narrow(card.title).c_str());
                            }
                        } else if (got->pet_id == card.pet_id || got->or_pet_id == card.pet_id) {
                            ++tally.right;
                        } else if (!best.empty() && best[0].pet_id == got->pet_id) {
                            ++tally.right; // two pets with the same name
                        } else {
                            ++tally.wrong;
                            std::printf("  wrong: %s read as %s\n", narrow(card.title).c_str(), game::pet_label(got->pet_id).c_str());
                        }
                    }
                    DeleteObject(font);
                    DeleteObject(small_font);
                }
                std::printf("%4dx%-4d interface %3d%% %s  right %3d/%-3d unread %2d  wrong %2d  cut too short %2d  blinks %d\n", size.w, size.h,
                            static_cast<int>(std::lround(ui * 100)), spanish ? "es" : "en", tally.right, tally.cards, tally.unread,
                            tally.wrong, tally.nameless, tally.blinks);
                std::fflush(stdout);
                all.cards += tally.cards;
                all.right += tally.right;
                all.unread += tally.unread;
                all.wrong += tally.wrong;
                all.nameless += tally.nameless;
                all.blinks += tally.blinks;
            }
        }
    }
    std::printf("all: right %d/%d, unread %d, wrong %d, cut too short %d, blinks %d\n", all.right, all.cards, all.unread, all.wrong, all.nameless, all.blinks);
    return all.wrong * 200 > all.cards || all.unread * 10 > all.cards ? 1 : 0;
}
