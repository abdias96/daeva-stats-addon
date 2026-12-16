# Vitals

Your own figures, your target's and your party's, in one overlay. Off until you turn it on.

![The vitals overlay](../../docs/images/overlay-vitals.png)

## What it shows

- **Yours:** HP, MP, stamina and flight, and how many enemies are fighting you.
- **Your target's:** name, HP, distance, whom it is on, and the time left at the rate its HP is falling.
- **Your party's:** each member's HP in their class's colour, red under 30%, and how many enemies are
  on them.

Each group has its own switch on the Vitals page.

## What to expect

- The server sends a figure only when it changes. If you open the app mid-game, one can be missing or
  have no maximum until you change map.
- Your own MP is sent seldom, so it can be behind the game's own bar.
- The game never sends which enemy you have selected. The target is the last one you attacked.
- The time left needs three seconds of falling HP, and starts over if the enemy heals.
- The party's figures have been seen in few games. If one looks wrong, leave them off.
- Experience and the stagger bar are not here: they have not been found in the traffic.

Like the rest of the app, it only reads the traffic your PC receives. It does not open the game's
process or send anything to the game.

## Configuration

**vitals**, in `%APPDATA%\daeva-stats\config.json`. The page edits them.

| Key | Default | Meaning |
|---|---|---|
| `plugin_enabled` | false | The plugin's switch. |
| `locked` | false | Click-through and fixed in place. |
| `opacity` | 1.0 | The whole overlay, 0.2 to 1. |
| `background_opacity` | 0.55 | The panel alone, 0 to 1. |
| `scale` | 1.0 | Size, 0.6 to 2.5. |
| `x`, `y`, `width`, `height` | -1, -1, 280, 290 | Position and size in screen pixels. |
| `show_own`, `show_target`, `show_party` | true | Each group of figures. |
| `hide_when_game_unfocused` | false | Hide while the game is not in front. Only while locked. |
| `show_in_dungeons_only` | false | Show only in a dungeon. Only while locked. |
| `hide_when_empty` | false | Hide until a figure arrives. Only while locked. |
