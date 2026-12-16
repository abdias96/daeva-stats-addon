# Vitals: Agent Guidelines

The rules of the whole repository are in [AGENTS.md](../../AGENTS.md); what the plugin does for a
player is in [README.md](README.md).

**What it is:** `VitalsTracker` reads the local player's HP, MP, stamina and flight, the enemy they
are attacking, how many enemies are on them, and the party's HP. Off by default, always fed, so a
figure sent before the plugin was turned on is there when it is.

## Protocol

- `00 8d`, kinds 1 and 3 (the local player only), by stat code: 0 and 7 HP and its maximum, 1 and 8
  MP, 3 and 10 stamina, 6 and 13 flight. 4 and 5 are sent too and are not identified. A current value
  was never above its maximum in 47 minutes of play. Maximums come with a map load, not with each one.
- `38 36`: `varint npc, varint target, u8 01`. An NPC turned to `target`. `3b 36`: `varint npc`. It let
  go.
- `1b 92`: `varint id, varint hp, varint max_hp, u32 mp, u32 max_mp`, a party member's. **No capture in
  hand has one**: it was seen once by hand. The parser refuses what does not add up.
- Not found: which enemy the player has selected, experience, and an enemy's stagger bar. Do not show
  a guess for any of them.

## Rules

- The target is inferred: the last enemy the local player pressed a skill on; a hit takes over only
  when no press held it for `kPressHolds`, so an area skill does not move it.
- The server does not say that an enemy left behind gave up. One that has not acted on its target for
  `kOnHolds` is not counted. Without that the count only climbs (28 with nothing near, in a capture).
- A gauge with no maximum has no fraction. Show the amount, never an assumed maximum.
- `time_left` is the rate over `kRateWindow` up to now, not to the last hit. Healing starts it over.
- Check a change against captures with `aion2meter-replay FILE --vitals`.
- The log takes ids, never names.
