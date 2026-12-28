# Pico Advance: the cart shelf

The home screen of Pico Advance is a shelf of GBA carts on a wooden table, after slot
(github.com/slot-cfw/slot). L1 and R1, or the D-pad's left and right, roll the carts; the top button drops the focused cart
into the slot at the bottom of the screen with slot's click, and the game starts. Leaving a game brings the
cart back up out of the slot. K puts a star on the focused cart, a favorite, or takes it off.

The code is new. From slot it takes only the art and the two cart sounds (GPL-3.0, shipped as
separate files in the card's menu pack, see `tools/pico_advance/slot/`), and the numbers that
make it feel the same: sizes, positions, timings.

## Layout

slot draws at 720 x 480. The KPA is 960 x 640, the same 3:2 shape, so every slot number is
multiplied by k = H / 480 (4/3). The art is scaled once, when the pack is built.

| Part | slot (720 x 480) | KPA (960 x 640) |
|---|---|---|
| Cart (GBA) | 360 x 212, foot at y 346 | 480 x 283, foot at y 461 |
| Label on the cart | x 48..312, y 50..186 | x 64..416, y 67..248 (352 x 181) |
| Side carts | 0.78 of full size | same |
| Cart pitch | one cart width (360) | 480 |
| Slot bar | 58 tall, top at y 422 | 77 tall, top at y 563 |
| Seated cart | 240 x 141, top at y 424 | 320 x 188, top at y 565 |
| A favorite's star (not slot's) | 33 across, its middle at 331, 190 on the cart | 44 across, at 442, 253 |

The shelf wraps round: after the last game comes the first.

## Favorites

The star is a sticker like the ones on slot's table, drawn by `star` in `build_pack.py` into the
card's menu pack, on the shell beside the label's lower right corner. It is part of the cart: it
rolls, goes into the slot and leaves with it.

`/gammaos/favorites.txt` names the favorites, `<type> <name>` a line as in `recent.txt`, each
profile its own. It is read as the menu starts and written off the menu's thread at every press.
Lines of games that are not on the card stay, also a deleted game's: the star is back when the game
is. A file over 64 KB, or one that does not read whole, is left as it is, and K does nothing.

## Motion

- Scroll: a critically damped spring, omega 16 per second (settles in about 0.3 s).
- Key repeat (L1, R1, D-pad left and right): the first repeat after 400 ms, then gaps of 110, 85, 65, then 50 ms.
- Insert, 0.73 s: the seat goes 0 to 1 over 0.45 s. The cart falls, shrinking to the seated
  size, until its foot meets the slot's lip (42 % of the seat), creeps 3 % of the way while it
  catches (to 62 %), then slides in. Both moves use the quintic smoothstep. The insert sound
  is heard from 0.45 - 0.097 s, so its click lands on the seat. The cart then rests 0.28 s.
- Then the menu's own opening (a crossfade from the seated scene to the game).
- Eject: after the menu's closing crossfade from the game to the seated scene, the seat goes
  1 to 0 over 0.45 s, and the eject sound is heard as it starts.
- A deleted cart (Settings, Shelf, Delete game), 0.90 s: it rises from its place, slowly at first,
  and is out of the top of the screen at 0.70 s (time cubed), at the insert's mean speed. From
  0.42 s the carts after it close its place, on the quintic smoothstep. The card is listed again
  before it starts, and the other carts keep their labels.
- A sound is heard 85 ms after it starts: the sound ring keeps 4096 frames of lead at 48 kHz. So
  each sound starts 85 ms before it must be heard; the eject holds the cart 85 ms first.

## Sequence table

| State | Event | Result |
|---|---|---|
| Shelf | L1 / R1 or D-pad left / right (not the stick), press or repeat | focus moves one cart (wraps); the spring rolls the shelf |
| Shelf | L2 / R2, press or repeat | focus to the first game of the next / this (or previous) letter |
| Shelf | the blue top button | launch check fails: the note says why, stay. Passes: Inserting |
| Shelf | A held 3 s (a fallback, not shown) | as the top button |
| Shelf | the menu key (the in-game menu's) | Settings; the menu key again, or B on its main page: back to the shelf |
| Shelf | K | the focused cart's star goes on or off, at once; held, nothing more |
| Shelf, rolling | K | the star of the cart that comes to the middle |
| Shelf | D-pad up / down, stick, A, B, X, Y, Start, Select | nothing |
| Shelf | top button, menu key or K held as the menu starts | counts once let go |
| Inserting | any key | ignored |
| Inserting | t reaches 0.268 s | insert sound starts (once), heard from 0.353 s |
| Inserting | t reaches 0.73 s | game remembered as last played; opening armed; the menu returns it |
| Back from a game | menu starts with do_reverse | focus on that game; closing crossfade lands on the seated scene; Ejecting |
| Back from a game that did not start | the error is taken | the note says why; the shelf, nothing seated |
| Back from a game that could not be saved (a full card, an error) | | the note says that the latest progress was not saved; Ejecting as ever |
| Shelf, Link's second player picks a game | the top button, or the menu key | the game goes to the other console and starts, or the pick ends and Settings opens; the note says so until then |
| Shelf, Link's second player picks a game | the other console leaves | the pick ends, the note says why |
| Ejecting | any key | ignored |
| Ejecting | first frame | eject sound starts; the cart holds 85 ms, then rises |
| Ejecting | t reaches 0.45 s (after the hold) | Shelf |
| Delete game | A held 2 s, the card took it | the shelf on the next game (after the last game: the first); the deleted cart Leaving |
| Delete game | A held 2 s, the card did not take it | its label says so, stay |
| Leaving | any key | ignored; A, still held from the delete, does nothing until it is let go |
| Leaving | t reaches 0.90 s | Shelf |
| Leaving, 1 game left | | its copy at the left rolls out to the left |
| Leaving, the same game in another file | the new list has it in the same place | it is there under the leaving cart; no place closes |
| Shelf, 1 game | L1 / R1, D-pad left / right | nothing; the one cart only, no copies at the sides |
| Settings opens or closes, or the shelf starts | a key still held | does nothing more until it is let go |
| Shelf, 2 games | | the other game at both sides (the wrap) |
| Inserting or Ejecting | | no copy of the moving game on the shelf |
| Shelf, all games one letter | L2 / R2 | nothing |
| Any | volume / brightness keys | the menu's own bar, as before |
| First menu of a power on | | focus on the last game played, else the first game |
| No games on the card | power on, or the USB drive ends | no shelf: a label says so until a computer has had the card |
| Delete game | the card then gives no list | the empty slot and "No games on the card" |

Box art for a cart is its label: `roms/gba/boxart/<rom name>.ART`, 352 x 181, made on the PC by
`tools/pico_advance/make_labels.py` (or Add games in `setup_app.py`, built by CI into
Pico Advance Setup for Windows, macOS and Linux) from the label scans on slot's art server. It can
copy the games to the card first.
A cart without one shows its name on a plain label. Art of another shape (a 224 x 224 cover) is
fitted inside the label, its shape kept.
