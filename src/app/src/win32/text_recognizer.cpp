#include "text_recognizer.hpp"

#include <windows.h>

#include <asyncinfo.h>
#include <inspectable.h>
#include <roapi.h>
#include <robuffer.h>
#include <windows.globalization.h>
#include <windows.graphics.imaging.h>
#include <windows.storage.streams.h>
#include <winstring.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <memory>
#include <string_view>

using Microsoft::WRL::ComPtr;
namespace globalization = ABI::Windows::Globalization;
namespace imaging = ABI::Windows::Graphics::Imaging;
namespace streams = ABI::Windows::Storage::Streams;

// mingw has no windows.media.ocr.h. These are its interfaces, in the order of the
// methods of Windows' own metadata; those the meter does not call take untyped
// parameters, and the WinRT collection and operation are declared for the one type
// each holds.
namespace {

struct OcrRect {
    float x, y, width, height;
};

struct OcrWordAbi : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_BoundingRect(OcrRect* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(HSTRING* value) = 0;
};

template <typename T>
struct VectorViewAbi : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetAt(unsigned index, T** item) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(unsigned* size) = 0;
};

struct OcrLineAbi : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Words(VectorViewAbi<OcrWordAbi>** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(HSTRING* value) = 0;
};

struct DoubleReferenceAbi : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Value(double* value) = 0;
};

struct OcrResultAbi : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Lines(VectorViewAbi<OcrLineAbi>** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TextAngle(DoubleReferenceAbi** value) = 0;
};

