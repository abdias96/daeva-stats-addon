// daeva-stats.exe: the tray icon, the app window, the overlay and the frame
// loop. Everything that is not Win32 lives in AppRuntime, draw_app, draw_overlay and
// the layers under them.

#include "app_window.hpp"
#include "overlay_window.hpp"
#include "screen_text.hpp"

#include "aion2/version.hpp"
#include "app/app_runtime.hpp"
#include "app/app_settings.hpp"
#include "app/aura_view.hpp"
#include "app/overlay_visibility.hpp"
#include "app/ping_view.hpp"
#include "app/power_view.hpp"
#include "app/pets_view.hpp"
#include "app/vitals_view.hpp"
#include "app/pvp_view.hpp"
#include "app/daeva_link.hpp"
#include "app/updater.hpp"
#include "capture/file_source.hpp"
#include "capture/os/connection_finder.hpp"
#include "capture/os/npcap_source.hpp"
#include "capture/os/pktmon_source.hpp"
#include "capture/packet_source.hpp"
#include "common/os/auto_start.hpp"
#include "common/os/http_client.hpp"
#include "common/os/install_entry.hpp"
#include "common/os/logger.hpp"
#include "common/os/paths.hpp"
#include "common/os/process_launch.hpp"
#include "common/os/single_instance.hpp"
#include "common/os/tray_icon.hpp"
#include "game/map_names.hpp"

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace aion2;
using Clock = std::chrono::steady_clock;

constexpr auto kVisibleFrame = std::chrono::milliseconds(33);
constexpr auto kHiddenFrame = std::chrono::milliseconds(100);
constexpr auto kHousekeeping = std::chrono::seconds(2);
/// Between two looks at where the game's window is and what covers it.
constexpr auto kGameViewEvery = std::chrono::milliseconds(200);
/// How long an updated build waits for the one that installed it to exit.
constexpr auto kRelaunchWait = std::chrono::seconds(15);

enum TrayCommand : uint32_t {
    kOpenApp = 1000,
    kShowHide,
    kLock,
    kEndFight,
    kRecord,
    kOpenHistory,
    kOpenRecordings,
    kOpenConfig,
    kOpenLog,
    kExit,
};

struct CommandLine {
    std::optional<std::filesystem::path> replay;
    double speed{1.0};
    /// Started by the updater (app::RELAUNCH_ARG).
    bool updated{false};
    /// Started again by relaunch_for_capture, with administrator rights.
    bool elevated{false};
    /// `--capture windows`: Packet Monitor even where Npcap is installed.
    bool force_pktmon{false};
    /// Started by Windows at sign-in (os::kAutoStartArg): the tray and overlays only.
    bool autostart{false};
};

constexpr const char* kElevatedArg = "--elevated";

CommandLine parse_command_line() {
    CommandLine cl;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) return cl;
    const std::wstring relaunch_arg(app::RELAUNCH_ARG.begin(), app::RELAUNCH_ARG.end());
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == relaunch_arg) {
            cl.updated = true;
        } else if (arg == os::to_wide(kElevatedArg)) {
            cl.elevated = true;
        } else if (arg == os::to_wide(os::kAutoStartArg)) {
            cl.autostart = true;
        } else if (arg == L"--capture" && i + 1 < argc) {
            cl.force_pktmon = std::wstring(argv[++i]) == L"windows";
        } else if (arg == L"--replay" && i + 1 < argc) {
            cl.replay = std::filesystem::path(argv[++i]);
        } else if (arg == L"--speed" && i + 1 < argc) {
            const double s = _wtof(argv[++i]);
            if (s > 0.0) cl.speed = s;
        }
    }
    LocalFree(argv);
    return cl;
}

/// Npcap where the user has it: it needs no administrator rights and sees ping
/// reducers. Windows' own Packet Monitor everywhere else, with nothing to install.
bool use_pktmon(const CommandLine& cl) {
    if (cl.replay) return false;
    return (cl.force_pktmon || !capture::NpcapSource::installed()) && capture::PktmonSource::available();
}

/// Packet Monitor needs administrator rights: the same program again, which Windows
/// asks the user about. False when they decline, and this one runs on without capture.
bool relaunch_for_capture(const CommandLine& cl) {
    wchar_t exe[MAX_PATH];
    const DWORD len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return false;
    std::vector<std::string> args{kElevatedArg};
    if (cl.force_pktmon) args.insert(args.end(), {"--capture", "windows"});
    if (cl.updated) args.emplace_back(app::RELAUNCH_ARG);
    if (cl.autostart) args.emplace_back(os::kAutoStartArg);
    return os::launch_elevated(exe, args);
}

/// The game's window as it shows on the screen.
struct GameView {
    HWND window{nullptr}; ///< nullptr when it is closed, minimized or wholly covered.
    std::vector<RECT> above; ///< The windows over it.
};

