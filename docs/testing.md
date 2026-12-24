# Testing and command-line reference

## Command-line reference

| Flag | Effect |
|------|--------|
| `--profile NAME` | use the settings and data of profile NAME (1 to 32 letters, digits, `-` or `_`), so that several Macucos can run side by side, each with its own callsign, audio, rig, frequency list and logs (see Files); the window title shows `[NAME]`. A new profile starts with default settings |
| `--call CALL` | set and save your callsign |
| `--grid LOCATOR` | set and save your 6-character locator |
| `--device NAME` | use this audio input (exact name from `--list-devices`) |
| `--list-devices` | print the audio input names and exit |
| `--stdin` | read audio from standard input (float32, mono, 8 kHz) instead of a device |
| `--quit-on-eof` | with `--stdin`: exit when the input ends |
| `--no-trace` | no Trace tab and no daily log (both are on by default; `--trace` is still accepted and changes nothing) |
| `--debug` | print every frame the receiver delivered to the terminal, including CRC failures, with its measurements |
| `--diag` | write a diagnostic log (path printed at startup), each line with the UTC time to the millisecond: the build's CPU features; every 10 s the decoder's time in `feed()`, its slowest call and its lag behind the audio, the GUI event loop's delay and the process's CPU use; every feed over 100 ms; every sync candidate rejected, frame and burst, with its stream time; carrier-detect changes (`dcd:`), each transmission with the time it waited (`tx:`) and collisions (`collision:`). For slow computers |
| `--tx-test TEXT` | write the audio for one message to standard output and exit (see below) |
| `--tx-test-ping` | the same for a PING burst from `--call` (at `--grid`) to `--to` with `--seq` |
| `--tx-file FILE` | write every transmission to FILE (float32, 8 kHz) instead of the sound card; nothing is played |
| `--tx-realtime` | with `--tx-file`: a transmission takes its own duration plus 0.5 s, as on a sound card (FILE can be a pipe) |
| `--no-tx-wait` | tests: a send waits for the carrier detect and the TX hold only, without the 2 s clear time and the random wait (for `--stdin` streams read faster than real time) |
| `--to CALL` | with `--tx-test` or `--tx-test-ping`: the destination (default `CQ`) |
| `--seq N` | with `--tx-test` or `--tx-test-ping`: the sequence number (default 0) |
| `--ping CALL` | send a ping to CALL at startup (for tests with `--stdin` and `--tx-file`) |
| `--send CALL TEXT` | send a message to CALL at startup, as Send does (for tests) |
| `--control FIFO` | tests, Linux: read operator commands from FIFO while running, one per line: `send CALL TEXT`, `qst TEXT`, `ping CALL`, `request CALL [qst]`, `resend CALL` (your messages to CALL not confirmed), `qry CALL` (did CALL copy the newest of them, or your newest message?), `cq` (as the CQ button: a run of CQs, or stop it), `quit` |
| `--dump-icon FILE` | save the application icon as a PNG and exit |

## Testing without a radio

`--tx-test` writes the audio for one message (float32, 8 kHz) to standard output,
without opening a window or a sound card. It does not use your saved settings:
`--grid` is required, `--call` defaults to `PY2SDR`, `--to` to `CQ`, and `--seq`
to 0.

Send it straight back into Macuco:

```
build/macuco --tx-test "PY2SDR test" --grid GG56tv | build/macuco --stdin
```

or through a simulated HF channel from `ep4v2` first:

```
build/macuco --tx-test "PY2SDR test" --grid GG56tv \
  | ../ep4v2/build/channelsim --type moderate --snr 0 | build/macuco --stdin
```

A ping and its answer, both ends, with no sound card (`tests/ping.sh` does this):

```
build/macuco --call W1ABC --grid FN31pr --to PY2SDR --tx-test-ping > ping.f32
build/macuco --stdin --call PY2SDR --grid GG56tv --tx-file ack.f32 --quit-on-eof --debug < ping.f32
build/macuco --stdin --call W1ABC --grid FN31pr --ping PY2SDR --tx-file ping2.f32 --quit-on-eof --debug < ack.f32
```

The second command answers the PING with an ACK written to `ack.f32`; the third
pings PY2SDR (its PING goes to `ping2.f32`) and reads that ACK as the answer.

