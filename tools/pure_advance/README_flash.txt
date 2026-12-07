Pico Advance for the KONKR Pocket Advance: the bootloader, release @VERSION@ (pure-advance @COMMIT@)

Pico Advance writes one partition: the bootloader (LK) in lk_a. Android, its data and every other
partition stay as they are. With a Pico Advance microSD card in the slot the console starts Pico
Advance; without it the console starts Android as before. The card's files are in the separate
sdcard package.

  pico-advance/   SP Flash Tool v5: the Pico Advance LK to lk_a
  stock/          SP Flash Tool v5: the stock LK (BW03) back to lk_a
  SHA256SUMS      checksums of every file here

SP Flash Tool talks to the console's own preloader over USB, so it works on a stock console with a
locked bootloader. Nothing is unlocked or wiped. The preloader file in each folder is there because
SP Flash Tool reads its memory setup to connect; it is not written.

You need SP Flash Tool v5 (v5.1924 is tested; v6 does not take this scatter file) and MediaTek's
USB driver. The windows-tools package on the GammaOS Pico releases page has both:
https://github.com/TheGammaSqueeze/GammaOSPico/releases

Install
  1. Install the MediaTek USB driver once.
  2. Open flash_tool.exe. On the Download tab, Scatter-loading File: browse to
     MT6785_Android_scatter.txt in the pico-advance folder (Browse, not the history list).
  3. Set the mode to "Download Only". Only lk_a is ticked. Never use "Format All + Download" or
     "Firmware Upgrade": they rewrite the whole flash.
  4. Switch the console off, click Download, then connect the console over USB.
  5. Wait for the green tick. Unplug, put the card in and switch the console on.

Back to stock
  The same steps with the scatter file in the stock folder. The console then starts Android as it
  did from the factory, with or without the card.

Power on buttons
  SELECT + START held        start Android
  SELECT + START + R held    the bootloader (fastboot)

If the console does not start after a flash, SP Flash Tool writes the stock LK whatever is in lk_a,
since it works below it.

Source: https://github.com/ChunkLeChuck/pure-advance
