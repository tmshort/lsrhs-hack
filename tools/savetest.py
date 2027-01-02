#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Save/restore round trip: play, save with S, restart (restores), compare status lines, keep playing."""
import os, pty, sys, time, select, re, shutil, signal, random
import pyte   # needs the tools virtualenv: .venv/bin/python tools/savetest.py
binp = sys.argv[1] if len(sys.argv) > 1 else "./hack"
seed = int(sys.argv[2]) if len(sys.argv) > 2 else 1
d = os.getcwd() + "/run/save_%d" % seed
shutil.rmtree(d, ignore_errors=True); os.makedirs(d); shutil.copy("data/moves", d + "/moves")

def try_again():
    """The hero died (or left) before the save.  Every game is different (the clock seeds it), so play another one, a few times."""
    n = int(os.environ.get("SAVETEST_TRY", "1"))
    if n >= 8:
        sys.exit("FAILED: %d games ended before they could be saved" % n)
    print("the game ended before it could be saved: trying another one", flush=True)
    os.environ["SAVETEST_TRY"] = str(n + 1)
    os.execv(sys.executable, [sys.executable] + sys.argv)

def session(keys, wait_exit=False, nrand=0):
    pid, fd = pty.fork()
    if pid == 0:
        os.environ.update(TERM="xterm", HACKDIR=d, HACK_CHARSET="ascii")
        os.execv(binp, [binp])
    import fcntl, termios, struct
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 25, 80, 0, 0))
    out = b""
    def drain(t=0.1):
        nonlocal out
        while True:
            r, _, _ = select.select([fd], [], [], t)
            if not r: return
            try: x = os.read(fd, 65536)
            except OSError: return
            if not x: return
            out += x
    drain(0.5)
    for k in keys:
        os.write(fd, k.encode()); drain(0.05)
    random.seed(seed)
    for _ in range(nrand):
        os.write(fd, random.choice("hjklyubn").encode()); drain(0.01)
    status = "alive"
    if wait_exit:
        time.sleep(0.5); drain(0.3)
        p, st = os.waitpid(pid, os.WNOHANG)
        status = st if p else "alive"
    if status == "alive":
        os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0)
    return out, status

def top_line(raw):
    """The message line (row 0) as it is on the screen."""
    scr = pyte.Screen(80, 25); pyte.ByteStream(scr).feed(raw)
    return scr.display[0].strip()

def last_status(raw):
    """The status line as it is on the screen: bot() redraws only the fields that changed, so the last
    complete line in the byte stream can be stale.  Render the stream with a terminal emulator instead."""
    scr = pyte.Screen(80, 25); pyte.ByteStream(scr).feed(raw)
    m = re.search(r"Level \d+\s+Gold \d+\s+Hp\s+-?\d+\(\d+\)\s+Ac\s+-?\d+\s+Str\s+\d+\s+Exp\s+\d+/\d+", scr.display[24])
    return m.group(0) if m else None

t1, s1 = session(["Q\r"], nrand=40)
st1 = last_status(t1)
# now save in a fresh session continuing is impossible (state is in the process), so do it in one go:
t1, s1 = session(["Q\r"], wait_exit=False, nrand=0)
# one session: move, remember status, save
pid, fd = pty.fork()
if pid == 0:
    os.environ.update(TERM="xterm", HACKDIR=d, HACK_CHARSET="ascii")
    os.execv(binp, [binp])
import fcntl, termios, struct
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 25, 80, 0, 0))
out = b""
def drain(t=0.1):
    global out
    while True:
        r, _, _ = select.select([fd], [], [], t)
        if not r: return
        try: x = os.read(fd, 65536)
        except OSError: return
        if not x: return
        out += x
drain(0.5)
def send(b):
    try:
        os.write(fd, b); return True
    except OSError:
        return False
os.write(fd, b"Q\r"); drain(0.5)
random.seed(seed)
for _ in range(30):
    if not send(random.choice("hjklyubn").encode()): break
    drain(0.02)
drain(0.5)                       # let the game finish the last move
for _ in range(5):               # clear a pending --More--
    shown = pyte.Screen(80, 25); pyte.ByteStream(shown).feed(out)
    if "--More--" not in shown.display[0]: break
    send(b" "); drain(0.3)
before = last_status(out)
send(b"%"); drain(0.4)                                   # "You are ... hungry": reads the hunger timer
hunger_before = top_line(out)
if not send(b"S"):
    try_again()
drain(0.8)
time.sleep(0.3); drain(0.3)
p, st = os.waitpid(pid, os.WNOHANG)
files = sorted(os.listdir(d))
print("before save :", before)
print("save exit   :", st if p else "still running", "| files:", files)
if not p:
    os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0)
    sys.exit("save did not exit")
if "hack.sav" not in files and "hack.lst" in files:      # a score, no save: the game was over
    try_again()
t2, s2 = session(["%"], wait_exit=False)
after = last_status(t2)
hunger_after = top_line(t2)
print("after restore:", after)
print("hack.sav removed after restore:", not os.path.exists(d + "/hack.sav"))
print("hunger      : before %r, after restore %r" % (hunger_before, hunger_after))
ok = bool(before) and before == after and hunger_before == hunger_after
print("MATCH" if ok else "MISMATCH")
t3, s3 = session([], wait_exit=False, nrand=0)  # fresh: no sav -> new game prompt
sys.exit(0 if ok else 1)          # make check-save needs a MATCH
