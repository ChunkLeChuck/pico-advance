#!/usr/bin/env python3
"""Pico Advance Labels: make_labels.py with a window. Drop games (.gba, .zip, .7z, .rar), a games
folder or the SD card on it (or on the program's icon, on Windows), or choose them. With "Copy the
games to the SD card" ticked, the games are copied to the card's GBA folder (a .rar unpacked) and get
their labels there; else the labels are written beside the games, where the console reads them. CI
builds it into one program for Windows, macOS and Linux (PyInstaller); elsewhere:
python3 labels_app.py (Pillow; tkinterdnd2 for dropping on the window, optional)."""
import os, queue, sys, threading, tkinter as tk
from tkinter import filedialog, ttk

import make_labels as ml

try:
    from tkinterdnd2 import DND_FILES, TkinterDnD
except ImportError:   # no dropping on the window: the buttons, and dropping on the icon, still work
    TkinterDnD = None

FONT = "Segoe UI" if sys.platform == "win32" else "Helvetica"


def cache_dir():
    base = os.environ.get("LOCALAPPDATA") or os.path.join(os.path.expanduser("~"), ".cache")
    return os.path.join(base, "PicoAdvanceLabels")


class App:
    def __init__(self, root, paths):
        self.root, self.q, self.busy = root, queue.Queue(), False
        root.title("Pico Advance Labels")
        root.minsize(600, 460)
        f = ttk.Frame(root, padding=12)
        f.pack(fill="both", expand=True)
        self.drop = tk.Label(f, text="Drop games (.gba, .zip, .7z, .rar), a games folder or the SD card here",
                             relief="groove", height=4, font=(FONT, 12))
        self.drop.pack(fill="x")
        card = ttk.Frame(f)
        card.pack(fill="x", pady=(8, 0))
        self.copy, self.card = tk.BooleanVar(value=False), tk.StringVar(value="")
        ttk.Checkbutton(card, text="Copy the games to the SD card:", variable=self.copy,
                        command=self.copy_ticked).pack(side="left")
        ttk.Label(card, textvariable=self.card).pack(side="left", padx=6)
        row = ttk.Frame(f)
        row.pack(fill="x", pady=8)
        self.buttons = [ttk.Button(card, text="Choose the SD card...", command=self.choose_card),
                        ttk.Button(row, text="Choose games...", command=self.choose_games),
                        ttk.Button(row, text="Choose a folder...", command=self.choose_folder)]
        self.buttons[0].pack(side="right")
        for b in self.buttons[1:]:
            b.pack(side="left", padx=(0, 8))
        self.force = tk.BooleanVar(value=False)
        ttk.Checkbutton(row, text="Make labels again (replace the ones there)", variable=self.force).pack(side="left", padx=4)
        box = ttk.Frame(f)
        box.pack(fill="both", expand=True)
        self.log = tk.Text(box, height=14, wrap="word", state="disabled", font=(FONT, 10))
        bar = ttk.Scrollbar(box, command=self.log.yview)
        self.log.configure(yscrollcommand=bar.set)
        bar.pack(side="right", fill="y")
        self.log.pack(side="left", fill="both", expand=True)
        ttk.Label(f, text="Label scans from slot's art server (github.com/slot-cfw/slot), found by each "
                          "game's checksum, so file names do not matter.", wraplength=560,
                  foreground="#555").pack(fill="x", pady=(8, 0))
        if TkinterDnD:
            self.drop.drop_target_register(DND_FILES)
            self.drop.dnd_bind("<<Drop>>", lambda e: self.start(root.tk.splitlist(e.data)))
        else:
            self.drop.configure(text="Choose games, a games folder or the SD card")
        self.say("Drop the SD card: its games get their labels. Drop games or a folder of games: they get "
                 "their labels where they are, or, with \"Copy the games to the SD card\" ticked, they are "
                 "copied to the card (into roms/gba) with their labels. A .rar is unpacked on the way, as "
                 "the console reads .gba, .zip and .7z. A GBA BIOS among them goes to bios/gba_bios.bin.")
        root.after(100, self.pump)
        if paths:
            root.after(200, lambda: self.start(paths))

    def say(self, text):
        self.log.configure(state="normal")
        self.log.insert("end", text + "\n")
        self.log.see("end")
        self.log.configure(state="disabled")

    def choose_card(self):
        d = filedialog.askdirectory(title="The SD card")
        if d:
            self.card.set(os.path.normpath(d))
            self.copy.set(True)

    def copy_ticked(self):
        if self.copy.get() and not self.card.get():
            self.choose_card()
            self.copy.set(bool(self.card.get()))

    def choose_games(self):
        fs = filedialog.askopenfilenames(title="Games", filetypes=[("Games", "*.gba *.zip *.7z *.rar *.bin"),
                                                                   ("All files", "*")])
        if fs:
            self.start(list(fs))

    def choose_folder(self):
        d = filedialog.askdirectory(title="A games folder or the SD card")
        if d:
            self.start([d])

    def start(self, paths):
        if self.busy or not paths:
            return
        self.busy = True
        for b in self.buttons:
            b.state(["disabled"])
        card = self.card.get() if self.copy.get() else ""
        threading.Thread(target=self.work, args=(list(paths), card, self.force.get()), daemon=True).start()

    def work(self, paths, card, force):
        try:
            jobs = ml.copy_games(paths, card, say=self.q.put) if card else ml.jobs_here(paths)
            made, kept, missed = ml.run(jobs, cache_dir(), force=force, say=self.q.put)
            self.q.put("Done. Put the SD card back in the console." if made or card else "Done.")
        except Exception as e:   # a folder that cannot be written, the card full...
            self.q.put("Stopped: %s" % e)
        self.q.put(None)

    def pump(self):
        try:
            while True:
                m = self.q.get_nowait()
                if m is None:
                    self.busy = False
                    for b in self.buttons:
                        b.state(["!disabled"])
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
    App(root, sys.argv[1:])
    root.mainloop()


if __name__ == "__main__":
    main()
