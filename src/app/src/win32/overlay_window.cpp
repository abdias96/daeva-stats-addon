#include "overlay_window.hpp"

#include "app/overlay_chrome.hpp"
#include "app/overlay_snap.hpp"
#include "common/os/logger.hpp"

#include <dwmapi.h>
#include <dxgi.h>
#include <windowsx.h>

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace aion2::app::win32 {

namespace {

constexpr const wchar_t* kWindowClass = L"DaevaStatsOverlay";
constexpr int kMinWidth = 160;
/// How near an edge a dragged overlay sticks, at 100% scaling.
constexpr float kSnapReach = 12.0f;
constexpr int kMinHeight = 90;
/// The aura overlay's default spot: under the meter overlay's default one.
constexpr int kAuraDefaultY = 440;
/// The ping overlay's: right of the meter overlay's default one, at its top.
constexpr int kPingDefaultX = 490;
/// The combat power overlay's: right of the ping overlay's default one.
constexpr int kPowerDefaultX = 720;
/// The PvP overlay's: under the ping overlay's default one, right of the aura
/// overlay's.
constexpr int kPvpDefaultX = 490;
constexpr int kPvpDefaultY = 370;
constexpr int kPetsDefaultX = 490;
constexpr int kPetsDefaultY = 650;
/// The vitals overlay's: right of the PvP and pets overlays' default ones.
constexpr int kVitalsDefaultX = 870;
constexpr int kVitalsDefaultY = 370;

/// A font file of Windows' own, or nothing where it is missing.
std::string windows_font(const char* file) {
    char dir[MAX_PATH] = {};
    const UINT len = GetWindowsDirectoryA(dir, MAX_PATH);
    const std::string path =
        (len > 0 && len < MAX_PATH ? std::string(dir) : std::string("C:\\Windows")) + "\\Fonts\\" + file;
    return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES ? path : std::string();
}

LRESULT CALLBACK overlay_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    auto* self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self == nullptr) return DefWindowProcW(hwnd, msg, wparam, lparam);
    return self->handle_message(hwnd, msg, wparam, lparam);
}

DWORD ex_style(bool locked) {
    DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED;
    if (locked) ex |= WS_EX_TRANSPARENT;
    return ex;
}

/// The saved position if any monitor still shows its top-left corner, else the
/// default. Only -1, -1 means unset: a monitor left of or above the main one has
/// negative coordinates.
POINT start_position(const OverlayPlacement& p) {
    POINT pt{p.x, p.y};
    if ((p.x == -1 && p.y == -1) || MonitorFromPoint(pt, MONITOR_DEFAULTTONULL) == nullptr) {
        pt = POINT{p.default_x, p.default_y};
    }
    return pt;
}

} // namespace

OverlayPlacement placement_of(const OverlaySettings& s, bool plugin_enabled) {
    OverlayPlacement p;
    p.locked = s.locked;
    p.visible = plugin_enabled && s.visible;
    p.scale = s.scale;
    p.x = s.x;
    p.y = s.y;
    p.width = s.width;
    p.height = s.height;
    return p;
}

OverlayPlacement placement_of(const AuraSettings& s, bool plugin_enabled) {
    OverlayPlacement p;
    p.locked = s.locked;
    p.visible = plugin_enabled;
    p.scale = s.scale;
    p.x = s.x;
    p.y = s.y;
    p.width = s.width;
    p.height = s.height;
    p.default_y = kAuraDefaultY;
    return p;
}

OverlayPlacement placement_of(const PingSettings& s, bool plugin_enabled) {
    OverlayPlacement p;
    p.locked = s.locked;
    p.visible = plugin_enabled;
    p.scale = s.scale;
    p.x = s.x;
    p.y = s.y;
    p.width = s.width;
    p.height = s.height;
    p.default_x = kPingDefaultX;
    return p;
}

OverlayPlacement placement_of(const PowerSettings& s, bool plugin_enabled) {
    OverlayPlacement p;
    p.locked = s.locked;
    p.visible = plugin_enabled;
    p.scale = s.scale;
    p.x = s.x;
    p.y = s.y;
    p.width = s.width;
    p.height = s.height;
    p.default_x = kPowerDefaultX;
    return p;
}

OverlayPlacement placement_of(const PvpSettings& s, bool plugin_enabled) {
    OverlayPlacement p;
    p.locked = s.locked;
    p.visible = plugin_enabled;
    p.scale = s.scale;
    p.x = s.x;
    p.y = s.y;
    p.width = s.width;
    p.height = s.height;
    p.default_x = kPvpDefaultX;
    p.default_y = kPvpDefaultY;
    return p;
}

