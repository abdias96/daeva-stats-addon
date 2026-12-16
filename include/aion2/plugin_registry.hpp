#pragma once

#include <array>
#include <cstdint>

// What the pipeline, the app and the plugins themselves agree a plugin is. Every
// plugin's name and config section is written here and nowhere else.

namespace aion2::plugins {

enum class PluginId : uint8_t {
    CombatMeter,
    Auras,
    Ping,
    CombatPower,
    Pvp,
    Pets,
    Vitals,
};

struct PluginDescriptor {
    PluginId id;
    const char* name;
    const char* description;
    /// The settings file's section holding the plugin's master switch
    /// (MASTER_SWITCH_KEY) and its own settings.
    const char* config_section;
    /// The master switch on a fresh install.
    bool enabled_by_default;
};

inline constexpr PluginDescriptor COMBAT_METER{
    PluginId::CombatMeter,
    "Combat Meter",
    "Damage, healing and damage taken per player, per fight, with a saved history",
    "meter",
    true,
};

inline constexpr PluginDescriptor AURAS{
    PluginId::Auras,
    "Auras",
    "Your buffs and debuffs, yours on the boss, your cooldowns and alerts, in an overlay of their own",
    "auras",
    false,
};

inline constexpr PluginDescriptor PING{
    PluginId::Ping,
    "Ping",
    "Your latency to the game server, its jitter and a graph of both, read off the game's own pings",
    "ping",
    false,
};

inline constexpr PluginDescriptor COMBAT_POWER{
    PluginId::CombatPower,
    "Combat Power",
    "The combat power of the player you are fighting, and of the strongest players on the map with you",
    "combat_power",
    false,
};

inline constexpr PluginDescriptor PVP{
    PluginId::Pvp,
    "PvP",
    "Your kills, deaths and assists against other players, the points they earned or cost, and a feed of each",
    "pvp",
    false,
};

inline constexpr PluginDescriptor PETS{
    PluginId::Pets,
    "Pets",
    "Every pet's level and souls, and how many souls each still needs, next to the game while you shop",
    "pets",
    true,
};

inline constexpr PluginDescriptor VITALS{
    PluginId::Vitals,
    "Vitals",
    "Your HP, MP, stamina and flight, your target's HP, distance and who it is on, and your party's HP",
    "vitals",
    false,
};

/// Key of every plugin's master switch in its config section.
inline constexpr const char* MASTER_SWITCH_KEY = "plugin_enabled";

/// Every plugin, in the order the app lists them.
inline constexpr std::array ALL{COMBAT_METER, AURAS, PING, COMBAT_POWER, PVP, PETS, VITALS};

/// Which plugins are switched on: the settings' master switches, and what the
/// pipeline feeds.
struct PluginSwitches {
    bool combat_meter{COMBAT_METER.enabled_by_default};
    bool auras{AURAS.enabled_by_default};
    bool ping{PING.enabled_by_default};
    bool combat_power{COMBAT_POWER.enabled_by_default};
    bool pvp{PVP.enabled_by_default};
    bool pets{PETS.enabled_by_default};
    bool vitals{VITALS.enabled_by_default};

    [[nodiscard]] constexpr bool enabled(PluginId id) const noexcept {
        switch (id) {
            case PluginId::CombatMeter: return combat_meter;
            case PluginId::Auras: return auras;
            case PluginId::Ping: return ping;
            case PluginId::CombatPower: return combat_power;
            case PluginId::Pvp: return pvp;
            case PluginId::Pets: return pets;
            case PluginId::Vitals: return vitals;
        }
        return false;
    }
    constexpr void set(PluginId id, bool on) noexcept {
        switch (id) {
            case PluginId::CombatMeter: combat_meter = on; break;
            case PluginId::Auras: auras = on; break;
            case PluginId::Ping: ping = on; break;
            case PluginId::CombatPower: combat_power = on; break;
            case PluginId::Pvp: pvp = on; break;
            case PluginId::Pets: pets = on; break;
            case PluginId::Vitals: vitals = on; break;
        }
    }

    bool operator==(const PluginSwitches&) const = default;
};

/// Every plugin on: the replay tool's and the tests' pipeline.
inline constexpr PluginSwitches ALL_ON{true, true, true, true, true, true, true};

/// The descriptor for `id`.
[[nodiscard]] constexpr const PluginDescriptor& find(PluginId id) noexcept {
    for (const auto& d : ALL) {
        if (d.id == id) return d;
    }
    return ALL[0];
}

} // namespace aion2::plugins