/// Finds the game's window whether or not it has the focus: with a gamepad, or through
/// a stream, it is played while another window keeps it. See-through windows, as
/// overlays are, do not count as over it.
GameView find_game_view(const std::vector<uint32_t>& game_pids) {
    constexpr int kMaxWindows = 2000; // the order may change while it is walked
    GameView view;
    if (game_pids.empty()) return view;
    HWND hwnd = GetTopWindow(nullptr);
    for (int i = 0; hwnd != nullptr && i < kMaxWindows; ++i, hwnd = GetWindow(hwnd, GW_HWNDNEXT)) {
        RECT rect{};
        if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || !GetWindowRect(hwnd, &rect) || IsRectEmpty(&rect)) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        const bool games = std::find(game_pids.begin(), game_pids.end(), static_cast<uint32_t>(pid)) != game_pids.end();
        if (!games) {
            DWORD cloaked = 0;
            if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) == 0 &&
                (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked == 0)) {
                view.above.push_back(rect);
            }
            continue;
        }
        RECT client{};
        POINT corner{0, 0};
        if (!GetClientRect(hwnd, &client) || client.right < 320 || client.bottom < 200 || !ClientToScreen(hwnd, &corner)) {
            continue;
        }
        OffsetRect(&client, corner.x, corner.y);
        HRGN left = CreateRectRgnIndirect(&client);
        for (const RECT& r : view.above) {
            HRGN over = CreateRectRgnIndirect(&r);
            CombineRgn(left, left, over, RGN_DIFF);
            DeleteObject(over);
        }
        RECT box{};
        if (GetRgnBox(left, &box) != NULLREGION) view.window = hwnd;
        DeleteObject(left);
        return view;
    }
    return view;
}

/// The part of the screen the shop's counts need: its rows, and room for the counts to
/// their right, or below for cards. Not the whole game, which may then keep presenting straight to the screen.
RECT shop_labels_area(const app::win32::ShopReading& shop, float dpi_scale) {
    float left = shop.rows.front().rect.x;
    float top = shop.rows.front().rect.y;
    float right = left;
    float bottom = top;
    float below = 0.0f;
    for (const app::ShopMatch& row : shop.rows) {
        if (row.card) below = std::max(below, 3.0f * row.rect.h + 48.0f * dpi_scale);
        left = std::min(left, row.rect.x);
        top = std::min(top, row.rect.y);
        right = std::max(right, row.rect.right());
        bottom = std::max(bottom, row.rect.bottom());
    }
    const LONG margin = static_cast<LONG>(16.0f * dpi_scale);
    const LONG text = static_cast<LONG>(260.0f * dpi_scale);
    return {shop.area.left + static_cast<LONG>(left) - margin, shop.area.top + static_cast<LONG>(top) - margin,
            shop.area.left + static_cast<LONG>(right) + text, shop.area.top + static_cast<LONG>(bottom + below) + margin};
}

/// Whether the game is running and in front (app::foreground_is_game), by process id
/// alone: GetWindowThreadProcessId opens no handle.
bool game_in_front(const std::vector<uint32_t>& game_pids) {
    std::optional<uint32_t> foreground;
    if (HWND fg = GetForegroundWindow(); fg != nullptr) {
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid != 0) foreground = static_cast<uint32_t>(pid);
    }
    return app::foreground_is_game(game_pids, foreground, static_cast<uint32_t>(GetCurrentProcessId()));
}