OverlayPlacement placement_of(const PetSettings& s, bool plugin_enabled) {
    OverlayPlacement p;
    p.locked = s.locked;
    p.visible = plugin_enabled;
    p.scale = s.scale;
    p.x = s.x;
    p.y = s.y;
    p.width = s.width;
    p.height = s.height;
    p.default_x = kPetsDefaultX;
    p.default_y = kPetsDefaultY;
    return p;
}

OverlayPlacement placement_of(const VitalsSettings& s, bool plugin_enabled) {
    OverlayPlacement p;
    p.locked = s.locked;
    p.visible = plugin_enabled;
    p.scale = s.scale;
    p.x = s.x;
    p.y = s.y;
    p.width = s.width;
    p.height = s.height;
    p.default_x = kVitalsDefaultX;
    p.default_y = kVitalsDefaultY;
    return p;
}

OverlayWindow::~OverlayWindow() { destroy(); }

bool OverlayWindow::create(const OverlayPlacement& placement, const wchar_t* title, bool hotkeys,
                           std::string& error) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = overlay_wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(kIconResource));
    wc.lpszClassName = kWindowClass;
    // Each further overlay finds the class registered by the first: that call fails, harmlessly.
    RegisterClassExW(&wc);

    m_locked = placement.locked;
    m_visible = placement.visible;
    m_hotkeys = hotkeys;
    m_default = POINT{placement.default_x, placement.default_y};
    const POINT pos = start_position(placement);
    m_hwnd = CreateWindowExW(ex_style(m_locked), kWindowClass, title, WS_POPUP, pos.x, pos.y,
                             std::max(placement.width, kMinWidth), std::max(placement.height, kMinHeight), nullptr,
                             nullptr, inst, this);
    if (m_hwnd == nullptr) {
        error = "cannot create the overlay window";
        return false;
    }
    s_windows.push_back(this);

    // Full layer alpha, then let DWM use the swap chain's per-pixel alpha.
    SetLayeredWindowAttributes(m_hwnd, RGB(0, 0, 0), 255, LWA_ALPHA);
    const MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(m_hwnd, &margins);

    if (!create_device()) {
        error = "cannot create a Direct3D 11 device for the overlay";
        destroy();
        return false;
    }

    IMGUI_CHECKVERSION();
    m_imgui = ImGui::CreateContext();
    ImGui::SetCurrentContext(m_imgui);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // the meter keeps its own geometry in config.json
    io.LogFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui_ImplWin32_Init(m_hwnd);
    ImGui_ImplDX11_Init(m_device.Get(), m_context.Get());
    rebuild_fonts(placement.scale * dpi_scale());

    if (m_hotkeys) register_hotkeys();
    ShowWindow(m_hwnd, m_visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    return true;
}

void OverlayWindow::destroy() {
    std::erase(s_windows, this);
    if (m_imgui != nullptr) {
        ImGuiContext* previous = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(m_imgui);
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(m_imgui);
        ImGui::SetCurrentContext(previous == m_imgui ? nullptr : previous);
        m_imgui = nullptr;
    }
    m_render_target.Reset();
    m_fade_blend.Reset();
    m_swap_chain.Reset();
    m_context.Reset();
    m_device.Reset();
    if (m_hwnd != nullptr) {
        if (m_hotkeys) {
            for (const Hotkey h : {Hotkey::ToggleLock, Hotkey::ToggleVisible, Hotkey::EndFight}) {
                UnregisterHotKey(m_hwnd, static_cast<int>(h));
            }
        }
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
        // Fails while the other overlay still uses the class; the last one out succeeds.
        UnregisterClassW(kWindowClass, GetModuleHandleW(nullptr));
    }
}

bool OverlayWindow::create_device() {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = m_hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    // The blt model: DWM composes its alpha with the extended frame, which a flip
    // model swap chain on a plain HWND does not.
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got{};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                               D3D11_SDK_VERSION, &sd, m_swap_chain.ReleaseAndGetAddressOf(),
                                               m_device.ReleaseAndGetAddressOf(), &got,
                                               m_context.ReleaseAndGetAddressOf());
    if (hr == DXGI_ERROR_UNSUPPORTED) {
        // No usable GPU (a VM, a remote session): software rendering is plenty here.
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                           &sd, m_swap_chain.ReleaseAndGetAddressOf(),
                                           m_device.ReleaseAndGetAddressOf(), &got,
                                           m_context.ReleaseAndGetAddressOf());
    }
    if (FAILED(hr)) return false;
    // The fade: the source counts for nothing, the back buffer for the blend factor.
    D3D11_BLEND_DESC fade{};
    fade.RenderTarget[0].BlendEnable = TRUE;
    fade.RenderTarget[0].SrcBlend = D3D11_BLEND_ZERO;
    fade.RenderTarget[0].DestBlend = D3D11_BLEND_BLEND_FACTOR;
    fade.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    fade.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    fade.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_BLEND_FACTOR;
    fade.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    fade.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    // Without it the overlay is drawn whole, whatever its opacity: no reason to fail.
    if (FAILED(m_device->CreateBlendState(&fade, m_fade_blend.ReleaseAndGetAddressOf()))) {
        os::Logger::warn("cannot create the overlay's fade blend state; its opacity stays at 100%");
    }
    // The overlay never goes fullscreen; keep DXGI's Alt+Enter away from it.
    Microsoft::WRL::ComPtr<IDXGIFactory> factory;
    if (SUCCEEDED(m_swap_chain->GetParent(IID_PPV_ARGS(factory.GetAddressOf())))) {
        factory->MakeWindowAssociation(m_hwnd, DXGI_MWA_NO_ALT_ENTER);
    }
    create_render_target();
    return true;
}

