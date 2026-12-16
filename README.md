# Daeva Stats addon

> A fork of [AION 2 Combat Meter](https://github.com/mgauna-ar/aion2-combat-meter) (MIT License), whose authors wrote most of the code here. It adds links to your [daevastats.com](https://daevastats.com) profile, the pets and soul shop overlay, event alerts, a standing recording of each session and capture on Windows 11 with nothing to install. Not affiliated with NCSOFT. **NCSOFT's rules forbid unauthorised third-party programs: use it at your own risk.**

![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0078D6)
![Game](https://img.shields.io/badge/AION%202-Global%20NA%2FEU-8A2BE2)
![C++20](https://img.shields.io/badge/standard-C%2B%2B20-crimson)
[![Latest Release](https://img.shields.io/github/v/release/abdias96/daeva-stats-addon?color=forestgreen)](https://github.com/abdias96/daeva-stats-addon/releases/latest)
[![License](https://img.shields.io/badge/license-MIT-green)](LICENSE)

**A lightweight, passive party DPS meter and combat overlay for AION 2 that draws directly on top of the game without modifying or injecting into it.**

The meter listens to incoming game network traffic on your PC (who hit what, with which skill, for how much) and displays real-time combat stats, aura tracking, network quality, other players' combat power and your PvP record across customizable in-game overlays and a companion desktop app.

| Plugin | What it provides | Default |
|---|---|---|
| [⚔️ **Combat Meter**](plugins/combat_meter/README.md) | Full party DPS, HPS, and damage taken with per-skill breakdowns (crits, double hits, directional hits, blocks). Includes boss HP, live fight timers, combat timelines, death logs, buff uptimes, each player's food, scrolls and potions, and saved encounter history. | **Enabled** |
| [✨ **Auras**](plugins/auras/README.md) | Tracks your personal and target buffs, debuffs, and estimated skill cooldowns as customizable bars or compact icons; pin the buffs you care about, per class, to see only those. Provides pop-up alerts for chain skill triggers, ready cooldowns, low HP warnings, or missing key buffs. | Disabled |
| [📶 **Ping**](plugins/ping/README.md) | Displays real-time server latency, jitter (RFC 3550), and a rolling 2-minute latency graph. Measured passively off server responses—the meter sends no network pings of its own. | Disabled |
| [🎯 **Combat Power**](plugins/combat_power/README.md) | Shows the combat power of the player you are fighting, and of the strongest players in view: all of an arena's opponents or a dungeon's party, with their Abyss rank and gear score where the overlay has room. Players leave the list as they leave your view or die. Can list the nearest players instead, with their distance. Enemies are listed first, in red: the other faction (in the open world, only those with War Mode on), the other side in the Abyss (an Elyos-against-Elyos match included), and anyone who fights you. A transformed player (a high Abyss rank's Guardian Lord) is marked with a violet ✦ and the transformation's tier, and the overlay warns while a transformed enemy is near. Read from what the game already sends as players come into view—nothing is looked up online. | Disabled |
| [💀 **PvP**](plugins/pvp/README.md) | Counts your kills, deaths and assists against other players this session, from the game's own notice of each death, with the ranking points and Abyss Points each one earned or cost and the damage you traded. Each opponent shows with their class, Abyss rank, gear score and combat power, and a violet ✦ if they were transformed. Nothing is looked up online or saved. | Disabled |
| [🐾 **Pets**](plugins/pets/README.md) | Every pet's level and souls, and what each still needs for MAX, with that count beside each row of the soul shop, read off the screen. | **Enabled** |
| [❤️ **Vitals**](plugins/vitals/README.md) | Your HP, MP, stamina and flight, how many enemies are on you, your target's HP, distance, whom it is on and the time left, and each party member's HP. | Disabled |

![The overlay through a whole boss fight, at twice the speed: three players trading places by DPS as the boss's HP bar falls, one dying and getting back up, until the kill](docs/images/overlay-fight.gif)

[Screenshots](#-screenshots) · [Quick start](#-quick-start) · [Account safety](#%EF%B8%8F-account-safety) · [Controls](#-controls) · [Troubleshooting](#-troubleshooting) · [Configuration](#%EF%B8%8F-configuration) · [Building](#-building-from-source)

---

## 📸 Screenshots

### Overlays

The Combat Meter's overlay is the one above, playing a 48-second fight at twice the speed. The other four plugins each draw their own, which you can move, resize and switch on separately.

<table>
  <tr>
    <th>✨ Auras, as bars</th>
    <th>✨ Auras, as icons</th>
    <th>📶 Ping and 🎯 Combat Power</th>
  </tr>
  <tr>
    <td valign="top"><a href="docs/images/overlay-auras.png"><img src="docs/images/overlay-auras.png" width="246" alt="The aura overlay mid-fight: low HP, a missing watched buff, a chain skill on offer, three buffs with their time left, three cooldowns, and the player's effect on the boss"></a></td>
    <td valign="top"><a href="docs/images/overlay-auras-icons.png"><img src="docs/images/overlay-auras-icons.png" width="246" alt="The aura overlay as icons: low HP, a missing buff and a chain skill on offer, three buffs, three cooldowns, and the player's effect on the boss"></a></td>
    <td valign="top">
      <a href="docs/images/overlay-ping.png"><img src="docs/images/overlay-ping.png" width="194" alt="The ping overlay: the ping in green, the jitter, a graph with one lag spike, and the least, average and most under it"></a><br>
      <a href="docs/images/overlay-combat-power-distance.png"><img src="docs/images/overlay-combat-power-distance.png" width="231" alt="The combat power overlay sorted by distance: a warning of one transformed enemy near, the enemy in red first with a violet transformation badge, then the two nearest players, each with their Abyss rank, combat power and distance, and nine more counted"></a>
    </td>
  </tr>
  <tr>
    <th colspan="3">💀 PvP</th>
  </tr>
  <tr>
    <td colspan="3" align="center"><a href="docs/images/overlay-pvp.png"><img src="docs/images/overlay-pvp.png" width="306" alt="The PvP overlay: 3 kills, 1 death and 2 assists, the ranking points and Abyss Points they earned, the damage dealt and taken over a split bar, and the four latest records with each opponent's class emblem, name, Abyss rank, gear score and combat power, the killer of the death marked transformed"></a></td>
  </tr>
  <tr>
    <th colspan="3">🐾 Pets</th>
  </tr>
  <tr>
    <td colspan="3" align="center"><a href="docs/images/overlay-pets.png"><img src="docs/images/overlay-pets.png" width="306" alt="The pets overlay: the pets that got souls last, with their levels, souls and those left for MAX"></a> <a href="docs/images/overlay-soul-shop.png"><img src="docs/images/overlay-soul-shop.png" width="306" alt="The soul shop with each pet's level, souls and those left for MAX beside its name"></a></td>
  </tr>
</table>

### The app window

Saved fights are listed by day and by dungeon visit. Pick one to see the party's ranking, then a player to see their skills. Right-click one, or a whole run, to keep it or delete it; Ctrl- and Shift-click select several.

[![The app window's Combat Meter page: saved fights by day and map visit on the left, each with its boss and how it ended and the kept one with a lock, the selected fight's ranking with the in-game window's hit columns, Keep and the bin over it, and one player's skills below](docs/images/app-damage.png)](docs/images/app-damage.png)

Each fight also keeps its timeline, deaths, buff uptimes and casts:

<table>
  <tr>
    <th>Timeline</th>
    <th>Deaths</th>
  </tr>
  <tr>
    <td><a href="docs/images/app-timeline.png"><img src="docs/images/app-timeline.png" width="380" alt="The Timeline tab: three players' DPS over a boss fight, the boss's HP falling, a death marked at 0:25, two bands of a party-wide buff, and the readout at the moment of the death"></a></td>
    <td><a href="docs/images/app-deaths.png"><img src="docs/images/app-deaths.png" width="380" alt="The Deaths tab: one death with its killing blow, and the hits and heals in the 12 seconds before it"></a></td>
  </tr>
  <tr>
    <th>Buffs &amp; Debuffs</th>
    <th>Casts</th>
  </tr>
  <tr>
    <td><a href="docs/images/app-buffs.png"><img src="docs/images/app-buffs.png" width="380" alt="The Buffs &amp; Debuffs tab: each buff on the party with who put it on, how often, for how long, and its uptime"></a></td>
    <td><a href="docs/images/app-casts.png"><img src="docs/images/app-casts.png" width="380" alt="The Casts tab: three players ranked by casts a minute, and one player's skills with their casts, share, casts a minute, average gap and hits per cast"></a></td>
  </tr>
</table>

Each plugin's own page has more: [Combat Meter](plugins/combat_meter/README.md), [Auras](plugins/auras/README.md), [Ping](plugins/ping/README.md), [Combat Power](plugins/combat_power/README.md), [PvP](plugins/pvp/README.md), [Pets](plugins/pets/README.md), [Vitals](plugins/vitals/README.md).

---

## 🚀 Quick start

### 1. Check your Windows
- **Windows 11:** nothing to install. The meter reads the game's traffic with Packet Monitor, which comes with Windows; that needs administrator permission, so Windows asks for it each time the meter starts.
- **Windows 10, or a ping reducer or VPN (ExitLag, GearUP) on any Windows:** install Npcap from **[npcap.com](https://npcap.com/)** (its license prevents bundling it). In its installer, check *Support loopback traffic* and uncheck *Restrict Npcap driver's access to Administrators only*. With Npcap installed, the meter uses it and needs no administrator permission.

### 2. Install the Meter
From **[Releases](https://github.com/abdias96/daeva-stats-addon/releases/latest)**, download either:
- **`daeva-stats-windows-x64-setup.exe`** (installer). It installs for your Windows user only, with no administrator prompt, into `%LOCALAPPDATA%\Programs\Daeva Stats`, and adds the meter to the Start menu and to Windows' **Installed apps**, where you can uninstall it. On Windows 10 it reminds you about Npcap if it isn't installed yet.
- **`daeva-stats-windows-x64.zip`** (portable). Extract it into its own folder where you have write permissions (e.g. `C:\Games\Aion2Meter` or Documents). Avoid `Program Files` so automatic self-updates can write to the directory.

Both are the same `daeva-stats.exe`, and both update themselves the same way. Your settings, fights and recordings live in `%APPDATA%\daeva-stats` either way: uninstalling keeps them unless you choose to delete them.

### 3. Set Game to Borderless Windowed
In AION 2's display settings, set the window mode to **Borderless Windowed**.
*(Exclusive fullscreen prevents external overlay windows from displaying on top of the game).*

### 4. Run & Play
- Launch **Daeva Stats** from the Start menu (installer) or `daeva-stats.exe` (zip).
- Hit an enemy or training dummy—the combat overlay activates automatically when combat starts!
- To enable the Auras, Ping, Combat Power or PvP overlays, open the companion app window and toggle them on their respective pages.

> **Windows SmartScreen / Antivirus notice:** Because releases are compiled directly from source on GitHub Actions without a costly commercial code-signing certificate, Windows Defender or SmartScreen may show an initial warning. Click **More info → Run anyway**.

---

## ⚠️ Account safety

**Is this safe to use?**
Like most online games, AION 2's Terms of Service broadly prohibit unauthorized third-party software. Use any third-party tool at your own discretion.

However, the meter is engineered from the ground up to be **100% passive and completely non-intrusive**:
- 🚫 **Never touches the game process:** No process handle (`OpenProcess`), no reading or writing game memory, no DLL injection, and no API hooks (DirectX, system, or input hooks). It discovers the game connection solely through Windows' standard TCP table.
- 🚫 **Never sends network packets:** No packet injection (`pcap_sendpacket`, WinDivert) and no simulated keystrokes or mouse actions (`SendInput`). Packet Monitor and Npcap are used read-only, filtered to server traffic.
- 🪟 **Standard external desktop window:** Overlays are normal, transparent, click-through Windows desktop windows placed on top of the game (identical to Discord, OBS, or Steam overlays). Nothing is injected into the DirectX rendering pipeline.
- 🔒 **Uploads only what you turn on:** with **Settings → Daeva Stats** off (the default) the app contacts no server. On, it sends your own PvP kills, deaths and assists to your daevastats.com account; of the other player, only class, level, combat power and rank, never a name, server or legion. A second switch sends a summary of your own boss fights (your DPS, HPS, share, activity, crits, back hits, casts and deaths, plus the boss and how many players there were), which only you see on your profile.

Automated checks (`tools/check_forbidden_apis.sh`) run on every build and CI test to guarantee these passive invariants are never violated.

---

## 🎮 Controls

### Global Hotkeys
| Hotkey | Action | Details |
|---|---|---|
| `Ctrl+Alt+L` | **Lock / Unlock overlays** | When **unlocked**, drag the title bar or bottom-right grip to reposition and resize overlays. When **locked**, clicks pass through seamlessly to the game. |
| `Ctrl+Alt+H` | **Hide / Show meter** | Instantly toggles visibility of the Combat Meter overlay. |
| `Ctrl+Alt+R` | **Reset / End fight** | Immediately concludes the active encounter and saves it to your fight history. |

### Companion App Window
The companion app window opens on start and can be restored anytime by clicking the system tray icon:
- **Dashboard:** Live capture status, connected server IP, packet rates, manual capture recording, and quick folder links.
- **Plugin Pages:** Dedicated tabs for **Combat Meter**, **Auras**, **Ping**, **Combat Power**, **PvP** and **Pets** to view detailed fight breakdowns, timeline charts, death logs, buff uptimes, your PvP session, and tweak overlay appearance.
- **Settings:** Adjust window preferences, *Start with Windows*, notification alerts, network capture port, and automatic update checks. All changes save automatically as you make them.
- **System Tray:** Closing the main window minimizes it to the tray. Right-click the tray icon to open folder locations, `config.json`, logs, or exit.

---

## 🩺 Troubleshooting

### Overlay does not appear over the game
1. **Display Mode:** Make sure AION 2 is running in **Borderless Windowed** (not exclusive fullscreen).
2. **Hidden or Locked:** Press `Ctrl+Alt+H` to ensure the overlay is not hidden, or press `Ctrl+Alt+L` to unlock overlays and bring them to the front.
3. **Visibility Settings:** By default, overlays may be set to show only in combat, only in dungeons, or only when the game is the foreground window. Unlocking overlays (`Ctrl+Alt+L`) forces them visible immediately so you can position them.
4. *Note for "Only in dungeons":* Requires passing through one loading screen after the meter starts so it can identify the current map.

### Meter stays on "WAIT" while in game
- **Ping Reducer or VPN (ExitLag, GearUP, LagoFast, etc.):** Game traffic travels through local loopback. Reinstall Npcap with **Support loopback traffic** checked, and ensure `capture.detect_relays` is `true`.
- **Custom Game Port or Executable:** Verify that the game executable is running as `Aion2.exe`. If connecting to an unlisted server port, record a packet capture to inspect the stream.

### Player names show as "#12345" or only your own damage appears
- **Character Names:** The game sends identity and name mappings during loading screens and teleports. Launch the meter *before* logging in or teleporting; until a loading screen is seen, your character is displayed as **You** and others appear by entity ID.
- **Party Members:** Outside a party in the open world, the server only transmits your personal combat events. When in a group or dungeon, launch the meter before forming or joining the party so the initial member roster packet is captured.

### Nothing is captured, "Npcap is not installed" or "Cannot open any adapter"
- On Windows 11, accept the administrator prompt when the meter starts: Packet Monitor does not work without it.
- On Windows 10, or with a ping reducer or VPN, install Npcap from [npcap.com](https://npcap.com/).
- If you see "Cannot open any adapter", Npcap was installed with administrator-only access. Reinstall Npcap with *Restrict Npcap driver's access to Administrators only* **unchecked**, or launch the meter as administrator.

### Encounter log says "Partial data"
On heavily crowded open-world bosses, the game server culls combat network packets and stops broadcasting every player's hits to nearby clients. The meter records all packets it received, but flags the encounter as partial data.

### Updating to new versions
A tray balloon and an **Update available** badge appear when a new version is released:
- Go to **Settings → Updates** and click **Update & restart**.
- The meter downloads the release, verifies its SHA-256 checksum against GitHub, swaps the executable, and restarts automatically (active fights in progress are preserved or cleanly closed).
- *Manual updates:* If running from a write-restricted location, you can unzip new releases directly over the existing folder, or run a newer installer over an installed copy.

---

## ⚙️ Configuration

Settings are stored in `%APPDATA%\daeva-stats\config.json` and generated with defaults on first launch. The app window saves modifications automatically; edit the file manually only while the meter is closed.

### App Settings (`app`)

| Key | Default | Meaning |
|---|---|---|
| `open_window_at_start` | `true` | Open the app window on launch; if `false`, starts minimized to the system tray. |
| `close_to_tray` | `true` | Closing the app window minimizes it to the tray; if `false`, closes the application. |
| `notifications` | `true` | Show system tray notifications (capture failures, recording started, updates). |
| `check_for_updates` | `true` | Automatically check GitHub for newer releases on startup. **Check now** in Settings works either way. |
| `window_x`, `window_y` | `-1`, `-1` | App window position in pixels (`-1, -1` centers on screen). |
| `window_width`, `window_height` | `1280`, `760` | App window dimensions in pixels (clamped to at most 90% screen size). |
| `fight_list_width` | `0` | Width of the saved-fights list on the Combat Meter page, in pixels at 100% scaling, as you last dragged its edge; `0` fits it to the window. |
| `snap_overlays` | `true` | An overlay being dragged sticks to the screen's edges and to the other overlays. Hold Shift to move it freely. |
| `idle_opacity` | `1` | Out of combat, every locked overlay but Pets is drawn at this share of its own opacity (0.2 to 1). |

*(Note: "Start with Windows" is managed directly through Windows' User Run registry key rather than `config.json`)*.

### Event Alerts (`events`)

Worked out from the clock alone: nothing is read from the game or asked of a server.

| Key | Default | Meaning |
|---|---|---|
| `enabled` | `false` | A tray notification before each event switched on below. Needs `app.notifications`. |
| `region` | `nae` | Your server's region, whose clock events run on: `nae`, `naw`, `eu`, `la` or `as`. The hours of the last two are not confirmed. |
| `lead_min` | `10` | Minutes ahead, 1 to 60. |
| `on_overlay` | `true` | Show the event about to start at the foot of the Combat Meter's overlay too. |
| `rift`, `argo`, `siege`, `executors`, `shugo` | `true`, `true`, `true`, `true`, `false` | Space-time Rift; Argo, the Spirit King; Artifact Siege; the Argo, Kaira and Tamasa executors; the hourly Shugo Festival sign-up. |

### Capture Settings (`capture`)

| Key | Default | Meaning |
|---|---|---|
| `server_port` | `13328` | Target game server TCP port. |
| `game_process` | `Aion2.exe` | Game executable name used to locate the active connection in the TCP table. |
| `detect_relays` | `true` | Automatically detect and capture secondary TCP flows carrying game heartbeats (e.g. ping reducers and VPNs). |
| `keep_sessions` | `true` | Keep the game's traffic on this PC from the first packet, as `captures/auto-*.pcapng`: a new file per session, every hour and every 256 MB. Never uploaded. |
| `keep_sessions_gb` | `2` | Disk those files may take together (1 to 200). The oldest are deleted first. |

### Plugin Settings
Each plugin's configuration options are stored in their respective sections and documented in their own guides:
- [⚔️ Combat Meter Configuration](plugins/combat_meter/README.md#configuration) (`meter`, `overlay`, `history`)
- [✨ Auras Configuration](plugins/auras/README.md#configuration) (`auras`)
- [📶 Ping Configuration](plugins/ping/README.md#configuration) (`ping`)
- [🎯 Combat Power Configuration](plugins/combat_power/README.md#configuration) (`combat_power`)
- [💀 PvP Configuration](plugins/pvp/README.md#configuration) (`pvp`)
- [🐾 Pets Configuration](plugins/pets/README.md#configuration) (`pets`)
- [❤️ Vitals Configuration](plugins/vitals/README.md#configuration) (`vitals`)

### Data & File Locations
All files are saved under `%APPDATA%\daeva-stats\`:
- `history/`: Encounter data (individual fight JSON files and `index.jsonl`).
- `captures/`: Saved packet captures recorded from the app or tray.
- `meter.log`: Current application log (`meter.prev.log` holds the previous run).

---

## 🎥 Recording a capture

Packet captures help diagnose protocol changes, fix bugs, and add missing features.
> **Privacy Warning:** Captures contain character names. Share captures only with trusted contributors, and never commit them publicly (`.gitignore` excludes `*.pcap*`).

- **Via the Meter:** Click **Record** on the Dashboard, or choose **Record capture** from the system tray menu. Captures save to `%APPDATA%\daeva-stats\captures\`.
- **Via Wireshark** (most complete):
  1. Capture simultaneously on your primary network interface and on "Adapter for loopback traffic capture".
  2. Set filter to `tcp port 13328`.
  3. Start capturing *before* logging in or teleporting (to capture character identity packets), and save as `.pcapng`.
  4. Note your character name and approximate hit values for validation.

---

## 🛠 Building from source

### macOS & Linux (Portable Core, Tests & Tools)
Requires Clang or GCC with C++20 support:

```bash
make test
```

`make test` compiles all components, verifies header self-containment, performs syntax checks, validates forbidden APIs, and runs all test suites against golden reference fights.

| Command | Purpose |
|---|---|
| `make tsan` | Runs all tests under ThreadSanitizer (race detection). |
| `make asan` | Runs all tests under AddressSanitizer and UndefinedBehaviorSanitizer. |
| `make replay` | Builds the standalone `./aion2meter-replay` CLI tool. |
| `make screenshots` | Re-renders documentation images in `docs/images/`. |
| `make gif` | Re-renders the animated overlay at the top of this page (`docs/images/overlay-fight.gif`). Needs `ffmpeg`. |
| `make fixtures` | Replays local captures in `tests/fixtures/local/` against their expected outputs. |

### Windows (Full Desktop Application)
Requires **Visual Studio 2022** (Desktop C++) and **CMake 3.22+**:

```bash
cmake -B build -A x64
cmake --build build --config Release
```

The compiled binaries are produced in `build\bin\Release\`:
- `daeva-stats.exe`: The primary desktop meter and overlay.
- `aion2meter-replay.exe`: The standalone CLI capture replay and diagnostic tool.

### Replaying Packet Captures
Captures can be simulated through the meter without running the game:

```bash
# Replay through the GUI overlay at real-time speed:
daeva-stats.exe --replay fight.pcapng --speed 1

# Inspect reports from the CLI (skills, deaths, auras, casts, ping, PvP):
./aion2meter-replay capture.pcapng --fights
```

---

## 📡 Protocol

The meter decodes the server-to-client stream of TCP port 13328, which is transmitted unencrypted: framed opcodes, optional LZ4 compression blocks, server timestamp heartbeats, ping response packets, the player records that carry each player's combat power, Abyss rank and gear score, and the notice the game sends of each death in view.

All opcode definitions are cataloged in `src/protocol/include/protocol/opcodes.hpp`. For protocol specifications, wire layouts, and reverse engineering notes, see [AGENTS.md](AGENTS.md). These structures were identified from Global client research; all implementation code is written independently.

---

## License

This project is licensed under the **MIT License** — see the [LICENSE](LICENSE) file for details. It is a fork of [AION 2 Combat Meter](https://github.com/mgauna-ar/aion2-combat-meter), whose copyright notice it keeps.

**Third-Party Components & Art:**
- **Dear ImGui:** Licensed under the MIT License (`src/third_party/imgui/LICENSE.txt`).
- **Icons:** Subset of [Lucide](https://lucide.dev) icons (ISC License), embedded via `tools/embed_icon_font.py`.
- **Game Data:** Skill names, cooldowns, effect names, NPC names and dungeon maps are sourced from questlog.gg; the skills, dungeon tiers and NPCs it does not carry from aion2.app (`src/game/data/*.tsv`, `plugins/auras/data/cooldowns.tsv`). The Abyss ranks' names are wikily.gg's list for Season 1 (`src/game/src/abyss_ranks.cpp`).
- **Game Art:** Class emblems, skill icons and item icons are property of NCSOFT (served via aion2.app, bundled into `src/app/src/game_icon_sheet.inc`). The MIT License does not apply to NCSOFT game assets.
- **Application Mark:** The winged crystal icon was custom drawn for this project (`tools/gen_app_icon.py`) under the MIT License.

*AION 2 is a registered trademark of NCSOFT Corporation. This project is an independent community tool and is not affiliated with or endorsed by NCSOFT.*
