#!/usr/bin/env python3
"""Pico Advance Labels: make_labels.py with a window. Drop the games folder or the SD card on it (or
on the program's icon), or choose it; the labels are written beside the games, where the console
reads them. CI builds it into one Windows program (PicoAdvanceLabels.exe, PyInstaller); elsewhere:
python3 labels_app.py (Pillow; tkinterdnd2 for dropping on the window, optional)."""
import os, queue, sys, threading, tkinter as tk
from tkinter import filedialog, ttk

import make_labels as ml

try:
    from tkinterdnd2 import DND_FILES, TkinterDnD
except ImportError:   # no dropping on the window: the button, and dropping on the icon, still work
    TkinterDnD = None


def cache_dir():
    base = os.environ.get("LOCALAPPDATA") or os.path.join(os.path.expanduser("~"), ".cache")
    return os.path.join(base, "PicoAdvanceLabels")


class App:
    def __init__(self, root, paths):
        self.root, self.q, self.busy = root, queue.Queue(), False
        root.title("Pico Advance Labels")
        root.minsize(560, 420)
        f = ttk.Frame(root, padding=12)
        f.pack(fill="both", expand=True)
        self.drop = tk.Label(f, text="Drop your games folder or the SD card here", relief="groove",
                             height=4, font=("Segoe UI", 12))
        self.drop.pack(fill="x")
        row = ttk.Frame(f)
        row.pack(fill="x", pady=8)
        self.pick = ttk.Button(row, text="Choose a folder...", command=self.choose)
        self.pick.pack(side="left")
        self.force = tk.BooleanVar(value=False)
        ttk.Checkbutton(row, text="Make labels again (replace the ones there)", variable=self.force).pack(side="left", padx=12)
        box = ttk.Frame(f)
        box.pack(fill="both", expand=True)
        self.log = tk.Text(box, height=14, wrap="word", state="disabled", font=("Segoe UI", 10))
        bar = ttk.Scrollbar(box, command=self.log.yview)
        self.log.configure(yscrollcommand=bar.set)
        bar.pack(side="right", fill="y")
        self.log.pack(side="left", fill="both", expand=True)
        ttk.Label(f, text="Label scans from slot's art server (github.com/slot-cfw/slot), found by each "
                          "game's checksum, so file names do not matter.", wraplength=520,
                  foreground="#555").pack(fill="x", pady=(8, 0))
        if TkinterDnD:
            self.drop.drop_target_register(DND_FILES)
            self.drop.dnd_bind("<<Drop>>", lambda e: self.start(root.tk.splitlist(e.data)))
        else:
            self.drop.configure(text="Choose your games folder or the SD card")
        self.say("Pick the folder with your .gba (or .zip) games, or the whole SD card. "
                 "The labels go into its boxart folder, where Pico Advance finds them.")
        root.after(100, self.pump)
        if paths:
            root.after(200, lambda: self.start(paths))

    def say(self, text):
        self.log.configure(state="normal")
        self.log.insert("end", text + "\n")
        self.log.see("end")
        self.log.configure(state="disabled")

    def choose(self):
        d = filedialog.askdirectory(title="The games folder or the SD card")
        if d:
            self.start([d])

    def start(self, paths):
        if self.busy:
            return
        folders = []
        for p in paths:
            p = p if os.path.isdir(p) else os.path.dirname(p)   # a game dropped: its folder
            for d in ml.game_folders(p):
                if d not in folders:
                    folders.append(d)
        if not folders:
            return
        self.busy = True
        self.pick.state(["disabled"])
        threading.Thread(target=self.work, args=(folders, self.force.get()), daemon=True).start()

    def work(self, folders, force):
        try:
            made, kept, missed = ml.run(folders, cache_dir(), force=force, say=self.q.put)
            self.q.put("Done. Put the SD card back in the console." if made else "Done.")
        except Exception as e:   # a folder that cannot be written, the disk full...
            self.q.put("Stopped: %s" % e)
        self.q.put(None)

    def pump(self):
        try:
            while True:
                m = self.q.get_nowait()
                if m is None:
                    self.busy = False
                    self.pick.state(["!disabled"])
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
