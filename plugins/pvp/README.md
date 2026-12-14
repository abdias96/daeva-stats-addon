# 💀 PvP

**Your kills, deaths and assists against other players, the ranking points and Abyss
Points each one earned or cost, and the damage you traded, in an overlay of their
own.** One of the meter's five plugins (the others are the
[Combat Meter](../combat_meter/README.md), [Auras](../auras/README.md),
[Ping](../ping/README.md) and [Combat Power](../combat_power/README.md)). Off until you
switch it on, at the top right of the app window's **PvP** page; switching it on shows
its overlay.

![The PvP overlay: 3 kills, 1 death and 2 assists, the ranking points and Abyss Points they earned, the damage dealt and taken over a split bar, and the four latest records, each with the other player's class emblem, name, Abyss rank, gear score and combat power, its points, and kill, assist or death over the damage; the death's killer has the violet badge of a transformation](../../docs/images/overlay-pvp.png)

## The overlay

A fifth window you place like the meter's (unlock with Ctrl+Alt+L, drag, resize).
- **At the top:** the session's kills, deaths and assists, and at the right the
  ranking points and Abyss Points they earned and cost. A window too narrow for both
  drops the Abyss Points first.
- **The damage** you and your summons dealt to the players you fought, and took from
  them, over a bar split between the two: green dealt, red taken.
- **The latest records,** newest first, as many as **Records shown** (4 unless you
  change it) and the window's height allow. Each has:
  - the other player's class emblem, their name and their Abyss rank, with their gear
    score and combat power under them (the killing skill, for a player whose record
    carried neither). A violet ✦ after the name, with its tier ("✦I"), says they were
    transformed (Guardian Lord, which high Abyss ranks can become) when it happened;
  - what it earned or cost: ranking points (RP) over Abyss Points (AP);
  - KILL, ASSIST or DEATH over the damage: dealt to them on a kill or an assist, taken
    from them on a death. A kill is tinted green, an assist blue, a death red.
- **Hiding it:** locked, it can hide while the game is not in front; until the
  session's first kill, death, assist or damage against another player ("Hide until
  something happens"); and from the start and each change of map until you next
  fight another player there ("Hide after a map change"). Coming back to life on the
  same map is no change. It has no "Only in dungeons": the Abyss, where most PvP is,
  is no dungeon.

