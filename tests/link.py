# Author: Edson Pereira (PY2SDR).
"""link -- the simulated HF link shared by two-stations.py and segments.py.

Each station's receive audio is a Stream: noise in real time on the station's
--stdin, plus the other stations' transmissions scheduled at their place. A
Channel applies one direction's fading (none for "awgn"). read_tx collects the
transmissions a Macuco writes to its --tx-file FIFO.
"""
import os
import select
import threading
import time

import numpy as np

FS = 8000
BLOCK = 160               # samples written per step (20 ms)
LEAD = 0.1                # s: a transmission enters the other stream this far ahead
TX_POWER = 0.5            # mean square of Macuco's transmit audio (constant envelope)
RX_GAIN = 0.1             # receive level: about -20 dB below full scale, as channelsim
GAIN_RATE = 64            # Hz, fading gains (as channelsim's gen_gain)
GAIN_SECONDS = 4 * 3600   # length of the precomputed fading processes (they wrap)

# ITU-R presets (delay spread ms, Doppler spread Hz), as in channelsim.
PRESETS = {"good": (0.5, 0.1), "moderate": (1.0, 0.5), "poor": (2.0, 1.0), "flat": (0.0, 1.0)}

out_lock = threading.Lock()


def say(line):
    with out_lock:
        print(line, flush=True)


def fading_gain(fd, rng):
    """A unit-power complex Gaussian process at GAIN_RATE Hz with a Gaussian
    Doppler spectrum, made as channelsim's gen_gain does, GAIN_SECONDS long."""
    n = GAIN_SECONDS * GAIN_RATE
    w = rng.standard_normal(n) + 1j * rng.standard_normal(n)
    sig = GAIN_RATE / (2.0 * np.pi * fd)
    half = int(4.0 * sig) + 1
    k = np.arange(-half, half + 1)
    h = np.exp(-0.5 * (k / sig) ** 2)
    h /= h.sum()
    # Circular convolution, so the process wraps without a seam.
    g = np.fft.ifft(np.fft.fft(w) * np.fft.fft(np.roll(np.pad(h, (0, n - len(h))), -half)))
    return g / np.sqrt(np.mean(np.abs(g) ** 2))


def analytic(x):
    """The analytic signal of x (FFT method)."""
    n = len(x)
    X = np.fft.fft(x)
    h = np.zeros(n)
    h[0] = 1
    if n % 2 == 0:
        h[n // 2] = 1
        h[1:n // 2] = 2
    else:
        h[1:(n + 1) // 2] = 2
    return np.fft.ifft(X * h)


class Channel:
    """One direction: fading (if any) applied to each transmission at its place
    in the receiver's timeline; the noise is added by the receiver's stream."""

    def __init__(self, kind, seed):
        rng = np.random.default_rng(seed)
        self.kind = kind
        if kind in PRESETS:
            delay_ms, fd = PRESETS[kind]
            self.delay = int(round(delay_ms * FS / 1000.0))
            self.g0 = fading_gain(fd, rng)
            self.g1 = fading_gain(fd, rng)

    def gains(self, g, start, n):
        t = (start + np.arange(n)) * GAIN_RATE / FS  # low-rate index of each sample
        i = np.floor(t).astype(np.int64)
        f = t - i
        m = len(g)
        return g[i % m] * (1 - f) + g[(i + 1) % m] * f

    def apply(self, x, start):
        if self.kind not in PRESETS:
            return x
        s = analytic(x.astype(np.float64))
        sd = np.concatenate([np.zeros(self.delay, complex), s])[: len(s)]
        a = np.sqrt(0.5)
        y = a * s * self.gains(self.g0, start, len(s)) + a * sd * self.gains(self.g1, start, len(s))
        return y.real


class Stream:
    """The receive audio of one station: noise in real time, plus the other
    station's transmissions scheduled at their place."""

    def __init__(self, proc, sigma, seed):
        self.proc = proc
        self.sigma = sigma
        self.rng = np.random.default_rng(seed)
        self.pos = 0          # samples written so far
        self.queue = []       # (start sample, samples)
        self.lock = threading.Lock()

    def schedule(self, channel, x):
        with self.lock:
            start = self.pos + int(LEAD * FS)
            self.queue.append((start, channel.apply(x, start)))
        return start

    def run(self):
        t0 = time.monotonic()
        try:
            while self.proc.poll() is None:
                blk = self.sigma * self.rng.standard_normal(BLOCK) if self.sigma > 0 else np.zeros(BLOCK)
                with self.lock:
                    a, b = self.pos, self.pos + BLOCK
                    keep = []
                    for start, sig in self.queue:
                        lo, hi = max(a, start), min(b, start + len(sig))
                        if lo < hi:
                            blk[lo - a:hi - a] += sig[lo - start:hi - start]
                        if start + len(sig) > b:
                            keep.append((start, sig))
                    self.queue = keep
                    self.pos = b
                self.proc.stdin.write((RX_GAIN * blk).astype(np.float32).tobytes())
                self.proc.stdin.flush()
                delay = t0 + self.pos / FS - time.monotonic()
                if delay > 0:
                    time.sleep(delay)
        except (BrokenPipeError, ValueError, OSError):
            pass


def read_tx(fd, proc, on_tx):
    """Collect each transmission from the FIFO (written in one go by Macuco) and
    pass its samples to on_tx(x)."""
    buf = b""
    while proc.poll() is None:
        r, _, _ = select.select([fd], [], [], 0.1)
        if r:
            buf += os.read(fd, 1 << 16)
            continue
        if len(buf) >= 4:  # nothing more for 0.1 s: the transmission is complete
            n = len(buf) // 4
            x = np.frombuffer(buf[: n * 4], dtype=np.float32)
            buf = buf[n * 4:]
            on_tx(x)


def prefix_output(proc, call, on_line=None):
    """Print each line of proc's stderr prefixed with the callsign, and pass it
    to on_line(line) if given."""
    for raw in proc.stderr:
        line = raw.decode("utf-8", "replace").rstrip()
        if line and "propagateSizeHints" not in line:
            say(f"[{call}] {line}")
            if on_line:
                on_line(line)


def waterfall_settings():
    """The [waterfall] section of the user's saved Macuco settings, or ''."""
    base = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    try:
        with open(os.path.join(base, "macuco", "macuco.conf"), encoding="utf-8") as f:
            lines = f.read().splitlines()
    except OSError:
        return ""
    out, inside = [], False
    for line in lines:
        if line.startswith("["):
            inside = line.strip() == "[waterfall]"
        if inside and line.strip():
            out.append(line)
    return "\n".join(out) + "\n" if out else ""
