#include "capture/os/pktmon_source.hpp"

namespace aion2::capture {

bool LayerPicker::take(uint32_t layer, Micros ts) noexcept {
    if (!m_layer || (*m_layer != layer && ts - m_last > kQuiet)) m_layer = layer;
    if (*m_layer != layer) return false;
    m_last = ts;
    return true;
}

} // namespace aion2::capture

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "capture/clock_offset.hpp"
#include "capture/os/connection_finder.hpp"
#include "capture/packet_headers.hpp"
#include "common/os/logger.hpp"
#include "common/os/performance_clock.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <span>
#include <thread>
#include <type_traits>
#include <utility>

namespace aion2::capture {

namespace {

// The Packet Monitor API as Microsoft documents it (learn.microsoft.com,
// win32/pktmon). The public SDK carries no header for it.
constexpr UINT32 kApiVersion = 0x00010000;
constexpr size_t kMaxName = 64;
/// The largest the API takes: ten 256 KB buffers, 9000 bytes of each packet.
constexpr UINT16 kBufferMultiplier = 10;
constexpr UINT16 kSnapLength = 9000;
constexpr UINT kHasTransportProtocol = 1U << 5;
constexpr UINT kHasPort1 = 1U << 11;
constexpr UCHAR kTcp = 6;
constexpr uint16_t kPacketEthernet = 1;
constexpr uint16_t kPacketIp = 3;
/// 100 ns ticks from 1601 to 1970.
constexpr int64_t kUnixEpochTicks = 116'444'736'000'000'000;

union PmAddress {
    ULONG v4;
    ULONGLONG v6[2];
};

struct PmConstraint {
    WCHAR name[kMaxName];
    UINT present;
    UCHAR mac1[6];
    UCHAR mac2[6];
    USHORT vlan;
    USHORT ether_type;
    USHORT dscp;
    UCHAR transport_protocol;
    PmAddress ip1;
    PmAddress ip2;
    UCHAR prefix1;
    UCHAR prefix2;
    USHORT port1;
    USHORT port2;
    UCHAR tcp_flags;
    ULONG encap_type;
    USHORT vxlan_port;
    UINT64 packets;
    UINT64 bytes;
};

struct PmData {
    const void* data;
    UINT32 size;
    UINT32 metadata_offset;
    UINT32 packet_offset;
    UINT32 packet_length;
    UINT32 missed_write;
    UINT32 missed_read;
};

using DataCallback = void(CALLBACK*)(void*, const PmData*);
using EventCallback = void(CALLBACK*)(void*, const void*, int);

struct PmStreamConfig {
    void* context;
    EventCallback on_event;
    DataCallback on_data;
    UINT16 buffer_multiplier;
    UINT16 truncation;
};

#pragma pack(push, 1)
struct PmMetadata {
    uint64_t group;
    uint16_t count;
    uint16_t appearance;
    uint16_t direction;
    uint16_t packet_type;
    uint16_t component;
    uint16_t edge;
    uint16_t reserved;
    uint32_t drop_reason;
    uint32_t drop_location;
    uint16_t processor;
    int64_t timestamp; ///< FILETIME
};
#pragma pack(pop)
static_assert(sizeof(PmMetadata) == 40);

struct PktmonApi {
    HRESULT(WINAPI* initialize)(UINT32, void*, void**){nullptr};
    void(WINAPI* uninitialize)(void*){nullptr};
    HRESULT(WINAPI* create_session)(void*, PCWSTR, void**){nullptr};
    void(WINAPI* close_session)(void*){nullptr};
    HRESULT(WINAPI* add_constraint)(void*, const PmConstraint*){nullptr};
    HRESULT(WINAPI* create_stream)(void*, const PmStreamConfig*, void**){nullptr};
    void(WINAPI* close_stream)(void*){nullptr};
    HRESULT(WINAPI* attach_output)(void*, void*){nullptr};
    HRESULT(WINAPI* set_active)(void*, BOOLEAN){nullptr};

