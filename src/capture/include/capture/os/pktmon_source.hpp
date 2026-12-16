#pragma once

#include "capture/packet_source.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace aion2::capture {

/**
 * @brief Which of Packet Monitor's copies of the traffic to read.
 *
 * Packet Monitor reports a packet once for every layer of the network stack it
 * crosses: ten identical copies on a common PC. One layer is enough. The first one
 * seen is kept, and another takes over only once it has been quiet for kQuiet while
 * others still deliver: the game moved to another adapter.
 */
class LayerPicker {
public:
    static constexpr Micros kQuiet = 3 * kMicrosPerSecond;

    /// Whether the packet `layer` reported at `ts` is the copy to read.
    [[nodiscard]] bool take(uint32_t layer, Micros ts) noexcept;

private:
    std::optional<uint32_t> m_layer;
    Micros m_last{0};
};

struct PktmonOptions {
    uint16_t server_port{13328};
    std::string game_process{"Aion2.exe"};
};

/**
 * @brief Live capture through Packet Monitor, part of Windows 11, read only.
 *
 * Nothing to install: PktMonApi.dll is loaded at run time from System32. It needs
 * administrator rights, and it reads below the Windows firewall, which hides the
 * server's packets from a raw socket. A constraint in the driver keeps everything
 * but the game server's port out. It does not see loopback, so a game behind a ping
 * reducer needs Npcap: status() says so.
 */
class PktmonSource final : public PacketSource {
public:
    static constexpr int kWatchIntervalMs = 2000;

    explicit PktmonSource(PktmonOptions options);
    ~PktmonSource() override;
    PktmonSource(const PktmonSource&) = delete;
    PktmonSource& operator=(const PktmonSource&) = delete;

    /// Whether this Windows has the Packet Monitor API (Windows 11 does).
    [[nodiscard]] static bool available();

    bool start(Push push, std::string& error) override;
    void stop() override;
    [[nodiscard]] Micros now() const override { return wall_clock_now(); }
    [[nodiscard]] uint64_t dropped() const override;
    [[nodiscard]] std::optional<Micros> counter_offset() const override;
    [[nodiscard]] std::string status() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace aion2::capture
