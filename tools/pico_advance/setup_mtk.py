#!/usr/bin/env python3
"""Pico Advance Setup's console step on macOS and Linux. EXPERIMENTAL: not yet tried on a console.

mtkclient (github.com/bkerler/mtkclient, GPLv3; the setup build pins one commit) writes the
bootloader image to lk_a and lk_b, reads both back in the same connection, then restarts the
console. mtkclient does not check its writes and ends with exit code 0 after a failed one, so the
byte-for-byte compare here is the only proof of the install.

Linux: mtkclient talks to the console through libusb; a udev rule (asked for once, through
pkexec) lets a user without root open it. macOS: no libusb, so the console's USB serial port
(mtkclient's --serialport), with the preloader's waiting bytes drained before the handshake
(mtkclient issue 458).

mtkclient runs in a child process, the setup program itself with --mtk first (setup_app.py),
because it ends with sys.exit and waits for the console without a time limit."""
import atexit, ctypes.util, os, shutil, signal, subprocess, sys, tempfile, threading, time

RULE_FILE = "/etc/udev/rules.d/52-pico-advance-mtk.rules"
RULE = ('SUBSYSTEM=="usb", ATTR{idVendor}=="0e8d", MODE="0666", TAG+="uaccess", '
        'ENV{ID_MM_DEVICE_IGNORE}="1"')   # MediaTek's USB ID; ModemManager leaves the port alone
WAIT_LIMIT = 600   # seconds to wait for the console
WORK_LIMIT = 300   # seconds for the write, the read-back and the restart once it answers
_running = set()   # mtkclient children: stopped when the setup closes


def _stop(p):
    """a child and what it started (a Linux one-file program is two processes): SIGTERM to its
    group, SIGKILL after 5 s"""
    if p.poll() is not None:
        return
    try:
        os.killpg(p.pid, signal.SIGTERM)
        p.wait(5)
    except Exception:
        try:
            os.killpg(p.pid, signal.SIGKILL)
        except Exception:
            pass


atexit.register(lambda: [_stop(p) for p in list(_running)])


def child(argv):
    """`PicoAdvanceSetup --mtk <mtkclient's arguments>`: mtkclient's command line in this process;
    returns its exit code"""
    import types
    try:   # each line to the setup's log as it comes (stdout to a pipe is block-buffered)
        sys.stdout.reconfigure(line_buffering=True)
    except Exception:
        pass
    sys.modules.setdefault("mfusepy", types.ModuleType("mfusepy"))   # no FUSE library: only mtkclient's fs command is lost
    from mtkclient.Library import Port as port_mod
    handshake = port_mod.Port.run_serial_handshake

    def drained(self):   # the preloader's "READY" bytes out of the way first (serial port only)
        dev = getattr(self.cdc, "device", None)
        try:
            for _ in range(5):
                n = dev.in_waiting if dev is not None else 0
                if not n:
                    break
                dev.read(n)
                time.sleep(0.02)
        except Exception:
            pass
        return handshake(self)
    port_mod.Port.run_serial_handshake = drained
    from mtkclient import mtk
    sys.argv = ["mtk"] + list(argv)
    if "--help" not in argv:   # ready to poll: only now does a console plugged in get seen
        print("Connect the console now: switched off, with a cable that carries data. If nothing happens within "
              "a minute, unplug it, wait until its screen is dark, then connect it again.", flush=True)
    try:
        return mtk.main() or 0
    except SystemExit as e:
        return e.code if isinstance(e.code, int) else (0 if e.code is None else 1)


def _self_command():
    if getattr(sys, "frozen", False):
        return [sys.executable]
    return [sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "setup_app.py")]


def linux_rule_ready():
    """this setup's udev rule is installed (other packages' rules with MediaTek's ID, libmtp's or
    ModemManager's, do not give a user the console's preloader port)"""
    try:
        with open(RULE_FILE, encoding="utf-8", errors="replace") as f:
            return RULE in f.read()
    except OSError:
        return False