struct OcrOperationAbi : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(void* handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(void** handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(OcrResultAbi** results) = 0;
};

struct OcrEngineAbi : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RecognizeAsync(imaging::ISoftwareBitmap* bitmap, OcrOperationAbi** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_RecognizerLanguage(globalization::ILanguage** value) = 0;
};

struct OcrEngineStaticsAbi : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_MaxImageDimension(UINT32* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AvailableRecognizerLanguages(VectorViewAbi<globalization::ILanguage>** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsLanguageSupported(globalization::ILanguage* language, boolean* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromLanguage(globalization::ILanguage* language, OcrEngineAbi** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromUserProfileLanguages(OcrEngineAbi** value) = 0;
};

constexpr GUID kOcrEngineStatics{0x5BFFA85A, 0x3384, 0x3540, {0x99, 0x40, 0x69, 0x91, 0x20, 0xD4, 0x28, 0xA8}};

/// The longest a picture may take before it is given up.
constexpr DWORD kReadTimeoutMs = 5000;

std::string hresult_text(const char* what, HRESULT hr) {
    char text[160];
    std::snprintf(text, sizeof(text), "Text recognition: %s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
    return text;
}

template <typename T>
HRESULT factory(const wchar_t* name, const GUID& iid, ComPtr<T>& out) {
    HSTRING_HEADER header;
    HSTRING text = nullptr;
    const HRESULT hr = WindowsCreateStringReference(name, static_cast<UINT32>(std::wcslen(name)), &header, &text);
    if (FAILED(hr)) return hr;
    return RoGetActivationFactory(text, iid, reinterpret_cast<void**>(out.ReleaseAndGetAddressOf()));
}

std::string utf8(HSTRING text) {
    UINT32 length = 0;
    const wchar_t* wide = WindowsGetStringRawBuffer(text, &length);
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size > 0 ? size : 0), '\0');
    if (size > 0) WideCharToMultiByte(CP_UTF8, 0, wide, static_cast<int>(length), out.data(), size, nullptr, nullptr);
    return out;
}

/// Whether the language is written with the letters the names are in: a Russian or Arabic
/// recognition would read them as its own.
bool is_latin(globalization::ILanguage* language) {
    constexpr std::array<std::string_view, 6> kOther{"ru", "uk", "bg", "el", "ar", "sr-Cyrl"};
    HSTRING text = nullptr;
    if (language == nullptr || FAILED(language->get_LanguageTag(&text))) return false;
    const std::string tag = utf8(text);
    WindowsDeleteString(text);
    return std::none_of(kOther.begin(), kOther.end(), [&](std::string_view o) { return tag.starts_with(o); });
}

/// The recognition of the user's languages, or else any installed: Windows has none for a
/// language whose pack was never added, and English reads the names as well.
HRESULT open_engine(OcrEngineStaticsAbi& statics, ComPtr<OcrEngineAbi>& out) {
    const HRESULT hr = statics.TryCreateFromUserProfileLanguages(out.ReleaseAndGetAddressOf());
    ComPtr<globalization::ILanguage> language;
    if (SUCCEEDED(hr) && out && SUCCEEDED(out->get_RecognizerLanguage(language.GetAddressOf())) &&
        is_latin(language.Get())) {
        return hr;
    }
    ComPtr<VectorViewAbi<globalization::ILanguage>> installed;
    unsigned count = 0;
    if (FAILED(statics.get_AvailableRecognizerLanguages(installed.GetAddressOf())) || FAILED(installed->get_Size(&count))) {
        return hr;
    }
    for (unsigned i = 0; i < count; ++i) {
        ComPtr<OcrEngineAbi> engine;
        if (FAILED(installed->GetAt(i, language.ReleaseAndGetAddressOf())) || !is_latin(language.Get()) ||
            FAILED(statics.TryCreateFromLanguage(language.Get(), engine.GetAddressOf())) || !engine) {
            continue;
        }
        out = engine;
        return S_OK;
    }
    return hr;
}

} // namespace

namespace aion2::app::win32 {

struct TextRecognizer::Engine {
    ComPtr<OcrEngineAbi> ocr;
    ComPtr<imaging::ISoftwareBitmapStatics> bitmaps;
    ComPtr<streams::IBufferFactory> buffers;
};

TextRecognizer::~TextRecognizer() { delete m_engine; }

bool TextRecognizer::create(std::string& error) {
    auto engine = std::make_unique<Engine>();
    ComPtr<OcrEngineStaticsAbi> statics;
    HRESULT hr = factory(L"Windows.Media.Ocr.OcrEngine", kOcrEngineStatics, statics);
    if (FAILED(hr)) {
        error = hresult_text("starting it", hr);
        return false;
    }
    UINT32 side = 0;
    hr = statics->get_MaxImageDimension(&side);
    if (SUCCEEDED(hr)) hr = open_engine(*statics.Get(), engine->ocr);
    if (FAILED(hr)) {
        error = hresult_text("opening a language", hr);
        return false;
    }
    if (!engine->ocr) {
        error = "Windows has no text recognition installed. Add a language with it in Settings, Time & language, Language.";
        return false;
    }
    hr = factory(L"Windows.Graphics.Imaging.SoftwareBitmap", __uuidof(imaging::ISoftwareBitmapStatics),
                 engine->bitmaps);
    if (SUCCEEDED(hr)) {
        hr = factory(L"Windows.Storage.Streams.Buffer", __uuidof(streams::IBufferFactory), engine->buffers);
    }
    if (FAILED(hr)) {
        error = hresult_text("preparing pictures", hr);
        return false;
    }
    m_max_side = static_cast<int>(side);
    delete m_engine;
    m_engine = engine.release();
    return true;
}

bool TextRecognizer::read(std::span<const uint8_t> gray, int width, int height, std::vector<TextLine>& lines,
                          std::string& error) {
    lines.clear();
    if (m_engine == nullptr || width <= 0 || height <= 0) return false;
    const size_t size = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (gray.size() < size) return false;

    ComPtr<streams::IBuffer> buffer;
    ComPtr<::Windows::Storage::Streams::IBufferByteAccess> access;
    byte* bytes = nullptr;
    HRESULT hr = m_engine->buffers->Create(static_cast<UINT32>(size), buffer.GetAddressOf());
    if (SUCCEEDED(hr)) hr = buffer->put_Length(static_cast<UINT32>(size));
    if (SUCCEEDED(hr)) hr = buffer.As(&access);
    if (SUCCEEDED(hr)) hr = access->Buffer(&bytes);
    ComPtr<imaging::ISoftwareBitmap> bitmap;
    if (SUCCEEDED(hr)) {
        std::memcpy(bytes, gray.data(), size);
        hr = m_engine->bitmaps->CreateCopyFromBuffer(buffer.Get(), imaging::BitmapPixelFormat_Gray8, width, height,
                                                     bitmap.GetAddressOf());
    }
    ComPtr<OcrOperationAbi> operation;
    if (SUCCEEDED(hr)) hr = m_engine->ocr->RecognizeAsync(bitmap.Get(), operation.GetAddressOf());
    ComPtr<IAsyncInfo> info;
    if (SUCCEEDED(hr)) hr = operation.As(&info);
    if (FAILED(hr)) {
        error = hresult_text("reading", hr);
        return false;
    }
    AsyncStatus status = static_cast<AsyncStatus>(0);
    const ULONGLONG start = GetTickCount64();
    while (SUCCEEDED(hr = info->get_Status(&status)) && static_cast<int>(status) == 0) {
        if (GetTickCount64() - start > kReadTimeoutMs) {
            info->Cancel();
            error = "Text recognition took too long";
            return false;
        }
        Sleep(5);
    }
    ComPtr<OcrResultAbi> result;
    if (SUCCEEDED(hr)) hr = operation->GetResults(result.GetAddressOf());
    ComPtr<VectorViewAbi<OcrLineAbi>> found;
    if (SUCCEEDED(hr)) hr = result->get_Lines(found.GetAddressOf());
    unsigned count = 0;
    if (SUCCEEDED(hr)) hr = found->get_Size(&count);
    if (FAILED(hr)) {
        error = hresult_text("reading", hr);
        return false;
    }
    for (unsigned i = 0; i < count; ++i) {
        ComPtr<OcrLineAbi> line;
        ComPtr<VectorViewAbi<OcrWordAbi>> words;
        unsigned word_count = 0;
        if (FAILED(found->GetAt(i, line.GetAddressOf())) || FAILED(line->get_Words(words.GetAddressOf())) ||
            FAILED(words->get_Size(&word_count))) {
            continue;
        }
        TextLine text;
        for (unsigned w = 0; w < word_count; ++w) {
            ComPtr<OcrWordAbi> word;
            OcrRect r{};
            HSTRING name = nullptr;
            if (FAILED(words->GetAt(w, word.GetAddressOf())) || FAILED(word->get_BoundingRect(&r)) ||
                FAILED(word->get_Text(&name))) {
                continue;
            }
            text.push_back({utf8(name), {r.x, r.y, r.width, r.height}});
            WindowsDeleteString(name);
        }
        if (!text.empty()) lines.push_back(std::move(text));
    }
    // No angle when the text was taken for level.
    ComPtr<DoubleReferenceAbi> turned;
    double angle = 0.0;
    if (SUCCEEDED(result->get_TextAngle(turned.GetAddressOf())) && turned && SUCCEEDED(turned->get_Value(&angle))) {
        turn_back(lines, static_cast<float>(angle), static_cast<float>(width), static_cast<float>(height));
    }
    return true;
}

} // namespace aion2::app::win32
