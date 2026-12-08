# Cart labels

Each cart on the shelf shows the label in `roms/gba/boxart/<game>.ART`, where `<game>` is the
game's file name without its extension. A game without one shows its name.

## The label program

**PicoAdvanceLabels** finds each game's label scan by the game's CRC32 on
[slot](https://github.com/slot-cfw/slot)'s art server, so file names do not matter. Each label
also gets the colour of the game's real cart (from the game code in the ROM): the clear Pokemon
Ruby, Sapphire and Emerald, the red FireRed, and so on.

- With **Copy the games to the SD card** ticked, the games go to the card's `roms/gba/` and their
  labels to `roms/gba/boxart/`. A `.rar` is unpacked on the way (the console reads `.gba`, `.zip`
  and `.7z`). A GBA BIOS among the dropped files goes to `bios/gba_bios.bin`, if the card has none.
- Without it, drop the SD card itself (or a games folder): its games get their labels where they are.
- A game is never replaced: when the card has a different game of the same name, the card's stays.
- Labels already there are kept (they still get their cart's colour). **Make labels again**
  makes them again.

| System | File | First start |
|---|---|---|
| Windows | `PicoAdvanceLabels.exe` | Not signed: if SmartScreen stops it, choose **More info**, then **Run anyway**. On Windows 10 a `.rar` made by a recent WinRAR (RAR5) may not open: unpack it first. |
| macOS (Apple silicon) | `PicoAdvanceLabels-macOS.zip` | Unzip it. Not signed: open it once, then in System Settings > Privacy & Security choose **Open Anyway**. |
| Linux (x86-64) | `PicoAdvanceLabels-Linux.tar.gz` | Unpack it and run `./PicoAdvanceLabels`. `.7z` and `.rar` need `bsdtar` (Debian and Ubuntu: `sudo apt install libarchive-tools`). |

## Fan translations and other patched games

A patched game has a CRC of its own. slot lists some of them. The others get the label of the
original cart, found by the game code in the ROM (a translation keeps its cart's code) in
[libretro-database](https://github.com/libretro/libretro-database)'s list of GBA carts. A patch
that changed the code needs the original cart's CRC, with `--base` (see below).

## From the command line

The program runs from the source too, with Python 3 and Pillow (`tkinterdnd2` for dropping on the
window):

```sh
python3 tools/pure_advance/labels_app.py
```

Or without a window:

```sh
python3 tools/pure_advance/make_labels.py <card or games folder> <a cache folder>
python3 tools/pure_advance/make_labels.py <games folder or game> <a cache folder> --copy-to <card>
python3 tools/pure_advance/make_labels.py <card>/roms/gba <cache> --base "Mother 3 (English).gba=42AC9CB9"
```

`--force` makes labels that are already there again.

## Your own pictures

Put a PNG named like the game (`<game>.png`) in `roms/gba/boxart/`. At the next power on the
console turns it into the game's `.ART`, fitted to the cart's label, and deletes the PNG, so keep
a copy elsewhere.
