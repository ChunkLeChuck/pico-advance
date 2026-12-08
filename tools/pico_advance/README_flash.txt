Pico Advance for the KONKR Pocket Advance: the bootloader, release @VERSION@ (commit @COMMIT@)

Pico Advance writes one partition: the bootloader (LK) in lk_a. Android, its data and every other
partition stay as they are. With a Pico Advance microSD card in the slot the console starts Pico
Advance; without it the console starts Android as before. The card's files are in the separate
sdcard package.

  flash.bat       writes Pico Advance, or the stock bootloader, with SP Flash Tool
  pico-advance/   SP Flash Tool v5: the Pico Advance LK to lk_a
  stock/          SP Flash Tool v5: the stock LK (BW03) back to lk_a
  SHA256SUMS      checksums of every file here

SP Flash Tool talks to the console's own preloader over USB, so it works on a stock console with a
locked bootloader. Nothing is unlocked or wiped, and Android's developer options and USB debugging
are not needed. The preloader file in each folder is there because SP Flash Tool reads its memory
setup to connect; it is not written.

You need a Windows 10 or 11 PC, a USB-C cable that carries data, and SP Flash Tool v5: download
gammaos-pico-kpa-windows-tools.zip from the GammaOS Pico releases page (the kpa one):
https://github.com/TheGammaSqueeze/GammaOSPico/releases/latest
Windows 10 and 11 need no extra driver. On Windows 7 or 8, first run
"MediaTek USB driver\MTK Driver Setup.exe" from that zip.

Install
  1. Put this zip and the windows-tools zip in one folder. Right-click each, choose
     "Extract All...", and click Extract.
  2. Double-click flash.bat in this package. If Windows says it protected your PC, click
     "More info", then "Run anyway".
  3. Press 1.
  4. Switch the console off (in Android: hold the power button, tap Power off; in Pico Advance:
     hold the power button) and connect it to the PC
     with the USB cable within 2 minutes.
  5. When the window says Done, unplug the console and switch it on with the card in.
  If flash.bat does not find SP Flash Tool, extract the windows-tools zip in the same folder as
  this package, or drag flash_tool.exe onto its window and press Enter.

Back to stock
  The same steps, but press 2. The console then starts Android as it did from the factory, with or
  without the card.

Without flash.bat
  Open flash_tool.exe. On the Download tab, click Browse (not the history list) and pick
  MT6785_Android_scatter.txt in the pico-advance (or stock) folder. Set the mode to
  "Download Only"; only lk_a is ticked. Never use "Format All + Download" or "Firmware Upgrade":
  they rewrite the whole flash. Switch the console off, click Download, then connect it over USB
  and wait for the green tick.

Power on buttons
  SELECT + START held        start Android
  SELECT + START + R held    the bootloader (fastboot)

If the console does not start after a flash, SP Flash Tool writes the stock LK whatever is in lk_a,
since it works below it.

Source: https://github.com/ChunkLeChuck/pico-advance
