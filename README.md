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

You need a microSD card, a card reader, a USB-C cable that carries data, and a Windows 10 or 11
PC. Nothing on the console is unlocked or erased, and Android's developer options and USB
debugging are not needed.

### 0. Download

Make a new folder, for example `Pico Advance` on the Desktop, and save these four files in it:

| File | Where |
|---|---|
| `pico-advance-…-flash.zip` | [Pico Advance, latest release](https://github.com/ChunkLeChuck/pico-advance/releases/latest), under Assets |
| `pico-advance-…-sdcard.zip` | the same page |
| `PicoAdvanceLabels.exe` | the same page |
| `gammaos-pico-kpa-windows-tools.zip` | [GammaOS Pico, latest release](https://github.com/TheGammaSqueeze/GammaOSPico/releases/latest), under Assets. Take the **kpa** one. It holds SP Flash Tool, which writes the bootloader. |

Then right-click each zip, choose **Extract All...**, and click **Extract**. Keep everything in
this one folder.

### 1. The SD card

1. Put the card in the PC. In File Explorer, right-click the card's drive and choose
   **Format...**. Choose **exFAT** (or FAT32 for a card of 32 GB or less), tick **Quick Format**,
   and click **Start**. This erases the card.
2. Open the extracted `pico-advance-…-sdcard` folder until you see the folders `gammaos`, `cores`,
   `bios` and `roms`. Press Ctrl+A, copy, and paste everything to the card.

![A ready SD card](documentation/screenshots/pico-advance/sdcard.png)

### 2. Games and their labels

1. Open `PicoAdvanceLabels.exe`. If Windows says it protected your PC, click **More info**, then
   **Run anyway**.
2. Tick **Copy the games to the SD card** and choose the card.
3. Drag your games onto the window: `.gba`, `.zip`, `.7z` or `.rar` files, or a whole folder. Add
   a dump of your own GBA's BIOS (`gba_bios.bin`) the same way: it is not included, and without
   it most games run, but some do not.
4. When it is done, right-click the card's drive, choose **Eject**, and put the card in the
   console.

<img src="documentation/screenshots/pico-advance/labels.png" alt="The label program" width="560">

Each game gets its real cart label, found by the game's checksum, so file names do not matter.
The labels come from [slot](https://github.com/slot-cfw/slot)'s art server.

**Your own label:** put a PNG named like the game (`<game>.png`) in `roms/gba/boxart/` on the
card. The console makes it the game's label at the next power on and deletes the PNG, so keep a
copy. More on labels, fan translations and the command line: [cart labels](documentation/cart-labels.md).

### 3. Flash the bootloader (once)

1. Open the extracted `pico-advance-…-flash` folder until you see `flash.bat`, and double-click
   it. If Windows says it protected your PC, click **More info**, then **Run anyway**.
2. Press **1**.
3. Switch the console off: in Android, hold the power button, then tap **Power off**.
4. Within 2 minutes, connect the console to the PC with the USB cable.
5. Wait until the window says **Done**. Unplug the console and switch it on: the shelf starts.

If the window says it did not find SP Flash Tool, the windows-tools zip is not extracted in the
same folder. Extract it there and run `flash.bat` again.

**Back to stock:** run `flash.bat` again and press **2**, then switch the console off (in Pico
Advance, hold the power button) and connect it. Without the card, the console starts Android
anyway; the flash to stock is only to remove Pico Advance completely.

There is no Mac or Linux way to flash yet. On Windows 7 or 8, first run
`MediaTek USB driver/MTK Driver Setup.exe` from the windows-tools zip.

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

## AI disclosure

Pico Advance's code was written by an AI (Claude, by Anthropic) and reviewed by ChunkLeChuck. If
you do not want to use software written this way, do not use it.
