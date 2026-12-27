#!/usr/bin/env python3
"""Pico Advance Setup: an install on one page, each part saying what it does, what happens to the
player's data and what comes next. The SD card: the release's card files onto the card, or an update
of them (setup_card.py), and games, their cart labels and a BIOS onto it (make_labels.py; drop games,
a folder or the card on the window or, on Windows, on the program's icon). Then, for a card new to
Pico Advance, the console's install (once): on Windows flash.bat in a window of its own (SP Flash
Tool); on macOS and Linux mtkclient (setup_mtk.py, experimental); for a Pico Advance card, eject it:
the console updates itself. The setup zip holds this program beside the folders sdcard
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
START = "Pico Advance %s. Choose the SD card, then follow the steps on this page."
INSTALL = ("Install Pico Advance on the console?\n\nThe card needs this version too. If it has an older one, click "
           "Cancel and update the card first.\n\n")
EJECT = ("in File Explorer, right-click its drive, then Eject" if sys.platform == "win32" else
         "in Finder, click the eject button beside it" if sys.platform == "darwin" else
         "in your file manager, click Eject")
WRAP = "465p"   # 620 pixels at 100 %: in points, so the text column grows with the screen's scaling as the font does
# the colours: Windows' own look in light mode; in dark mode (the computer's apps set to dark) these. macOS's
# own look follows its dark mode by itself: there only its own colours (None: the theme's).
LIGHT = dict(accent="#3b3fa8", muted="#5c5c5c", field="#ffffff", border="#b9b9b9")
MAC = dict(accent=None, muted=None, field=None, border=None)
BASE = 13 if sys.platform == "darwin" else 10   # the body text's size (aqua's points are pixels)
DARK = dict(bg="#202020", fg="#ececec", accent="#9da1f5", muted="#a3a3a3", field="#2c2c2c", border="#4a4a4a",
            button="#333333", hover="#404040", select="#3b3fa8")


def dark_mode():
    """Windows' "Choose your app mode" set to Dark"""
    if sys.platform != "win32":
        return False
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                            r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize") as k:
            return winreg.QueryValueEx(k, "AppsUseLightTheme")[0] == 0
    except OSError:
        return False


def style(root, dark):
    """the fonts and, in dark mode, the colours of every part; the palette in use"""
    s = ttk.Style(root)
    pal = DARK if dark else MAC if sys.platform == "darwin" else LIGHT
    if dark:
        bg, fg = pal["bg"], pal["fg"]
        s.theme_use("clam")
        s.configure(".", background=bg, foreground=fg, fieldbackground=pal["field"], bordercolor=pal["border"],
                    lightcolor=bg, darkcolor=bg, troughcolor=bg, selectbackground=pal["select"],
                    selectforeground="#ffffff", insertcolor=fg, arrowcolor=fg)
        s.configure("TButton", background=pal["button"], bordercolor=pal["border"], padding=(12, 2))
        s.map("TButton", background=[("disabled", bg), ("pressed", pal["hover"]), ("active", pal["hover"])],
              foreground=[("disabled", pal["muted"])], lightcolor=[("pressed", pal["hover"])],
              darkcolor=[("pressed", pal["hover"])])   # (clam's own maps win over configure)
        s.map("TCombobox", fieldbackground=[("readonly", pal["field"])], foreground=[("readonly", fg)],
              selectbackground=[("readonly", pal["field"])], selectforeground=[("readonly", fg)],
              background=[("readonly", pal["button"])])
        s.configure("TCheckbutton", indicatorbackground=pal["field"], indicatorforeground=fg,
                    indicatorsize=int(13 * root.winfo_fpixels("1i") / 96), upperbordercolor=pal["border"],
                    lowerbordercolor=pal["border"])
        s.map("TCheckbutton", background=[("active", bg)], indicatorbackground=[("selected", pal["select"])])
        s.configure("Vertical.TScrollbar", background=pal["button"], bordercolor=bg)
        s.map("Vertical.TScrollbar", background=[("disabled", bg), ("active", pal["hover"])])
        for k, v in (("background", pal["field"]), ("foreground", fg), ("selectBackground", pal["select"]),
                     ("selectForeground", "#ffffff")):
            root.option_add("*TCombobox*Listbox." + k, v)
        root.configure(bg=bg)
    tint = lambda c: {"foreground": c} if c else {}
    s.configure("Title.TLabel", font=(FONT, BASE + 5, "bold"))
    s.configure("Head.TLabel", font=(FONT, BASE + 1, "bold"), **tint(pal["accent"]))
    s.configure("Num.TLabel", font=(FONT, BASE, "bold"), **tint(pal["accent"]))
    s.configure("Muted.TLabel", font=(FONT, BASE - 1), **tint(pal["muted"]))
    s.configure("Go.TButton", font=(FONT, BASE, "bold"), padding=(16, 6))
    return pal


