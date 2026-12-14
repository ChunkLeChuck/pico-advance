# Pico Advance: the emulator, menu and SD card objects, with their compiler flags. Included by
# platform/mt6785/rules.mk where its object list is built.

OBJS += emu/gba/gba_driver.o
OBJS += emu/gba/gba_core_loader.o
OBJS += emu/gba/core_file.o		# cores load from the SD card (core_file.h)
OBJS += emu/gba/pico_lk_update.o	# a newer Pico Advance installed from the card
OBJS += emu/gba/gba_cc_lut444.o		# color-correction LUT (LK display-side, not core)
OBJS += emu/gba/pa_cc.o emu/gba/pa_cc_lut.o	# the measured GBA screen colour in 24 bits
OBJS += emu/gba/pa_lcd.o		# the GBA screen's grid and ghosting
OBJS += emu/gba/gba_boxart.o
OBJS += emu/gba/gba_boxart_sd.o
OBJS += emu/gba/fat_ro.o
OBJS += emu/gba/sd_fat.o
OBJS += emu/gba/fat_wr.o
OBJS += emu/gba/fat_exfat.o
OBJS += emu/gba/gba_sd_save.o
OBJS += emu/gba/pico_input.o		# the buttons: the player's map, hotkeys, the Controls page
ifeq ($(PICO_REC),yes)
OBJS += emu/gba/pico_rec.o		# the page clips' recorder (a test build only)
endif
$(BUILDDIR)/emu/gba/pico_input.o:       CFLAGS += -Os
OBJS += emu/gba/pico_drive.o		# the USB drive: the card on a computer, from the shelf
OBJS += emu/gba/sd_fastboot.o
OBJS += emu/gba/menu_fastboot.o
OBJS += emu/gba/card_writer.o		# in-game saves written to the card off the game's thread
OBJS += emu/gba/pico_clock.o emu/gba/pico_stats.o	# the date and time, play time
OBJS += emu/gba/pico_profile.o	# the players' profiles: each one's files in its own place
OBJS += emu/gba/pico_state_shot.o	# a save state's picture and time (the Suspend Point List)
$(BUILDDIR)/emu/gba/pico_state_shot.o: CFLAGS += -O2
OBJS += emu/gba/pico_png.o emu/gba/pico_artimport.o	# box art put on the card as PNG
OBJS += emu/gba/pico_libmem.o	# the game library's memory
OBJS += emu/gba/sd_check.o	# oem sd-check: the card's clusters each used once
OBJS += emu/gba/rom_archive.o emu/gba/rom_7z.o emu/gba/rom_lzma.o	# games in .zip and .7z
OBJS += emu/gba/pico_version.o	# the version and commit, for the menus
OBJS += emu/gba/pico_fold.o	# games' names: accents folded for sorting and the ASCII menus
OBJS += emu/gba/pico_names.o	# games' names in any script: the names glyph pack
# armGBA is a loadable blob on the SD card (/cores/armgba-pico.blob, built in its own repository);
# lk_a carries only the loader and the session runner (video, input, audio).
# The menu pack's reader and the sounds of the carousel menu engine this LK came from (imported
# from lk-snes-menu), and its driver
OBJS += emu/gba/menu/snes_pack.o emu/gba/menu/snes_audio.o emu/gba/gba_snes_menu.o
# the shelf (its own layout, drawn in software from its card pack)
OBJS += emu/gba/pico_current.o emu/gba/pico_i18n.o
# the settings
OBJS += emu/gba/pico_settings.o
$(BUILDDIR)/emu/gba/pico_settings.o:    CFLAGS += -Os
# a core's emulation on a big CPU core
OBJS += emu/gba/pico_bigrun.o
OBJS += emu/gba/pico_scale.o
# playing together over Bluetooth
OBJS += emu/gba/pico_link_ui.o
OBJS += emu/gba/pico_labels.o	# new games' cart labels after the USB drive (slot's scans)
$(BUILDDIR)/emu/gba/pico_labels.o:      CFLAGS += -O2
$(BUILDDIR)/emu/gba/pico_link_ui.o:     CFLAGS += -Os
OBJS += emu/gba/pico_net_ui.o emu/gba/pico_ra.o	# the Network tab: Wi-Fi, RetroAchievements
$(BUILDDIR)/emu/gba/pico_net_ui.o:      CFLAGS += -Os
$(BUILDDIR)/emu/gba/pico_ra.o:          CFLAGS += -Os
GBA_MENU_FP := -mfpu=neon -mfloat-abi=softfp -ffast-math
$(BUILDDIR)/emu/gba/menu/snes_audio.o:  CFLAGS += $(GBA_MENU_FP) -Os
# menu orchestration + the fastboot debug harness: not perf-critical, -Os to fit lk_a
$(BUILDDIR)/emu/gba/gba_snes_menu.o:    CFLAGS += -Os
$(BUILDDIR)/emu/gba/menu_fastboot.o:    CFLAGS += -Os
$(BUILDDIR)/emu/gba/gba_driver.o:       CFLAGS += -Os
$(BUILDDIR)/emu/gba/menu/snes_pack.o:   CFLAGS += -Os
$(BUILDDIR)/emu/gba/gba_snes_menu.o:    CFLAGS += $(GBA_MENU_FP) -Os
$(BUILDDIR)/emu/gba/pico_current.o:     CFLAGS += $(GBA_MENU_FP) -O2
$(BUILDDIR)/emu/gba/pico_i18n.o:       CFLAGS += -Os
# reclaim the last few KB of the 2MB lk_a budget from the (correctness-safe) SD driver objects
$(BUILDDIR)/emu/gba/gba_driver.o:       CFLAGS += -Os
$(BUILDDIR)/emu/gba/gba_sd_save.o:      CFLAGS += -Os
$(BUILDDIR)/emu/gba/sd_fastboot.o:      CFLAGS += -Os
$(BUILDDIR)/emu/gba/fat_ro.o:           CFLAGS += -Os
$(BUILDDIR)/emu/gba/fat_wr.o:           CFLAGS += -Os
$(BUILDDIR)/emu/gba/fat_exfat.o:        CFLAGS += -Os
