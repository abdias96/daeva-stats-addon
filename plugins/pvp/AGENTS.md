# PvP: Agent Guidelines

The rules of the PvP plugin (`plugins/pvp`, namespace `aion2::pvp`). The repository's
[`AGENTS.md`](../../AGENTS.md) holds what every plugin shares: Passive only, the
engineering principles, the layering, the threads, the protocol (the kill notice and
the points are under "Other opcodes", a player's rank and item level under
"Identity") and the self-update. What a user sees and sets is in this plugin's
[`README.md`](README.md).

**What it is:** `PvpPlugin` (a `game::Plugin`) owns one part, `PvpTracker`, fed on the
engine thread and the capture clock: identities (`33 36`, `45 36`), values (`00 8D`),
casts (`02 38`), damage (`04 38`), ticks (`05 38`), spawns (`41 36`, for a summon's
owner), map loads (`21 36`), leaving view (`47 36`), the party's roster (`02 97`), the
kill notice (`04 8d`), the local player's points (`73 e2`, `ab ff`), and effects put
on and taken off (`2a 38`, `2b 38`, `1a 92`) with the heartbeats (`00 36`), for who is
transformed and who is in War Mode, as War Mode's switch (`54 36`) is too. Who is on
the map, who of them is an enemy and who is transformed, is a `game::PlayerBook` of
its own.

The app draws it: the PvP overlay (`src/app/src/pvp_view.cpp`) and the PvP page
(`src/app/src/ui/view_pvp.cpp`).

**What it may use:** the protocol and game layers. Never another plugin: it marks
enemies as the Combat Power plugin does because each keeps a `game::PlayerBook`, not
because one asks the other. Switched off, the pipeline feeds it nothing and clears it;
switched on, it hands it where the local player is and their totals, as they last
came (Points).

---

## 🔒 Passive, here too

Everything it shows the server sent on its own: the notice of a death, the local
player's totals, each player's record. It never fetches a rank, a figure or a name
(the repository's Passive only). It works nothing out from gear either: the gear
score is the item level the record carries (`Identity::item_level`).

## 👥 Who is who (`game::PlayerBook`)

- **The book's rules are the Combat Power plugin's,** moved into `src/game` so each
  plugin keeps one, as with `game::EffectBook`: players from `45 36`, one row a
  character (name and server), the local player, ids belong to a map, leaving view,
  dead from HP, who is transformed, who is in War Mode, and who is an enemy (a party
  member never; then a fight, the Abyss side, the faction outside
  `is_party_instance`, and on an open map only in War Mode). They are written
  down once, in [`plugins/combat_power/AGENTS.md`](../combat_power/AGENTS.md) (Who is
  on the map, Transformed, War Mode, Enemies).
- **What the plugin keeps by id follows the book** (`follow_book`, from each
  `BookChange`): another map, or a newer connection, takes the exchanges and the
  summons' owners with it, their ids being the map's. A reload of the same map keeps
  them.

## ⚔️ The exchange (`PvpTracker::Exchange`)

- **One a character** (`PlayerBook::character_key`, name and server): the damage the
  local player and their summons dealt that player, and took from them and theirs, and
  the last hit each way, with its skill and time. A player back under a new id keeps
  theirs.
- **From `04 38` and damage ticks (`05 38`), never heal ticks.** A heal tick names as
  its actor whoever's hit set it off: a Templar's passives, healing them as an enemy
  hit them, named that enemy, in all three captures of a fight between players.
- **Only with an enemy,** as the book says at the hit (`PlayerBook::hostile`). `04 38`
  carries heals on allies too (the repository's Protocol, Damage), and its amount is
  then no damage. A record to itself is no hit.
- **A summon's hit is its owner's:** the owner a `41 36` named, kept by the summon's
  id for the map. A summon's kill is its owner's too.
- **It starts over** as the other player dies (their exchange goes with the notice),
  as the local player dies (what they took from everyone, and the last hits on them),
  and with another map.
- **Bounded:** `kMaxKept` (2,048) exchanges and as many summons; a misread flood
  stops there.

## 💀 Kills, deaths and assists (`on_kill`)

The kill notice (`04 8d`) comes for every death in view: monsters', bystanders', the
local player's. It names the victim, the killing skill, and the killer (an id, and a
player's name and legion). Read so:
- **A death:** the victim is the local player.
  - **The killer** is the notice's when it names a player (or a player's summon): as
    the book has them, or, out of view, by the notice's name alone.
  - **Named no one** (`killer` 0, inside an instance): the hostile player whose last
    hit on the local player, in the `kKillWindow` (5 s) before, carried the notice's
    skill; else the last hostile player to hit them in that window. No such hit, no
    record.
  - **A monster's kill is no PvP death:** an NPC is in no book, and the notice gives it
    no name (its code is in the tail).
  - **The killer's legion** is the notice's; the damage, what the local player took
    from the killer since either last died.
- **A kill:** the killer is the local player or their summon, and the victim a player
  in the book. **Named no one,** the local player's last hit on the victim, in the
  `kKillWindow` before, carried the notice's skill. In the arena capture each of the
  three notices named no killer, came 50 ms after the opponent's HP 0, and carried the
  skill of the local player's last hit.
- **An assist:** a player the local player or their summon hit as an enemy, in the
  `kAssistWindow` (30 s) before, died to anyone else. The PvP capture's paid +5,289
  ranking points and +2,998 Abyss Points, 7.2 s after the local player's last hit.
  The game's own rule is not known (the repository's Unknowns): 30 s is wide enough
  for that one.
