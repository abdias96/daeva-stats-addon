#pragma once

#include "app/app_settings.hpp"
#include "common/os/http_client.hpp"
#include "common/micros.hpp"
#include "meter/history_store.hpp"
#include "meter/types.hpp"
#include "pvp/pvp_tracker.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace aion2::app {

inline constexpr std::string_view DAEVA_ACCOUNT_URL = "https://daevastats.com/en/cuenta/?addon#addon";
inline constexpr std::string_view DAEVA_STATUS_URL = "https://daevastats.com/api/addon/estado/";
inline constexpr std::string_view DAEVA_PVP_URL = "https://daevastats.com/api/addon/pvp/";
inline constexpr std::string_view DAEVA_FIGHTS_URL = "https://daevastats.com/api/addon/peleas/";

/// Whether `code` has the shape of an account code: "ds_" and 32 base64url
/// characters. Nothing else may reach a request header.
[[nodiscard]] bool plausible_daeva_code(std::string_view code) noexcept;

/// The upload of one character's records. It says what the local player did and the
/// opponent's class, level, combat power and rank; never their name, server or
/// legion, which no caller can add.
[[nodiscard]] std::string daeva_pvp_json(std::string_view character, std::span<const pvp::PvpRecord> records);

/// What is uploaded of a boss fight: the boss, how it ended, how many players there
/// were, and the local player's own figures. It has no room for anybody else's.
/// One skill of the local player's in a fight.
struct DaevaSkill {
    /// game::skill_key().
    uint32_t code{0};
    uint32_t casts{0};
    /// Of their damage, 0..1.
    double share{0.0};
    bool operator==(const DaevaSkill&) const = default;
};

/// One buff the local player kept on themselves in a fight.
struct DaevaBuff {
    /// The skill it comes from.
    uint32_t code{0};
    /// Of the fight's time, 0..1.
    double uptime{0.0};
    bool operator==(const DaevaBuff&) const = default;
};

struct DaevaFight {
    Micros start_ts{0};
    uint32_t duration_s{0};
    uint32_t map_id{0};
    uint32_t boss_code{0};
    std::string boss;
    bool killed{false};
    uint32_t players{0};
    uint64_t dps{0};
    uint64_t hps{0};
    /// Of the fight's damage, 0..1, as the rates below.
    double share{0.0};
    uint32_t deaths{0};
    /// Absent when the player landed no hit: 0 would read as a bad fight.
    std::optional<double> active;
    std::optional<double> crit;
    std::optional<double> back;
    std::optional<double> casts_per_minute;
    /// Their own presses, most first, and the buffs of their own skills on themselves,
    /// longest first. Empty for a record saved before the meter kept them.
    std::vector<DaevaSkill> skills;
    std::vector<DaevaBuff> buffs;

    bool operator==(const DaevaFight&) const = default;
};

/// The upload's view of `fight`; nothing for one that would not compare: no boss, too
/// short, a lossy capture, or the local player not in it.
[[nodiscard]] std::optional<DaevaFight> daeva_fight(const meter::FightSummary& fight);

/// The upload of one character's boss fights.
[[nodiscard]] std::string daeva_fights_json(std::string_view character, std::span<const DaevaFight> fights);

enum class DaevaState : uint8_t {
    Off,
    /// On, but there is no code to upload with.
    NoCode,
    Ready,
    /// The site does not know the code; nothing is sent until it changes or is checked.
    BadCode,
    /// The last request failed and will be tried again.
    Retrying,
};

struct DaevaStatus {
    DaevaState state{DaevaState::Off};
    bool checking{false};
    /// The account's characters, once the site has said.
    std::optional<std::vector<std::string>> characters;
    /// Records held because their character is not on the account.
    size_t unlinked{0};
    size_t waiting{0};
    size_t sent{0};
    std::string error;
};

/**
 * @brief Uploads the local player's PvP records and boss fights to their Daeva Stats
 * account.
 *
 * Opt-in, each with its switch: without it and a code nothing is kept and nothing is
 * sent. Only what was made after it was turned on counts. observe() runs on the app's main thread
 * and only fills a queue; the requests run on a worker thread, one at a time.
 */
