Pico Advance replaces the bootloader of the KONKR Pocket Advance and runs GBA games from the microSD card. Take the card out and the console boots its stock Android as normal.

**New in this release**

- Updates install by themselves: update the card with the setup (the card can stay in the console, over USB), eject it, and the console restarts and installs the new version.
- Profiles: each player has their own saves, settings, button maps, achievements and play time. Add, rename and switch them in Settings > Profile.
- A smaller, cleaner game menu and Settings. Settings pages slide out beside the main list.
- Settings > Shelf: hide the clock or the profile name in the corner of the shelf.
- Auto sleep is now called Auto power off.
- Save states are gone from the game menu. Games keep their own saves, and Auto resume still continues each game where you left it.
- The setup is one page: it finds the SD card by itself, adds your games, and shows only the steps your card needs. It follows the computer's dark mode.
- The console install now also runs on macOS and Linux (experimental).
- A fix for USB drive mode not opening after a quick replug.

For everything new in 1.1, see the [1.1.0 release notes](https://github.com/ChunkLeChuck/pico-advance/releases/tag/v1.1.0).

To update from 1.1.1 or older: open the new setup, update the card, then install on the console once more (the setup shows this for such a card). After that, updating the card is all an update needs. Your games, saves and labels won't be harmed.

**Which file to download**

Download only ONE file: the setup for your computer.

- Windows 10 or 11: `pico-advance-…-setup-windows.zip`
- Linux: `pico-advance-…-setup-linux.tar.gz`
- Mac: `pico-advance-…-setup-macos.zip`

Extract it and open **PicoAdvanceSetup**. It prepares the microSD card, adds your games with their cart labels, and installs Pico Advance on the console. The console install is needed once. On macOS and Linux it is experimental: it has not been tried on a console yet, so please report how it went. The full steps are in the [README](https://github.com/ChunkLeChuck/pico-advance#install).

You do not need the other files. `pico-advance-…-flash.zip` and `pico-advance-…-sdcard.zip` are only for a manual install without the setup app: `flash.bat` with SP Flash Tool v5 writes the bootloader (Windows), and the sdcard files go to the top of the card. `SHA256SUMS` lists the checksums of those two zips. `mtkclient-…-source.tar.gz` is the source of mtkclient (GPLv3), which the macOS and Linux setups use for the console install.
