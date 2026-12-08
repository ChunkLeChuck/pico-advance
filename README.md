# Pico Advance

![Pico Advance on the KONKR Pocket Advance: the cart shelf, a game, the game menu](documentation/screenshots/pico-advance/hero.webp)

Pico Advance turns the KONKR Pocket Advance into a dedicated Game Boy Advance. It replaces only
the console's bootloader (LK) and plays GBA games straight from the microSD card, with nothing
else in the way: no Android, no launcher, no settings to tune. Without the card, the console
starts its stock Android as before.

Pico Advance is based on [GammaOS Pico](https://github.com/TheGammaSqueeze/GammaOSPico), cut
down to the Game Boy Advance and given a home screen of its own.

![The cart shelf](documentation/screenshots/pico-advance/shelf.png)

## Features

- **The cart shelf.** Your games stand as carts with their real labels on a table, each cart in the
  colour of its real one (the clear Pokemon Ruby, Sapphire and Emerald, the red FireRed). Roll through
  them, press the blue top button and the cart drops into the slot with a click; the game
  starts. Leave the game and the cart comes back out of the slot.
- **Fast on.** Power on and the shelf is there in a few seconds. Hold Power to save where you
  are and switch off; the next power on goes straight back into the game.
- **GBA SP or GBA screen.** The colours of the GBA SP's front-lit screen or of the original
  GBA's darker one (from Pokefan531's colour tables), in 24-bit colour. The K button switches
  between them, and each game keeps its own choice.
- **The LCD grid and ghosting.** A fine pixel grid like the real screen's, and the slow LCD's
  ghosting, which some games use for see-through and flicker effects. Both can be switched off.
- **Run-ahead.** One frame of run-ahead removes a frame of the games' own input lag. It is on
  from the start and needs no setting.
- **An automatic CPU clock.** The clock rises only when a game needs it and comes back down
  when it does not, so heavy games hold full speed.
- **Rewind and fast forward.** Hold L2 to rewind; R2 turns fast forward on and off.
- **Save states.** Save and load your place from the in-game menu.
- **The real clock.** Games with a clock in the cart (Pokemon Ruby, Sapphire and Emerald,
  Boktai) run on the console's own clock, set in Settings.
- **The battery.** The shelf shows the battery level beside the clock. The power light turns
  red at 10 % or less, and shows green for 10 seconds at power on when the battery is at 90 % or
  more.
- **RetroAchievements, also offline.** Sign in once with a retroachievements.org account.
  Achievements unlock with or without a network: unlocks are kept on the card and sent when Wi-Fi
  is on. A game needs Wi-Fi at its first start, to get its achievement list; after that it
  works offline too. Softcore only.
- **Wi-Fi only when you want it.** Wi-Fi is off at every power on and goes on only from
  Settings. Nothing uses the network while a game plays.
- **Zipped games.** Games can stay in .zip or .7z archives.
- **Android stays.** Only the bootloader changes. Take out the card and the console starts
  Android, untouched.

## Screenshots

Captured on a KONKR Pocket Advance from its display buffers.

| | |
|---|---|
| ![The shelf](documentation/screenshots/pico-advance/shelf.png) | ![A cart in the slot](documentation/screenshots/pico-advance/insert.png) |
| The shelf | The cart in the slot, the game starting |
| ![In game](documentation/screenshots/pico-advance/game.png) | ![The in-game menu](documentation/screenshots/pico-advance/menu.png) |
| In game: the GBA SP screen with the LCD grid | The in-game menu (Menu button) |
| ![Settings](documentation/screenshots/pico-advance/settings.png) | |
| Settings over the shelf (Menu button) | |

## Buttons

On the shelf:

| Button | Does |
|---|---|
| L1 / R1, or D-pad left / right | roll the shelf one cart (hold to roll faster) |
| L2 / R2 | jump to the previous / next letter |
| Blue top button | put the cart in the slot and start the game |
| Menu | Settings (Menu again to close) |

In a game:

| Button | Does |
|---|---|
| Menu | the in-game menu |
| Blue top button | eject the cart: save and go back to the shelf |
| K | switch between the GBA SP and the GBA screen |
| LC / RC | brightness down / up |
| L2 (hold) | rewind |
| R2 | fast forward on / off |
| Volume wheel | volume |
| Power (hold) | save and switch off |

At power on:

| Hold | Starts |
|---|---|
| nothing | Pico Advance (or Android when there is no Pico Advance card) |
| SELECT + START | Android |
| SELECT + START + R | the bootloader (fastboot) |

## The menus

**In-game menu** (Menu button in a game):

