Pico Advance for the KONKR Pocket Advance: the bootloader, release @VERSION@ (commit @COMMIT@)

Pico Advance writes only the bootloader (LK), in both of its slots, lk_a and lk_b: the console
starts the slot marked active, and a KONKR system update can leave that on B. Android, its data and
every other partition stay as they are. With a Pico Advance microSD card in the slot the console
starts Pico Advance; without it the console starts Android as before. The card's files are in the
separate sdcard package.

  flash.bat               writes Pico Advance, or the stock bootloader, with SP Flash Tool
  pico-advance/           the Pico Advance LK for lk_a and lk_b, with its scatter file
  stock/                  the stock LK (BW03) for lk_a and lk_b, to go back
  SP Flash Tool v5.1924/  MediaTek's SP Flash Tool, unchanged (as GammaOS Pico ships it)
  SHA256SUMS              checksums of every file here

SP Flash Tool talks to the console's own preloader over USB, so it works on a stock console with a
locked bootloader. Nothing is unlocked or wiped, and Android's developer options and USB debugging
are not needed. The preloader file in each folder is there because SP Flash Tool reads its memory
setup to connect; it is not written.

You need a Windows 10 or 11 PC and a USB-C cable that carries data. No driver is needed: Windows'
own USB serial driver takes the console's port.

Install
  1. Right-click this zip, choose "Extract All...", and click Extract.
  2. Double-click flash.bat. If Windows says it protected your PC, click "More info", then
     "Run anyway".
  3. Press 1.
  4. Put the Pico Advance card in the console. Switch the console off (in Android: hold the power
     button, tap Power off; in Pico Advance: hold the power button) and connect it to the PC with
     the USB cable within 2 minutes.
  5. When the window says Done, unplug the console. It starts by itself, on the shelf when the
     card is in. Without the card that start is Android: switch it off, put the card in, switch it
     on.

Back to stock
  The same steps, but press 2. The console then starts Android as it did from the factory, with or
  without the card.

Without flash.bat
  Open flash_tool.exe. On the Download tab, click Browse (not the history list) and pick
  MT6785_Android_scatter.txt in the pico-advance (or stock) folder. Set the mode to
  "Download Only"; only lk_a and lk_b are ticked. Never use "Format All + Download" or "Firmware Upgrade":
  they rewrite the whole flash. Switch the console off, click Download, then connect it over USB
  and wait for the green tick.

Power on buttons
  SELECT + START held        start Android
  SELECT + START + R held    the bootloader (fastboot)

If the console does not start after a flash, SP Flash Tool writes the stock LK whatever is in the
slots, since it works below them.

Source: https://github.com/ChunkLeChuck/pico-advance
