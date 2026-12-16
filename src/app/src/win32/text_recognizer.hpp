#pragma once

#include "app/shop_reader.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace aion2::app::win32 {

/**
 * @brief Windows' own text recognition (Windows.Media.Ocr), in the user's languages.
 *
 * Everything runs on the computer. Create and use it on one thread, which must have
 * called RoInitialize.
 */
class TextRecognizer {
public:
    TextRecognizer() = default;
    ~TextRecognizer();
    TextRecognizer(const TextRecognizer&) = delete;
    TextRecognizer& operator=(const TextRecognizer&) = delete;

    bool create(std::string& error);
    /// The longest side of a picture it takes, in pixels.
    [[nodiscard]] int max_side() const noexcept { return m_max_side; }
    /// Reads a picture of one brightness byte per pixel, rows top down with no padding.
    bool read(std::span<const uint8_t> gray, int width, int height, std::vector<TextLine>& lines,
              std::string& error);

private:
    struct Engine;
    Engine* m_engine{nullptr};
    int m_max_side{0};
};

} // namespace aion2::app::win32
