#!/usr/bin/env python3
"""Pico Advance Setup: the three steps of an install in one window, each saying what it does, what
happens to the player's data and what comes next. 1. SD card: the release's card files onto the card,
or an update of them (setup_card.py). 2. Games: games, their cart labels and a BIOS onto the card
(make_labels.py; drop games, a folder or the card on the window or, on Windows, on the program's
icon). 3. Console: on Windows flash.bat in a window of its own (SP Flash Tool); on macOS and Linux
mtkclient (setup_mtk.py, experimental). The setup zip holds this program beside the folders sdcard
(the card's files) and console (Windows: the flash package; macOS, Linux: its LK image). CI builds it for Windows, macOS and Linux
(PyInstaller); elsewhere: python3 setup_app.py (Pillow; tkinterdnd2 for dropping, optional)."""
import os, queue, subprocess, sys, threading, tkinter as tk
from tkinter import filedialog, messagebox, ttk

import make_labels as ml
import setup_card as sc
import setup_mtk

try:
    from tkinterdnd2 import DND_FILES, TkinterDnD
except ImportError:   # no dropping on the window: the buttons, and dropping on the icon, still work
    TkinterDnD = None

FONT = "Segoe UI" if sys.platform == "win32" else "Helvetica"
SELF_UPDATE = (1, 2, 0)   # the first version that installs a newer one from the card (pico_lk_update.c)
UPDATES = ("To update a console that runs Pico Advance, do step 1 with the new setup, eject the card, put it in "
           "the console and switch the console off and on: it installs the new version by itself and restarts (if "
           "Android starts, hold SELECT while you switch it on). A console on Pico Advance 1.1.1 or older needs "
           "step 3 once more for this.")
WRAP = "465p"   # 620 pixels at 100 %: in points, so the text column grows with the screen's scaling as the font does


def version_tuple(v):
    """"1.1.1" as (1, 1, 1); None for anything else (a dev build's "dev-abc1234")"""
    try:
        return tuple(int(x) for x in (v or "").split("."))
    except ValueError:
        return None


def cache_dir():
    base = os.environ.get("LOCALAPPDATA") or os.path.join(os.path.expanduser("~"), ".cache")
    return os.path.join(base, "PicoAdvanceSetup")


def here():
    """the folder holding this program (on macOS the one holding the .app)"""
    d = os.path.dirname(os.path.abspath(sys.executable if getattr(sys, "frozen", False) else __file__))
    if ".app/Contents/" in d:
        d = os.path.dirname(d.split(".app/Contents/")[0])
    return d


