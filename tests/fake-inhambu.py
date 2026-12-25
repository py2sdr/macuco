#!/usr/bin/env python3
# Author: Edson Pereira (PY2SDR).
# fake-inhambu.py -- a stand-in for the Inhambu transmitter's firmware
# (~/Projects/Inhambu) on a pseudo-terminal, for tests/inhambu.sh. It answers
# F, symbol lines and A as the firmware does, without real-time keying (TX end
# follows 0.1 s after Accepted), and logs every line it receives.
#
#   fake-inhambu.py PATHFILE LOGFILE [--reject-freq]
#
# Writes the pseudo-terminal's path to PATHFILE, then serves until killed.
# --reject-freq answers every F as the firmware does outside the bands.
import os
import sys
import time
import tty


def main():
    path_file, log_file = sys.argv[1], sys.argv[2]
    reject = "--reject-freq" in sys.argv[3:]
    master, slave = os.openpty()
    tty.setraw(slave)  # no echo, no line editing: bytes pass as they are
    with open(path_file, "w") as f:
        f.write(os.ttyname(slave))
    log = open(log_file, "w", buffering=1)
    center = 7044500
    buf = b""

    def reply(text):
        os.write(master, (text + "\n").encode())

    while True:
        buf += os.read(master, 4096)
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            line = raw.decode(errors="replace").strip()
            if not line:
                continue
            log.write(line + "\n")
            if line[0] in "Ff":
                if len(line) == 1:
                    reply("[FREQ] %d Hz (40 m, MS 106, VCO 746717 kHz)" % center)
                elif reject:
                    reply("[FREQ] Rejected: %s Hz is not inside an HF amateur band "
                          "(200 Hz edge guard)" % line[1:])
                else:
                    center = int(line[1:])
                    reply("[FREQ] %d Hz (40 m, MS 106, VCO 746823 kHz)" % center)
            elif line[0] in "Xx":
                reply("[XTAL] 25002935 Hz")
            elif line in ("A", "a"):
                reply("[4GFSK] Not transmitting")
            else:
                n = sum(1 for c in line if c in "Cc0123")
                reply("[4GFSK] Accepted %d" % n)
                time.sleep(0.1)
                reply("[4GFSK] TX end (overruns 0)")


if __name__ == "__main__":
    main()
