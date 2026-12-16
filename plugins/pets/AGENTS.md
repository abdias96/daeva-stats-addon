# Pets: Agent Guidelines

The rules of the Pets plugin (`plugins/pets`, namespace `aion2::pets`). What every plugin
shares is in the repository's [`AGENTS.md`](../../AGENTS.md); what a user sees is in this
plugin's [`README.md`](README.md).

**What it is:** `PetPlugin` (a `game::Plugin`) keeps one `PetBook` a character;
`pet_store` turns the library into `pets.json` and back. The app draws it
(`src/app/src/pets_view.cpp`, `src/app/src/ui/view_pets.cpp`) and finds the shop's rows
(`src/app/src/shop_reader.cpp`, from what `win32/screen_text` and `win32/text_recognizer`
read). It uses the protocol and game layers, never another plugin.

## Protocol

- **`00 90`, the list,** once as a character enters: a u32 left out, varint n, n times
  (id u32, the id again, level u32), varint m, m times (id u32, souls u32). Bytes may follow.
- **`0d 90`, souls got:** kind u8 (1), id u32, amount u32.
- Ids are 1001 to 1299. Level 3 is the last and always has 0 souls.
- **The list does not say whose it is.** It goes to the character named within
  `kSameEntry` (20 s), before or after. Until then it waits.

## The shop

- **Read off the screen, never asked for.** The stock does come on the wire
  (`91 56`: ten goods, 34 bytes each, tab 204 for pets), but by goods id, and which pet a
  goods id is has only been seen for seven, by what came after buying them. Nothing is clicked, injected or sent.
- **The game's shop is cards** titled "Pet: Klaw", cut with "..." past some ten letters.
- **Elsewhere a name alone is not a row:** `find_shop_rows` needs "soul" or "alma" by it, or three
  names lined up. The chat has the same names.
- **No picture leaves memory.** The log gets lines with "soul" or "pet:" only.

## Data

`src/game/data/pets.tsv` becomes `pet_table.inc` with `tools/gen_pet_table.py`. Its source
is AION2-pet-tracker (MIT). Aion 2 Helper's catalogue is GPL-3.0: do not copy from it.