void OverlayWindow::create_render_target() {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> back_buffer;
    if (SUCCEEDED(m_swap_chain->GetBuffer(0, IID_PPV_ARGS(back_buffer.GetAddressOf())))) {
        m_device->CreateRenderTargetView(back_buffer.Get(), nullptr, m_render_target.ReleaseAndGetAddressOf());
    }
}

void OverlayWindow::rebuild_fonts(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    // Class emblems and skill icons in the font's texture, at the size they are drawn:
    // what the overlay asked for, else a text line.
    const float icon_px = std::round((m_icon_px > 0.0f ? m_icon_px : kBaseFontSize) * scale);
    const bool loaded = chrome::build_overlay_fonts(windows_font("segoeui.ttf"), windows_font("segoeuib.ttf"),
                                                    kBaseFontSize * scale, icon_px);
    // ImGui's own font, the fallback, comes at one size: it is scaled instead.
    io.FontGlobalScale = loaded ? 1.0f : scale;
    m_built_icon_px = m_icon_px;
    // The atlas texture is rebuilt by the next NewFrame.
    ImGui_ImplDX11_InvalidateDeviceObjects();

    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);
    style.ScaleAllSizes(scale);
    ImGui::GetStyle() = style;
    m_font_scale = scale;
}

void OverlayWindow::register_hotkeys() {
    const struct {
        Hotkey id;
        UINT key;
        const char* name;
    } keys[] = {
        {Hotkey::ToggleLock, 'L', "Ctrl+Alt+L"},
        {Hotkey::ToggleVisible, 'H', "Ctrl+Alt+H"},
        {Hotkey::EndFight, 'R', "Ctrl+Alt+R"},
    };
    for (const auto& k : keys) {
        if (!RegisterHotKey(m_hwnd, static_cast<int>(k.id), MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, k.key)) {
            os::Logger::warn(std::string("hotkey ") + k.name + " is taken by another program");
        }
    }
}

void OverlayWindow::set_locked(bool locked) {
    m_locked = locked;
    if (m_hwnd == nullptr) return;
    // A click-through window gets no more mouse messages, so ImGui would keep the
    // last position and its hover (a tooltip) for good.
    if (locked && m_imgui != nullptr) {
        ImGui::SetCurrentContext(m_imgui);
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, static_cast<LONG_PTR>(ex_style(locked)));
    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
}

