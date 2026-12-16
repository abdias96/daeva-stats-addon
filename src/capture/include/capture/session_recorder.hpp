#pragma once

#include "capture/pcapng_writer.hpp"
#include "common/micros.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace aion2::capture {

struct SessionRecorderOptions {
    /// All the session files together; the oldest go first.
    uint64_t max_total_bytes{10ull << 30};
    /// A file this big, or this old, is closed and the next one opened.
    uint64_t max_file_bytes{256ull << 20};
    Micros max_file_time{3600 * kMicrosPerSecond};
    /// This long with no packet is the game closed: what follows is a new session.
    Micros quiet_after{120 * kMicrosPerSecond};
    /// Never takes the disk below this.
    uint64_t min_free_bytes{2ull << 30};
};

/**
 * @brief Keeps the game's traffic without being asked: a file per session, cut by
 * size and by the hour.
 *
 * Only its own files ("auto-*.pcapng") count toward the limit and are deleted; a
 * recording started by hand is never touched. One thread only.
 */
class SessionRecorder {
public:
    SessionRecorder(std::filesystem::path dir, SessionRecorderOptions options);

    void set_max_total(uint64_t bytes) noexcept { m_options.max_total_bytes = bytes; }
    void write(uint32_t link_type, Micros ts, std::span<const uint8_t> data);
    /// Closes the file once the game has gone quiet.
    void tick(Micros now);
    void close();
    [[nodiscard]] bool is_open() const noexcept { return m_out.is_open(); }

private:
    static constexpr Micros kRetryAfter = 60 * kMicrosPerSecond;

    bool open(Micros now);
    /// Deletes the oldest session files until a full new one fits under the limit.
    void prune();

    std::filesystem::path m_dir;
    SessionRecorderOptions m_options;
    PcapngFileWriter m_out;
    Micros m_opened_at{0};
    Micros m_last_packet{0};
    Micros m_retry_at{0};
};

} // namespace aion2::capture
