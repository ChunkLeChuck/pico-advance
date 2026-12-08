# slot's art and cart sounds

These files are from slot, a Game Boy frontend by its own authors (github.com/slot-cfw/slot),
commit 8cf1fe5b6417e65967031af1e29d7fee794db0ae, folders `assets/` and `crates/slot/assets/`.
They are under the GNU General Public License version 3 (COPYING), unchanged.

- `background_default.png`, `gba_neutral.png`, `slot_back_dark.png`, `slot_front_dark.png`,
  `gba_interior.png`, `board.png`: the skeuomorphic art by Markus (github.com/MarkusMaribu), 720 x
  480 design size. The last two are the inside of a clear cart and its board.
- `insert.pcm`, `eject.pcm`: slot's author's own recording of a cart going into a GBA and coming
  out. Raw signed 16-bit little-endian mono, 48 kHz.

`tools/ayaneo/pico_current/build_pack.py --slot` scales them to the screen and puts them in the
Current theme's card pack, the cart shell once in each colour of `tools/pico_advance/cart_shells.py`
(the games and colours of slot's `crates/slot-ui/src/shell.rs`), a data file the menu reads from the SD card. They are not built into
the LK. The shelf's code (`emu/gba/pa_shelf.h` and the shelf in `emu/gba/pico_current.c`) is
Pico Advance's own.
