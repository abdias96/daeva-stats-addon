#include "capture/session_recorder.hpp"

#include "common/os/logger.hpp"
#include "common/time_format.hpp"

#include <algorithm>
#include <system_error>
#include <utility>
#include <vector>

namespace aion2::capture {

namespace {
constexpr const char* kPrefix = "auto-";
constexpr const char* kExtension = ".pcapng";
} // namespace

SessionRecorder::SessionRecorder(std::filesystem::path dir, SessionRecorderOptions options)
    : m_dir(std::move(dir)), m_options(options) {}

void SessionRecorder::write(uint32_t link_type, Micros ts, std::span<const uint8_t> data) {
    if (m_out.is_open() &&
        (ts >= m_last_packet + m_options.quiet_after || ts >= m_opened_at + m_options.max_file_time ||
         m_out.bytes_written() >= m_options.max_file_bytes)) {
        close();
    }
    if (!m_out.is_open() && !open(ts)) return;
    m_last_packet = std::max(m_last_packet, ts);
    m_out.write(link_type, ts, data);
}

void SessionRecorder::tick(Micros now) {
    if (m_out.is_open() && now >= m_last_packet + m_options.quiet_after) close();
}

void SessionRecorder::close() {
    if (!m_out.is_open()) return;
    m_out.close();
    os::Logger::info("session recording: file closed, " + std::to_string(m_out.bytes_written() >> 10) + " KB");
}

bool SessionRecorder::open(Micros now) {
    if (now < m_retry_at) return false;
    prune();
    std::error_code ec;
    std::filesystem::create_directories(m_dir, ec);
    const auto space = std::filesystem::space(m_dir, ec);
    std::string error;
    if (!ec && space.available < m_options.min_free_bytes) {
        error = "the disk is almost full";
    } else {
        // Two files in one second must not write over each other.
        const std::string stem = kPrefix + common::utc_file_stamp(now);
        std::filesystem::path path = m_dir / (stem + kExtension);
        for (int n = 2; std::filesystem::exists(path, ec); ++n) {
            path = m_dir / (stem + "-" + std::to_string(n) + kExtension);
        }
        if (m_out.open(path, error)) {
            m_opened_at = now;
            m_last_packet = now;
            m_retry_at = 0;
            os::Logger::info("session recording: file opened");
            return true;
        }
    }
    m_retry_at = now + kRetryAfter;
    os::Logger::warn("session recording: " + error);
    return false;
}

void SessionRecorder::prune() {
    struct Kept {
        std::filesystem::file_time_type written;
        std::filesystem::path path;
        uint64_t bytes{0};
    };
    std::vector<Kept> files;
    uint64_t total = 0;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(m_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code file_ec;
        const std::string name = it->path().filename().string();
        if (!name.starts_with(kPrefix) || !name.ends_with(kExtension) || !it->is_regular_file(file_ec)) continue;
        const uint64_t bytes = it->file_size(file_ec);
        if (file_ec) continue;
        const auto written = it->last_write_time(file_ec);
        if (file_ec) continue;
        files.push_back({written, it->path(), bytes});
        total += bytes;
    }
    std::sort(files.begin(), files.end(), [](const Kept& a, const Kept& b) {
        return a.written != b.written ? a.written < b.written : a.path < b.path;
    });
    for (const Kept& f : files) {
        if (total + m_options.max_file_bytes <= m_options.max_total_bytes) break;
        std::error_code file_ec;
        if (std::filesystem::remove(f.path, file_ec)) total -= f.bytes;
    }
}

} // namespace aion2::capture
