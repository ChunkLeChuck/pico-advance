# Pico Advance

**Native GBA firmware for the KONKR Pocket Advance. No Android.**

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
- **The screen of a GBA SP, the original GBA, a Game Boy Micro or a DS Lite**, or the game's own
  colours (None), with an optional LCD grid and the LCD's ghosting (some games use it for
  see-through effects).
- **Low input lag.** One frame of run-ahead, always on.
- **Rewind, fast forward and save states.**
- **Bluetooth headphones.** Pair them once in Settings; after that they connect by themselves at
  power on.
- **Rumble** for the games that had a rumble cart (Drill Dozer, for example), in four strengths.
- **Sunlight for Boktai.** The three Boktai games get a Sun row in the game menu, from Dark to
  Full sun, in place of the cart's light sensor.
- **Save backups.** When a game starts with a save that differs from the last one kept, the card
  keeps a copy in `saves/gba/backup` (the one before in `saves/gba/backup/older`). To go back to
  one, copy it into `saves/gba`.
- **Play time.** The shelf shows how long the cart in front has been played.
- **RetroAchievements**, which also work offline: unlocks are sent the next time Wi-Fi is on (a
  game needs Wi-Fi once, at its first start).
- **Wi-Fi only when you want it.** It is off at every power on.
- **Auto sleep and Battery care.** Put the console down and the screen goes off after 2 minutes;
  any button wakes it, with the game paused. After 10 minutes on battery the game is saved and
  the console switches off. Battery care stops charging at 90 %, for a battery that lasts
  longer.
- **The card stays in.** Connect the console to a computer while it is on the shelf, and the
  computer sees the SD card as a USB drive. Copy games, eject, and they are on the shelf. A
  charger never does this.

| | |
|---|---|
| ![The shelf](documentation/screenshots/pico-advance/shelf.png) | ![A cart in the slot](documentation/screenshots/pico-advance/insert.png) |
| ![In game](documentation/screenshots/pico-advance/game.png) | ![The game menu](documentation/screenshots/pico-advance/menu.png) |

## Install

You need a microSD card, a card reader, a USB-C cable that carries data, and a Windows 10 or 11
PC for the one-time install on the console. Nothing on the console is unlocked or erased, and
Android's developer options and USB debugging are not needed.

### 1. Download and open Pico Advance Setup