- **Anything else is none:** a monster's death, a bystander's.
- **The victim must be in the book** for a kill or an assist. A dead player leaves
  view (`47 36`) a second or two after the notice: 1.4 and 3.4 s in the PvP capture.

## 🏅 Points (`73 e2`, `ab ff`)

- **Totals, not changes.** `73 e2` is the local player's ranking points after each
  change; `ab ff` their Abyss Points and the season's cap, after each change and with
  each map load. Their own record (`33 36`, `Identity::ranking_points`) gives the
  ranking points as they enter a map.
- **The first total is a base:** a change needs a second. A record that first total
  came with (in the `kPointsWindow` after it) changed a total never seen, by as much
  as is not known: `ranking_points_unknown` or `abyss_points_unknown`, which the
  view shows as "?" (`kUnknownPoints`). It takes no later change.
  - **Only a meter started on a map meets one.** The game sends the totals only as
    the local player enters a map (`33 36`, `ab ff`) and after each change; nothing
    else in the captures carries them (the repository's Protocol, Ranking points).
  - **Switched on mid-map, the plugin is handed them.** While it is off the
    pipeline keeps the last map load, own `33 36`, party roster, `73 e2` and `ab ff`
    (`Pipeline::keep_for_pvp`), and hands them over as it is switched on, its
    session starting then (`reset(now)`). Without them, the first kill or death
    after the switch showed no points.
- **An own record that says other ranking points than those held prices nothing.**
  Its figure is found after a tag (`read_ranking_points`), not read whole as `73 e2`
  is, and a figure misread there and a change the game sent no `73 e2` for look the
  same. The total becomes the record's, but the next change with a record is not
  known (`m_rp_doubted`, "?"), and its `73 e2` gives the total again.
  - **Why:** a first kill after a map change showed more than +10,000,000 ranking
    points (2026-12-13, the user; no capture). Its change is its `73 e2` less the
    total held, which on a new map is the figure its own record set, unless a
    change came first. No capture has an own record that disagreed with the `73 e2`
    before it (the repository's Unknowns).
  - **Where they agree** (every own record of the captures), nothing changes.
  - **The first total of all** has nothing to disagree with: the record's figure
    is then the base, as before.
- **A change past `kMaxPointsChange` (1,000,000) either way is not known,** of
  either total: no kill, death or assist is believed to pay that much (the
  captures' largest was 5,289), so the two totals compared were not both the local
  player's live one. The total still moves to it.
- **A change goes to a record:** the oldest of the `kPointsWindow` (1 s) before it
  that has none of that kind yet. In every capture the notice came first and the
  change in the same instant: the PvP capture's death −1,000, its assist +5,289 and
  +2,998; the same-faction Abyss capture's death −110. Several records in one instant
  would take them oldest first: no capture has shown that.
- **A change with no record only moves the total:** a monster's kill (+2, +6 in the
  captures), points spent.
- **Some records are paid nothing:** the arena's three kills moved neither total.
  Their points stay unset, and the view shows "-".
- **The session's points are its records',** summed as they pair, so the overlay's
  header and its rows agree, and nothing the session did not earn counts.

## 🧾 The feed and the session

- **The feed** holds `kMaxRecords` (100), newest first; `records_made()` counts every
  record, for `aion2meter-replay --pvp`.
- **A record keeps the other player as they were** at the notice: class, combat
  power, rank, level, item level, legion, and whether they were transformed and in
  which tier (`Opponent::transformed`, `transform_tier`; `MapPlayer::transformed_at`
  the notice's time).
  - **A victim is still transformed at their kill:** their HP 0 comes some 50 ms
    before the notice, and the book keeps a transformation through a death (the
    Combat Power plugin's AGENTS.md, Transformed).
  - **A killer an instance names no one for** is taken from the exchange, as they
    were at their last hit; whether they are transformed is the book's at the
    notice, by that id, while it is still the same character's (name and server).
    One who left view since shows none.
  - **One known by the notice alone** (out of view) is never marked: nothing says.
  - **Switched on mid-map,** the plugin learns who is transformed as their records
    come: a player already in view, transformed before, shows none until their
    record comes again (they leave and return, or the next map) or a new effect of
    it. The pipeline hands it no records (`keep_for_pvp`).
- **Start over** (`reset(now)`): the page asks it, through
  `AppRuntime::request_pvp_reset`, an atomic the engine applies on its next pass. It
  zeroes the tally, the damage and the feed, and starts the session's clock again. It
  keeps the book, the exchanges and the totals: a kill just after it counts the
  damage dealt before.
- **Nothing is saved,** the user's call (2026-12-03): a session is the meter's run.
  Switched off (`clear()`), the plugin forgets everything.

## 🖼️ The view (`pvp_layout`, `draw_pvp`)

- **`pvp_layout` is data,** tested on the Mac: the records the overlay lists
  (`show_feed`, `feed_rows`), whether its points column is drawn (a row it lists has
  points), how the damage bar splits, and `empty` (no record and no damage), which
  `hide_when_empty` reads through `OverlayConditions::pvp_empty`.
- **`hide_after_map_change`** reads `PvpSnapshot::fought_on_map`, through
  `OverlayConditions::pvp_fought_on_map`: whether the local player fought another
  player since the map last changed.
  - **A fight** is a hit an exchange counts, either way, or a record. A hit on an
    ally is none.
  - **A change** is the book's `new_map` or `forgot_all` (`follow_book`), and the
    start; `clear()` forgets it too.
  - **A reload of the same map is none, nor is a reset.** In both captures of a
    death in the Abyss, the return to life came as a load of the same map over the
    same connection, 3.5 and 5.6 s after the death; so did a teleport within the
    town (the War Mode capture).
- **Only whole rows are drawn:** one the window's bottom would cut is left out.
- **Figures:** `format_points` (+5,289, -1,000), `format_power_short` for the combat
  power (204k), the gear score whole (3,169 GS).
- **A transformed opponent** has the Combat Power overlay's violet badge after their
  name (`transform_badge`, "✦II"), in the feed (`draw_record`) and in the page's
  Player cell (`ui::player_cell`): the name is cut for it, and the rank goes after
  it, fitted to what is left. It is never dropped.
- **No `show_in_dungeons_only`.** PvP is mostly the Abyss's, and Chaotic Reshanta is
  no dungeon (`is_dungeon`): the condition would hide the overlay where it is wanted.

---

## 🧪 Tests

`tests/test_pvp.cpp` (the tracker, the view's figures and layout, a transformed
killer or victim), `tests/test_player_book.cpp` (the book, transformations included)
and `tests/test_parser.cpp` (`04 8d`, `73 e2`,
`ab ff`, a record's rank and levels). To check a capture:
`aion2meter-replay <capture> --pvp --anonymize`. For a figure that looks wrong,
`--events --anonymize` lines up what it came from: each own record's figure
(`identity own ... rp`), each `73 e2` total (`rp`), each map load (`map`) and each
notice (`killed`). The captures gave:

| Capture | Records |
|---|---|
| The PvP capture (map 20) | a death to an Elementalist (Combustion, −1,000 RP); an assist on the same player 2.1 s later (+5,289 RP, +2,998 AP) |
| The same-faction Abyss capture | a death to an Assassin (Exploit Weakness, −110 RP) |
| The arena capture | three kills of the opponent, no points |
| The other four (the dungeon, Ludra, the War Mode switch, the open world) | none |
