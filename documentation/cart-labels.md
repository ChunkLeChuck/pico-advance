# Cart labels

Each cart on the shelf shows the label in `roms/gba/boxart/<game>.ART`, where `<game>` is the
game's file name without its extension. A game without one shows its name.

## Pico Advance Setup's Add games

Add games, on the SD card page of **Pico Advance Setup** (see the README's Install), finds each game's label scan
by the game's CRC32 on [slot](https://github.com/slot-cfw/slot)'s art server, so file names do
not matter. Each label also gets the colour of the game's real cart (from the game code in the
ROM): the clear Pokemon Ruby, Sapphire and Emerald, the red FireRed, and so on.

- Dropped games go to the card's `roms/gba/` and their labels to `roms/gba/boxart/`. A `.rar` is
  unpacked on the way (the console reads `.gba`, `.zip` and `.7z`). A GBA BIOS among the dropped
  files goes to `bios/gba_bios.bin`, if the card has none.
- Drop the SD card itself: its games get their labels where they are.
- A game is never replaced: when the card has a different game of the same name, the card's stays.
- Labels already there are kept (they still get their cart's colour). **Make the labels again**
  makes them again.
- On Windows 10 a `.rar` made by a recent WinRAR (RAR5) may not open: unpack it first. On Linux,
  `.7z` and `.rar` need `bsdtar` (Debian and Ubuntu: `sudo apt install libarchive-tools`).

## On the console, after the USB drive

Games copied by hand over the USB drive get their labels on the console. When the drive ends
(Eject, B, or the cable out), the shelf looks for GBA games without a label and finds each one's
scan the same way as the setup's Add games: by CRC, by slot's list of patched games, then by the game
code. The shelf shows **Labels 12/100** beside the battery while it works, and each cart gets its
label as it is made. There is no setting.

- It needs a saved Wi-Fi network (Settings, Wi-Fi). Without one it does nothing.
- Wi-Fi that was off is turned on for it and off again at the end. Wi-Fi that was on stays on.
- Starting a game pauses it; it carries on back on the shelf. After a power off it carries on at
  the next power on. Auto sleep waits until it is done.
- A game with no scan is not looked for again for 30 days. The lists are kept on the card in
  `gammaos/labels/` and read again from the internet once a week.

## Fan translations and other patched games

A patched game has a CRC of its own. slot lists some of them. The others get the label of the
original cart, found by the game code in the ROM (a translation keeps its cart's code) in
[libretro-database](https://github.com/libretro/libretro-database)'s list of GBA carts. A patch
that changed the code needs the original cart's CRC, with `--base` (see below).

## From the command line

Pico Advance Setup runs from the source too, with Python 3 and Pillow (`tkinterdnd2` for
dropping on the window). It reads the card's files from an `sdcard` folder beside it (the sdcard
zip's files):

```sh
python3 tools/pico_advance/setup_app.py
```

Or the labels without a window:

```sh
python3 tools/pico_advance/make_labels.py <card or games folder> <a cache folder>
python3 tools/pico_advance/make_labels.py <games folder or game> <a cache folder> --copy-to <card>
python3 tools/pico_advance/make_labels.py <card>/roms/gba <cache> --base "Mother 3 (English).gba=42AC9CB9"
```

`--force` makes labels that are already there again.

## Your own pictures

Put a PNG named like the game (`<game>.png`) in `roms/gba/boxart/`. At the next power on the
console turns it into the game's `.ART`, fitted to the cart's label, and deletes the PNG, so keep
a copy elsewhere.