1. From [the latest release](https://github.com/ChunkLeChuck/pico-advance/releases/latest), under
   Assets, download the setup of your computer:

   | Computer | File |
   |---|---|
   | Windows 10 or 11 | `pico-advance-…-setup-windows.zip` |
   | Mac (Apple silicon) | `pico-advance-…-setup-macos.zip` |
   | Linux (x86-64) | `pico-advance-…-setup-linux.tar.gz` |

2. Extract it. On Windows: right-click the zip, choose **Extract All...**, and click **Extract**.
   Do not open the program from inside the zip: it needs the folders beside it.
3. Open **PicoAdvanceSetup** in the extracted folder. The program is not signed:
   - Windows: if Windows says it protected your PC, click **More info**, then **Run anyway**.
   - Mac: open it once, then in System Settings > Privacy & Security choose **Open Anyway**. If
     it asks for the setup folder, choose the extracted folder.
   - Linux: run `./PicoAdvanceSetup`. `.7z` and `.rar` games need `bsdtar` (Debian and Ubuntu:
     `sudo apt install libarchive-tools`).

### 2. Do the three steps

The program has a page for each step. Each page says what the step does, what happens to your
data, and what comes next.

| | | |
|---|---|---|
| ![Step 1: the SD card](documentation/screenshots/pico-advance/setup-1-card.png) | ![Step 2: games](documentation/screenshots/pico-advance/setup-2-games.png) | ![Step 3: the console](documentation/screenshots/pico-advance/setup-3-console.png) |

1. **SD card.** Choose the card. Pico Advance's files go to the top of the card. Nothing is
   erased or formatted: other files on the card stay. A new card must be formatted exFAT or
   FAT32; most cards come that way.
2. **Games.** Drag your games onto the window: `.gba`, `.zip`, `.7z` or `.rar` files, or a whole
   folder. They are copied to the card, each with its real cart label, found by the game's
   checksum, so file names do not matter. The labels come from
   [slot](https://github.com/slot-cfw/slot)'s art server. Add a dump of your own GBA's BIOS
   (`gba_bios.bin`) the same way, or in a dropped folder: it goes to the right place on the card
   by itself. It is not included, and without it most games run, but some do not.
3. **Console** (Windows, once). Eject the card and put it in the console. Click **Install Pico
   Advance on the console**. A window opens: switch the console off, connect it to the PC within
   2 minutes, and wait until it says **Done**. Unplug the console: it starts by itself, on the
   shelf. Without the card in, that start is Android: switch the console off, put the card in,
   and switch it on.

**More games later:** the card can stay in the console. See [USB drive](#usb-drive).

**Updates:** download the new setup, do step 1 on the same card (it replaces only Pico Advance's
own files; your games, saves, states, labels, settings and Wi-Fi networks stay), then step 3.

**Back to stock:** on the Console page, click **Put the original back**. Without the card, the
console starts Android anyway; this is only to remove Pico Advance completely.

**Your own label:** put a PNG named like the game (`<game>.png`) in `roms/gba/boxart/` on the
card. The console makes it the game's label at the next power on and deletes the PNG, so keep a
copy. More on labels, fan translations and the command line: [cart labels](documentation/cart-labels.md).

### By hand

The release also has the same files as two zips, for an install without the program:

- `pico-advance-…-sdcard.zip`: copy everything in it to the top of the card.
- `pico-advance-…-flash.zip`: `flash.bat` with SP Flash Tool writes the bootloader (Windows).
  Its `README.txt` has the steps.

The cart labels then come from `make_labels.py` (see [cart labels](documentation/cart-labels.md)).

## Playing

| Button | On the shelf | In a game |
|---|---|---|
| D-pad, L1 / R1 | roll the shelf | play |
| Top button | put the cart in, start the game | eject: save and back to the shelf |
| Menu | Settings | the game menu |
| L2 / R2 | jump a letter back / forward | rewind (hold) / fast forward on or off |
| X / Y | | turbo A / turbo B (when Turbo is on) |
| K | | the next screen (GBA SP, GBA, Micro, DS Lite, None) |
| Power (hold) | switch off | save and switch off |

Hold SELECT + START at power on to start Android instead.

**The game menu** has the screen, grid and ghosting (on these the menu folds down to one row at the
bottom, so the whole game shows as it changes), the D-pad (8-way or 4-way, kept for each game),
the sun (Boktai only), save and load state, reset and exit. The console's own brightness buttons set the brightness.

**Settings** (Menu on the shelf):

| | |
|---|---|
| ![Settings](documentation/screenshots/pico-advance/settings.png) | ![Headphones](documentation/screenshots/pico-advance/headphones.png) |
| ![Power: Battery care](documentation/screenshots/pico-advance/power-battery-care.png) | ![Power: Auto sleep](documentation/screenshots/pico-advance/power-auto-sleep.png) |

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
- **Power**: Battery care (charging stops at 90 %) and Auto sleep (the screen off after 2
  minutes without a button, the console off after 10 on battery; on a charger it only stays
  dark).

## USB drive

After the first install, the card never has to come out of the console again. To add games:

1. Switch the console on and wait for the shelf.
2. Connect it to a computer with a USB cable that carries data. The console shows **USB drive**,
   and the computer shows the SD card as a new drive (Windows, macOS and Linux, no driver).
3. Copy your games: with Pico Advance Setup's Games page (choose that drive, and the games get
   their labels), or by hand into `roms/gba/`. A game copied by hand gets its label on the
   console after the drive ends, when the console has a saved Wi-Fi network (see
   [cart labels](documentation/cart-labels.md)).
4. Eject the drive on the computer (Windows: right-click it in File Explorer, **Eject**). The
   console goes back to the shelf, with the new games.

Pulling the cable out also ends it, but eject first if files are still being copied. While the
computer has the card, the console does not use it: games cannot be started until the drive
ends. B on the console ends it too, after a question.

The drive opens once per plug-in, only from the shelf, and only for a computer: a charger or a
power bank never opens it. If the console starts with the cable already in, the drive stays shut;
unplug and plug in again. Playing on the cable charges as before: in a game the drive does not
open, and opens when you go back to the shelf.

## Credit

- [GammaOS Pico](https://github.com/TheGammaSqueeze/GammaOSPico) by TheGammaSqueeze: the
  bootloader OS Pico Advance is built on.
- [armGBA](https://github.com/TheGammaSqueeze/armGBA-pico) and gpSP: the emulators.
- [slot](https://github.com/slot-cfw/slot): the shelf's design and art (by Markus), its cart
  sounds and the label scans.
- Pokefan531: the GBA SP, GBA, Game Boy Micro and DS Lite colour tables.
- [libretro-database](https://github.com/libretro/libretro-database): the GBA carts' game codes
  (CC-BY-SA 4.0), read by Pico Advance Setup.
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
