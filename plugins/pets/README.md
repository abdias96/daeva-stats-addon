# Pets

**Every pet's level and souls, what each still needs for MAX, and that count beside each
row of the soul shop.** One of the meter's six plugins. On by default; its switch is at
the top right of the app window's **Pets** page.

![The pets overlay: the four pets that got souls last, each with its level, its souls over a bar and those left for MAX](../../docs/images/overlay-pets.png)

## The soul shop

With **Shop counts** on, the plugin looks for pet names in the game's window and writes
on each card of the shop its souls and how many are left for MAX ("67/75  8 left"), or
"MAX". Where pets come in rows, it writes beside the name ("Lv 2  67/75  8 to MAX").

![Four rows of a soul shop, each with its count to the right of the name](../../docs/images/overlay-soul-shop.png)

- The rows are found by reading the text on the screen with Windows' own text
  recognition, on your PC. It needs a Windows language with text recognition installed.
  No picture is saved or sent.
- Names are read in English and Spanish. A name misread is left without a count.
- The shop cuts long names short ("Pet: Drana Muta..."). When that may be two pets, the
  card gets both counts ("57/75 or MAX"); when it may be more, none.
- While the game's window to buy a pet is open, the counts under it step aside. They are
  back as it closes.
- The shop is read during a hunt too, but not while a boss fight is on.
- A card under one of the meter's overlays is not read. Move the overlay off the shop.

## The page

- **Tiles:** pets at MAX, in progress, souls left for all of them, souls got this session.
- **Collection:** every pet, with a search by name and filters, those nearest MAX first.
- **Settings:** what the overlay shows, its look and position, the names' language.

![The Pets page: the tiles and the collection](../../docs/images/app-pets.png)

## Where the figures come from

- The game sends the whole list once, as a character enters the world, then each soul
  as it comes in. **Open the meter before entering with the character.** Opened later, it
  shows the last list saved, of the character last played, until you enter again.
- Levels cost 5, 25 and 75 souls: 105 from nothing to MAX.
- Each character has its own list, kept in `%APPDATA%\daeva-stats\pets.json`.
- Changing character within 20 seconds of the last can give the list to the wrong one;
  entering again puts it right.

## Configuration

**pets**, in `%APPDATA%\daeva-stats\config.json`. The page edits them.

| Key | Default | Meaning |
|---|---|---|
| `plugin_enabled` | true | The plugin's switch. |
| `locked` | false | Click-through and fixed in place. |
| `opacity` | 1.0 | The whole overlay, 0.2 to 1. |
| `background_opacity` | 0.55 | The panel alone, 0 to 1. |
| `scale` | 1.0 | Size, 0.6 to 2.5. |
| `x`, `y`, `width`, `height` | -1, -1, 360, 200 | Position and size in screen pixels. |
| `rows` | 4 | Pets listed, 1 to 10. |
| `hide_maxed` | true | Leave out pets at MAX. |
| `spanish_names` | false | The Spanish client's names. |
| `shop_counts` | true | The counts over the soul shop. |
| `hide_when_game_unfocused` | false | Hide while the game is not in front. Only while locked. |
| `hide_when_empty` | true | Hide until souls come in. Only while locked. |

## Credits

The packets and the pets' names come from
[AION2-pet-tracker](https://github.com/elkaida/AION2-pet-tracker) (MIT; its licence is in
[`src/game/data/pets.LICENSE`](../../src/game/data/pets.LICENSE)).
