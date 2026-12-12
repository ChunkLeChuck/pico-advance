Pico Advance replaces the bootloader of the KONKR Pocket Advance and runs GBA games from the microSD card. Take the card out and the console boots its stock Android as normal.

**New in this release**

- **Cart labels made on the console.** Copy games over the USB drive, eject, and the console makes each new game's label itself
- **New Screen option: None.**
- **The game menu now folds when looking at the different screen options to give a better picture of what changes**
- **D-pad: 8-way or 4-way**, separately configurable per game.
- **Save backups.** At each game's start, a changed battery save is copied to `saves/gba/backup`, and the copy before it to `saves/gba/backup/older`.
- **Sun for the Boktai games**, from Dark to Full sun, in the game menu.
- **Play time is now displayed in the cart shelf**
- **flash.bat writes both bootloader slots.** A console that a KONKR system update left on slot B now starts Pico Advance after the flash, not Android.
- **Smaller.** armGBA is the only emulator (gpSP is gone), cleaned up a lot of unused code.
- Fix: starting linked play from a game no longer crashes when the card cannot be read.

To update from 1.0.0, open the new setup and run only step 3 (Console). Your games, saves and labels won't be harmed.

**Which file to download**

Download only ONE file: the setup for your computer.

- Windows 10 or 11: `pico-advance-…-setup-windows.zip`
- Linux: `pico-advance-…-setup-linux.tar.gz`
- Mac: `pico-advance-…-setup-macos.zip`

Extract it and open **PicoAdvanceSetup**. It prepares the microSD card, adds your games with their cart labels, and installs Pico Advance on the console. The console install needs Windows, once. The full steps are in the [README](https://github.com/ChunkLeChuck/pico-advance#install).

You do not need the other files. `pico-advance-…-flash.zip` and `pico-advance-…-sdcard.zip` are only for a manual install without the setup app: `flash.bat` with SP Flash Tool v5 writes the bootloader (Windows), and the sdcard files go to the top of the card. `SHA256SUMS` lists the checksums of those two zips.
