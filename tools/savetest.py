#!/usr/bin/env python3
"""Save/restore round trip: play, save with S, restart (restores), compare status lines, keep playing."""
import os, pty, sys, time, select, re, shutil, signal, random
binp = sys.argv[1] if len(sys.argv) > 1 else "./hack"
seed = int(sys.argv[2]) if len(sys.argv) > 2 else 1
d = os.getcwd() + "/run/save_%d" % seed
shutil.rmtree(d, ignore_errors=True); os.makedirs(d); shutil.copy("run/moves", d + "/moves")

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
    txt = re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]", b"", out).decode("latin1")
    return txt, status

def last_status(txt):
    m = re.findall(r"Level \d+\s+Gold \d+\s+Hp\s+\d+\(\d+\)\s+Ac\s+-?\d+\s+Str\s+\d+\s+Exp\s+\d+/\d+", txt)
    return m[-1] if m else None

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
os.write(fd, b"Q\r"); drain(0.5)
random.seed(seed)
for _ in range(30):
    os.write(fd, random.choice("hjklyubn").encode()); drain(0.02)
before = last_status(re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]", b"", out).decode("latin1"))
os.write(fd, b"S"); drain(0.8)
time.sleep(0.3); drain(0.3)
p, st = os.waitpid(pid, os.WNOHANG)
files = sorted(os.listdir(d))
print("before save :", before)
print("save exit   :", st if p else "still running", "| files:", files)
if not p:
    os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0)
    sys.exit("save did not exit")
t2, s2 = session([], wait_exit=False)
after = last_status(t2)
print("after restore:", after)
print("hack.sav removed after restore:", not os.path.exists(d + "/hack.sav"))
print("MATCH" if before and before == after else "MISMATCH")
t3, s3 = session([], wait_exit=False, nrand=0)  # fresh: no sav -> new game prompt
