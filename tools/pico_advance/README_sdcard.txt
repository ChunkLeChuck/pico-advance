Pico Advance: the microSD card, release @VERSION@ (commit @COMMIT@)

Copy everything in this folder to the root of a microSD card formatted FAT32 or exFAT, put the
card in the console and switch it on. The console needs the Pico Advance bootloader first (the
flash package).

  gammaos/          the menu and its settings (boot.cfg: boot=sd starts Pico Advance)
  cores/            armGBA, the Game Boy Advance emulator, and ra-pico, RetroAchievements
  bios/connsys/     the Wi-Fi chip's firmware, as the console's Android has it
  bios/certs/       the certificates Wi-Fi's secure connections are checked against
  bios/             put your own Game Boy Advance BIOS here as gba_bios.bin (16384 bytes). Games
                    then start with the real boot logo and run on Nintendo's own BIOS routines.
                    Without it a built-in replacement runs most games, but not all of them the
                    same way. The BIOS is Nintendo's and is not included
  roms/gba/         your games: .gba files, or .zip and .7z archives
  roms/gba/boxart/  the cart labels: <game>.ART, named like the game file without its extension.
                    A PNG named <game>.png put here becomes the game's label at the next power on,
                    and the PNG is then deleted (keep a copy elsewhere)
  licences/         the licences of the emulators, RetroAchievements, the fonts and the shelf's
                    art and sounds

The console makes saves/gba/ (saves), states/armgba/ (where auto resume carries on) and gammaos/ra/ and
gammaos/net/ (the RetroAchievements account and the unlocks to send, the saved Wi-Fi networks)
itself.

The card can stay in the console: connect the console to a computer while it shows the shelf, and
the computer sees this card as a USB drive. Eject it there when done.

Games and labels from a computer: Pico Advance Setup (on the release page, for Windows, macOS and
Linux) finds each game's label scan by the game's checksum, so file names do not matter. On its
SD card page, choose this card and drop your games on it (.gba, .zip, .7z, .rar, or folders of
them): they go to roms/gba/ with their labels in roms/gba/boxart/, a .rar unpacked, and a GBA BIOS
among them to bios/gba_bios.bin. Or drop this card itself: its games get their labels. The same
program also updates this card to a new release, and keeps your files. A card with a newer release
updates the console too: gammaos/lk.img is Pico Advance itself, and the console installs it at its
next start (from 1.2.0 on). See the README on the project page.

Source: https://github.com/ChunkLeChuck/pico-advance
