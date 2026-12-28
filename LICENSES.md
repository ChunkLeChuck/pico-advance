# Licences

This repository mixes code and data from several sources. Each part keeps its own terms; the MIT
licence in [LICENSE](LICENSE) applies only where it says so below.

| Part | Terms |
|---|---|
| Little Kernel core (Travis Geiselbrecht): `kernel/`, `arch/`, `lib/` and the other files carrying his MIT notice | MIT ([LICENSE](LICENSE)) |
| GammaOS Pico additions by TheGammaSqueeze: `emu/`, the `platform/mt6785/ayaneo_*` drivers, the panel driver `dev/lcm/st7123p_hd640_boe_dsi_vdo/` (code), `project/k85v1_64_kpa.mk`, the build scripts (`build_*.sh`), `tools/ayaneo/` scripts, `tools/konkr/` scripts, `tools/release/` and the documentation | MIT ([LICENSE](LICENSE)) |
| GammaOS Pico changes inside MediaTek files (`platform/`, `app/`, `dev/`) | the file's own terms below; the GammaOS Pico lines in them are also offered under MIT |
| MediaTek BSP (`platform/`, `app/mt_boot/`, `dev/`, `include/`, `certs/` and other files carrying MediaTek's copyright statement) | MediaTek's terms in each file's header; third-party code inside it is listed in [NOTICE](NOTICE) |
| Stock firmware files of the console: `tools/konkr/stock/` (Konkr Pocket Advance BW03 LK, preloader, scatter), the stock cert partitions and `lk_main_dtb` under `tools/konkr/`, the panel init table transcribed from the stock LK, and the amplifier profile and DSP firmware extracted from the stock vendor image into `platform/mt6785/ayaneo_aw88166_acf.h` | the property of their makers (Konkr/Arbor, MediaTek, Awinic); redistributed unmodified so the console can be installed and restored. Not covered by the MIT licence. |
| MediaTek test signing keys (`tools/ayaneo/keys/`) | MediaTek's published default test keys, included for signing images the consoles accept |
| The Current theme's art and type (`tools/ayaneo/pico_current/art/`, listed in its `CREDITS.md`) | the console photographs public domain; the platform marks CC BY-NC-SA (from the Slate theme for ES-DE); the Inter and Noto fonts SIL Open Font License 1.1 (`art/fonts/OFL.txt`, `art/fonts/OFL-Noto.txt`); the icons MIT |
| slot's art and cart sounds (`tools/pico_advance/slot/`, from github.com/slot-cfw/slot; the art by Markus) | GPL 3.0 (`tools/pico_advance/slot/COPYING`). Data in the Current theme's card pack, not built into the LK; the licence ships beside it on the card (`licences/slot/`) |
| simplewebp, the WebP decoder of the cart labels (`emu/gba/simplewebp/`, from github.com/MikuAuahDark/simplewebp, two fixes listed in its `README.md`) | BSD-3-Clause with Google's WebM patent grant, at the end of `simplewebp.h`; built into the LK. The release's card package carries the text (`licences/simplewebp/`) |
| mtkclient (github.com/bkerler/mtkclient, one pinned commit), bundled in the macOS and Linux setup programs for their console step (`tools/pico_advance/setup_mtk.py`) | GPL 3.0. Those two setup programs as a whole are offered under the GPL 3.0; each release carries mtkclient's source (`mtkclient-<commit>-source.tar.gz`), and the setups carry its licence (`licences/mtkclient/`) |
| The emulator core (`cores/armGBA-pico`, a git submodule, with the changes in `cores/armGBA-pico.patch`) | armGBA's own licence in its repository (MPL 2.0), the changes too. It runs as a separate program loaded from the SD card. `cores/armNES-pico` (a git submodule) is fetched only for its copy of `libretro.h` (MIT), which `cores/ra-pico` is built with. |

If you are a rights holder and want something removed, open an issue.