`tests/ping-test.sh` repeats that exchange through a simulated channel from
`ep4v2`, each direction with its own seed, and counts how often the PING is
decoded and the ACK confirmed, with the Es/N0 at each end and the report:

```
sh tests/ping-test.sh -n 20 --type poor --snr -6
```

Options: `-n` trials (default 20), `--type` channel (default `poor`), `--snr` of
the bursts in 2500 Hz (default −3 dB), `--clean` (no channel), `--real-time`
(feed at 8000 samples/s, needs `pv`), `--from` and `--to` as `CALL/GRID`
(default W1ABC/FN31pr and PY2SDR/GG56tv). It uses temporary settings and writes
transmissions to files, so it plays nothing and leaves your saved station alone.
The answer delay and the reply window run on the real clock, but there is no
sound card or VOX in the loop: those need an on-air test.

**Two live stations.** `tests/two-stations.py` opens two Macuco windows, W1ABC
and PY2SDR, and links them through a simulated channel in real time: each
window hears continuous noise, and what one transmits reaches the other through
its own channel. Send a message (or ping from the Monitor) in one window and watch the
other receive and answer.

```
python3 tests/two-stations.py --type poor --snr 0
```

Options: `--type` `awgn`, `good`, `moderate` (default), `poor` or `flat`;
`--snr` in 2500 Hz (default 0 dB); `--clean` (no noise, no fading); `--seed`;
`--a` and `--b` for the stations as `CALL/GRID`. The fading uses `channelsim`'s
ITU presets and gain generator, running continuously, so numbers can differ a
little from a `channelsim` run. Each window transmits into a pipe with
`--tx-file --tx-realtime`, so nothing is played on the sound card. The windows
use temporary settings with your waterfall palette and levels copied in, and
a beacon power of 20 dBm so BEACON can be sent. Their
`--debug` lines and the link's own lines are printed in the terminal. Close
either window, or press Ctrl+C, to stop both. Needs Python 3 with numpy.

**Missed frames, QSTs and QRY.** `tests/segments.py` runs two or three
Macucos with no windows, linked in real time, and plays their operators
through `--control`. The link decodes every transmission with ep4v2's `rx`, so
a scenario can lose a chosen frame or burst for a chosen station, and then
checks what each station does about it: `smoke` (a lost frame, not
repeated, resent by its operator), `gap` (a missed message, requested and
resent), `copied`, `missing` and `noanswer` ("did you copy?": answered with an
ACK, with a REQ and the resend, and lost), `qst` (a missed QST segment, two
requests, one resend) and `qstend` (a QST's last segment missed). Each
scenario takes 1–4 minutes, so it is not in the default `ctest` run:

```
python3 tests/segments.py smoke copied
ctest --test-dir build -C long -R segments
```

The channel is clean by default; `--type` and `--snr` add one as in
`two-stations.py`. Needs Python 3 with numpy.

Without pacing, `--stdin` decodes as fast as the data arrives. To watch it in
real time, put `pv -qL 32000` (32000 bytes/s = 8000 samples/s) before
`build/macuco`.

## Files

| Path | Contents |
|------|----------|
| `~/.config/macuco/macuco.conf` | settings: callsign, locator, audio (Receive while transmitting included), rig, CQ text, beacon power, antenna and interval, the last QST bulletin, the QST gap, Resend QSTs and Answer pings, the frequency list, the sequence counters (`[seq]`), PSK Reporter, theme, waterfall, font size, window position |
| `~/.local/share/macuco/qst/qst-YYYY-MM-DD.jsonl` | every QST frame sent or received, one JSON line per frame (UTC day); read back at start for the QST tab |
| `~/.local/share/macuco/traces/trace-YYYY-MM-DD.log` | Trace log, one file per UTC day, about 400 bytes per frame (not written with `--no-trace`) |
| `~/.local/share/macuco/diag/diag-YYYYMMDD-HHMMSS.log` | diagnostic log, one file per run (only with `--diag`) |

With `--profile NAME` the settings are in `~/.config/macuco/macuco-NAME.conf`
(on Windows, the registry key `macuco\macuco-NAME`; without it, `macuco\macuco`)
and the data files in `~/.local/share/macuco/profiles/NAME/` (`qst/`, `traces/`,
`diag/`).
