# Pico Advance

![Pico Advance on the KONKR Pocket Advance: the cart shelf, a game, the game menu](documentation/screenshots/pico-advance/hero.webp)

Pico Advance turns the KONKR Pocket Advance into a dedicated Game Boy Advance. Switch it on and
your games are there as carts on a shelf. Pick one, push it into the slot, play. No Android, no
launcher, nothing to set up.

It replaces only the console's bootloader and plays the games from the microSD card. Take the
card out and the console starts its stock Android, untouched. Pico Advance is built on
[GammaOS Pico](https://github.com/TheGammaSqueeze/GammaOSPico).

## What you get

- **A shelf of real carts.** Every game shows its real label, on a cart in the colour of the real
  one. Press the top button and the cart drops into the slot with a click.
- **On in seconds.** Hold Power to save and switch off; the next power on takes you straight back.
- **The screen of a GBA SP or of the original GBA**, with an optional LCD grid and the LCD's
  ghosting (some games use it for see-through effects).
- **Low input lag.** One frame of run-ahead, always on.
- **Rewind, fast forward and save states.**
- **Bluetooth headphones.** Pair them once in Settings; after that they connect by themselves at
  power on.
- **Rumble** for the games that had a rumble cart (Drill Dozer, for example), in four strengths.
- **RetroAchievements**, which also work offline: unlocks are sent the next time Wi-Fi is on (a
  game needs Wi-Fi once, at its first start).
- **Wi-Fi only when you want it.** It is off at every power on.

| | |
|---|---|
| ![The shelf](documentation/screenshots/pico-advance/shelf.png) | ![A cart in the slot](documentation/screenshots/pico-advance/insert.png) |
| ![In game](documentation/screenshots/pico-advance/game.png) | ![The game menu](documentation/screenshots/pico-advance/menu.png) |

## Install

You need a microSD card, a Windows PC, and the two packages from the
[latest release](https://github.com/ChunkLeChuck/pure-advance/releases/latest).

### 1. The SD card

1. Format the card as exFAT or FAT32.
2. Copy everything inside the SD card package's `pico-advance-<version>-sdcard` folder to the
   root of the card.
3. Put a dump of your own GBA's BIOS on the card as `bios/gba_bios.bin` (16 KB). It is
   Nintendo's and is not included. Without it most games still run, but some do not.
4. Add your games with the label program (next step).

![A ready SD card](documentation/screenshots/pico-advance/sdcard.png)

### 2. Games and their labels

**PicoAdvanceLabels** (Windows, macOS, Linux, on the release page) puts your games on the card
and gives each one its cart label:

1. Put the SD card in the computer and open the program.
2. Tick **Copy the games to the SD card** and choose the card.
3. Drop your games on the window: `.gba`, `.zip`, `.7z` or `.rar` files, or a whole folder.

<img src="documentation/screenshots/pico-advance/labels.png" alt="The label program" width="560">

The labels come from [slot](https://github.com/slot-cfw/slot)'s art server, found by each game's
checksum, so file names do not matter. Games can also go on the card by hand, into `roms/gba/`;
drop the card on the program afterwards to give them labels.

**Your own label:** put a PNG named like the game (`<game>.png`) in `roms/gba/boxart/`. The
console makes it the game's label at the next power on and deletes the PNG, so keep a copy.

More on labels, fan translations and the command line: [cart labels](documentation/cart-labels.md).

### 3. Flash the bootloader

You need SP Flash Tool v5 (v5.1924 is tested; v6 does not take the scatter file) and MediaTek's
USB driver. Both are in the `windows-tools` package on the
[GammaOS Pico releases page](https://github.com/TheGammaSqueeze/GammaOSPico/releases).

1. Install the MediaTek USB driver.
2. Unzip the flash package. Open `flash_tool.exe`, and on the Download tab browse to
   `MT6785_Android_scatter.txt` in the package's `pico-advance` folder.
3. Set the mode to **Download Only** and check that only `lk_a` is ticked. Never use
   "Format All + Download" or "Firmware Upgrade": they rewrite the whole flash.
4. Switch the console off, click **Download**, then connect the console by USB.
5. Wait for the green tick, unplug, put the card in and switch the console on.

This works on a stock console: nothing is unlocked or wiped. To go back to stock, do the same
with the scatter file in the flash package's `stock` folder.

## Playing

| Button | On the shelf | In a game |
|---|---|---|
| D-pad, L1 / R1 | roll the shelf | play |
| Top button | put the cart in, start the game | eject: save and back to the shelf |
| Menu | Settings | the game menu |
| L2 / R2 | jump a letter back / forward | rewind (hold) / fast forward on or off |
| X / Y | | turbo A / turbo B (when Turbo is on) |
| K | | GBA SP or GBA screen |
| Power (hold) | switch off | save and switch off |

Hold SELECT + START at power on to start Android instead.

**The game menu** has the screen, grid, ghosting and brightness, save and load state, reset and
exit.

**Settings** (Menu on the shelf):

| | |
|---|---|
| ![Settings](documentation/screenshots/pico-advance/settings.png) | ![Headphones](documentation/screenshots/pico-advance/headphones.png) |

- **Date & Time**: the clock that games with a clock in the cart use (Pokemon Ruby, Sapphire and
  Emerald, Boktai).
- **Wi-Fi**: networks nearby, join one, saved networks.
- **Headphones**: switch Bluetooth on, find and pair your headphones. While they are connected
  the speaker is off.
- **Achievements**: sign in to RetroAchievements (softcore).
- **Controls**: rumble strength, rewind, fast forward and turbo on or off.
- **Auto resume**: a game starts again where you left it.
- **Link**: play with a second console over Bluetooth. Off by default, and not yet tested on two
  consoles.

## Credit

- [GammaOS Pico](https://github.com/TheGammaSqueeze/GammaOSPico) by TheGammaSqueeze: the
  bootloader OS Pico Advance is built on.
- [armGBA](https://github.com/TheGammaSqueeze/armGBA-pico) and gpSP: the emulators.
- [slot](https://github.com/slot-cfw/slot): the shelf's design and art (by Markus), its cart
  sounds and the label scans.
- Pokefan531: the GBA SP and GBA colour tables.
- [libretro-database](https://github.com/libretro/libretro-database): the GBA carts' game codes
  (CC-BY-SA 4.0), read by the label program.
- [svoboda18/lk](https://github.com/svoboda18/lk): the MediaTek LK.

## Licence

The Little Kernel code and the GammaOS Pico and Pico Advance additions are MIT
([LICENSE](LICENSE)). The MediaTek files, the stock firmware files and the emulator cores keep
their own terms: see [LICENSES.md](LICENSES.md). The shelf's art and its two cart sounds are
slot's, GPL-3.0; they ship as separate files on the card, with their licence in
`licences/slot/`.

To build it yourself: [building](documentation/building.md).