class App:
    def __init__(self, root, paths):
        self.root, self.q, self.busy, self.flashing = root, queue.Queue(), False, None
        self.src = os.path.join(here(), "sdcard")
        self.console = os.path.join(here(), "console")
        self.ver = sc.version(self.src) if os.path.isdir(self.src) else None
        root.title("Pico Advance %s Setup" % self.ver if self.ver else "Pico Advance Setup")
        px = root.winfo_fpixels("1i") / 96   # the screen's scaling (1 at 100 %)
        root.minsize(int(700 * px), int(640 * px))
        self.card = tk.StringVar(value="")       # the card's path
        self.card_shown = tk.StringVar(value="No SD card found yet: put it in this computer")   # the list's text
        self.cards, self.combos = [], []          # the cards found (sc.find_cards), the two pages' lists
        self.buttons = []
        outer = ttk.Frame(root, padding=10)
        outer.pack(fill="both", expand=True)
        tabs = ttk.Notebook(outer)
        tabs.pack(fill="both", expand=True)
        self.tab_card(tabs)
        self.tab_games(tabs)
        self.tab_console(tabs)
        box = ttk.Frame(outer)
        box.pack(fill="both", pady=(8, 0))
        self.log = tk.Text(box, height=5, wrap="word", state="disabled", font=(FONT, 10))
        bar = ttk.Scrollbar(box, command=self.log.yview)
        self.log.configure(yscrollcommand=bar.set)
        bar.pack(side="right", fill="y")
        self.log.pack(side="left", fill="both", expand=True)
        if not self.ver and sys.platform == "darwin":   # macOS may run a downloaded app from a copy elsewhere
            root.after(300, self.ask_folder)
        elif not self.ver:
            self.say("The sdcard folder is not beside this program. Extract the whole setup download (on Windows: "
                     "right-click it, Extract All...), then open Pico Advance Setup from the extracted folder.")
        else:
            self.say("Pico Advance %s. Start with step 1, then 2, then 3. Steps 1 and 2 can be done again at any "
                     "time: they never erase anything." % self.ver)
        root.after(100, self.pump)
        root.after(200, self.look_for_cards)
        if paths:
            tabs.select(1)
            root.after(200, lambda: self.games(paths))

    # ---- the page parts ----
    def page(self, tabs, title):
        f = ttk.Frame(tabs, padding=12)
        tabs.add(f, text=title)
        return f

    def para(self, f, head, text):
        ttk.Label(f, text=head, font=(FONT, 10, "bold")).pack(anchor="w", pady=(8, 0))
        ttk.Label(f, text=text, wraplength=WRAP, justify="left").pack(anchor="w")

    def button(self, parent, text, cmd, **pack):
        b = ttk.Button(parent, text=text, command=cmd)
        b.pack(**pack)
        self.buttons.append(b)
        return b

    def card_row(self, f):
        """the SD card: a list of the cards found on this computer (looked for every 2 s), or any folder"""
        row = ttk.Frame(f)
        row.pack(fill="x", pady=(12, 0))
        ttk.Label(row, text="SD card:", font=(FONT, 10, "bold")).pack(side="left")
        cb = ttk.Combobox(row, state="readonly", width=44, textvariable=self.card_shown)
        cb.pack(side="left", padx=8)
        cb.bind("<<ComboboxSelected>>", lambda e, cb=cb: self.pick_card(cb.current()))
        self.combos.append(cb)
        self.button(row, "Other folder...", self.choose_card, side="left")

    def tab_card(self, tabs):
        f = self.page(tabs, "1. SD card")
        ttk.Label(f, text="Prepare the SD card", font=(FONT, 14, "bold")).pack(anchor="w")
        self.para(f, "What this does",
                  "Copies Pico Advance's menu, emulators and Wi-Fi files (about 16 MB) to the top of the card. On a "
                  "card that already has Pico Advance, it replaces these files with the ones of this version: this is "
                  "how you update the card.")
        self.para(f, "Your data",
                  "Nothing is erased, and the card is not formatted. Your games, saves, save states, labels, BIOS, "
                  "settings, Wi-Fi networks and RetroAchievements account stay as they are. Other files on the card "
                  "stay too, except a README.txt at its top, which becomes Pico Advance's.")
        self.para(f, "The card",
                  "A microSD card formatted exFAT or FAT32 (most cards come that way). Put it in this computer: the "
                  "setup finds it by itself and shows it in the list below. Once the console runs Pico Advance, the "
                  "card can stay in it: see step 2.")
        self.card_row(f)
        self.card_state = ttk.Label(f, text="", wraplength=WRAP, justify="left")
        self.card_state.pack(anchor="w", pady=(6, 0))
        self.card_go = self.button(f, "Set up the card", self.do_card, anchor="w", pady=(8, 0))
        self.para(f, "After this step",
                  "Go to step 2 to add your games. " + UPDATES)

    def tab_games(self, tabs):
        f = self.page(tabs, "2. Games")
        ttk.Label(f, text="Add games and their cart labels", font=(FONT, 14, "bold")).pack(anchor="w")
        self.para(f, "What this does",
                  "Copies your games to the card's game folder (roms/gba). Use .gba, .zip, .7z or .rar files, or a "
                  "folder of them. A .rar is unpacked on the way, because the console reads .gba, .zip and .7z.\n"
                  "Automatic, with nothing to set:\n"
                  "  - Each game gets its real cart label, found by the game's checksum, so file names do not matter.\n"
                  "  - A GBA BIOS (gba_bios.bin, or a .zip that holds it) among the files or anywhere in a dropped "
                  "folder goes to the right place on the card (bios/gba_bios.bin).\n"
                  "Choose the card itself to give the games already on it their labels.")
        self.para(f, "Your data",
                  "The games on this computer are only read: they are never moved or changed. A game already on the "
                  "card with the same name stays as it is. Labels already on the card are kept, unless you tick "
                  "\"Make labels again\". The labels come from slot's art server (art.slot-cfw.fyi), which sees "
                  "which labels are downloaded; nothing else is sent.")
        self.para(f, "The card in the console",
                  "Once the console runs Pico Advance, you do not have to take the card out. Switch the console on and "
                  "wait for the shelf, then connect it to this computer with a USB cable that carries data. The "
                  "console shows \"USB drive\" and the card appears in the list below. A charger does not do this.")
        self.card_row(f)
        self.drop = tk.Label(f, text="Drop games, a games folder or the SD card here", relief="groove", height=3,
                             font=(FONT, 12))
        self.drop.pack(fill="x", pady=(10, 0))
        row = ttk.Frame(f)
        row.pack(fill="x", pady=(8, 0))
        self.button(row, "Choose games...", self.choose_games, side="left", padx=(0, 8))
        self.button(row, "Choose a folder...", self.choose_folder, side="left", padx=(0, 8))
        self.force = tk.BooleanVar(value=False)
        ttk.Checkbutton(row, text="Make labels again (replace the ones there)", variable=self.force).pack(side="left")
        if TkinterDnD:
            self.drop.drop_target_register(DND_FILES)
            self.drop.dnd_bind("<<Drop>>", lambda e: self.games(self.root.tk.splitlist(e.data)))
        else:
            self.drop.configure(text="Choose games, a games folder or the SD card with the buttons below")
        self.para(f, "After this step",
                  "Eject the card (in File Explorer: right-click its drive, Eject). If it is in the console, the "
                  "console goes back to the shelf with the new games. If not, put it in the console and switch it on. "
                  "If the console does not run Pico Advance yet, do step 3 first.")

    def tab_console(self, tabs):
        f = self.page(tabs, "3. Console")
        ttk.Label(f, text="Install Pico Advance on the console (once)", font=(FONT, 14, "bold")).pack(anchor="w")
        self.para(f, "What this does",
                  "Writes Pico Advance's start-up program (the bootloader) to the console. Only that one part is "
                  "written, over USB: on Windows by SP Flash Tool, MediaTek's own tool; on macOS and Linux by "
                  "mtkclient.")
        self.para(f, "Your data",
                  "Android, its apps, games and data, and the rest of the console stay as they are. Nothing is "
                  "unlocked or erased, and Android's developer options are not needed. With the Pico Advance card "
                  "in, the console starts Pico Advance; without it, it starts Android as before.")
        win = sys.platform == "win32" and os.path.isfile(os.path.join(self.console, "flash.bat"))
        if win:
            self.para(f, "What happens",
                      "Do the SD card and Games pages first, then eject the card. A black window opens and waits for "
                      "the console. Then:\n"
                      "  1. Put the card in the console. After the install the console starts by itself, and without "
                      "the card that start is Android.\n"
                      "  2. Switch the console off (in Android: hold the power button, then tap Power off; in Pico "
                      "Advance: hold the power button).\n"
                      "  3. Within 2 minutes, connect it to this PC with a USB cable that carries data.\n"
                      "  4. Wait until the window says Done, about half a minute. Do not unplug before.\n"
                      "  5. Unplug the console. It starts by itself, on the shelf. If Android starts, the card was "
                      "not in: switch the console off, put the card in and switch it on.\n"
                      "A failed or stopped install can always be done again.")
            self.button(f, "Install Pico Advance on the console", lambda: self.flash(1), anchor="w", pady=(10, 0))
            self.para(f, "Back to the original",
                      "Writes the console's original start-up program back, with the same steps. Android then starts "
                      "as it did from the factory, with or without the card. The card and its games are not touched.")
            self.button(f, "Put the original back", lambda: self.flash(2), anchor="w", pady=(6, 0))
            self.para(f, "Updates", UPDATES)
        elif sys.platform == "win32":
            self.para(f, "Not found", "The console folder is not beside this program. Extract the whole setup zip "
                                      "(right-click it, Extract All...) and open Pico Advance Setup from there.")
        else:   # macOS, Linux (the image is looked for at the click: macOS may find the folder later)
            self.para(f, "Not yet tried on a console",
                      "On macOS and Linux this step uses mtkclient, an open-source MediaTek tool. It has not been "
                      "tried on a console yet. It reads both copies back and compares them, so it says plainly if "
                      "the install did not work. If it fails, a Windows PC with the Windows setup can always do this "
                      "step. Please report what happened on the project's GitHub page.")
            self.para(f, "What happens",
                      "Do the SD card and Games pages first, then eject the card. Then:\n"
                      "  1. Put the card in the console.\n"
                      "  2. Switch the console off (in Android: hold the power button, then tap Power off; in Pico "
                      "Advance: hold the power button).\n"
                      "  3. Click the button below. When the lines below say \"Connect the console now\", connect "
                      "the console to this computer with a USB cable that "
                      "carries data." + ("" if sys.platform == "darwin" else " Linux asks once for your password, "
                                         "for a USB permission rule.") + "\n"
                      "  4. Wait until the lines below say Done. Do not unplug before.\n"
                      "  5. Unplug the console. It starts by itself, on the shelf.")
            self.button(f, "Install Pico Advance on the console", self.flash_mtk, anchor="w", pady=(10, 0))

    # ---- the work ----
    def ask_folder(self):
        messagebox.showinfo("Pico Advance Setup", "Choose the extracted setup folder: the one that holds "
                            "PicoAdvanceSetup and the sdcard folder.")
        d = filedialog.askdirectory(title="The extracted Pico Advance setup folder")
        v = sc.version(os.path.join(d, "sdcard")) if d else None
        if not v:
            self.say("No sdcard folder with Pico Advance was found there. Open Pico Advance Setup again to retry.")
            return
        self.src, self.ver, self.console = os.path.join(d, "sdcard"), v, os.path.join(d, "console")
        self.root.title("Pico Advance %s Setup" % v)
        self.say("Pico Advance %s. Start with step 1, then 2. Steps 1 and 2 can be done again at any time: they "
                 "never erase anything." % v)

    def say(self, text):
        self.log.configure(state="normal")
        self.log.insert("end", text + "\n")
        self.log.see("end")
        self.log.configure(state="disabled")

    def choose_card(self):
        d = filedialog.askdirectory(title="The SD card")
        if not d:
            return
        self.card.set(os.path.normpath(d))
        self.show_card()

    def card_text(self, path):
        for p, what in self.cards:
            if os.path.normcase(os.path.normpath(p)) == os.path.normcase(os.path.normpath(path)):
                return "%s   (%s)" % (p.rstrip("\\/") or p, what)
        return path

    def pick_card(self, i):
        if not self.busy and 0 <= i < len(self.cards):
            self.card.set(os.path.normpath(self.cards[i][0]))
            self.show_card()
        elif self.card.get():   # (during a copy the list keeps the card being written)
            self.card_shown.set(self.card_text(self.card.get()))

    def look_for_cards(self):
        """the list of cards, again every 2 s (not during a copy). The chosen card's state is shown again
        when the list changes; a chosen card taken out is let go. The only card found is chosen when
        none is (not a drive with other files: that may be a USB stick, so the player chooses it)."""
        self.root.after(2000, self.look_for_cards)
        if self.busy:
            return
        found = sc.find_cards()
        if found == self.cards:
            return
        same = lambda a, b: os.path.normcase(os.path.normpath(a)) == os.path.normcase(os.path.normpath(b))
        was, self.cards = self.cards, found
        for cb in self.combos:
            cb.configure(values=[self.card_text(p) for p, _ in found])
        cur = self.card.get()
        if cur and any(same(p, cur) for p, _ in found):
            self.show_card()
        elif cur and any(same(p, cur) for p, _ in was):
            self.card.set("")
            self.card_state.configure(text="")
            self.card_go.configure(text="Set up the card")
            self.say("The SD card %s was taken out." % cur)
        if not self.card.get() and len(found) == 1 and found[0][1] != "other files":
            self.pick_card(0)
            self.say("Found the SD card %s." % self.card_text(found[0][0]))
        if not self.card.get():
            self.card_shown.set("No SD card found yet: put it in this computer" if not found else
                                "Choose the SD card in this list")

    def show_card(self):
        """the chosen card's state and the step 1 button's name"""
        d = self.card.get()
        self.card_shown.set(self.card_text(d))
        k, v = sc.kind(d), sc.version(d)
        if k == "pico" and v == self.ver:
            self.card_state.configure(text="This card has Pico Advance %s. Step 1 is done; doing it again "
                                           "rewrites the same files." % v)
            self.card_go.configure(text="Update the card")
        elif k == "pico":
            old = version_tuple(v)
            self.card_state.configure(text="This card has Pico Advance %s. Step 1 updates it to %s and keeps "
                                           "everything of yours.%s" % (v, self.ver or "this version",
                                           " Then do step 3 once more: a console on %s cannot install a new version "
                                           "by itself yet." % v if old and old < SELF_UPDATE else ""))
            self.card_go.configure(text="Update the card")
        elif k == "gammaos":
            self.card_state.configure(text="This card has a GammaOS Pico menu, or a Pico Advance setup that "
                                           "stopped. Step 1 makes it a Pico Advance card: the menu files are "
                                           "replaced. Games and other files stay.")
            self.card_go.configure(text="Set up the card")
        else:
            self.card_state.configure(text="No Pico Advance on this card yet%s. Step 1 sets it up." %
                                           (" (its files stay)" if k == "other" else ""))
            self.card_go.configure(text="Set up the card")

    def need_card(self):
        """the chosen card, else one chosen now in the folder dialog; "" when that is cancelled (even if
        the list chose a card meanwhile)"""
        if self.card.get():
            return self.card.get()
        d = filedialog.askdirectory(title="The SD card")
        if not d:
            return ""
        self.card.set(os.path.normpath(d))
        self.show_card()
        return self.card.get()

    def run(self, work):
        if self.busy:
            return
        self.busy = True
        for b in self.buttons:
            b.state(["disabled"])

        def go():
            try:
                work()
            except Exception as e:   # a card pulled out, full, read only...
                self.q.put("Stopped: %s. Each file on the card is whole, old or new: run the step again." % e)
            self.q.put(None)
        threading.Thread(target=go, daemon=True).start()

    def do_card(self):
        if not self.ver:
            messagebox.showerror("Pico Advance Setup", "The sdcard folder is not beside this program. Extract the "
                                 "whole setup download, then open Pico Advance Setup from the extracted folder.")
            return
        card = self.need_card()
        if not card:
            return
        problems, warnings = sc.check(card, self.src)
        if problems:
            messagebox.showerror("Pico Advance Setup", "\n\n".join(problems))
            return
        k = sc.kind(card)
        update = k == "pico"
        text = ("Update Pico Advance on %s to %s?" if update else "Set up Pico Advance %s on %s?") % \
               ((card, self.ver) if update else (self.ver, card))
        text += "\n\nNothing on the card is erased. Your games, saves and settings stay."
        if k == "gammaos":
            text += "\n\nGammaOS Pico's menu files on this card are replaced: the card then starts Pico Advance."
        if warnings:
            text += "\n\n" + "\n\n".join(warnings)
        if not messagebox.askokcancel("Pico Advance Setup", text, icon="warning" if warnings else "question"):
            return

        old = version_tuple(sc.version(card)) if update else None

        def work():
            self.q.put("%s the card %s..." % ("Updating" if update else "Setting up", card))
            sc.copy(self.src, card, say=self.q.put)
            self.q.put("Done. The card has Pico Advance %s. Next: step 2, games. Eject the card before you pull "
                       "it out." % self.ver)
            if old and old < SELF_UPDATE:
                self.q.put("This card had Pico Advance %s: do step 3 once more, so the console can install new "
                           "versions from the card by itself." % ".".join(map(str, old)))
        self.run(work)

    def choose_games(self):
        fs = filedialog.askopenfilenames(title="Games", filetypes=[("Games", "*.gba *.zip *.7z *.rar *.bin"),
                                                                   ("All files", "*")])
        if fs:
            self.games(list(fs))

    def choose_folder(self):
        d = filedialog.askdirectory(title="A games folder or the SD card")
        if d:
            self.games([d])

    def games(self, paths):
        if not paths:
            return
        card = self.card.get()
        if not card:
            messagebox.showinfo("Pico Advance Setup", "Choose the SD card first: the games are copied to it.")
            card = self.need_card()
            if not card:
                return
        force = self.force.get()

        def work():
            jobs = ml.copy_games(list(paths), card, say=self.q.put)
            ml.run(jobs, cache_dir(), force=force, say=self.q.put)
            self.q.put("Done. Eject the card. In the console, the games are then on the shelf; else put it in the "
                       "console and switch it on.")
        self.run(work)

    def lk_image(self):
        return os.path.join(self.console, "lk_pico_advance.img")

    def flash_mtk(self):
        """macOS and Linux: the bootloader through mtkclient (setup_mtk.py), its lines in the log"""
        if not messagebox.askokcancel("Pico Advance Setup", "Install Pico Advance on the console?\n\nPut the card "
                                      "in the console and switch the console off. After you click OK, wait for the line "
                                      "\"Connect the console now\", then connect it to this computer and wait until the lines "
                                      "say Done.\n\nAndroid and everything on "
                                      "the console stay. Nothing is erased."):
            return
        img = self.lk_image()
        if not os.path.isfile(img):
            messagebox.showerror("Pico Advance Setup", "The console folder is not beside this program. Extract the "
                                 "whole setup download, then open Pico Advance Setup from the extracted folder.")
            return

        def work():
            try:
                setup_mtk.install(img, self.q.put)
            except Exception as e:
                self.q.put("The install stopped: %s. A failed install can always be done again." % e)
        self.run(work)

    def flash(self, which):
        bat = os.path.join(self.console, "flash.bat")
        if which == 1:
            text = ("Install Pico Advance on the console?\n\nA black window opens. Put the card in the console, "
                    "switch the console off, then connect it to this PC within 2 minutes, and wait until the window "
                    "says Done.\n\nAndroid and everything on the console stay. Nothing is erased.")
        else:
            text = ("Put the console's original start-up program back?\n\nA black window opens. Switch the console "
                    "off, then connect it to this PC within 2 minutes, and wait until the window says Done.\n\n"
                    "Android then starts as from the factory. The card is not touched.")
        if self.flashing and self.flashing.poll() is None:   # two SP Flash Tools would fight for the port
            messagebox.showinfo("Pico Advance Setup", "The flash window is still open. Finish there first, or close it.")
            return
        if not messagebox.askokcancel("Pico Advance Setup", text):
            return
        # a console window of its own; /s takes the outer quotes off, so a path with spaces, & or ( works
        self.flashing = subprocess.Popen('cmd.exe /d /s /c ""%s" %d"' % (bat, which), cwd=self.console,
                                         creationflags=subprocess.CREATE_NEW_CONSOLE)
        self.say("The flash window is open. Follow it: the card in the console, the console off, connected within 2 "
                 "minutes, then wait for Done." if which == 1 else "The flash window is open: the original start-up program goes back.")

    def pump(self):
        try:
            while True:
                m = self.q.get_nowait()
                if m is None:
                    self.busy = False
                    for b in self.buttons:
                        b.state(["!disabled"])
                    if self.card.get():
                        self.show_card()
                else:
                    self.say(m)
        except queue.Empty:
            pass
        self.root.after(100, self.pump)


def main():
    if sys.platform == "win32":
        try:   # sharp text on a scaled screen
            import ctypes
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except Exception:
            pass
    root = TkinterDnD.Tk() if TkinterDnD else tk.Tk()
    if sys.platform == "darwin":   # Quit (Cmd+Q, the Dock) through Python, so atexit stops an install's mtkclient
        root.createcommand("::tk::mac::Quit", root.destroy)
    App(root, sys.argv[1:])
    root.mainloop()


if __name__ == "__main__":
    if sys.argv[1:2] == ["--mtk"]:   # setup_mtk.install's child: mtkclient, no window
        sys.exit(setup_mtk.child(sys.argv[2:]))
    main()