    /// The library stays loaded for the life of the process.
    bool load() {
        HMODULE dll = LoadLibraryExW(L"PktMonApi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (dll == nullptr) return false;
        const auto resolve = [dll](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(
                reinterpret_cast<void*>(GetProcAddress(dll, name)));
            return fn != nullptr;
        };
        return resolve(initialize, "PacketMonitorInitialize") && resolve(uninitialize, "PacketMonitorUninitialize") &&
               resolve(create_session, "PacketMonitorCreateLiveSession") &&
               resolve(close_session, "PacketMonitorCloseSessionHandle") &&
               resolve(add_constraint, "PacketMonitorAddCaptureConstraint") &&
               resolve(create_stream, "PacketMonitorCreateRealtimeStream") &&
               resolve(close_stream, "PacketMonitorCloseRealtimeStream") &&
               resolve(attach_output, "PacketMonitorAttachOutputToSession") &&
               resolve(set_active, "PacketMonitorSetSessionActive");
    }
};

std::string hex(HRESULT hr) {
    std::array<char, 16> text{};
    std::snprintf(text.data(), text.size(), "0x%08lx", static_cast<unsigned long>(hr));
    return text.data();
}

} // namespace

struct PktmonSource::Impl {
    PktmonOptions options;
    PktmonApi api;
    Push push;
    void* monitor{nullptr};
    void* session{nullptr};
    void* stream{nullptr};
    std::thread watcher;
    std::atomic<bool> stopping{false};
    std::atomic<uint64_t> missed{0};

    /// The callback's own state.
    std::mutex data_mutex;
    LayerPicker layers;

    mutable std::mutex mutex;
    std::string status;
    ClockOffsetEstimator clock_offset;

    explicit Impl(PktmonOptions o) : options(std::move(o)) {}

    void set_status(std::string s) {
        std::lock_guard<std::mutex> lock(mutex);
        if (s != status) os::Logger::info("capture: " + s);
        status = std::move(s);
    }

    static void CALLBACK on_event(void*, const void*, int) {}

    static void CALLBACK on_data(void* context, const PmData* d) {
        if (context != nullptr && d != nullptr && d->data != nullptr) static_cast<Impl*>(context)->receive(*d);
    }

    void receive(const PmData& d) {
        // Read first: every microsecond until then counts as delivery delay.
        const Micros counter = os::performance_counter_now();
        if (stopping.load()) return;
        missed = static_cast<uint64_t>(d.missed_write) + d.missed_read;
        if (d.metadata_offset > d.size || d.size - d.metadata_offset < sizeof(PmMetadata) || d.packet_offset > d.size)
            return;
        const auto* bytes = static_cast<const uint8_t*>(d.data);
        PmMetadata meta{};
        std::memcpy(&meta, bytes + d.metadata_offset, sizeof meta);

        OwnedPacket pkt;
        if (meta.packet_type == kPacketEthernet) pkt.link_type = link_type::Ethernet;
        else if (meta.packet_type == kPacketIp) pkt.link_type = link_type::Raw;
        else return;
        pkt.ts = static_cast<Micros>((meta.timestamp - kUnixEpochTicks) / 10);

        const std::span<const uint8_t> frame(bytes + d.packet_offset,
                                             std::min<size_t>(d.packet_length, d.size - d.packet_offset));
        const auto segment = parse_tcp_segment(pkt.link_type, frame, pkt.ts);
        // The constraint matches the port on either side; only the server's is read.
        if (!segment || segment->flow.src_port != options.server_port) return;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            if (!layers.take(static_cast<uint32_t>(meta.component) << 16 | meta.edge, pkt.ts)) return;
        }
        clock_offset.sample(pkt.ts, counter);
        pkt.data.assign(frame.begin(), frame.end());
        push(std::move(pkt));
    }

