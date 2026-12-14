Pico Advance replaces the bootloader of the KONKR Pocket Advance and runs GBA games from the microSD card. Take the card out and the console boots its stock Android as normal.

**New in this release**

- Grid and Ghosting are now on by default for new installs.

For everything new in 1.1, see the [1.1.0 release notes](https://github.com/ChunkLeChuck/pico-advance/releases/tag/v1.1.0).

To update, open the new setup, update the card, then install on the console once more (the setup shows this for a card from 1.1.1 or older). From this version on, updating the card is all an update needs: with the card in, the console installs the new version by itself. Your games, saves and labels won't be harmed.

**Which file to download**

Download only ONE file: the setup for your computer.

- Windows 10 or 11: `pico-advance-…-setup-windows.zip`
- Linux: `pico-advance-…-setup-linux.tar.gz`
- Mac: `pico-advance-…-setup-macos.zip`

Extract it and open **PicoAdvanceSetup**. It prepares the microSD card, adds your games with their cart labels, and installs Pico Advance on the console. The console install is needed once. On macOS and Linux it is experimental: it has not been tried on a console yet, so please report how it went. The full steps are in the [README](https://github.com/ChunkLeChuck/pico-advance#install).

You do not need the other files. `pico-advance-…-flash.zip` and `pico-advance-…-sdcard.zip` are only for a manual install without the setup app: `flash.bat` with SP Flash Tool v5 writes the bootloader (Windows), and the sdcard files go to the top of the card. `SHA256SUMS` lists the checksums of those two zips.
