Pico Advance: the microSD card, release @VERSION@ (pure-advance @COMMIT@)

Copy everything in this folder to the root of a microSD card formatted FAT32 or exFAT, put the
card in the console and switch it on. The console needs the Pico Advance bootloader first (the
flash package).

  gammaos/          the menu and its settings (boot.cfg: boot=sd starts Pico Advance)
  cores/            the Game Boy Advance emulators: armGBA, and gpSP when armGBA is missing
  bios/             put your own Game Boy Advance BIOS here as gba_bios.bin (16384 bytes). Games
                    then start with the real boot logo and run on Nintendo's own BIOS routines.
                    Without it a built-in replacement runs most games, but not all of them the
                    same way. The BIOS is Nintendo's and is not included
  roms/gba/         your games: .gba files, or .zip and .7z archives
  roms/gba/boxart/  the cart labels: <game>.ART, named like the game file without its extension.
                    A PNG named <game>.png put here becomes the game's label at the next power on,
                    and the PNG is then deleted (keep a copy elsewhere)
  licences/         the licences of the emulators, the fonts and the shelf's art and sounds

The console makes saves/gba/ (saves) and states/armgba/ (save states) itself.

Labels from scans: tools/pure_advance/make_labels.py in the source finds each game's label scan by
its CRC32 and writes the .ART files (see the README on the project page).

Source: https://github.com/ChunkLeChuck/pure-advance
