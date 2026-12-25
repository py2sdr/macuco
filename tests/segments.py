#!/usr/bin/env python3
# Author: Edson Pereira (PY2SDR).
"""segments -- missed frames, QSTs and "did you copy?", tested end to end.

Runs two or three Macucos with no windows (Qt offscreen), linked in real time
through tests/link.py, and plays their operators through each one's --control
FIFO. The link decodes every transmission with ep4v2's rx, so a scenario can
lose a given frame or burst for a given receiver (a hole) and watch what each
station does about it. Each scenario waits for --debug lines, with a timeout,
and prints PASS or FAIL; the run exits 1 if any check failed.

Scenarios (A = W1ABC, B = PY2SDR, C = PY3XY; ep4v2 docs/segments-design.md):
  smoke  A sends B a one-frame message; it is lost. A is not repeating (no
         automatic repeats): it marks the frame not confirmed; A's operator
         resends it; B receives it, A gets the ACK.
  gap    A sends B 3 messages; the 2nd is lost. B finds the gap when the
         3rd arrives, requests it and gets it.
  copied A sends B a message; B's ACK is lost. A asks "did you copy?" (QRY);
         B answers with an ACK; A does not resend.
  missing A sends B a message; it is lost. A asks with a QRY; B answers with
         a REQ; A resends it; B receives it, A gets the ACK.
  noanswer A's QRY is lost: A shows no answer.
  qst    A sends a 3-segment QST; the 2nd is lost for B and for C. Both
         request it; A merges the requests and resends it once.
  qstend A sends a 3-segment QST; the last is lost for B. B marks the end
         missing after the wait (71 s), requests it, A resends what exists.

Directed messages are one frame; only QSTs have segments.

Nothing reaches a sound card: each Macuco transmits into a FIFO (--tx-file
--tx-realtime) and runs with temporary settings. The channel is clean by
default (no noise, no fading), so the only losses are the scenario's;
--type/--snr add a channel as in two-stations.py. A scenario takes 1-4 minutes.

Usage: tests/segments.py [--type TYPE] [--snr DB] [--timeout S] [--macuco PATH]
                         [--rx PATH] [SCENARIO ...]
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time

import numpy as np

from link import FS, PRESETS, TX_POWER, Channel, Stream, prefix_output, read_tx, say

STATIONS = {"A": ("W1ABC", "FN31pr"), "B": ("PY2SDR", "GG56tv"), "C": ("PY3XY", "GG66ra")}

# The --debug lines the scenarios wait for. The first four are printed today;
# the others are the contract for the 2.0 receiving and request code.
LINES = {
    # sender
    "noack": r"FRAME {src}->{dst} seq={seq}: no ACK",
    "acked": r"FRAME {src}->{dst} seq={seq}: ACK from {dst}",
    "ended": r"FRAME {src}->{dst} seq={seq}: (ACK from|no ACK)",
    "msg_end": r"message to {dst} seq={first}\.\.\d+: ",
    # receiver, a frame as received
    "frame": r'{src}->{dst} seq={seq} \S+ "{text}"',
    # receiver: missing frames found (last "?" when the end is missing)
    "missing": r"missing {src}->{dst} seq={first}\.\.{last}",
    # receiver: a message complete, its whole text
    "complete": r'message {src}->{dst} id={id}: complete "{text}"',
    # requester: the REQ burst sent
    "req_sent": r"REQ sent {src}->{dst} base={base} qst={qst} mask={mask}",
    # sender: a REQ received, and each frame resent
    "req_rx": r"REQ from {src} base={base} qst={qst} mask=[0-9a-f]{{8}}",
    "resend": r"resend {src}->{dst} seq={seq}",
    # "did you copy?": the sender's QRY and its result; the receiver's answer
    "qry_sent": r"QRY sent {src}->{dst} seq={seq}",
    "qry_result": r"QRY {src}->{dst} seq={seq}: {result}",
    "qry_answer": r"QRY from {src} seq={seq}: {result}",
}


def line(kind, **kw):
    """The regex for a LINES entry; text values are escaped."""
    return LINES[kind].format(**{k: re.escape(str(v)) if k == "text" else v for k, v in kw.items()})


def long_text(n=300):
    """n bytes of numbered words, so each segment's text can be told apart."""
    words, i = [], 0
    while len(" ".join(words)) < n:
        i += 1
        words.append(f"w{i:03d}")
    return " ".join(words)[:n].rstrip()