    void watch_loop() {
        while (!stopping.load()) {
            const auto conns = find_game_connections(options.game_process, options.server_port);
            const bool direct = std::any_of(conns.begin(), conns.end(), [](const auto& c) { return !c.relayed(); });
            if (direct) set_status("capturing with Windows Packet Monitor, game connected");
            else if (!conns.empty())
                set_status("the game goes through a ping reducer or VPN on this PC: install Npcap to read it");
            else if (game_running(options.game_process))
                set_status("capturing with Windows Packet Monitor, game running, not connected yet");
            else set_status("capturing with Windows Packet Monitor, waiting for " + options.game_process);
            for (int waited = 0; waited < kWatchIntervalMs && !stopping.load(); waited += 100)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    void close() {
        if (session != nullptr) {
            api.set_active(session, FALSE);
            api.close_session(session);
        }
        if (stream != nullptr) api.close_stream(stream);
        if (monitor != nullptr) api.uninitialize(monitor);
        session = stream = monitor = nullptr;
    }
};

PktmonSource::PktmonSource(PktmonOptions options) : m_impl(std::make_unique<Impl>(std::move(options))) {}

PktmonSource::~PktmonSource() { stop(); }

bool PktmonSource::available() { return PktmonApi{}.load(); }

bool PktmonSource::start(Push push, std::string& error) {
    Impl& impl = *m_impl;
    if (!impl.api.load()) {
        error = "this Windows has no Packet Monitor: install Npcap from npcap.com";
        impl.set_status(error);
        return false;
    }
    impl.push = std::move(push);
    impl.stopping = false;

    const auto step = [&](HRESULT hr, const char* what) {
        if (SUCCEEDED(hr)) return true;
        os::Logger::warn(std::string("capture: Packet Monitor ") + what + " failed: " + hex(hr));
        error = hr == E_ACCESSDENIED ? "Windows needs your permission to read the game's traffic: open Daeva Stats "
                                       "again and choose Yes"
                                     : std::string("Packet Monitor could not start (") + what + ", " + hex(hr) + ")";
        impl.close();
        impl.set_status(error);
        return false;
    };

    PmConstraint constraint{};
    wcscpy_s(constraint.name, L"Daeva Stats");
    constraint.present = kHasTransportProtocol | kHasPort1;
    constraint.transport_protocol = kTcp;
    constraint.port1 = impl.options.server_port;
    const PmStreamConfig config{&impl, &Impl::on_event, &Impl::on_data, kBufferMultiplier, kSnapLength};

    if (!step(impl.api.initialize(kApiVersion, nullptr, &impl.monitor), "initialize") ||
        !step(impl.api.create_session(impl.monitor, L"Daeva Stats", &impl.session), "session") ||
        !step(impl.api.add_constraint(impl.session, &constraint), "filter") ||
        !step(impl.api.create_stream(impl.monitor, &config, &impl.stream), "stream") ||
        !step(impl.api.attach_output(impl.session, impl.stream), "output") ||
        !step(impl.api.set_active(impl.session, TRUE), "start"))
        return false;

    impl.set_status("capturing with Windows Packet Monitor");
    impl.watcher = std::thread([&impl] { impl.watch_loop(); });
    return true;
}

void PktmonSource::stop() {
    m_impl->stopping = true;
    if (m_impl->watcher.joinable()) m_impl->watcher.join();
    m_impl->close();
}

uint64_t PktmonSource::dropped() const { return m_impl->missed.load(); }

std::optional<Micros> PktmonSource::counter_offset() const { return m_impl->clock_offset.offset(); }

std::string PktmonSource::status() const {
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->status;
}

} // namespace aion2::capture

#else // !_WIN32

namespace aion2::capture {

struct PktmonSource::Impl {
    PktmonOptions options;
};

PktmonSource::PktmonSource(PktmonOptions options) : m_impl(std::make_unique<Impl>(Impl{std::move(options)})) {}

PktmonSource::~PktmonSource() = default;

bool PktmonSource::available() { return false; }

bool PktmonSource::start(Push, std::string& error) {
    error = "live capture runs on Windows only; replay a capture file instead";
    return false;
}

void PktmonSource::stop() {}

uint64_t PktmonSource::dropped() const { return 0; }

std::optional<Micros> PktmonSource::counter_offset() const { return std::nullopt; }

std::string PktmonSource::status() const { return "live capture runs on Windows only"; }

} // namespace aion2::capture

#endif