def colours(**parts):
    """a tk widget's colour options, without those the palette leaves to the theme (None)"""
    return {k: v for k, v in parts.items() if v}


def dark_title_bar(root):
    """Windows 10 and 11: the window's title bar dark too"""
    try:
        import ctypes
        root.update_idletasks()
        hwnd = ctypes.windll.user32.GetParent(root.winfo_id())
        on = ctypes.c_int(1)
        for attr in (20, 19):   # DWMWA_USE_IMMERSIVE_DARK_MODE; 19 before Windows 10 20H1
            if ctypes.windll.dwmapi.DwmSetWindowAttribute(hwnd, attr, ctypes.byref(on), 4) == 0:
                break
    except Exception:
        pass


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
        dark = dark_mode()
        self.pal = style(root, dark)
        px = root.winfo_fpixels("1i") / 96   # the screen's scaling (1 at 100 %)
        root.minsize(int(720 * px), int(690 * px))   # (a 1366 x 768 screen at 100 %: 690 + the title bar fit)
        self.card = tk.StringVar(value="")       # the card's path
        self.card_shown = tk.StringVar(value="No SD card found yet: put it in this computer")   # the list's text
        self.cards, self.combos = [], []          # the cards found (sc.find_cards), the card lists
        self.buttons = []
        self.viewed = None                        # the card the part after the games was chosen for
        outer = ttk.Frame(root, padding=12)
        outer.pack(fill="both", expand=True)
        self.build(outer)
        ttk.Label(outer, text="Progress", style="Muted.TLabel").pack(anchor="w", pady=(8, 2))
        box = ttk.Frame(outer)
        box.pack(fill="both")
        self.log = tk.Text(box, height=3, wrap="word", state="disabled", font=(FONT, BASE), relief="flat",
                           padx=8, pady=6, highlightthickness=1,
                           **colours(highlightbackground=self.pal["border"], highlightcolor=self.pal["border"],
                                     background=self.pal["field"], foreground=self.pal.get("fg")))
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
            self.say(START % self.ver)
        if dark:   # (once the pages are built: no empty window first)
            dark_title_bar(root)
        root.after(100, self.pump)
        root.after(200, self.look_for_cards)
        if paths:
            root.after(200, lambda: self.games(paths))

    # ---- the page parts ----
    def head(self, f, text):
        ttk.Label(f, text=text, style="Head.TLabel").pack(anchor="w", pady=(10, 2))

    def text(self, f, text, muted=False, pady=(0, 0)):
        ttk.Label(f, text=text, wraplength=WRAP, justify="left",
                  style="Muted.TLabel" if muted else "TLabel").pack(anchor="w", pady=pady)

    def steps(self, f, lines):
        """numbered lines, each wrapped beside its number"""
        g = ttk.Frame(f)
        g.pack(anchor="w", fill="x", pady=(2, 0))
        g.columnconfigure(1, weight=1)
        for i, line in enumerate(lines):
            ttk.Label(g, text="%d" % (i + 1), style="Num.TLabel").grid(row=i, column=0, sticky="nw", padx=(2, 10),
                                                                        pady=1)
            ttk.Label(g, text=line, wraplength="440p", justify="left").grid(row=i, column=1, sticky="w", pady=1)

    def button(self, parent, text, cmd, go=False, **pack):
        b = ttk.Button(parent, text=text, command=cmd, style="Go.TButton" if go else "TButton")
        b.pack(**pack)
        self.buttons.append(b)
        return b

    def card_row(self, f):
        """the SD card: a list of the cards found on this computer (looked for every 2 s), or any folder"""
        row = ttk.Frame(f)
        row.pack(fill="x", pady=(8, 0))
        cb = ttk.Combobox(row, state="readonly", width=48, textvariable=self.card_shown)
        cb.pack(side="left", padx=(0, 8))
        cb.bind("<<ComboboxSelected>>", lambda e, cb=cb: self.pick_card(cb.current()))
        self.combos.append(cb)
        self.button(row, "Other folder...", self.choose_card, side="left")

    def build(self, parent):
        """the one page: the card, the games, then what comes next for this card (self.view)"""
        f = ttk.Frame(parent, padding=(4, 0))
        f.pack(fill="both", expand=True)
        ttk.Label(f, text="Set up Pico Advance", style="Title.TLabel").pack(anchor="w")
        self.text(f, "Puts Pico Advance and your games on a microSD card. Nothing on the card is erased.", pady=(4, 0))
        self.head(f, "Your SD card")
        self.text(f, "Put the card in this computer, or connect a console on the shelf with a USB data cable.",
                  muted=True)
        self.card_row(f)
        self.card_state = ttk.Label(f, text="", wraplength=WRAP, justify="left")
        self.card_state.pack(anchor="w", pady=(6, 0))
        self.card_go = self.button(f, "Set up the card", self.do_card, go=True, anchor="w", pady=(8, 0))
        self.head(f, "Add games")
        self.text(f, "Drop your games or a folder of games here. They go to roms/gba on the card, each with its "
                     "cart label.")
        self.drop = tk.Label(f, text="Drop games here", height=1, pady="4p", font=(FONT, BASE + 2),
                             relief="flat" if self.pal["border"] else "groove", highlightthickness=1,
                             **colours(background=self.pal["field"], foreground=self.pal["muted"],
                                       highlightbackground=self.pal["border"]))
        self.drop.pack(fill="x", pady=(8, 0))
        row = ttk.Frame(f)
        row.pack(fill="x", pady=(8, 0))
        self.button(row, "Choose games...", self.choose_games, side="left", padx=(0, 8))
        self.button(row, "Choose a folder...", self.choose_folder, side="left", padx=(0, 12))
        self.force = tk.BooleanVar(value=False)
        ttk.Checkbutton(row, text="Make the labels again", variable=self.force).pack(side="left")
        self.text(f, "Labels come from art.slot-cfw.fyi. A GBA BIOS file dropped here goes to the bios folder.",
                  muted=True, pady=(6, 0))
        if TkinterDnD:
            self.drop.drop_target_register(DND_FILES)
            self.drop.dnd_bind("<<Drop>>", lambda e: self.games(self.root.tk.splitlist(e.data)))
        else:
            self.drop.configure(text="Choose your games with the buttons below")
        # what comes next: a card new to Pico Advance (or from 1.1.1 or older) needs the console's install
        # once; a Pico Advance card is ejected and the console updates itself (show_card chooses)
        self.first, self.later = ttk.Frame(f), ttk.Frame(f)
        self.part_install(self.first)
        self.part_later(self.later)
        self.view(True)

    def view(self, first):
        """the install part (first) or the eject-and-update part under the games"""
        (self.later if first else self.first).pack_forget()
        (self.first if first else self.later).pack(fill="x", anchor="w")

    def part_install(self, f):
        self.head(f, "Install on the console")
        self.text(f, "Once per console: writes Pico Advance's start-up program to it over USB. Android and "
                     "everything else on the console stay: nothing is unlocked or erased.")
        off = "Switch the console off: hold the power button (in Android, then tap Power off)."
        if sys.platform == "win32" and os.path.isfile(os.path.join(self.console, "flash.bat")):
            self.steps(f, ["Set up the card above, eject it (" + EJECT + ") and put it in the console.",
                           off,
                           "Click Install. A black window opens.",
                           "Within 2 minutes, connect the console to this PC with a USB data cable.",
                           "Wait for Done in that window (about 30 seconds), then unplug. The console starts on the "
                           "shelf."])
            row = ttk.Frame(f)
            row.pack(fill="x", pady=(8, 0))
            self.button(row, "Install", lambda: self.flash(1), go=True, side="left", padx=(0, 8))
            self.button(row, "Put the original back", lambda: self.flash(2), side="left")
            self.text(f, "If Android starts, the card was not in: switch the console off, put the card in, switch it "
                         "on. To undo the install: \"Put the original back\", then steps 2 and 4.", muted=True,
                      pady=(6, 0))
        elif sys.platform == "win32":
            self.text(f, "The console folder is not beside this program. Extract the whole setup zip (right-click "
                         "it, Extract All...) and open Pico Advance Setup from there.", pady=(6, 0))
        else:   # macOS, Linux (the image is looked for at the click: macOS may find the folder later)
            self.steps(f, ["Set up the card above, eject it (" + EJECT + ") and put it in the console.",
                           off,
                           "Click Install. When Progress says \"Connect the console now\", connect it to this "
                           "computer with a USB data cable." + ("" if sys.platform == "darwin" else
                                                                " Linux asks once for your password."),
                           "Wait until Progress says Done, then unplug. The console starts on the shelf."])
            self.button(f, "Install", self.flash_mtk, go=True, anchor="w", pady=(8, 0))
            self.text(f, "Not yet tried on a console: this uses mtkclient, an open-source MediaTek tool. It says "
                         "plainly if the install did not work; a Windows PC can then do it. Please report what "
                         "happened on the project's GitHub page.", muted=True, pady=(6, 0))

    def part_later(self, f):
        self.head(f, "When you are done")
        self.text(f, "If the console is connected with a USB cable: eject its drive (" + EJECT + "), then unplug "
                     "the cable. With an update on the card, the console restarts by itself to install it.")
        self.text(f, "If the card is in this computer: eject it (" + EJECT + "), put it in the console, then switch "
                     "the console on. It installs an update from the card by itself.", pady=(6, 0))
        self.text(f, "To update later: get the newest Pico Advance Setup, connect the console on the shelf with a "
                     "USB data cable, and click \"Update the card\".", muted=True, pady=(6, 0))
        row = ttk.Frame(f)
        row.pack(fill="x", pady=(8, 0))
        ttk.Label(row, text="A console without Pico Advance, or on 1.1.1 or older?").pack(side="left", padx=(0, 8))
        self.button(row, "Install on the console...", lambda: self.view(True), side="left")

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
        self.say(START % v)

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
            self.viewed = None   # (another card may come at the same path: its own part)
            self.view(True)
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
        """the chosen card's state, the button's name and, for a card just chosen, what comes after: the
        console's install for a card without Pico Advance or from 1.1.1 or older (kept after the card is
        set up), else eject and the console updates itself"""
        d = self.card.get()
        self.card_shown.set(self.card_text(d))
        k, v = sc.kind(d), sc.version(d)
        old = version_tuple(v) if k == "pico" else None
        if d != self.viewed:
            self.viewed = d
            self.view(k != "pico" or bool(old and old < SELF_UPDATE))
        if k == "pico" and v == self.ver:
            self.card_state.configure(text="This card already has Pico Advance %s. You can add games below." % v)
            self.card_go.configure(text="Set up the card again")
        elif k == "pico":
            self.card_state.configure(text="This card has Pico Advance %s. Update it to %s: your games, saves and "
                                           "settings stay.%s" % (v, self.ver or "this version",
                                           " Then install on the console once more (below): Pico Advance %s "
                                           "cannot update the console by itself." % v if old and old < SELF_UPDATE else ""))
            self.card_go.configure(text="Update the card")
        elif k == "gammaos":
            self.card_state.configure(text="This card has the GammaOS Pico menu, or a setup that stopped. Setting "
                                           "it up replaces the menu files. Games and other files stay.")
            self.card_go.configure(text="Set up the card")
        else:
            self.card_state.configure(text="This card has no Pico Advance yet.%s" %
                                           (" Its files stay." if k == "other" else ""))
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
            if old and old < SELF_UPDATE:
                self.q.put("Done: the card has Pico Advance %s." % self.ver)
                self.q.put("This card had Pico Advance %s: install on the console once more (below), so it can install "
                           "new versions from the card by itself." % ".".join(map(str, old)))
            elif update and old != version_tuple(self.ver):
                self.q.put("Done: the card has Pico Advance %s. Now eject the card: the console restarts by itself "
                           "and installs the update. (A card in this computer: put it in the console and switch it "
                           "on.)" % self.ver)
            else:
                self.q.put("Done: the card has Pico Advance %s. Now add your games, or eject the card." % self.ver)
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
            self.q.put("Done. Eject the card. If it is in the console, the new games then show on the shelf.")
        self.run(work)

    def lk_image(self):
        return os.path.join(self.console, "lk_pico_advance.img")

    def flash_mtk(self):
        """macOS and Linux: the bootloader through mtkclient (setup_mtk.py), its lines in the log"""
        if not messagebox.askokcancel("Pico Advance Setup", INSTALL + "Put the card "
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
            text = (INSTALL + "A black window opens. Put the card in the console, "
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