class Station:
    """One Macuco, its output lines and its control FIFO."""

    def __init__(self, key, macuco, tmp, sigma, seed, conf=""):
        self.key = key
        self.call, self.grid = STATIONS[key]
        self.lines = []
        self.cond = threading.Condition()
        self.tx_fifo = os.path.join(tmp, f"tx-{self.call}")
        ctl = os.path.join(tmp, f"ctl-{self.call}")
        os.mkfifo(self.tx_fifo)
        os.mkfifo(ctl)
        self.tx_fd = os.open(self.tx_fifo, os.O_RDWR)  # RDWR: never sees EOF
        self.ctl_fd = os.open(ctl, os.O_RDWR)
        if conf:  # settings for this scenario, in the station's own config
            d = os.path.join(tmp, f"config-{self.call}", "macuco")
            os.makedirs(d, exist_ok=True)
            with open(os.path.join(d, "macuco.conf"), "w") as f:
                f.write(conf)
        env = dict(os.environ, QT_QPA_PLATFORM="offscreen",
                   XDG_CONFIG_HOME=os.path.join(tmp, f"config-{self.call}"),
                   XDG_DATA_HOME=os.path.join(tmp, f"data-{self.call}"))
        self.proc = subprocess.Popen(
            [macuco, "--stdin", "--call", self.call, "--grid", self.grid, "--tx-file", self.tx_fifo,
             "--tx-realtime", "--control", ctl, "--debug"],
            stdin=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        self.stream = Stream(self.proc, sigma, seed)

    def add(self, text):
        with self.cond:
            self.lines.append(text)
            self.cond.notify_all()

    def mark(self):
        with self.cond:
            return len(self.lines)

    def command(self, cmd):
        say(f"[test] {self.call} < {cmd[:70]}{'...' if len(cmd) > 70 else ''}")
        os.write(self.ctl_fd, (cmd + "\n").encode())

    def wait(self, pattern, timeout, since=0):
        """The first line from index `since` on that matches `pattern`, waiting
        up to `timeout` s; None on timeout."""
        rx = re.compile(pattern)
        end = time.monotonic() + timeout
        i = since
        with self.cond:
            while True:
                while i < len(self.lines):
                    m = rx.search(self.lines[i])
                    i += 1
                    if m:
                        return m
                left = end - time.monotonic()
                if left <= 0 or self.proc.poll() is not None:
                    return None
                self.cond.wait(left)

    def stop(self):
        if self.proc.poll() is None:
            self.command("quit")
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()


def decode(rx, x):
    """What a transmission is, from ep4v2's rx: ("frame", dst, seq),
    (burst type, dst, seq or base), or ("?", "", -1)."""
    pad = np.zeros(2 * FS, np.float32)
    out = subprocess.run([rx], input=np.concatenate([x, pad]).tobytes(), capture_output=True).stdout
    for raw in out.decode("utf-8", "replace").splitlines():
        try:
            o = json.loads(raw)
        except ValueError:
            continue
        if o.get("type") == "frame" and "header" in o and "addr" in o["header"]:
            return "frame", o["header"]["addr"]["dst"], o["header"]["seq"]
        if o.get("type") == "burst" and "field" in o:
            f = o["field"]
            name = "PING" if f["btype"] == "SOUND" else f["btype"]
            return name, f["dst"], f.get("seq", f.get("base", -1))
    return "?", "", -1


class Harness:
    """The stations of one scenario, the link between them, the drop rules and
    the results."""

    def __init__(self, keys, args, tmp, conf=""):
        self.args = args
        sigma = 0.0 if args.type == "clean" else np.sqrt(
            TX_POWER * (FS / 2) / (2500.0 * 10 ** (args.snr / 10)))
        kind = "awgn" if args.type == "clean" else args.type
        self.st = {k: Station(k, args.macuco, tmp, sigma, 10 * i + 1, conf) for i, k in enumerate(keys)}
        self.drops = []      # [sender, receiver or None, what, dst or None, seq, copies left or None]
        self.on_air = []     # (sender call, what, dst, seq)
        self.failed = 0
        self.lock = threading.Lock()
        threads = []
        for i, (k, s) in enumerate(self.st.items()):
            chans = {o: Channel(kind, 100 * i + j) for j, o in enumerate(self.st) if o != k}
            threads += [threading.Thread(target=s.stream.run, daemon=True),
                        threading.Thread(target=read_tx, daemon=True, args=(s.tx_fd, s.proc, self.on_tx(k, chans))),
                        threading.Thread(target=prefix_output, daemon=True, args=(s.proc, s.call, s.add))]
        for t in threads:
            t.start()

    def __getattr__(self, name):
        if name in STATIONS and name in self.__dict__.get("st", {}):
            return self.st[name]
        raise AttributeError(name)

    def drop(self, sender, what, seq, to=None, dst=None, copies=None):
        """Lose `sender`'s `what` ("frame", "ACK", "PING", "REQ", "QRY") with
        this seq (or REQ base), for receiver `to` (all if None), addressed to
        `dst` (any if None): its first `copies` transmissions, or all."""
        with self.lock:
            self.drops.append([sender, to, what, dst, seq, copies])

    def on_tx(self, k, chans):
        s = self.st[k]

        def handle(x):
            what, dst, seq = decode(self.args.rx, x)
            with self.lock:
                self.on_air.append((s.call, what, dst, seq))
                lost = set()
                for r in self.drops:
                    if r[0] == k and r[2] == what and r[4] == seq and (r[3] is None or r[3] == dst) and \
                            (r[5] is None or r[5] > 0):
                        lost |= set(chans) if r[1] is None else {r[1]}
                        if r[5] is not None:
                            r[5] -= 1
            for o, ch in chans.items():
                if o not in lost:
                    self.st[o].stream.schedule(ch, x)
            gone = ", ".join(self.st[o].call for o in sorted(lost))
            say(f"[link] {s.call}: {what} to {dst} seq={seq}, {len(x) / FS:.2f} s"
                + (f" -- LOST for {gone}" if gone else ""))
        return handle

    def count_on_air(self, sender, what, dst, seq):
        with self.lock:
            return sum(1 for t in self.on_air if t == (STATIONS[sender][0], what, dst, seq))

    def check(self, desc, ok):
        say(f"{'PASS' if ok else 'FAIL'}: {desc}")
        if not ok:
            self.failed += 1
        return ok

    def expect(self, key, kind, desc, since=0, **kw):
        m = self.st[key].wait(line(kind, **kw), self.args.timeout, since)
        return self.check(f"{self.st[key].call}: {desc}", m is not None)

    def stop(self):
        for s in self.st.values():
            s.stop()


# ---- Scenarios ------------------------------------------------------------
A, B, C = (STATIONS[k][0] for k in "ABC")


def smoke(h):
    h.drop("A", "frame", 0, copies=1)
    h.A.command(f"send {B} smoke test")
    if not h.expect("A", "noack", "marks the lost frame not confirmed", src=A, dst=B, seq=0):
        return
    time.sleep(3)
    h.check(f"{A}: does not repeat it by itself", h.count_on_air("A", "frame", B, 0) == 1)
    h.A.command(f"resend {B}")
    h.expect("A", "resend", "resends it when the operator asks", src=A, dst=B, seq=0) and \
        h.expect("B", "frame", "receives it", src=A, dst=B, seq=0, text="smoke test") and \
        h.expect("A", "acked", "gets the ACK", src=A, dst=B, seq=0)


def gap(h):
    msgs = ["first message", "second message, lost", "third message"]
    h.drop("A", "frame", 1, copies=1)  # a one-frame message
    for i, m in enumerate(msgs):
        h.A.command(f"send {B} {m}")
        if not h.expect("A", "ended", f"ends message {i + 1}", src=A, dst=B, seq=i):
            return
    if not h.expect("B", "missing", "finds seq 1 missing", src=A, dst=B, first=1, last=1):
        return
    h.B.command(f"request {A}")
    h.expect("B", "req_sent", "requests seq 1", src=B, dst=A, base=1, qst=0, mask="80000000") and \
        h.expect("A", "resend", "resends seq 1", src=A, dst=B, seq=1) and \
        h.expect("B", "complete", "has the second message", src=A, dst=B, id=1, text=msgs[1])


def copied(h):
    h.drop("B", "ACK", 0, copies=1)  # B's ACK to A's message; its answer to the QRY gets through
    h.A.command(f"send {B} did you get this")
    if not h.expect("A", "noack", "marks the message not confirmed (its ACK was lost)", src=A, dst=B, seq=0) or \
            not h.expect("B", "frame", "received it", src=A, dst=B, seq=0, text="did you get this"):
        return
    time.sleep(3)
    h.A.command(f"qry {B}")
    h.expect("A", "qry_sent", "asks: did you copy? (QRY)", src=A, dst=B, seq=0) and \
        h.expect("B", "qry_answer", "answers copied", src=A, seq=0, result="copied") and \
        h.expect("A", "qry_result", "gets the answer: copied", src=A, dst=B, seq=0, result="copied")
    time.sleep(5)
    h.check(f"{A}: does not resend it", h.count_on_air("A", "frame", B, 0) == 1)


def missing(h):
    h.drop("A", "frame", 0, copies=1)
    h.A.command(f"send {B} lost the first time")
    if not h.expect("A", "noack", "marks the message not confirmed", src=A, dst=B, seq=0):
        return
    time.sleep(3)
    h.A.command(f"qry {B}")
    h.expect("A", "qry_sent", "asks: did you copy? (QRY)", src=A, dst=B, seq=0) and \
        h.expect("B", "qry_answer", "answers missing (a REQ)", src=A, seq=0,
                 result="missing base=0 mask=80000000") and \
        h.expect("A", "qry_result", "gets the answer: missing", src=A, dst=B, seq=0, result="missing") and \
        h.expect("A", "resend", "resends it", src=A, dst=B, seq=0) and \
        h.expect("B", "frame", "receives it", src=A, dst=B, seq=0, text="lost the first time") and \
        h.expect("A", "acked", "gets the ACK", src=A, dst=B, seq=0)


def noanswer(h):
    h.drop("A", "frame", 0, copies=1)
    h.drop("A", "QRY", 0, copies=1)
    h.A.command(f"send {B} nobody heard")
    if not h.expect("A", "noack", "marks the message not confirmed", src=A, dst=B, seq=0):
        return
    time.sleep(3)
    h.A.command(f"qry {B}")
    h.expect("A", "qry_sent", "asks: did you copy? (QRY)", src=A, dst=B, seq=0) and \
        h.expect("A", "qry_result", "shows no answer", src=A, dst=B, seq=0, result="no answer")
    h.check(f"{A}: resends nothing by itself", h.count_on_air("A", "frame", B, 0) == 1)


def qst(h):
    text = long_text()
    h.drop("A", "frame", 1, copies=1)  # a QST segment is sent once; lost for B and C
    h.A.command(f"qst {text}")
    ok = h.expect("B", "missing", "marks QST segment 1 missing", src=A, dst="QST", first=1, last=1)
    ok = h.expect("C", "missing", "marks QST segment 1 missing", src=A, dst="QST", first=1, last=1) and ok
    if not ok:
        return
    # C asks once B's REQ is out: two requests queued at the same moment leave
    # the gate together and can collide (segments-design, open question 7).
    h.B.command(f"request {A} qst")
    if not h.expect("B", "req_sent", "requests seq 1", src=B, dst=A, base=1, qst=1, mask="80000000"):
        return
    time.sleep(3)
    h.C.command(f"request {A} qst")
    h.expect("A", "req_rx", "receives B's request", src=B, base=1, qst=1) and \
        h.expect("A", "req_rx", "receives C's request", src=C, base=1, qst=1) and \
        h.expect("A", "resend", "resends seq 1 to QST", src=A, dst="QST", seq=1) and \
        h.expect("B", "complete", "has the whole QST", src=A, dst="QST", id=0, text=text) and \
        h.expect("C", "complete", "has the whole QST", src=A, dst="QST", id=0, text=text)
    h.check(f"{A}: QST seq 1 on the air twice (once, then one merged resend)",
            h.count_on_air("A", "frame", "QST", 1) == 2)


def qstend(h):
    text = long_text()
    h.drop("A", "frame", 2, to="B", copies=1)  # the QST's last segment
    h.A.command(f"qst {text}")
    if not h.expect("B", "missing", "marks the end missing after the wait", src=A, dst="QST", first=2, last=r"\?"):
        return
    h.B.command(f"request {A} qst")
    h.expect("B", "req_sent", "requests seq 2 and after", src=B, dst=A, base=2, qst=1, mask="ffffffff") and \
        h.expect("A", "resend", "resends seq 2", src=A, dst="QST", seq=2) and \
        h.expect("B", "complete", "has the whole QST", src=A, dst="QST", id=0, text=text)
    h.check(f"{A}: resends nothing beyond seq 2", h.count_on_air("A", "frame", "QST", 3) == 0)


# keys, function, settings for the stations (macuco.conf)
SCENARIOS = {"smoke": ("AB", smoke, ""), "gap": ("AB", gap, ""), "copied": ("AB", copied, ""),
             "missing": ("AB", missing, ""), "noanswer": ("AB", noanswer, ""), "qst": ("ABC", qst, ""),
             "qstend": ("AB", qstend, "")}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("scenarios", nargs="*", metavar="SCENARIO", help=", ".join(SCENARIOS) + " (default: all)")
    ap.add_argument("--type", default="clean", choices=["clean", "awgn"] + list(PRESETS))
    ap.add_argument("--snr", type=float, default=10.0, help="dB in 2500 Hz, with --type (default 10)")
    ap.add_argument("--timeout", type=float, default=240.0, help="s to wait for each line (default 240)")
    here = os.path.dirname(os.path.abspath(__file__))
    ap.add_argument("--macuco", default=os.path.join(here, "..", "build", "macuco"))
    ap.add_argument("--rx", default=os.path.join(here, "..", "build", "ep4v2", "rx"),
                    help="ep4v2's rx from Macuco's build (the same ep4v2 as Macuco)")
    args = ap.parse_args()
    for p in (args.macuco, args.rx):
        if not os.access(p, os.X_OK):
            sys.exit(f"missing {p} (build it first)")
    names = args.scenarios or list(SCENARIOS)
    for n in names:
        if n not in SCENARIOS:
            sys.exit(f"unknown scenario '{n}'; known: {', '.join(SCENARIOS)}")

    failed = 0
    for n in names:
        keys, fn, conf = SCENARIOS[n]
        say(f"==== {n}")
        with tempfile.TemporaryDirectory() as tmp:
            h = Harness(keys, args, tmp, conf)
            try:
                fn(h)
            except KeyboardInterrupt:
                h.stop()
                raise
            h.stop()
            failed += h.failed
            say(f"==== {n}: {'FAIL' if h.failed else 'PASS'}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
