"""Checks the Infinite Health cheat when it is on at boot (set in shipofharkinian.json).

Ship of Harkinian registers a cheat's frame hook when its CVar is read at boot (or
when the Cheats menu flips it), so a cheat has to be in the config before launch to
be live. Control run (cheat off) saw health fall 224 -> 207 in the fire at 0x165.
"""
import re
import socket
import sys
import time

PORT = 28765


def connect():
    deadline = time.time() + 90
    while time.time() < deadline:
        try:
            connection = socket.create_connection(("127.0.0.1", PORT), timeout=5)
            return connection.makefile("rw")
        except OSError:
            time.sleep(2)
    raise SystemExit("console never came up")


stream = connect()


def ask(command, wait=0.0):
    stream.write(command + "\n")
    stream.flush()
    reply = stream.readline().strip()
    if wait:
        time.sleep(wait)
    return reply


def dask(command, wait=0.0):
    return ask("diorama " + command, wait)


def hands():
    reply = dask("hands")
    link = [float(v) for v in re.search(r"link=(\S+)", reply)[1].split(",")]
    fields = {k: int(v) for k, v in re.findall(r"(held|rupees|health|room)=(-?\d+)", reply)}
    return link, fields, reply


def at(kind, *point):
    return dask(f"{kind} " + " ".join(f"{p:.1f}" if isinstance(p, float) else str(p) for p in point))


failures = 0


def check(passed, what, detail=""):
    global failures
    failures += not passed
    print("PASS" if passed else "FAIL", what, detail)


print("ping ->", ask("ping"))
print("cheat at boot ->", ask("cvar gCheats.InfiniteHealth"))
check(ask("cvar gCheats.InfiniteHealth") == "ok gCheats.InfiniteHealth=1", "Infinite Health is on from the config")
print(dask("on"), dask("nohand"), dask("zoom 1"), dask("warp 165"))
time.sleep(6)
link, before, reply = hands()
print("at the fire:", reply)
at("pinchat", 9, link[0], link[1] + 40, link[2])
time.sleep(0.4)
at("pinchat", 9, link[0], link[1] + 140, link[2] - 400)
time.sleep(1)
dask("release 9")
low = before["health"]
samples = []
end = time.time() + 8
while time.time() < end:
    time.sleep(0.4)
    _, now, _ = hands()
    samples.append(now["health"])
    low = min(low, now["health"])
print("health samples:", samples)
check(low == before["health"] and low >= 224, "health holds at full in the fire with Infinite Health on",
      f"{before['health']} -> {low}")
dask("warp cd")
print("cheat off ->", ask("cvar gCheats.InfiniteHealth 0"))
print("failures", failures)
sys.exit(1 if failures else 0)