| Row | Does |
|---|---|
| Resume | back to the game |
| Screen | GBA SP or GBA |
| Grid | the LCD grid on or off |
| Ghosting | the LCD ghosting on or off |
| Brightness | the backlight, in five steps |
| Save state / Load state | save or load your place (Left / Right pick the slot) |
| Reset game | start the game again |
| Exit game | save and go back to the shelf |

**Settings** (Menu button on the shelf):

| Row | Does |
|---|---|
| Date & Time | the console's clock, which games with a clock in the cart use |
| Wi-Fi | Wi-Fi on or off, the networks nearby, join one (a keyboard for the password), the saved networks |
| Achievements | RetroAchievements: sign in, your points, the unlocks still to send, sign out |
| About | the version |

On the Wi-Fi keyboard: A types the key, Y is Shift, X is Done, B deletes (B on an empty field
goes back). A saved network is joined by itself when Wi-Fi is on and it is in range.

## Install

Pico Advance writes one partition, `lk_a`. Android, its data and every other partition stay as
they are. Download the two packages from the
[latest release](https://github.com/ChunkLeChuck/pure-advance/releases/latest):
`pico-advance-<version>-flash.zip` and `pico-advance-<version>-sdcard.zip`.

### 1. The microSD card

1. Format a microSD card as FAT32 or exFAT.
2. Unzip the SD card package. Copy everything inside its `pico-advance-<version>-sdcard` folder
   to the root of the card.
3. Put your games in `roms/gba/` (see below), and the BIOS in `bios/` (see below). The label
   program (see [Cart labels](#cart-labels)) can do this, and adds the cart labels.

A ready card looks like this:

![The SD card's root](documentation/screenshots/pico-advance/sdcard.png)

```
SD card
├── bios/
│   ├── gba_bios.bin          your GBA's BIOS (you add it)
│   ├── README.txt            the SD card package
│   ├── certs/                the SD card package
│   └── connsys/              the SD card package: Wi-Fi and Bluetooth firmware
├── cores/                    the SD card package: the emulators
├── gammaos/                  the SD card package: the menus, the shelf's art, boot.cfg
├── licences/                 the SD card package
├── roms/
│   └── gba/
│       ├── <game>.gba        your games: .gba, .zip or .7z
│       └── boxart/
│           └── <game>.ART    the cart labels (the label program makes them)
├── saves/gba/                made by the console at the first save
└── states/armgba/            made by the console at the first save state
```

### 2. Flash the bootloader (Windows)

You need SP Flash Tool v5 (v5.1924 is tested; v6 does not take the scatter file) and
MediaTek's USB driver. The `windows-tools` package on the
[GammaOS Pico releases page](https://github.com/TheGammaSqueeze/GammaOSPico/releases) has both.

1. Install the MediaTek USB driver once.
2. Unzip the flash package. Open `flash_tool.exe`. On the Download tab, browse to
   `MT6785_Android_scatter.txt` in the package's `pico-advance` folder.
3. Set the mode to **Download Only**. Make sure only `lk_a` is ticked. Never use "Format All +
   Download" or "Firmware Upgrade": they rewrite the whole flash.
4. Switch the console off, click Download, then connect the console over USB.
5. Wait for the green tick, unplug, put the card in and switch the console on.

SP Flash Tool talks to the console's own preloader, so this works on a stock console with a
locked bootloader. Nothing is unlocked or wiped.

### Back to stock

Do the same steps with the scatter file in the flash package's `stock` folder. It writes the
stock LK back to `lk_a`, and the console then starts Android as it did from the factory.

## Games and BIOS

- **Games** go in `roms/gba/` on the card: `.gba` files, or `.zip` and `.7z` archives.
- **The BIOS** goes in `bios/gba_bios.bin`: a dump of your own Game Boy Advance's BIOS, exactly
  16384 bytes. Games then start with the real boot logo and run on Nintendo's own BIOS routines.
  Without it a built-in replacement runs most games, but not all of them the same way. The BIOS
  is Nintendo's and is not included.
- **Saves** are kept in `saves/gba/` and save states in `states/armgba/`. Both are made by the
  console.

## Cart labels

Each cart on the shelf shows the label from `roms/gba/boxart/<game>.ART`, where `<game>` is the
game's file name without its extension. A game without one shows its name. There are two ways to
get labels.

### Label scans, made on a PC

**PicoAdvanceLabels** (on the release page) finds each game's label scan by the game's CRC32 on
[slot](https://github.com/slot-cfw/slot)'s art server, so file names do not matter. It can also put
the games on the card.

1. Put the SD card in the computer and open the program.
2. To copy games to the card: tick **Copy the games to the SD card** and choose the card.
3. Drop the games on the window: `.gba` files, `.zip`, `.7z` or `.rar` archives, or whole folders
   of them. Or use **Choose games...** or **Choose a folder...**.

With the copy ticked, the games go to the card's `roms/gba/`, and their labels to
`roms/gba/boxart/`. A `.rar` is unpacked on the way, because the console reads `.gba`, `.zip` and
`.7z`. A Game Boy Advance BIOS among the dropped files goes to `bios/gba_bios.bin` (only the right
one, and only when the card has none). Archives without a GBA game are left out. A game is never
replaced: when the card already has a different game of the same name, the card's stays and the
program says so. Without the copy, drop the SD card itself (or a games folder): its games get
their labels, beside them.

| System | File | First start |
|---|---|---|
| Windows | `PicoAdvanceLabels.exe` | The program is not signed. If SmartScreen stops it, choose **More info**, then **Run anyway**. On Windows 10 a `.rar` made by a recent WinRAR (RAR5) may not open: unpack it first. |
| macOS (Apple silicon) | `PicoAdvanceLabels-macOS.zip` | Unzip it. The app is not signed: open it once, then in System Settings > Privacy & Security choose **Open Anyway**. |
| Linux (x86-64) | `PicoAdvanceLabels-Linux.tar.gz` | Unpack it and run `./PicoAdvanceLabels`. `.7z` and `.rar` need `bsdtar` (Debian and Ubuntu: `sudo apt install libarchive-tools`). |

Each system can also run the program from the source, with Python 3 and Pillow (`tkinterdnd2`
too, for dropping on the window):

```sh
python3 tools/pure_advance/labels_app.py
```

or without a window:

```sh
python3 tools/pure_advance/make_labels.py <card or games folder> <a cache folder>
python3 tools/pure_advance/make_labels.py <games folder or game> <a cache folder> --copy-to <card>
```

Each label also names the colour of the game's cart, from the game code in the ROM. A label
already there is kept but gets that colour too, so run the program again over a card with older
labels. Labels already there are kept; `--force` (the program's **Make labels again**) makes them again.

A patched game (a fan translation, for example) has a CRC of its own. slot lists some of them by
theirs. The others get the label of the original cart, found by the game code in the ROM (a
translation keeps its cart's code) in [libretro-database](https://github.com/libretro/libretro-database)'s
list of GBA carts, which the program reads when it needs it. A patch that changed the code needs
the CRC of the original cart with `--base`:

```sh
python3 tools/pure_advance/make_labels.py <card>/roms/gba <cache> --base "Mother 3 (English).gba=42AC9CB9"
```

### Your own pictures

Put a PNG named like the game (`<game>.png`) in `roms/gba/boxart/`. At the next power on the
console turns it into the game's `.ART`, fitted to the cart's label, and deletes the PNG, so keep
a copy elsewhere.

## Build from source

```sh
git clone --recursive https://github.com/ChunkLeChuck/pure-advance.git
cd pure-advance
./build_konkr_kpa.sh     # out/lk_a_kpa_signed.img and out/sdcard/ (the card)
```

It needs Linux, Python 3 with Pillow and numpy, `openssl`, and `arm-none-eabi-gcc` for the
emulator cores. The LK itself builds with the toolchain in `gcc/`. Every push to `main` is built
and tested on GitHub Actions (`.github/workflows/pico-advance.yml`).

## Licence

The Little Kernel code and the GammaOS Pico and Pico Advance additions are MIT
([LICENSE](LICENSE)). The MediaTek files, the stock firmware files and the emulator cores keep
their own terms; [LICENSES.md](LICENSES.md) says which part is under what. The shelf's art and
its two cart sounds are slot's, GPL-3.0; they ship as separate files on the card, with their
licence in `licences/slot/`.

## Credit

- [GammaOS Pico](https://github.com/TheGammaSqueeze/GammaOSPico) by TheGammaSqueeze: the
  bootloader OS Pico Advance is built on.
- [armGBA](https://github.com/TheGammaSqueeze/armGBA-pico) and gpSP: the emulators.
- [slot](https://github.com/slot-cfw/slot): the shelf's design and art (by Markus), its cart
  sounds and the label scans.
- Pokefan531: the GBA SP and GBA colour tables.
- [libretro-database](https://github.com/libretro/libretro-database): the GBA carts' game codes and
  CRCs (CC-BY-SA 4.0), read by the label program.
- [svoboda18/lk](https://github.com/svoboda18/lk): the MediaTek LK.
