# Pico Advance

**Native GBA firmware for the KONKR Pocket Advance. No Android.**

![Pico Advance on the KONKR Pocket Advance: the cart shelf, a game, the game menu](documentation/screenshots/pico-advance/hero.webp)

Pico Advance replaces the bootloader of the KONKR Pocket Advance and runs GBA games from the
microSD card with the armGBA emulator. Take the card out and the console boots its stock Android
as normal. It is built on [GammaOS Pico](https://github.com/TheGammaSqueeze/GammaOSPico).

## Who it's for

People who want a no-fuss, dedicated GBA machine: it starts quickly, goes straight to your games,
and has plenty of quality-of-life features made for GBA games only. If you want other systems,
Android apps or a lot of settings to tweak, the stock firmware or GammaOS Pico will suit you
better.

## Features

- Games shown as carts on a shelf, with their label art
- Screen options: GBA SP, GBA or None, with an optional LCD grid and ghosting
- One frame of run-ahead for low input lag
- Rewind and fast forward
- Auto resume: hold Power to save and switch off, and the game continues at the next power on
- 8-way or 4-way D-pad, set per game
- Bluetooth headphones
- Rumble for games that had a rumble cart, such as Drill Dozer, with four strength levels
- Sun setting for the Boktai games
- Automatic save backups
- Play time shown on the shelf
- RetroAchievements (softcore); unlocks made offline are sent once Wi-Fi is on again
- USB drive mode: copy games from a computer without taking the card out
- Cart labels made on the console for games copied over USB
- Auto power off and Battery care (charging stops at 90 %)
- Profiles: each player has their own saves, settings and achievements
- Updates install by themselves: update the card, eject it, and the console restarts into the new version
- Wi-Fi is off at every power on

| | |
|---|---|
| ![The shelf](documentation/screenshots/pico-advance/shelf.png) | ![A cart in the slot](documentation/screenshots/pico-advance/insert.png) |
| ![In game](documentation/screenshots/pico-advance/game.png) | ![The game menu](documentation/screenshots/pico-advance/menu.png) |

## Install

You need a microSD card, a card reader, a USB-C cable that carries data, and a Windows 10 or 11
PC for the first install on the console. Nothing on the console gets unlocked or erased, and
Android's developer options and USB debugging are not needed.

### 1. Download Pico Advance Setup

1. Download the setup for your computer from
   [the latest release](https://github.com/ChunkLeChuck/pico-advance/releases/latest), under Assets:

   | Computer | File |
   |---|---|
   | Windows 10 or 11 | `pico-advance-…-setup-windows.zip` |
   | Mac (Apple silicon) | `pico-advance-…-setup-macos.zip` |
   | Linux (x86-64) | `pico-advance-…-setup-linux.tar.gz` |

2. Extract it. On Windows, right-click the zip, choose **Extract All...** and click **Extract**.
   Don't run the program from inside the zip.
3. Open **PicoAdvanceSetup** in the extracted folder. The program isn't signed:
   - Windows: if Windows says it protected your PC, click **More info**, then **Run anyway**.
   - Mac: open it once, then go to System Settings > Privacy & Security and choose
     **Open Anyway**. If it asks for the setup folder, pick the extracted folder.
   - Linux: run `./PicoAdvanceSetup`. `.7z` and `.rar` games need `bsdtar`
     (`sudo apt install libarchive-tools` on Debian and Ubuntu).

### 2. Follow the page

| A new card | A card with Pico Advance |
|---|---|
| ![Pico Advance Setup with a new card: the card, the games, the install on the console](documentation/screenshots/pico-advance/setup-install.png) | ![Pico Advance Setup with a card that has Pico Advance: the card, the games, then eject](documentation/screenshots/pico-advance/setup-update.png) |

1. **The SD card.** Put the card in the computer; the setup finds it. Click **Set up the card**:
   Pico Advance's files go to the root of the card; nothing is erased or formatted. The card has
   to be exFAT or FAT32, which most cards are.
2. **Games.** On the same page, drag in `.gba`, `.zip`, `.7z` or `.rar` files, or a whole
   folder. Each game gets its label from [slot](https://github.com/slot-cfw/slot)'s art server,
   matched by checksum, so file names don't matter. You can add a dump of your own GBA BIOS
   (`gba_bios.bin`) the same way. It isn't included; most games run without it, but some don't.
3. **The console** (first time only; the page shows this part for a card new to Pico Advance).
   Put the card in the console and click **Install**. In the window that opens, switch the
   console off, connect it to the PC within 2 minutes and wait for **Done**. Unplug it and it
   starts on the shelf. If it starts Android instead, the card isn't in: switch it off, insert
   the card and switch it on.
   On macOS and Linux this step uses [mtkclient](https://github.com/bkerler/mtkclient) inside the
   setup window instead: click the button and, when the setup says "Connect the console now",
   connect the switched-off console. It is
   **experimental: it has not been tried on a console yet.** It reads the install back and says
   plainly if it did not work; a Windows PC can always do this step. Reports are welcome in the
   issues.

**Adding games later:** use [USB drive](#usb-drive) mode; the card can stay in the console.

**Updating:** download the new setup and open it. On the shelf, connect the console with a USB
data cable (the card stays in it) and click **Update the card**. Eject the drive: the console
restarts by itself and installs the new version from the card. A card in a card reader: put it
back in the console and switch it on. If Android starts, hold SELECT while
you switch it on. A console on Pico Advance 1.1.1 or older needs the console's install once more
for this: the setup shows it for such a card. Your games, saves, labels, settings and Wi-Fi
networks are kept.

**Going back to stock** (Windows): click **Put the original back** beside **Install** (on a
card that already has Pico Advance, click **Install on the console...** first). Without the card the
console boots Android anyway; this removes Pico Advance completely.

**Custom labels:** put a PNG with the same name as the game (`<game>.png`) in `roms/gba/boxart/`.
The console turns it into the game's label at the next power on and deletes the PNG, so keep a
copy. More on labels and fan translations: [cart labels](documentation/cart-labels.md).

### Manual install

The release also has two zips for installing without the setup program:

- `pico-advance-…-sdcard.zip`: copy everything in it to the root of the card.
- `pico-advance-…-flash.zip`: `flash.bat` writes the bootloader with SP Flash Tool (Windows).
  The steps are in its `README.txt`.

The labels then come from `make_labels.py` (see [cart labels](documentation/cart-labels.md)).

## Controls

| Button | On the shelf | In a game |
|---|---|---|
| D-pad, L1 / R1 | move along the shelf | play |
| Top button | start the game | save and go back to the shelf |
| Menu | Settings | game menu |
| L2 / R2 | jump to the previous / next letter | rewind (hold) / fast forward on or off |
| X / Y | | turbo A / turbo B (when Turbo is on) |
| K | | next screen option (GBA SP, GBA, None) |
| Power (hold) | switch off | save and switch off |

Hold SELECT + START at power on to boot Android instead.

**Game menu:** screen, grid, ghosting, D-pad (8-way or 4-way, per game), sun (Boktai only),
reset and exit. The menu sits at the left edge and the game is never
darkened, so you see each screen, grid or ghosting change as you make it. Brightness is set with
the console's own buttons.

**Settings** (Menu on the shelf):

| | |
|---|---|
| ![Settings](documentation/screenshots/pico-advance/settings.png) | ![Controls, beside the main list](documentation/screenshots/pico-advance/controls.png) |
| ![Power: Battery care](documentation/screenshots/pico-advance/power-battery-care.png) | ![Power: Auto power off](documentation/screenshots/pico-advance/power-auto-power-off.png) |
| ![Shelf: Hide clock and Hide profile](documentation/screenshots/pico-advance/shelf-page.png) | ![Bluetooth headphones](documentation/screenshots/pico-advance/headphones.png) |

Date & Time, Controls, Link, Power and Shelf open beside the main list; the other pages open in
its place.

- **Profile**: each player's own saves, settings, button maps, achievements and play time. Add,
  rename, switch or remove profiles here; switching restarts the console. Wi-Fi, Bluetooth, the
  games and their labels are shared.
- **Date & Time**: the clock for games with a clock in the cart (Pokemon Ruby, Sapphire and
  Emerald, Boktai).
- **Wi-Fi**: find, join and manage networks.
- **Headphones**: turn on Bluetooth and pair headphones. The speaker is off while they are
  connected, and they reconnect at every power on.
- **Achievements**: sign in to RetroAchievements (softcore). A game needs Wi-Fi once, at its first
  start.
- **Controls**: rumble strength, and rewind, fast forward and turbo on or off.
- **Auto resume**: each game continues where you left it (on by default).
- **Link**: two players over Bluetooth. Off by default, and not yet tested on two consoles.
- **Power**: Battery care (charging stops at 90 %) and Auto power off (screen off after 2 minutes
  without a button, console off after 10 minutes on battery; on a charger the screen just stays
  off).
- **Shelf**: hide the clock or the profile's name in the corner of the shelf (both shown by
  default).

## Save backups

When a game starts with a save that differs from the last backup, the old backup moves to
`saves/gba/backup/older` and the new save is copied to `saves/gba/backup`. To restore one, copy it
back into `saves/gba`.

## USB drive

Once Pico Advance is installed, the card can stay in the console. To add games:

1. Switch the console on and wait for the shelf.
2. Connect it to a computer with a USB cable that carries data. The console shows **USB drive**
   and the card shows up as a drive on the computer (Windows, macOS and Linux, no driver needed).
3. Copy games with Pico Advance Setup (choose that drive, so the games get their
   labels), or by hand into `roms/gba/`. Games copied by hand get their labels on the console
   after the drive closes, if the console has a saved Wi-Fi network (see
   [cart labels](documentation/cart-labels.md)).
4. Eject the drive on the computer (Windows: right-click it in File Explorer, **Eject**). The
   console goes back to the shelf with the new games.

Unplugging the cable or pressing B on the console also closes the drive, but eject first if files
are still copying. Games can't be started while the computer has the card.

The drive only opens from the shelf, once per plug-in, and only for a computer, never for a
charger or power bank. If the console was switched on with the cable already in, unplug it and
plug it back in. Charging while playing works as usual: in a game the drive stays closed, and it
opens when you go back to the shelf.

## Credits

- [GammaOS Pico](https://github.com/TheGammaSqueeze/GammaOSPico) by TheGammaSqueeze: the
  bootloader OS Pico Advance is built on.
- [armGBA](https://github.com/TheGammaSqueeze/armGBA-pico): the emulator.
- [slot](https://github.com/slot-cfw/slot): the shelf's design and art (by Markus), its cart
  sounds and the label scans.
- Pokefan531: the GBA SP and GBA colour tables.
- [libretro-database](https://github.com/libretro/libretro-database): the GBA game codes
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
you don't want to use software written this way, don't use it.
