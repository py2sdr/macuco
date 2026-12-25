#!/usr/bin/env python3
# Author: Edson Pereira (PY2SDR).
"""two-stations -- two Macuco windows linked through a simulated HF channel.

Starts two Macucos (default W1ABC/FN31pr and PY2SDR/GG56tv), each reading a
continuous real-time stream of noise on --stdin, and routes what each one
transmits to the other through a channel of its own (one per direction). Press
Ping or send a message in one window and watch the other receive and answer,
with the delays of real time.

Nothing reaches the sound card: each Macuco transmits into a FIFO with
--tx-file --tx-realtime (a transmission takes its own duration plus 0.5 s, as
with a sound card). Both run with temporary settings, so your saved station and
Trace logs are not touched; only your waterfall settings (palette, min, max) are
copied in, read from ~/.config/macuco/macuco.conf, and a beacon power of 20 dBm
is set so BEACON can be sent. Their --debug lines are printed here, prefixed with
the callsign, with the link's own lines.

The channel: Gaussian noise at --snr (dB in 2500 Hz, relative to the mean power
of the signal; Es/N0 = SNR + 14.0 dB) and, for --type good/moderate/poor/flat,
two-path Watterson fading with the ITU presets and the gain generator of
ep4v2's channelsim (Gaussian Doppler spectrum, 64 Hz gain rate), here running
continuously instead of over one file. The fading is not renormalized per
transmission as channelsim does per run, so each transmission sees the fade
level of its moment. --clean: no noise, no fading. --loss P loses each frame (not the bursts) for
the other station with probability P, on top of the channel, to see missing
frames and repeats more often.

Usage: tests/two-stations.py [--type TYPE] [--snr DB] [--clean] [--loss P]
                             [--seed N] [--a CALL/GRID] [--b CALL/GRID] [--macuco PATH]
Close either window (or Ctrl+C) to stop both.
"""
import argparse
import os
import signal
import subprocess
import sys
import tempfile
import threading
import time

import numpy as np

from link import FS, PRESETS, TX_POWER, Channel, Stream, prefix_output, read_tx, say, waterfall_settings


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--type", default="moderate", choices=["awgn"] + list(PRESETS))
    ap.add_argument("--snr", type=float, default=0.0, help="dB in 2500 Hz (default 0)")
    ap.add_argument("--clean", action="store_true", help="no noise, no fading")
    ap.add_argument("--loss", type=float, default=0.0, help="probability of losing each frame (default 0)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--a", default="W1ABC/FN31pr", help="first station, CALL/GRID")
    ap.add_argument("--b", default="PY2SDR/GG56tv", help="second station, CALL/GRID")
    here = os.path.dirname(os.path.abspath(__file__))
    ap.add_argument("--macuco", default=os.path.join(here, "..", "build", "macuco"))
    args = ap.parse_args()
    if not os.access(args.macuco, os.X_OK):
        sys.exit(f"missing {args.macuco} (build Macuco first)")

    # sigma^2 = Ps (fs/2) / (B snr), as channelsim.
    sigma = 0.0 if args.clean else np.sqrt(TX_POWER * (FS / 2) / (2500.0 * 10 ** (args.snr / 10)))
    kind = "awgn" if args.clean else args.type
    stations = [s.split("/") for s in (args.a, args.b)]
    wf = waterfall_settings()
    tmp = tempfile.TemporaryDirectory()
    procs, fds = [], []
    for k, (call, grid) in enumerate(stations):
        fifo = os.path.join(tmp.name, f"tx-{call}")
        os.mkfifo(fifo)
        fds.append(os.open(fifo, os.O_RDWR))  # read end; RDWR so it never sees EOF
        conf = os.path.join(tmp.name, f"config-{call}")
        os.makedirs(os.path.join(conf, "macuco"))
        with open(os.path.join(conf, "macuco", "macuco.conf"), "w", encoding="utf-8") as f:
            f.write(wf)
            f.write("[beacon]\npowerDbm=20\n")  # so BEACON can be sent (Config, Messages)
        env = dict(os.environ, XDG_CONFIG_HOME=conf, XDG_DATA_HOME=os.path.join(tmp.name, f"data-{call}"))
        procs.append(subprocess.Popen(
            [args.macuco, "--stdin", "--call", call, "--grid", grid, "--tx-file", fifo,
             "--tx-realtime", "--debug", "-geometry", f"+{40 + 700 * k}+{40 + 60 * k}"],
            stdin=subprocess.PIPE, stderr=subprocess.PIPE, env=env))

    chan = "no channel" if args.clean else f"{kind}, SNR {args.snr:g} dB (Es/N0 {args.snr + 14:g} dB)"
    if args.loss > 0:
        chan += f", {args.loss:g} of the frames lost"
    say(f"[link] {stations[0][0]} <-> {stations[1][0]}: {chan}. Close a window or Ctrl+C to stop.")
    streams = [Stream(p, sigma, args.seed * 10 + k) for k, p in enumerate(procs)]
    loss_rng = np.random.default_rng(args.seed + 1000)

    def forward(call, other, ch, stream):
        def on_tx(x):
            if len(x) > 5 * FS and loss_rng.random() < args.loss:  # a frame (14 s), not a burst (2 s)
                say(f"[link] {call} -> {other}: {len(x) / FS:.2f} s of audio -- LOST (--loss)")
                return
            start = stream.schedule(ch, x)
            say(f"[link] {call} -> {other}: {len(x) / FS:.2f} s of audio, starts at {start / FS:.1f} s "
                f"in {other}'s stream")
        return on_tx

    threads = []
    for k in (0, 1):
        o = 1 - k
        ch = Channel(kind, args.seed * 100 + k)  # direction k -> o
        threads += [threading.Thread(target=streams[k].run, daemon=True),
                    threading.Thread(target=read_tx, daemon=True,
                                     args=(fds[k], procs[k], forward(stations[k][0], stations[o][0], ch, streams[o]))),
                    threading.Thread(target=prefix_output, daemon=True, args=(procs[k], stations[k][0]))]
    for t in threads:
        t.start()

    def stop(*_):
        raise KeyboardInterrupt

    signal.signal(signal.SIGTERM, stop)  # stop both windows as for Ctrl+C
    signal.signal(signal.SIGHUP, stop)
    try:
        while all(p.poll() is None for p in procs):
            time.sleep(0.2)
    except KeyboardInterrupt:
        pass
    for p in procs:
        if p.poll() is None:
            p.terminate()
    for p in procs:
        try:
            p.wait(timeout=5)
        except subprocess.TimeoutExpired:
            p.kill()
    tmp.cleanup()


if __name__ == "__main__":
    main()
