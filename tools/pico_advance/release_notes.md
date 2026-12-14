Pico Advance replaces the bootloader of the KONKR Pocket Advance and runs GBA games from the microSD card. Take the card out and the console boots its stock Android as normal.

**New in this release**

- Updates install by themselves: update the card with the setup, and the console restarts and installs the new version.
- Profiles: each player has their own saves, settings, button maps, achievements and play time. Find them in Settings > Profile.
- A smaller, cleaner game menu and Settings.
- Settings > Shelf: hide the clock or the profile name on the shelf.
- Auto sleep is now called Auto power off.
- Save states are gone from the game menu. Auto resume still continues each game where you left it.
- A simpler setup on one page. It finds the SD card by itself and follows your computer's dark mode.
- The console install now also runs on macOS and Linux (experimental).
- USB drive mode opens more reliably after a quick replug.

For everything new in 1.1, see the [1.1.0 release notes](https://github.com/ChunkLeChuck/pico-advance/releases/tag/v1.1.0).

**How to update**

1. Download and open the new setup.
2. Follow the instructions on the screen.

After this update, the console restarts and updates itself each time you put a new version on the card with the setup. Your games, saves, labels and settings stay.

**Which file to download**

Download only ONE file: the setup for your computer.

- Windows 10 or 11: `pico-advance-…-setup-windows.zip`
- Linux: `pico-advance-…-setup-linux.tar.gz`
- Mac: `pico-advance-…-setup-macos.zip`

Extract it, open **PicoAdvanceSetup** and follow the steps on the screen. On macOS and Linux the console install is experimental and has not been tried on a console yet, so please report how it went. The full steps are in the [README](https://github.com/ChunkLeChuck/pico-advance#install).

You do not need the other files. The flash and sdcard zips are for installing by hand without the setup, and `SHA256SUMS` has their checksums. The mtkclient source is included for its GPLv3 licence.
