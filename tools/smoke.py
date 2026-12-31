#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Drive ./hack in a pty with random keys; report crashes.  usage: smoke.py [binary] [nkeys] [seed]"""
import os, pty, sys, time, select, random, signal, re
binp = sys.argv[1] if len(sys.argv) > 1 else "./hack"
nkeys = int(sys.argv[2]) if len(sys.argv) > 2 else 500
seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
import string
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
mode = sys.argv[4] if len(sys.argv) > 4 else "move"
if mode == "move":
    keys = "hjklyubn" * 6 + "HJKLYUBN" + "s.i:<>" + " "
else:
    # every command key, biased to movement; '!' (shell escape) is left out, the rest of the keys would go to a shell.
    # Also arrow-key escape sequences and a few high bytes, which a real terminal can send.
    keys = string.printable[:94].replace("!", "") + "  \r\x1b" + "hjklyubn" * 10 + "\x7f\xc3\xa9"
    keys = list(keys) + ["\x1b[A", "\x1b[B", "\x1b[C", "\x1b[D"] * 4
random.seed(seed)
pid, fd = pty.fork()
if pid == 0:
    os.environ["TERM"] = "xterm"
    import shutil
    d = os.getcwd() + "/run/s%d_%s" % (seed, mode)
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d); shutil.copy(os.path.join(root, "data", "moves"), d + "/moves")
    os.environ["HACKDIR"] = d
    for _k in ("HACK_FUZZ_LEVEL", "HACK_FUZZ_HP"):
        pass
    os.execv(binp, [binp])
import fcntl, termios, struct
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 25, 80, 0, 0))
out = b""
def drain(t=0.05):
    global out
    while True:
        r, _, _ = select.select([fd], [], [], t)
        if not r: return
        try: d = os.read(fd, 65536)
        except OSError: return
        if not d: return
        out += d
drain(0.5)
random.seed(seed)
for _ in range(random.randint(0, 6)):
    try: os.write(fd, (random.choice(string.ascii_letters[:26] + "ABCDEF") + "\r").encode())
    except OSError: break                   # the game has ended
    drain(0.1)
try: os.write(fd, b"Q\r")
except OSError: pass
drain(0.5)
sent = 0
status = None
for i in range(nkeys):
    k = random.choice(keys)
    try: os.write(fd, k.encode('latin1'))
    except OSError: break
    sent += 1
    drain(0.01)
    p, st = os.waitpid(pid, os.WNOHANG)
    if p: status = st; break
if status is None:
    time.sleep(0.2); drain(0.2)
    p, st = os.waitpid(pid, os.WNOHANG)
    if p: status = st
    else:
        os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0); status = "alive"
txt = re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]", b"", out).decode("latin1")
print("sent", sent, "keys; exit status:", status)
sig = os.WTERMSIG(status) if isinstance(status, int) and os.WIFSIGNALED(status) else None
print("signal:", sig)
import re as _re
bad = sig is not None
for m in _re.finditer(r"(runtime error:[^\n]*|ERROR: AddressSanitizer[^\n]*|SUMMARY:[^\n]*|#\d+ 0x[0-9a-f]+ in [^\n]*)", txt):
    print("SAN:", m.group(0)[:200])
    bad = True
print("--- tail of output ---"); print(txt[-600:].replace("\r", ""))
sys.exit(1 if bad else 0)       # a crash or a sanitizer report fails the run (make check)