std::filesystem::path data_dir() {
    std::filesystem::path dir = os::app_data_dir();
    if (dir.empty()) dir = os::executable_dir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const CommandLine cl = parse_command_line();
    const std::filesystem::path data = data_dir();

    // Before the log: opening it starts it afresh, which would wipe the running
    // instance's.
    os::SingleInstance instance;
    // An updated build waits for the one that installed it: its lock frees as it exits.
    const bool primary = cl.updated || cl.elevated ? instance.acquire_within(kRelaunchWait) : instance.try_acquire();
    if (!primary) {
        // The running one shows its overlay.
        instance.notify_existing_instance();
        return 0;
    }
    const bool pktmon = use_pktmon(cl);
    if (pktmon && !cl.elevated && !os::is_elevated()) {
        instance.release();
        if (relaunch_for_capture(cl)) return 0;
        if (!instance.acquire_within(kRelaunchWait)) return 0;
    }

    os::Logger::init(data / "meter.log");
    os::Logger::info(std::string("Daeva Stats ") + VERSION_STRING);
    // After the lock, so the build that left them has exited.
    app::remove_update_leftovers(os::executable_dir());
    // An installed copy updated in place: Windows' app list shows the version it runs.
    os::refresh_install_entry(VERSION_STRING);
    // A value written by an older build starts the window too, or a copy since moved:
    // written again, it names this one and carries kAutoStartArg.
    if (!cl.elevated && os::auto_start_enabled() && !os::set_auto_start(true)) {
        os::Logger::warn("cannot refresh the start-with-Windows entry");
    }

    const std::filesystem::path config_path = data / "config.json";
    app::AppSettings settings = app::load_settings(config_path);
    std::error_code ec;
    if (!std::filesystem::exists(config_path, ec)) {
        const std::string why = app::save_settings(config_path, settings);
        if (!why.empty()) os::Logger::warn("cannot write config.json: " + why);
    }

    app::AppRuntime runtime(settings, data);
    std::unique_ptr<capture::PacketSource> source;
    if (cl.replay) {
        source = std::make_unique<capture::FileSource>(*cl.replay, cl.speed);
    } else if (pktmon) {
        capture::PktmonOptions options;
        options.server_port = static_cast<uint16_t>(settings.capture.server_port);
        options.game_process = settings.capture.game_process;
        source = std::make_unique<capture::PktmonSource>(options);
    } else {
        capture::NpcapOptions npcap;
        npcap.server_port = static_cast<uint16_t>(settings.capture.server_port);
        npcap.game_process = settings.capture.game_process;
        source = std::make_unique<capture::NpcapSource>(npcap);
    }
    // A replay is a recording already.
    const auto apply_keep_sessions = [&] {
        if (!cl.replay) runtime.set_keep_sessions(settings.capture.keep_sessions, settings.capture.keep_sessions_gb);
    };
    apply_keep_sessions();
    std::string capture_error;
    const bool capturing = runtime.start(std::move(source), capture_error);

    app::win32::OverlayWindow window;
    // The class emblems, at the size the rows draw them.
    window.set_icon_px(app::kMeterEmblemPx);
    std::string window_error;
    if (!window.create(app::win32::placement_of(settings.overlay, settings.plugins.combat_meter), L"Daeva Stats",
                       true, window_error)) {
        os::Logger::error(window_error);
        MessageBoxW(nullptr, os::to_wide(window_error).c_str(), L"Daeva Stats", MB_OK | MB_ICONERROR);
        runtime.stop();
        return 1;
    }
    // The Auras plugin's overlay is another window like it, without the hotkeys; the
    // meter runs on without it. Each shows only while its plugin is switched on.
    app::win32::OverlayWindow aura_window;
    std::string aura_error;
    const bool have_auras =
        aura_window.create(app::win32::placement_of(settings.auras, settings.plugins.auras), L"Daeva Stats Auras",
                           false, aura_error);
    if (!have_auras) os::Logger::error(aura_error);
    // The Ping plugin's, a third one on the same terms.
    app::win32::OverlayWindow ping_window;
    std::string ping_error;
    const bool have_ping =
        ping_window.create(app::win32::placement_of(settings.ping, settings.plugins.ping), L"Daeva Stats Ping",
                           false, ping_error);
    if (!have_ping) os::Logger::error(ping_error);
    // The Combat Power plugin's, a fourth.
    app::win32::OverlayWindow power_window;
    std::string power_error;
    const bool have_power =
        power_window.create(app::win32::placement_of(settings.power, settings.plugins.combat_power),
                            L"Daeva Stats Combat Power", false, power_error);
    if (!have_power) os::Logger::error(power_error);
    // The PvP plugin's, a fifth, its atlas holding the class emblems at its rows' size.
    app::win32::OverlayWindow pvp_window;
    pvp_window.set_icon_px(app::kPvpEmblemPx);
    std::string pvp_error;
    const bool have_pvp =
        pvp_window.create(app::win32::placement_of(settings.pvp, settings.plugins.pvp), L"Daeva Stats PvP",
                          false, pvp_error);
    if (!have_pvp) os::Logger::error(pvp_error);
    app::win32::OverlayWindow pets_window;
    std::string pets_error;
    const bool have_pets = pets_window.create(app::win32::placement_of(settings.pets, settings.plugins.pets),
                                              L"Daeva Stats Pets", false, pets_error);
    if (!have_pets) os::Logger::error(pets_error);
    app::win32::OverlayWindow vitals_window;
    std::string vitals_error;
    const bool have_vitals = vitals_window.create(app::win32::placement_of(settings.vitals, settings.plugins.vitals),
                                              L"Daeva Stats Vitals", false, vitals_error);
    if (!have_vitals) os::Logger::error(vitals_error);
    // The counts over the soul shop: never clickable, shown only while a shop is read.
    app::win32::OverlayWindow shop_window;
    std::string shop_error;
    app::win32::OverlayPlacement shop_placement;
    shop_placement.locked = true;
    shop_placement.visible = false;
    const bool have_shop = shop_window.create(shop_placement, L"Daeva Stats Soul Shop", false, shop_error);
    if (!have_shop) os::Logger::error(shop_error);
    std::vector<RECT> shop_labels;  // the counts now on the screen
    app::win32::ScreenText shop_text;
    // The app window is a convenience: without it the overlay and the tray still work.
    app::win32::AppWindow app_window;
    std::string app_error;
    const bool have_app = app_window.create(settings.window, app::win32::OverlayWindow::kIconResource, app_error);
    if (!have_app) os::Logger::error(app_error);
    if (have_app && settings.window.open_at_start && !cl.autostart) app_window.show();

    os::TrayIcon tray;
    bool running = true;
    bool settings_dirty = false;
    const auto save_now = [&] {
        const std::string why = app::save_settings(config_path, settings);
        if (!why.empty()) os::Logger::warn("cannot save config.json: " + why);
        settings_dirty = false;
    };
    // Ctrl+Alt+L and the tray lock or unlock every overlay together.
    const auto set_locked = [&](bool locked) {
        settings.overlay.locked = locked;
        window.set_locked(locked);
        settings.auras.locked = locked;
        if (have_auras) aura_window.set_locked(locked);
        settings.ping.locked = locked;
        if (have_ping) ping_window.set_locked(locked);
        settings.power.locked = locked;
        if (have_power) power_window.set_locked(locked);
        settings.pvp.locked = locked;
        if (have_pvp) pvp_window.set_locked(locked);
        settings.pets.locked = locked;
        if (have_pets) pets_window.set_locked(locked);
        settings.vitals.locked = locked;
        if (have_vitals) vitals_window.set_locked(locked);
        settings_dirty = true;
    };
    // The window follows overlay_shown() each frame; this is the user's switch.
    const auto set_visible = [&](bool visible) {
        settings.overlay.visible = visible;
        settings_dirty = true;
    };
    const auto toggle_recording = [&] {
        runtime.request_recording(!runtime.recording());
    };
    const auto notify = [&](const std::string& title, const std::string& text) {
        if (settings.window.notifications) tray.notify(title, text);
    };
    const auto open_app = [&] {
        if (have_app) app_window.show();
    };
    const auto open_target = [&](app::OpenTarget target) {
        std::error_code dir_ec;
        switch (target) {
            case app::OpenTarget::DataFolder: os::open_with_default_app(data); break;
            case app::OpenTarget::History:
                std::filesystem::create_directories(runtime.history_dir(), dir_ec);
                os::open_with_default_app(runtime.history_dir());
                break;
            case app::OpenTarget::Recordings:
                std::filesystem::create_directories(runtime.captures_dir(), dir_ec);
                os::open_with_default_app(runtime.captures_dir());
                break;
            case app::OpenTarget::Config:
                if (settings_dirty) save_now();
                os::open_with_default_app(config_path);
                break;
            case app::OpenTarget::Log: os::open_with_default_app(os::Logger::log_file_path()); break;
            case app::OpenTarget::None: break;
        }
    };
    // The overlay window follows its settings, which the app window edits in place;
    // whether it shows is decided each frame.
    const auto apply_overlay = [&] {
        if (window.locked() != settings.overlay.locked) window.set_locked(settings.overlay.locked);
        if (have_auras && aura_window.locked() != settings.auras.locked) aura_window.set_locked(settings.auras.locked);
        if (have_ping && ping_window.locked() != settings.ping.locked) ping_window.set_locked(settings.ping.locked);
        if (have_power && power_window.locked() != settings.power.locked) power_window.set_locked(settings.power.locked);
        if (have_pvp && pvp_window.locked() != settings.pvp.locked) pvp_window.set_locked(settings.pvp.locked);
        if (have_pets && pets_window.locked() != settings.pets.locked) pets_window.set_locked(settings.pets.locked);
        if (have_vitals && vitals_window.locked() != settings.vitals.locked) vitals_window.set_locked(settings.vitals.locked);
    };

    window.on_hotkey = [&](app::win32::Hotkey key) {
        switch (key) {
            case app::win32::Hotkey::ToggleLock: set_locked(!settings.overlay.locked); break;
            case app::win32::Hotkey::ToggleVisible: set_visible(!settings.overlay.visible); break;
            case app::win32::Hotkey::EndFight: runtime.request_end_fight(); break;
        }
    };
    window.on_geometry_changed = [&] {
        const RECT r = window.screen_rect();
        settings.overlay.x = r.left;
        settings.overlay.y = r.top;
        settings.overlay.width = r.right - r.left;
        settings.overlay.height = r.bottom - r.top;
        settings_dirty = true;
    };
    aura_window.on_geometry_changed = [&] {
        const RECT r = aura_window.screen_rect();
        settings.auras.x = r.left;
        settings.auras.y = r.top;
        settings.auras.width = r.right - r.left;
        settings.auras.height = r.bottom - r.top;
        settings_dirty = true;
    };
    ping_window.on_geometry_changed = [&] {
        const RECT r = ping_window.screen_rect();
        settings.ping.x = r.left;
        settings.ping.y = r.top;
        settings.ping.width = r.right - r.left;
        settings.ping.height = r.bottom - r.top;
        settings_dirty = true;
    };
    power_window.on_geometry_changed = [&] {
        const RECT r = power_window.screen_rect();
        settings.power.x = r.left;
        settings.power.y = r.top;
        settings.power.width = r.right - r.left;
        settings.power.height = r.bottom - r.top;
        settings_dirty = true;
    };
    pvp_window.on_geometry_changed = [&] {
        const RECT r = pvp_window.screen_rect();
        settings.pvp.x = r.left;
        settings.pvp.y = r.top;
        settings.pvp.width = r.right - r.left;
        settings.pvp.height = r.bottom - r.top;
        settings_dirty = true;
    };
    pets_window.on_geometry_changed = [&] {
        const RECT r = pets_window.screen_rect();
        settings.pets.x = r.left;
        settings.pets.y = r.top;
        settings.pets.width = r.right - r.left;
        settings.pets.height = r.bottom - r.top;
        settings_dirty = true;
    };
    vitals_window.on_geometry_changed = [&] {
        const RECT r = vitals_window.screen_rect();
        settings.vitals.x = r.left;
        settings.vitals.y = r.top;
        settings.vitals.width = r.right - r.left;
        settings.vitals.height = r.bottom - r.top;
        settings_dirty = true;
    };

    tray.create(app::win32::OverlayWindow::kIconResource, instance.activation_message_id());
    tray.set_menu_builder([&] {
        std::vector<os::TrayMenuItem> items;
        items.push_back({kOpenApp, "Open Daeva Stats", false, have_app});
        items.push_back({0, "", false, true, true});
        items.push_back({kShowHide, settings.overlay.visible ? "Hide overlay\tCtrl+Alt+H" : "Show overlay\tCtrl+Alt+H"});
        items.push_back({kLock, "Lock (click-through)\tCtrl+Alt+L", settings.overlay.locked});
        items.push_back({kEndFight, "End current fight\tCtrl+Alt+R"});
        items.push_back({kRecord, "Record capture", runtime.recording()});
        items.push_back({0, "", false, true, true});
        items.push_back({kOpenHistory, "Open history folder"});
        items.push_back({kOpenRecordings, "Open recordings folder"});
        items.push_back({kOpenConfig, "Open config.json"});
        items.push_back({kOpenLog, "Open log"});
        items.push_back({0, "", false, true, true});
        items.push_back({kExit, "Exit"});
        return items;
    });
    // A click on the icon, or a second launch, opens the app window.
    tray.set_on_activate([&] {
        if (have_app) {
            open_app();
        } else {
            set_visible(true);
        }
    });
    app_window.on_close = [&] {
        if (settings.window.close_to_tray) {
            app_window.hide();
        } else {
            running = false;
        }
    };
    app_window.on_geometry_changed = [&] {
        const RECT r = app_window.screen_rect();
        settings.window.x = r.left;
        settings.window.y = r.top;
        settings.window.width = r.right - r.left;
        settings.window.height = r.bottom - r.top;
        settings_dirty = true;
    };
    tray.set_on_command([&](uint32_t id) {
        switch (id) {
            case kOpenApp: open_app(); break;
            case kShowHide: set_visible(!settings.overlay.visible); break;
            case kLock: set_locked(!settings.overlay.locked); break;
            case kEndFight: runtime.request_end_fight(); break;
            case kRecord: toggle_recording(); break;
            case kOpenHistory: open_target(app::OpenTarget::History); break;
            case kOpenRecordings: open_target(app::OpenTarget::Recordings); break;
            case kOpenConfig: open_target(app::OpenTarget::Config); break;
            case kOpenLog: open_target(app::OpenTarget::Log); break;
            case kExit: running = false; break;
            default: break;
        }
    });
    if (!capturing) notify("Daeva Stats", capture_error);
    if (cl.updated) notify("Daeva Stats", std::string("Updated to version ") + VERSION_STRING + ".");

    app::Updater updater(os::executable_dir());
    app::UpdateNotifier update_notifier;

    // A recording played back is someone's past, maybe not this player's: never uploaded.
    std::optional<app::DaevaLink> daeva;
    if (!cl.replay && os::http_supported()) {
        daeva.emplace();
        daeva->configure(settings.daeva, capture::wall_clock_now());
        daeva->start();
    }

    app::AppViewState app_view;
    // The overlay's hide conditions: when a fight was last seen live, and the game's
    // processes, refreshed with the housekeeping.
    std::optional<Clock::time_point> last_live;
    std::vector<uint32_t> game_pids = capture::game_process_ids(settings.capture.game_process);
    bool start_with_windows = os::auto_start_enabled();
    const std::string data_utf8 = os::to_utf8(data);
    const std::string log_utf8 = os::to_utf8(os::Logger::log_file_path());
    std::vector<meter::HistoryEntry> history;
    uint64_t history_revision = 0;
    // The fights saved since last asked go to the Daeva Stats link, window open or not.
    uint64_t linked_revision = 0;
    const auto link_fights = [&] {
        const uint64_t revision = runtime.history_revision();
        if (!daeva || revision == linked_revision) return;
        linked_revision = revision;
        if (!settings.daeva.fights || settings.daeva.code.empty()) return;
        const auto latest = runtime.snapshot();
        for (const std::string& file : daeva->new_fights(runtime.history())) {
            if (const auto fight = runtime.load_fight(file)) {
                daeva->add_fight(latest ? std::string_view(latest->local_name) : std::string_view(), *fight);
            }
        }
    };
    bool was_recording = false;
    auto last_housekeeping = Clock::now();
    GameView game_view;
    auto last_game_view = Clock::time_point{};
    app::EventAlerts event_alerts;
    // When the snapshot on view arrived: the aura bars count down from it.
    const pipeline::LiveSnapshot* aura_snapshot = nullptr;
    auto aura_snapshot_at = Clock::now();
    const auto started = Clock::now();

    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;
        const auto frame_start = Clock::now();

        updater.tick(frame_start, os::http_supported() && settings.window.check_for_updates);
        const app::UpdateStatus update = updater.status();
        if (update.state == app::UpdateState::Available && update.release) {
            if (const auto notice = update_notifier.update(update.release->version)) {
                notify(notice->title, notice->message);
            }
        }
        if (update.state == app::UpdateState::Ready && updater.apply_staged()) {
            const std::filesystem::path exe = updater.install_dir() / app::UPDATE_EXE_NAME;
            if (os::launch_detached(exe, {std::string(app::RELAUNCH_ARG)})) {
                os::Logger::info("restarting into the update");
                break;
            }
            os::Logger::warn("cannot start the updated meter; restart it to finish updating");
        }

        if (daeva) daeva->configure(settings.daeva, capture::wall_clock_now());

        const bool show_app = have_app && app_window.visible();
        // The revision before the list: a save in between then shows next frame
        // instead of being taken as seen.
        if (show_app) {
            if (const uint64_t revision = runtime.history_revision(); revision != history_revision) {
                history = runtime.history();
                history_revision = revision;
            }
        }
        const auto snapshot = runtime.snapshot();
        if (daeva && snapshot != nullptr) {
            daeva->observe(snapshot->local_name, snapshot->pvp.feed, capture::wall_clock_now());
        }
        link_fights();
        for (const app::UpcomingEvent& e : event_alerts.due(settings.events, capture::wall_clock_now())) {
            notify(app::event_name(e.event), "Starts at " + common::local_clock(e.start) + ", your time.");
        }

        if (show_app) {
            app::AppFrameInput input;
            input.snapshot = snapshot.get();
            input.history = &history;
            // The window, not the pipeline: naming a day "Today" is no capture time.
            input.now = capture::wall_clock_now();
            input.source_status = runtime.source_status();
            input.recording = runtime.recording();
            input.recording_path = runtime.recording_path();
            input.keeping_session = runtime.keeping_session();
            input.settings = &settings;
            input.start_with_windows = start_with_windows;
            input.data_dir = data_utf8;
            input.log_path = log_utf8;
            input.update = update;
            if (daeva) input.daeva = daeva->status();
            const app::AppActions actions = app_window.render(input, app_view);

            if (actions.check_updates) updater.check_now();
            if (actions.install_update) updater.install();
            if (actions.open_release_notes && update.release) os::open_url(update.release->page_url);
            if (actions.save_settings) apply_keep_sessions();
            if (actions.overlay_changed) apply_overlay();
            if (actions.engine_changed) runtime.update_settings(settings.meter, settings.history, settings.plugins);
            if (actions.save_settings) {
                save_now();
            } else if (actions.settings_changed) {
                settings_dirty = true;
            }
            if (actions.start_with_windows) {
                if (os::set_auto_start(*actions.start_with_windows)) {
                    start_with_windows = *actions.start_with_windows;
                } else {
                    os::Logger::warn("cannot change Start with Windows");
                }
            }
            if (actions.end_fight) runtime.request_end_fight();
            if (actions.toggle_recording) toggle_recording();
            if (actions.clear_history) runtime.request_clear_history();
            if (!actions.delete_files.empty()) runtime.request_delete_fights(actions.delete_files);
            if (!actions.keep_files.empty()) runtime.request_keep_fights(actions.keep_files, true);
            if (!actions.unkeep_files.empty()) runtime.request_keep_fights(actions.unkeep_files, false);
            if (actions.reset_overlay_position) {
                window.reset_position();
                settings.overlay.x = -1;
                settings.overlay.y = -1;
                save_now();
            }
            if (actions.reset_aura_position && have_auras) {
                aura_window.reset_position();
                settings.auras.x = -1;
                settings.auras.y = -1;
                save_now();
            }
            if (actions.reset_ping_position && have_ping) {
                ping_window.reset_position();
                settings.ping.x = -1;
                settings.ping.y = -1;
                save_now();
            }
            if (actions.reset_power_position && have_power) {
                power_window.reset_position();
                settings.power.x = -1;
                settings.power.y = -1;
                save_now();
            }
            if (actions.reset_pvp_position && have_pvp) {
                pvp_window.reset_position();
                settings.pvp.x = -1;
                settings.pvp.y = -1;
                save_now();
            }
            if (actions.reset_pets_position && have_pets) {
                pets_window.reset_position();
                settings.pets.x = -1;
                settings.pets.y = -1;
                save_now();
            }
            if (actions.reset_vitals_position && have_vitals) {
                vitals_window.reset_position();
                settings.vitals.x = -1;
                settings.vitals.y = -1;
                save_now();
            }
            if (actions.reset_pvp) runtime.request_pvp_reset();
            open_target(actions.open);
            if (actions.check_daeva && daeva) {
                daeva->configure(settings.daeva, capture::wall_clock_now());
                daeva->check_now();
            }
            if (actions.open_daeva_account) os::open_url(std::string(app::DAEVA_ACCOUNT_URL));
            if (!actions.load_file.empty()) {
                app_view.selected_file = actions.load_file;
                app_view.selected_fight = runtime.load_fight(actions.load_file);
            }
        }

        app::win32::OverlayWindow::set_snapping(settings.window.snap_overlays);
        app::OverlayConditions conditions;
        conditions.fight_live = snapshot != nullptr && snapshot->fight.live;
        conditions.boss_fight_live = conditions.fight_live && snapshot->fight.boss.is_boss;
        if (conditions.fight_live) last_live = Clock::now();
        if (last_live) {
            conditions.seconds_since_fight = std::chrono::duration<double>(Clock::now() - *last_live).count();
        }
        conditions.game_in_front = game_in_front(game_pids);
        conditions.in_dungeon = snapshot != nullptr && game::is_dungeon(snapshot->map_id);
        conditions.power_empty = settings.plugins.combat_power && settings.power.hide_when_empty &&
                                 app::power_layout(snapshot != nullptr ? snapshot->power : combat_power::PowerSnapshot{},
                                                   settings.power)
                                     .empty();
        conditions.pvp_empty = settings.plugins.pvp && settings.pvp.hide_when_empty &&
                               app::pvp_layout(snapshot != nullptr ? snapshot->pvp : pvp::PvpSnapshot{}, settings.pvp)
                                   .empty;
        conditions.pets_empty =
            settings.plugins.pets && settings.pets.hide_when_empty &&
            (snapshot == nullptr || app::pet_layout(snapshot->pets, settings.pets).rows.empty());
        conditions.vitals_empty =
            settings.plugins.vitals && settings.vitals.hide_when_empty &&
            (snapshot == nullptr || app::vitals_empty(snapshot->vitals, settings.vitals));
        conditions.pvp_fought_on_map = snapshot != nullptr && snapshot->pvp.fought_on_map;
        if (const bool shown = app::overlay_shown(settings, conditions); shown != window.visible()) {
            window.set_visible(shown);
        }

        if (window.visible()) {
            app::OverlayFrameInput input;
            input.snapshot = snapshot.get();
            input.source_status = runtime.source_status();
            input.recording = runtime.recording();
            input.settings = &settings.overlay;
            input.event = app::event_line(settings.events, capture::wall_clock_now());
            const app::OverlayActions actions =
                window.render(settings.overlay.scale, app::idle_fade(settings, settings.overlay.opacity, settings.overlay.locked, conditions), [&](float scale) {
                    input.scale = scale;
                    return app::draw_overlay(input);
                });

            if (actions.lock) {
                settings.overlay.locked = true;
                window.set_locked(true);
                settings_dirty = true;
            }
            if (actions.open_app) open_app();
        }

        if (have_auras) {
            if (const bool shown = app::auras_shown(settings, conditions);
                shown != aura_window.visible()) {
                aura_window.set_visible(shown);
            }
            if (snapshot.get() != aura_snapshot) {
                aura_snapshot = snapshot.get();
                aura_snapshot_at = Clock::now();
            }
            if (aura_window.visible()) {
                app::AuraFrameInput input;
                input.snapshot = snapshot.get();
                input.settings = &settings.auras;
                if (snapshot != nullptr) {
                    const auto since = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - aura_snapshot_at);
                    input.now = app::aura_display_time(snapshot->now, static_cast<Micros>(since.count()));
                }
                input.pulse_s = std::chrono::duration<double>(Clock::now() - started).count();
                aura_window.set_icon_px(settings.auras.icons ? static_cast<float>(settings.auras.icon_size)
                                                             : app::kAuraBarIconPx);
                const app::OverlayActions actions =
                    aura_window.render(settings.auras.scale, app::idle_fade(settings, settings.auras.opacity, settings.auras.locked, conditions), [&](float scale) {
                        input.scale = scale;
                        return app::draw_auras(input);
                    });
                if (actions.lock) {
                    settings.auras.locked = true;
                    aura_window.set_locked(true);
                    settings_dirty = true;
                }
                if (actions.open_app) open_app();
            }
        }

        if (have_ping) {
            if (const bool shown = app::ping_shown(settings, conditions); shown != ping_window.visible()) {
                ping_window.set_visible(shown);
            }
            if (ping_window.visible()) {
                app::PingFrameInput input;
                input.snapshot = snapshot.get();
                input.settings = &settings.ping;
                const app::OverlayActions actions =
                    ping_window.render(settings.ping.scale, app::idle_fade(settings, settings.ping.opacity, settings.ping.locked, conditions), [&](float scale) {
                        input.scale = scale;
                        return app::draw_ping(input);
                    });
                if (actions.lock) {
                    settings.ping.locked = true;
                    ping_window.set_locked(true);
                    settings_dirty = true;
                }
                if (actions.open_app) open_app();
            }
        }

        if (have_power) {
            if (const bool shown = app::power_shown(settings, conditions); shown != power_window.visible()) {
                power_window.set_visible(shown);
            }
            if (power_window.visible()) {
                app::PowerFrameInput input;
                input.snapshot = snapshot.get();
                input.settings = &settings.power;
                const app::OverlayActions actions =
                    power_window.render(settings.power.scale, app::idle_fade(settings, settings.power.opacity, settings.power.locked, conditions), [&](float scale) {
                        input.scale = scale;
                        return app::draw_power(input);
                    });
                if (actions.lock) {
                    settings.power.locked = true;
                    power_window.set_locked(true);
                    settings_dirty = true;
                }
                if (actions.open_app) open_app();
            }
        }

        if (have_pvp) {
            if (const bool shown = app::pvp_shown(settings, conditions); shown != pvp_window.visible()) {
                pvp_window.set_visible(shown);
            }
            if (pvp_window.visible()) {
                app::PvpFrameInput input;
                input.snapshot = snapshot.get();
                input.settings = &settings.pvp;
                const app::OverlayActions actions =
                    pvp_window.render(settings.pvp.scale, app::idle_fade(settings, settings.pvp.opacity, settings.pvp.locked, conditions), [&](float scale) {
                        input.scale = scale;
                        return app::draw_pvp(input);
                    });
                if (actions.lock) {
                    settings.pvp.locked = true;
                    pvp_window.set_locked(true);
                    settings_dirty = true;
                }
                if (actions.open_app) open_app();
            }
        }

        if (have_pets) {
            if (const bool shown = app::pets_shown(settings, conditions); shown != pets_window.visible()) {
                pets_window.set_visible(shown);
            }
            if (pets_window.visible()) {
                app::PetFrameInput input;
                input.snapshot = snapshot.get();
                input.settings = &settings.pets;
                const app::OverlayActions actions =
                    pets_window.render(settings.pets.scale, settings.pets.opacity, [&](float scale) {
                        input.scale = scale;
                        return app::draw_pets(input);
                    });
                if (actions.lock) {
                    settings.pets.locked = true;
                    pets_window.set_locked(true);
                    settings_dirty = true;
                }
                if (actions.open_app) open_app();
            }
        }
        if (have_vitals) {
            if (const bool shown = app::vitals_shown(settings, conditions); shown != vitals_window.visible()) {
                vitals_window.set_visible(shown);
            }
            if (vitals_window.visible()) {
                app::VitalsFrameInput input;
                input.snapshot = snapshot.get();
                input.settings = &settings.vitals;
                const app::OverlayActions actions =
                    vitals_window.render(settings.vitals.scale, app::idle_fade(settings, settings.vitals.opacity, settings.vitals.locked, conditions), [&](float scale) {
                        input.scale = scale;
                        return app::draw_vitals(input);
                    });
                if (actions.lock) {
                    settings.vitals.locked = true;
                    vitals_window.set_locked(true);
                    settings_dirty = true;
                }
                if (actions.open_app) open_app();
            }
        }

        if (have_shop) {
            // Read only with something to say: the pets known, the game on the screen,
            // with the focus or not, and no boss fight going on.
            const bool wanted = app::shop_read(settings, conditions) && snapshot != nullptr && snapshot->pets.known;
            if (wanted && Clock::now() - last_game_view >= kGameViewEvery) {
                last_game_view = Clock::now();
                game_view = find_game_view(game_pids);
            }
            const HWND game = wanted ? game_view.window : nullptr;
            std::vector<RECT> covered;
            std::vector<RECT> own;
            if (game != nullptr) {
                for (const app::win32::OverlayWindow* w :
                     {&window, &aura_window, &ping_window, &power_window, &pvp_window, &vitals_window}) {
                    if (w->visible()) own.push_back(w->screen_rect());
                }
                covered = game_view.above;
                if (pets_window.visible()) covered.push_back(pets_window.screen_rect());
                // The counts too. Hiding their window from capture would also hide them
                // from who plays through a stream (Sunshine, Moonlight, Steam Link).
                if (shop_window.visible()) covered.insert(covered.end(), shop_labels.begin(), shop_labels.end());
            }
            shop_text.watch(game, std::move(covered), std::move(own), conditions.fight_live);
            app::win32::ShopReading shop = shop_text.reading();
            // No count over a window opened on top of the shop since it was read.
            for (const RECT& r : game_view.above) {
                shop.rows = app::clear_of(std::move(shop.rows),
                                          {static_cast<float>(r.left - shop.area.left), static_cast<float>(r.top - shop.area.top),
                                           static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top)});
            }
            const bool shown = game != nullptr && !shop.rows.empty();
            if (shown) {
                const RECT area = shop_labels_area(shop, shop_window.dpi_scale());
                shop_window.cover(area);
                if (!shop_window.visible()) shop_window.set_visible(true);
                shop_window.render(1.0f, 1.0f, [&](float) {
                    shop_labels.clear();
                    for (const app::TextRect& box : app::draw_shop_counts(
                             shop.rows, snapshot->pets.book, static_cast<float>(area.left - shop.area.left),
                             static_cast<float>(area.top - shop.area.top))) {
                        const LONG left = shop.area.left + static_cast<LONG>(box.x);
                        const LONG top = shop.area.top + static_cast<LONG>(box.y);
                        shop_labels.push_back({left - 1, top - 1, left + static_cast<LONG>(box.w) + 2,
                                               top + static_cast<LONG>(box.h) + 2});
                    }
                    return app::OverlayActions{};
                });
            } else if (shop_window.visible()) {
                shop_window.set_visible(false);
            }
        }

        if (Clock::now() - last_housekeeping >= kHousekeeping) {
            last_housekeeping = Clock::now();
            window.keep_on_top();
            if (have_auras) aura_window.keep_on_top();
            if (have_ping) ping_window.keep_on_top();
            if (have_power) power_window.keep_on_top();
            if (have_pvp) pvp_window.keep_on_top();
            if (have_pets) pets_window.keep_on_top();
            if (have_vitals) vitals_window.keep_on_top();
            if (have_shop) shop_window.keep_on_top();
            if (settings.overlay.hide_when_game_unfocused || settings.auras.hide_when_game_unfocused ||
                settings.ping.hide_when_game_unfocused || settings.power.hide_when_game_unfocused ||
                settings.pvp.hide_when_game_unfocused || settings.pets.hide_when_game_unfocused ||
                settings.vitals.hide_when_game_unfocused ||
                (settings.plugins.pets && settings.pets.shop_counts)) {
                game_pids = capture::game_process_ids(settings.capture.game_process);
            }
            std::string tip = "Daeva Stats";
            const std::string status = runtime.source_status();
            if (!status.empty()) tip += "\n" + status;
            tray.set_tooltip(tip.substr(0, 120));
            const bool recording = runtime.recording();
            if (recording && !was_recording) notify("Recording", "Saving the game's traffic to " + runtime.recording_path());
            was_recording = recording;
            if (settings_dirty) save_now();
        }

        const bool drawing = window.visible() || (have_auras && aura_window.visible()) ||
                             (have_ping && ping_window.visible()) || (have_power && power_window.visible()) ||
                             (have_pvp && pvp_window.visible()) ||
                             (have_pets && pets_window.visible()) ||
                             (have_vitals && vitals_window.visible()) ||
                             (have_shop && shop_window.visible()) || (have_app && app_window.visible());
        const auto budget = drawing ? kVisibleFrame : kHiddenFrame;
        const auto spent = Clock::now() - frame_start;
        if (spent < budget) std::this_thread::sleep_for(budget - spent);
    }

    if (settings_dirty) save_now();
    // The engine first: it saves the fight it was in, and that one goes too.
    updater.stop();
    runtime.stop();
    link_fights();
    if (daeva) daeva->stop();
    app_window.destroy();
    shop_text.stop();
    shop_window.destroy();
    vitals_window.destroy();
    pets_window.destroy();
    pvp_window.destroy();
    power_window.destroy();
    ping_window.destroy();
    aura_window.destroy();
    window.destroy();
    tray.destroy();
    os::Logger::info("exit");
    os::Logger::shutdown();
    return 0;
}