class DaevaLink {
public:
    using Clock = std::chrono::steady_clock;
    using Get = std::function<std::optional<os::HttpResponse>(const os::HttpRequest&, std::string*)>;
    using Post = std::function<std::optional<os::HttpResponse>(const os::HttpRequest&, std::string_view, std::string*)>;

    /// How old a record is when queued: its points come up to a second after it.
    static constexpr Micros kSettle = 3'000'000;
    /// What the site takes in one request.
    static constexpr size_t kMaxBatch = 100;
    /// Fights carry their skills: this many stay under the 64 KB the site reads.
    static constexpr size_t kMaxFightBatch = 20;
    static constexpr size_t kMaxSkills = 20;
    static constexpr size_t kMaxBuffs = 12;
    /// The oldest records go first past this.
    static constexpr size_t kMaxWaiting = 2000;
    /// The shortest and longest fight the site takes, in seconds.
    static constexpr double kMinFight = 20.0;
    static constexpr double kMaxFight = 7200.0;
    static constexpr std::chrono::seconds kFirstRetry{15};
    static constexpr std::chrono::seconds kLastRetry{600};

    explicit DaevaLink(Get get = &os::https_get, Post post = &os::https_post);
    ~DaevaLink();
    DaevaLink(const DaevaLink&) = delete;
    DaevaLink& operator=(const DaevaLink&) = delete;

    /// Starts the worker. Without it, as in the tests, only pump() sends.
    void start();
    /// Tries once more to send what is queued, then joins the worker.
    void stop();

    /// Applies the settings; cheap when they are unchanged. `now` is the wall clock.
    void configure(const DaevaSettings& settings, Micros now);
    /// Takes the new records of the PvP feed. `character` is the local player's name,
    /// empty while unknown: the records then wait for it. `now` is the wall clock.
    void observe(std::string_view character, std::span<const pvp::PvpRecord> feed, Micros now);
    /// The saved boss fights to load and hand to add_fight(), each named once.
    [[nodiscard]] std::vector<std::string> new_fights(std::span<const meter::HistoryEntry> history);
    /// Queues a saved fight. `character` stands in when its record has no name.
    void add_fight(std::string_view character, const meter::FightSummary& fight);
    /// Asks the site whether the code works and which characters it covers.
    void check_now();
    [[nodiscard]] DaevaStatus status() const;

    /// Makes at most one request, if one is due. True when it made one.
    bool pump(Clock::time_point now);

private:
    using Key = std::pair<Micros, pvp::PvpKind>;
    struct Entry {
        std::string character;
        pvp::PvpRecord record;
    };

    struct FightEntry {
        std::string character;
        DaevaFight fight;
    };

    [[nodiscard]] os::HttpRequest request(std::string_view url, const std::string& code) const;
    [[nodiscard]] bool active() const noexcept { return pvp_on() || fights_on(); }
    [[nodiscard]] bool pvp_on() const noexcept { return m_settings.enabled && !m_settings.code.empty(); }
    [[nodiscard]] bool fights_on() const noexcept { return m_settings.fights && !m_settings.code.empty(); }
    void failed(Clock::time_point now, std::string error);
    void check(const std::string& code, uint64_t generation, Clock::time_point now);
    void run();

    Get m_get;
    Post m_post;

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    DaevaSettings m_settings;
    /// Moves on with the settings, so an answer to the old code is not taken for the new one's.
    uint64_t m_generation{0};
    Micros m_since{0};
    /// The feed's records already taken, and those still settling.
    std::set<Key> m_seen;
    std::map<Key, Entry> m_settling;
    std::deque<Entry> m_queue;
    Micros m_fights_since{0};
    /// The saved fights already named, by when they started.
    std::set<Micros> m_seen_fights;
    std::deque<FightEntry> m_fights;
    /// Characters the site said are not on the account, until when they are left alone.
    std::map<std::string, Clock::time_point> m_unlinked;
    bool m_check{false};
    bool m_bad_code{false};
    Clock::time_point m_not_before{};
    std::chrono::seconds m_backoff{0};
    DaevaStatus m_status;

    std::atomic<bool> m_stopping{false};
    std::thread m_worker;
};

} // namespace aion2::app