void OverlayWindow::set_visible(bool visible) {
    m_visible = visible;
    if (m_hwnd != nullptr) ShowWindow(m_hwnd, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
}

void OverlayWindow::keep_on_top() {
    if (m_hwnd == nullptr || !m_visible) return;
    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void OverlayWindow::reset_position() {
    if (m_hwnd == nullptr) return;
    SetWindowPos(m_hwnd, nullptr, m_default.x, m_default.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

RECT OverlayWindow::screen_rect() const {
    RECT r{};
    if (m_hwnd != nullptr) GetWindowRect(m_hwnd, &r);
    return r;
}

void OverlayWindow::snap_drag(RECT& rect) const {
    // From the cursor, not from `rect`: Windows moves the rectangle it was last given,
    // so a small drag off an edge would be pulled back forever.
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    const LONG width = rect.right - rect.left;
    const LONG height = rect.bottom - rect.top;
    const SnapRect free{cursor.x - m_grab.x, cursor.y - m_grab.y, cursor.x - m_grab.x + width,
                        cursor.y - m_grab.y + height};
    SnapRect to = free;
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    const bool held = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (s_snapping && !held && GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &monitor)) {
        std::vector<SnapRect> others;
        for (const OverlayWindow* w : s_windows) {
            if (w == this || !w->m_visible || w->m_covers) continue;
            const RECT r = w->screen_rect();
            others.push_back({r.left, r.top, r.right, r.bottom});
        }
        const RECT& m = monitor.rcMonitor;
        to = snap_to_edges(free, {m.left, m.top, m.right, m.bottom}, others,
                           static_cast<int>(kSnapReach * dpi_scale()));
    }
    rect = RECT{to.left, to.top, to.right, to.bottom};
}

void OverlayWindow::cover(const RECT& area) {
    m_covers = true;
    if (m_hwnd == nullptr) return;
    if (const RECT now = screen_rect(); EqualRect(&now, &area)) return;
    SetWindowPos(m_hwnd, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

float OverlayWindow::dpi_scale() const {
    const UINT dpi = m_hwnd != nullptr ? GetDpiForWindow(m_hwnd) : 96;
    return dpi == 0 ? 1.0f : static_cast<float>(dpi) / 96.0f;
}

void OverlayWindow::fade_callback(const ImDrawList*, const ImDrawCmd* cmd) {
    const auto* self = static_cast<const OverlayWindow*>(cmd->UserCallbackData);
    const float factor[4] = {self->m_fade, self->m_fade, self->m_fade, self->m_fade};
    self->m_context->OMSetBlendState(self->m_fade_blend.Get(), factor, 0xFFFFFFFFu);
}

OverlayActions OverlayWindow::render(float scale_setting, float opacity,
                                     const std::function<OverlayActions(float)>& draw) {
    if (m_imgui == nullptr) return {};
    ImGui::SetCurrentContext(m_imgui);
    if (m_resize_width != 0 && m_resize_height != 0) {
        m_render_target.Reset();
        m_swap_chain->ResizeBuffers(0, m_resize_width, m_resize_height, DXGI_FORMAT_UNKNOWN, 0);
        m_resize_width = m_resize_height = 0;
        create_render_target();
    }
    // A failed resize (the device was lost) leaves none: try again next frame.
    if (!m_render_target) {
        create_render_target();
        if (!m_render_target) return {};
    }
    const float scale = scale_setting * dpi_scale();
    if (std::fabs(scale - m_font_scale) > 0.01f || m_icon_px != m_built_icon_px) rebuild_fonts(scale);

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    const OverlayActions actions = draw(scale);
    m_drag_area = actions.drag_area;
    m_resize_grip = actions.resize_grip;
    m_fade = std::clamp(opacity, 0.0f, 1.0f);
    if (m_fade < 0.999f && m_fade_blend) {
        // The whole overlay fades as one: the finished frame is scaled, after every
        // window and tooltip. Fading each shape on its own (ImGui's style alpha) would
        // let a text's shadow, or the bar under it, show through the letters. The back
        // buffer holds premultiplied colour, as DWM composes it, so scaling colour and
        // alpha alike is exactly that opacity. The rectangle is drawn by ImGui's own
        // shaders under fade_callback's blend; its colour does not count.
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        fg->AddCallback(&OverlayWindow::fade_callback, this);
        fg->AddRectFilled(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, IM_COL32_WHITE);
        fg->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    }
    ImGui::Render();

    const float clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    m_context->OMSetRenderTargets(1, m_render_target.GetAddressOf(), nullptr);
    m_context->ClearRenderTargetView(m_render_target.Get(), clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    m_swap_chain->Present(1, 0);
    return actions;
}

LRESULT OverlayWindow::handle_message(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (m_imgui != nullptr) {
        ImGui::SetCurrentContext(m_imgui);
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam)) return 1;
    }

    switch (msg) {
        case WM_NCHITTEST: {
            if (m_locked) return HTTRANSPARENT;
            POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(hwnd, &pt);
            const auto x = static_cast<float>(pt.x);
            const auto y = static_cast<float>(pt.y);
            if (m_resize_grip.contains(x, y)) return HTBOTTOMRIGHT;
            if (m_drag_area.contains(x, y)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_SIZE:
            if (wparam != SIZE_MINIMIZED) {
                m_resize_width = LOWORD(lparam);
                m_resize_height = HIWORD(lparam);
            }
            return 0;
        case WM_ENTERSIZEMOVE: {
            const RECT r = screen_rect();
            GetCursorPos(&m_grab);
            m_grab.x -= r.left;
            m_grab.y -= r.top;
            return 0;
        }
        case WM_MOVING:
            snap_drag(*reinterpret_cast<RECT*>(lparam));
            return TRUE;
        case WM_EXITSIZEMOVE:
            if (on_geometry_changed) on_geometry_changed();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
            info->ptMinTrackSize.x = static_cast<LONG>(kMinWidth * dpi_scale());
            info->ptMinTrackSize.y = static_cast<LONG>(kMinHeight * dpi_scale());
            return 0;
        }
        case WM_DPICHANGED: {
            const auto* suggested = reinterpret_cast<const RECT*>(lparam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_HOTKEY:
            if (on_hotkey) on_hotkey(static_cast<Hotkey>(wparam));
            return 0;
        case WM_CLOSE:
            set_visible(false);  // the tray's Exit quits; closing only hides
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SYSCOMMAND:
            if ((wparam & 0xFFF0) == SC_KEYMENU) return 0;
            break;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

} // namespace aion2::app::win32
