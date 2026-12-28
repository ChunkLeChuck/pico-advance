# Konkr Pocket Advance (KPA): the port notes

MT6785 handheld, board family `k85v1_64`, with an ST7123 panel scanned in portrait and mounted
landscape, a volume wheel, no analog sticks and I2S smart amps for the speaker. Stock firmware
package: `BW03_20260730` (Android 12, kernel 4.14.186, vendor `ARBOR/GT78-VN`).

## Build

    git submodule update --init --recursive   # once, or let the build fetch armGBA
    ./build_konkr_kpa.sh                       # add "clean" for a fresh LK build

Output in `out/`:

| Output | Where it goes | What it is |
|---|---|---|
| `lk_a_kpa_signed.img` | `lk_a` and `lk_b` | the LK (2 MB), signed with the Konkr cert partitions + stock `lk_main_dtb` |
| `sdcard/` | the microSD card | the card template: `gammaos/` (boot.cfg, the shelf's packs), `cores/`, `bios/`, `roms/gba/` |

The LK, in both bootloader slots `lk_a` and `lk_b`, is the only thing Pico Advance writes: the
console starts the slot marked active, and a KONKR system update can leave that on B (the stock
package itself writes `lk_a` alone). `logo`, `boot_a/b`, `vendor_boot`, `dtbo`, `misc`, `vendor`,
`system` stay stock, so Android boots as before whenever the LK does not start Pico Advance.

armGBA is the git submodule `cores/armGBA-pico`, with the emulator's upstream as its own submodule
plus the Pico patches and glue. This tree's own changes to the emulator are in
`cores/armGBA-pico.patch`, applied last. `tools/ayaneo/gba/make_sdcard.sh` fetches armGBA when
missing, rebuilds it whenever its commit or that patch changed or its tree has local changes
(`out/.built-commit`), and notes a checkout at a different commit than this tree pins.
`CORE_REPOS=<dir>` builds from another checkout while working on the core. The core builds need
`arm-none-eabi-gcc` and `g++`.
`cores/ra-pico` (RetroAchievements) is built from this tree each time, with `libretro.h` from the
`cores/armNES-pico` submodule.

## Flashing

`lk_a` and `lk_b`. A first flash on a locked stock unit goes through SP Flash Tool: the release's
flash package (`flash.bat`, a V2.1.0 text scatter made by `tools/release/lk_scatter.py` that ticks
the two LK slots only, Download Only, SP Flash Tool v5; v5.1924 rejects the BW03 V2.2.0 scatter
with S_DL_SCAT_VERSION_SUPPORTED 5079). Its `stock` folder recovers a bad LK the same way, the
stock `lk.img` to both slots.

Once the Pico Advance LK runs, fastboot works from the bootloader and alongside the running menu
(USB VID 0x0E8D PID 0x201C). The serial is unique per unit (`oem serialinfo` shows its source):

    fastboot -s <serial> flash lk_a out/lk_a_kpa_signed.img

Flashing over USB, learned on the device:
- Always address the device: `fastboot -s <serial> ...`. Other devices share the host.
- Flash from plain bootloader mode (`fastboot reboot-bootloader` from the running menu, then
  `fastboot oem mode` until it reports boot=99), then ONE `fastboot flash`, then ONE `fastboot
  reboot`. The menu side channel refuses flashing ("EMU(no flash)" in `oem mode`).
- `oem sd-put:/path` (after `fastboot stage <file>`) writes a file to the card from the
  bootloader, paths with spaces included when the argument is quoted.
- Do not fire commands back to back right after a reboot, and never pipe fastboot output into
  `head` or wrap it in `timeout`: an unread reply desyncs the LK link. From WSL,
  `/usr/bin/fastboot` is the Windows fastboot.exe; NEVER kill it, a hang needs a cable replug.
- `oem` commands are registered in both the plain bootloader and the menu channel, so their
  presence does not tell the two apart; `oem mode` does.

## microSD card

FAT16, FAT32 or exFAT, MBR or GPT, first partition. Case insensitive names. Copy `out/sdcard/` to
the root and add games (the release's `README.txt` on the card lists its folders for players).

```
/gammaos/boot.cfg        boot=sd (start Pico Advance) or boot=android (one key per line, # comments)
/gammaos/current-960x640.pack, current-igm-960x640.pack   the shelf and its in-game menu
/gammaos/names.pack      the glyphs of game names past the menu fonts' own
/gammaos/recent.txt      the games played most recently (written by the LK)
/gammaos/playtime.txt    each game's play time and when it was last played (written by the LK)
/gammaos/favorites.txt   the games with a star on the shelf (written by the LK)
/gammaos/settings.bin    the settings (written by the LK)
/gammaos/cart_header.bin the last game's header, so the intro starts at once (written by the LK)
/gammaos/blackbox.bin    fault and event records moved here from DRAM (oem blackbox)
/cores/armgba-pico.blob  /cores/ra-pico.blob
/bios/gba_bios.bin       the GBA BIOS, exactly 16384 bytes: put your own here (/gba_bios.bin is read
                         too); without it armGBA runs on its built-in replacement
/roms/gba/*.gba          (or .zip and .7z)
/roms/gba/boxart/<romstem>.ART   the cart labels
/saves/gba/              /states/armgba/        saves and the auto resume state (created by the LK)
/gba/armgba-pico.cfg     armGBA's options
```

ROMs can also be pushed over USB with `tools/ayaneo/push_roms.py gba <files> --serial <serial>`
(device in the bootloader; `--extract` unpacks zipped ROMs first).

### USB drive

On the shelf, a computer sees the card as USB mass storage (`emu/gba/pico_drive.c`):

- Trigger: a SET_ADDRESS (`g_usb_addr_n`, `mt_ssusb.c`) after the LED thread saw no cable, held
  1.5 s, and no fastboot command since the cable came in (`g_fb_cmd_n`). A charger never sends a
  SET_ADDRESS. One drive per plug-in; a cable in at power on never opens it.
- Switch: `udc_pico_role` patches the descriptors in place (PID 0x5041, interface 08/06/50, USB 2
  only), leaves the bus, fails the queued requests and comes back. A PID of its own keeps WinUSB
  (bound to 0x201C by Zadig) off it. The fastboot thread serves Bulk-Only Transport and SCSI
  (`pd_command`, host test `emu/gba/pico_drive_test.sh`).
- A CBW is read with 64 bytes: `mt_ssusb.c` completes a short OUT packet only for a 64-byte
  request (fastboot's command size). Get Max LUN is answered with 0.
- The card: `gba_sd_give_pc` shuts the console's own access (sd_fat.c), after the card writer and
  the settings writer are idle; `gba_sd_take_back` mounts it again under the FAT write hold.
- End: Eject (START STOP with LoEj), a SUSPEND (cable out, Safely Remove, the host asleep), 3 s
  offline, or B twice. Then the list is read again. A card without games, then or at power on, has
  no shelf: the console says "No games" and waits for the next computer.
- `oem diag` prints `drive: cmds <n> last op <op> len <n> where <1 wait, 2 command, 3 ended>
  readfails <n>`.

## Boot

On a normal power on the panel comes up on the stock timing and the SD gate decides:

- SELECT + START held: Android. SELECT + START + R held: fastboot.
- SELECT held: Pico Advance, rewriting `boot=sd` if the card was set to Android.
- Two watchdog resets in a row inside the Pico Advance path: Android (the never brick guard).
- No card, a card that does not mount, no valid `boot.cfg`, `boot=android` or no
  `gammaos/current-960x640.pack`: Android, with the stock logo and the stock panel timing.
- Otherwise Pico Advance starts. The intro is the card's GBA BIOS boot logo on armGBA, or armGBA's
  own Open BIOS splash when there is no valid BIOS. Without armGBA on the card there is no intro,
  and a game start says the emulator is missing from the card.
  The volume wheel works during the intro (no OSD); hold B to cut the intro short. The intro
  plays on black by default: each frame's white is turned to black and its dark ink to light
  (`intro_on_black` in `emu/gba/gba_driver.c`), and the menu then fades in from black.

## Panel timing

Every boot initialises the ST7123 exactly as the stock LK does: sync 4, back porch 40, front porch
280, PLL_CLOCK 177 (354 Mbps, integer PCW), start line 0x2C in register 0xD7. Android, recovery,
fastboot and the charging screen keep it. When the SD gate starts Pico Advance it retimes the
running panel (`st7123_gammaos_timing`, `ayaneo_dsi_retime`): start line 4 written to 0xD7 in
video mode, the PHY timing words for PLL 239, sync 2 / back porch 2 / front porch 769, 477.6 Mbps.
That is 1739 lines at 59.7275 Hz with 9.24 ms of scan and 7.5 ms of blanking. The PLL spread
spectrum depth is a fixed PCW step worked out from the boot rate, so the retime rewrites it for
the new clock with the spread spectrum off for 1 ms (written while it runs, the refresh lands
anywhere from 59.73 to 59.79 Hz). `oem dsitime` shows the live timing, `oem palate` measures the
refresh.

## Code map

- `project/k85v1_64_kpa.mk`: includes `k85v1_64.mk`, sets `KONKR_KPA` and `PICO_ADVANCE`, the
  ST7123 LCM, `MTK_LCM_PHYSICAL_ROTATION = 90`, and forces the SD flow.
- Panel: `dev/lcm/st7123p_hd640_boe_dsi_vdo/`. 640x960 portrait scan, mounted landscape.
  Two glass vendors, chosen by the GPIO12/13 ID pins after reset; both init tables are kept.
  Name `st7123p_hd640_boe_lcm_drv` must match the kernel.
- Rotation layer in `platform/mt6785/mt_disp_drv.c` (`AYANEO_ROT`): game frames are turned before
  the resizer and the game and the BIOS intro present through `ayaneo_rsz_present`. The menu,
  dialogs and transitions draw on a canvas the size of the logical screen (960x640,
  `ayaneo_canvas_back`) that `ayaneo_canvas_present` turns into the frame buffer in 16 row bands
  (3.8 ms). The in-game overlay, the volume OSD and the FF/RW badge are turned too. `oem rot:0|1`
  flips the turn direction live (0 = clockwise, the default).
- Input: `platform/mt6785/ayaneo_joypad_kpa.c` reads the buttons and the volume wheel's encoder
  (GPIO15/GPIO6). The encoder is decoded as a quadrature
  accumulator and sampled every 20 us inside the frame end wait. The buttons are A 82, B 83, X 84,
  Y 85, START 90, SELECT 91. The power on combinations are in [Boot](#boot)
  (`app/mt_boot/mt_boot.c`, `emu/gba/gba_driver.c` `ayaneo_gba_sd_boot`). `oem volstep:+N|-N`
  turns the wheel from USB.
- Timer: the Konkr preloader hands GPT4 over with its divider at 2 (6.5 MHz, everything ran at
  half speed and the panel looked like 120 Hz); `platform/mt6785/timer.c` re-arms it at 13 MHz.
  `oem clk` compares GPT4 with the architected timer.
- Refresh: `platform/mt6785/ddp_dsi.c` Konkr constants measured on the device: the line
  constant 76972117 is given for 353935 kHz and scaled to the live rate, 970 fixed lines, the
  shorter scan of 1739 lines at 477.6 Mbps for the GBA's 59.7275 Hz (see
  [Panel timing](#panel-timing)).
- Strobe = backlight black frame insertion: one DISP_PWM period per frame (div 424) restarted at
  every RDMA frame end by the pacer, the brightness scales the lit pulse.
- Captures: `oem shotstage[:o]` then `fastboot -s <serial> get_staged x.bin` and
  `tools/konkr/shot2png.py x.bin x.png [--turn]` (frame buffer, game plane or the in-game
  overlay). The fastboot `upload` path sends 64512 byte requests (the QMU GPD limit). Never
  dump more than `oem shot:4` as text (a long INFO dump wedges the USB link).
- Audio: two AW88166 smart amps on i2c6 (0x34 left, reset GPIO24; 0x35 right, reset GPIO21)
  on AFE I2S3 (GPIO67/68/71 mode 1, the kernel's "I2S3" DAI is the I2S4 register block,
  48 kHz, 32 bit slots). `platform/mt6785/ayaneo_aw88166.c` replays the kernel driver's
  bring-up with the stock Music profile, DSP firmware and config that
  `tools/konkr/aw883xx_acf.py` extracts from `vendor/firmware/aw883xx_acf.bin` into
  `ayaneo_aw88166_acf.h`. `oem aw[:reinit]` reports both amps (step 12, SYSST 0x0311 = up).
- Signing: `tools/konkr/` (cert partitions carved from the stock BW03 `lk.img`, stock
  `lk_main_dtb`), `tools/ayaneo/sign_lk.py --device konkr`, with MediaTek's test key
  (`tools/ayaneo/keys/`).
