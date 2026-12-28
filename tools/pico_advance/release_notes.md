Pico Advance replaces the bootloader of the KONKR Pocket Advance and runs GBA games from the microSD card. Take the card out and the console boots its stock Android as normal.

**New in this release**

- Favorites: press K on the shelf to put a star on the cart in front. Press K again to take it off.
- Delete games on the console: Settings > Shelf > Delete game. This deletes the game and its label from the card. Your save stays.
- Empty battery: the game pauses and the console asks for the charger. Without a charger, it saves your game after 30 seconds and switches off. The game continues at the next power on.
- Full or worn-out card: when you close a game, the shelf tells you if your latest progress could not be saved.
- Link: each game now goes on from where you left it. The Link messages have the look of the menu. Both consoles need version 1.3.0. Link has not been tested on two consoles yet, so please report how it went.

**Fixed**

- A save could get lost if the power went or the card was taken out while the console saved.
- With a full card, the console did not keep your place in the game when you closed it.
- A card with a read error could lose a save. The game now stays closed, and the shelf tells you that it could not be read.
- The console crashed when it started with no games on the card. It now says so, and you can copy games to the card over USB.
- A save that you copied to the card was not used if the console had kept your place in the game. The game now starts from that save.
- A new version of a game could start from the old version's place and crash. It now starts from your save.
- A game with a name such as "Game 4.1" could start from the place of "Game 4".
- With a GBA BIOS file on the card, some games froze in Link. A game could also freeze when it continued after you added or changed that file.
- A cancelled Link start could lose your place in the game.
- Some messages in Link showed "%*s".

For everything new in 1.2, see the [1.2.0 release notes](https://github.com/ChunkLeChuck/pico-advance/releases/tag/v1.2.0).

**How to update**

1. Download and open the new setup.
2. Follow the instructions on the screen.

The console then restarts and installs the new version by itself. Your games, saves, labels and settings stay. From version 1.1.1 or older, the setup shows one more step: the install on the console.

**Which file to download**

Download only ONE file: the setup for your computer.

- Windows 10 or 11: `pico-advance-…-setup-windows.zip`
- Linux: `pico-advance-…-setup-linux.tar.gz`
- Mac: `pico-advance-…-setup-macos.zip`

Extract it, open **PicoAdvanceSetup** and follow the steps on the screen. On macOS and Linux the console install is experimental and has not been tried on a console yet, so please report how it went. The full steps are in the [README](https://github.com/ChunkLeChuck/pico-advance#install).

You do not need the other files. The flash and sdcard zips are for installing by hand without the setup, and `SHA256SUMS` has their checksums. The mtkclient source is included for its GPLv3 licence.