TRIGGER = "udevadm control --reload-rules && udevadm trigger --subsystem-match=usb --attr-match=idVendor=0e8d"


def linux_add_rule(say):
    """the udev rule through pkexec (a password box of the system); True when it is there after"""
    if not shutil.which("pkexec"):
        say("This computer has no pkexec. In a terminal, run these two lines, then try again:")
        say("  echo '%s' | sudo tee %s" % (RULE, RULE_FILE))
        say("  sudo sh -c '%s'" % TRIGGER)
        return False
    say("Linux needs a permission rule for the console's USB port, once. Your system asks for your password.")
    r = subprocess.run(["pkexec", "sh", "-c", "printf '%%s\\n' '%s' > %s && %s" % (RULE, RULE_FILE, TRIGGER)],
                       capture_output=True, text=True)
    if r.returncode != 0 or not linux_rule_ready():
        say("The rule was not added (%s). Try again, or add it in a terminal:" % (r.stderr.strip() or r.returncode))
        say("  echo '%s' | sudo tee %s" % (RULE, RULE_FILE))
        return False
    return True


def install(image, say):
    """the bootloader image onto lk_a and lk_b, both read back and compared; True when both match.
    say(text) gets each line of mtkclient's output and the result."""
    linux = sys.platform.startswith("linux")
    if linux and not ctypes.util.find_library("usb-1.0"):
        say("libusb is missing. Install it (for example: sudo apt install libusb-1.0-0), then try again.")
        return False
    if linux and not linux_rule_ready() and not linux_add_rule(say):
        return False
    with open(image, "rb") as f:
        want = f.read()
    base = tempfile.gettempdir()
    tmp = tempfile.mkdtemp(prefix="pico-advance-", dir=base if " " not in base else "/tmp")
    try:
        img, a, b = (os.path.join(tmp, n) for n in ("lk.img", "lk_a.bin", "lk_b.bin"))
        shutil.copyfile(image, img)   # (mtkclient's multi splits its commands at spaces: a path without any)
        args = ["--mtk"] + (["--serialport", "DETECT"] if sys.platform == "darwin" else []) + \
               ["multi", "w lk_a,lk_b %s,%s;r lk_a,lk_b %s,%s;reset" % (img, img, a, b)]
        say("Starting mtkclient. Do not plug in the console yet.")
        p = subprocess.Popen(_self_command() + args, cwd=tmp, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True, errors="replace", bufsize=1, start_new_session=True)
        _running.add(p)
        limit = [time.time() + WAIT_LIMIT]

        def watch():
            while p.poll() is None:
                if time.time() > limit[0]:
                    say("No answer from the console in time: stopped.")
                    _stop(p)
                    return
                time.sleep(1)
        threading.Thread(target=watch, daemon=True).start()
        shown = 0.0
        try:
            for line in p.stdout:
                s = line.strip()
                if not s or set(s) <= {"."}:   # (the wait's rows of dots)
                    continue
                if any(w in s.lower() for w in ("device detected", "handshake successful", "preloader-mode")):
                    limit[0] = time.time() + WORK_LIMIT   # it answers: time for the write, not for waiting
                if "%" in s:   # a progress line, again at each step: one each 2 s
                    if time.time() - shown < 2:
                        continue
                    shown = time.time()
                say(s)
            p.wait()
        finally:
            _running.discard(p)
        for name, path in (("lk_a", a), ("lk_b", b)):
            try:
                with open(path, "rb") as f:
                    got = f.read(len(want))
            except OSError:
                got = b""
            if got != want:
                say("The install was NOT confirmed: %s %s. Keep the console connected or run the install again; "
                    "a failed install can always be done again." % (name, "was not read back" if not got else
                                                                    "differs from the image"))
                return False
        say("Done: lk_a and lk_b were written, read back and match the image. Unplug the console.")
        return True
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