![The PvP page: the plugin's switch; tiles for the kills, deaths and assists with the K/D, the ranking points gained and the total now, the Abyss Points gained and the total against the season's cap, and the damage dealt and taken; and the session's records with their time, result, player (the transformed killer with the violet badge), Abyss rank, gear score, combat power, killing skill, damage and points](../../docs/images/app-pvp.png)

## The page

- **The tiles:** kills, deaths and assists with the K/D (kills over deaths, a session
  with none counted as one), the ranking points gained with your total now, the Abyss
  Points gained with your total against the season's cap, and the damage dealt and
  taken.
- **Session:** every record of the session, newest first, with its time, the other
  player's Abyss rank, gear score and combat power, the killing skill, the damage, the
  points, and on a death the killer's legion. A transformed player has the violet ✦
  after their name, as on the overlay. A narrow window drops the columns that
  matter least first.
- **Start over** asks first, then zeroes the tally and empties the list, here and on
  the overlay.
- **Settings:** what the overlay shows, and its look and position.

## What counts

When a player in your view dies, the game tells you: who died, the killing blow's
skill, and who struck it, by name and legion. The plugin reads that, and nothing is
sent or looked up.
- **A kill:** you struck the killing blow on another player, or your summon did.
- **A death:** another player killed you, or their summon did. A monster's kill is not
  counted.
- **An assist:** an enemy you or your summon hit in the 30 seconds before dies to
  anyone else.
- **Inside an arena or a dungeon the game names no killer,** so the last hit decides:
  a kill when your last hit on them, in the 5 seconds before, carried the killing
  skill; a death to the enemy whose last hit on you did, else to the last enemy who hit
  you.
- **An enemy** is one the [Combat Power](../combat_power/README.md#who-counts-as-an-enemy)
  plugin would mark: the other faction (in the open world, only with War Mode on),
  the other side in the Abyss, anyone who fights you or your party, never a member
  of your party. The PvP plugin keeps its own
  record of them, so it does not need that plugin on.
- **Damage** is your hits on enemies and theirs on you, your summons' and theirs
  included, heals left out: a hit on an ally counts for nothing. A record's damage is
  what you traded with that player since either of you last died on that map.
- **The other player** is as their record showed them when they came into view: their
  combat power, Abyss rank and gear score. Their class comes from the skills they used.
  A killer outside your view is known by name alone.
- **Transformed** is as it was when they died or killed you: the game says so in
  their record as they come into view, and when they transform or it ends in front of
  you. A player you killed is still transformed in the record, though they died.
  Switched on with players already in view, the plugin does not know who of them is
  transformed until the game says it again (they leave and come back, or a new map).
  Transformed players used to show no combat power and no rank: their record has
  one field more, which is now read.
- **The Abyss rank** is one of the season's 19, from Trainee to Supreme Commander. Its
  name comes from the season's published list, which the figure in the record matched
  in count and order; no capture has yet been checked against a rank shown in game.

## Points

- **Your ranking points (RP) and Abyss Points (AP)** are your totals, which the game
  sends after each change. A change in the same instant as a record is that record's:
  what the kill or the assist earned, what the death cost. In every capture it came in
  the same instant.
- **A death costs ranking points, never Abyss Points.**
- **A change with no record** (a monster's kill, points spent) moves your total, and
  counts for nothing in the session.
- **A record the game paid nothing for** shows "-": the arena's kills paid none in the
  captures.
- **Your totals** come with each change. As you enter a map your ranking points come
  with your own record, and your Abyss Points with their cap. Nothing else sends
  them, so a meter started mid-map says so on the page until one does. If that
  first change came with a kill, a death or an assist, the record shows "?" for it:
  how much it earned or cost is not known. Switching the plugin on while the app
  runs loses nothing: it gets the totals the app saw before.
- **A "?" after a change of map:** when the ranking points your own record brings
  onto a map differ from the total the plugin held, it cannot tell which is right,
  so the next record shows "?" rather than the difference between them. The record
  after that is priced again. Nor does a record ever show a change of more than a
  million points either way: it shows "?" instead.
- **The session's points** are the sum of its records' points, so the figures at the
  top and the records under them agree.

## The session

- It starts when the meter does, and **Start over** starts it again.
- **Nothing is saved:** closing the meter, or switching the plugin off, forgets it
  all. The page keeps the latest 100 records.

## Not shown

- **The server.** Each player's record carries a server number, but nothing public
  names the numbers yet.
- **The legion on a kill or an assist.** The game names the killer's alone, so only a
  death shows one.

## Configuration

Its keys live in `%APPDATA%\aion2-combat-meter\config.json`, beside the app's
([README, Configuration](../../README.md#%EF%B8%8F-configuration)). The page edits them
and saves as you go.

**pvp**

| Key | Default | Meaning |
|---|---|---|
| `plugin_enabled` | false | The plugin's switch, which shows and hides its overlay. |
| `locked` | false | Click-through and fixed in place. |
| `opacity` | 1.0 | The whole overlay's opacity, 0.2 to 1: its panel, names and figures fade together. |
| `background_opacity` | 0.55 | The panel's alone, 0 to 1, behind the names and figures. |
| `scale` | 1.0 | Size, 0.6 to 2.5, on top of the monitor's DPI scaling. |
| `x`, `y`, `width`, `height` | -1, -1, 360, 260 | Position and size in screen pixels. -1, -1 places it under the ping overlay's default spot. |
| `show_points` | true | The ranking points and Abyss Points the session earned and cost, beside the tally, and each record's. |
| `show_damage` | true | The damage dealt to and taken from other players, over its split bar. |
| `show_feed` | true | The latest records under the figures, newest first. |
| `feed_rows` | 4 | The most records listed, 1 to 10, as the window's height allows. |
| `hide_when_game_unfocused` | false | Hide it while neither the game nor the meter's window is in front, and while the game is not running. Applies only while locked. |
| `hide_when_empty` | false | Hide it until the session's first kill, death, assist or damage against another player. Applies only while locked. |
| `hide_after_map_change` | false | Hide it from the start and from each change of map until you next fight another player there: a hit either way, a kill, a death or an assist. Coming back to life on the same map is no change. Applies only while locked. |

## For developers

The rules are in this plugin's [`AGENTS.md`](AGENTS.md). `aion2meter-replay --pvp`
prints each record as the plugin made it, with its points ("?" for a change whose
size is not known: before any total, after an own record that said otherwise, or of
more than a million), then the session's tally;
`--events` prints each death the game announced (`killed`), each change of ranking
points (`rp`) and Abyss Points (`ap`), and `rank`, `level` and `il` on player records.
