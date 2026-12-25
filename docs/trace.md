# The Trace tab

The Trace tab is a record of how the receiver decoded each frame. For each frame
the modem passes up, it prints one block: the stages the frame went through
(detection → sync → demod → FEC → CRC) and the measurement at each stage. It is
text only, and it is written to a log file as well as shown on screen.

The tab and the log are on by default. Start Macuco with `--no-trace` to turn
both off.

## Log file

Every block shown in the tab is also added to a daily file:

- Linux: `~/.local/share/macuco/traces/trace-YYYY-MM-DD.log`
- Windows: `%LOCALAPPDATA%\macuco\traces\trace-YYYY-MM-DD.log`

The file is plain text (no color). A new file starts at UTC midnight.

The same block, for the frame selected in the Monitor table, is shown in the
pane under the table, whether or not the Trace tab is on.

## A frame block

```
2026-08-28 19:05:58Z
  DETECT:    1503 Hz · Δf +3.2 Hz · Δt +0.0 ms
  ASM1:     !32/32 01021313130013210221231232120232
  ASM2:      31/32 11212011030330030121211201311313
  DEMOD:     Es/N0 20.4 dB · fade 0.00/0
  CHANNEL:   Doppler 0.05 Hz · spill 0.0%
  FEC:       Viterbi 1.000 · RS 0 · Errors 0.0% · GOOD
  FRAME:     W1ABC > PY2SDR · FN31pr · seq 21
  MSG:       PY2SDR de W1ABC gm
```

A block is a line with the UTC date and time, followed by the indented stage
lines, all for that one frame. Blocks are separated by a blank line, so each
paragraph of the log is one frame:

```
awk 'BEGIN{RS=""}' trace-2026-08-28.log     # process the log frame by frame
```

ASM stands for attached sync marker, a term from the CCSDS standards for
space-link telemetry: a fixed pattern, known to the receiver, placed next to the
coded data so the receiver can find where it starts and lock onto its timing.
In EP4 an ASM is a 32-symbol 4-FSK sequence that follows an acquisition tone. A
frame has two: ASM1 before the text and ASM2 after it; a burst (ACK, PING, REQ,
QRY) has one. The receiver correlates the audio with these known sequences to
find the frame or burst and its exact symbol timing before it demodulates the
text (see "ASM" below).

On screen, the measurement lines are gray, the ASM symbols are colored by
their margin (green, amber, red), and the frame header and message (FRAME and
MSG) are blue: darker shades in the light theme, lighter ones in the dark theme.
The log has the same text without color.

## The stages

### DETECT

```
  DETECT:    1503 Hz · Δf +3.2 Hz · Δt +0.0 ms
```

- **Hz:** acquisition detected a frame and measured its center frequency, in
  audio Hz. The EP4 tones are centered on 1500 Hz, so this is 1500 plus the
  measured offset **Δf**, which is also shown. The rest of the frame is
  demodulated at this frequency. The receiver searches ±200 Hz.
- **Δt:** how far from acquisition's coarse estimate the sync sequence was found,
  in ms (a symbol is 10 ms). The payload is read at this corrected timing. The
  search covers ±125 ms. Which ASM acquisition used is shown by the `!` on
  the ASM lines below.

### ASM

```
  ASM1:     !32/32 01021313130013210221231232120232
  ASM2:      31/32 11212011030330030121211201311313
```

The ASM (attached sync marker) is a known 32-symbol sync sequence, each after
an acquisition tone: a frame has ASM1 at its start and ASM2 at its end. Frames
and bursts use different sequences (ASM1 `syncseq1`, ASM2 `syncseq2`, a burst's
ASM `syncseq3`, in the ep4v2 code), so the sequence also says what kind of
transmission it is; a change of waveform gets new sequences, so an older
receiver never misreads it. Both ASMs of a frame are shown, `ASM1` above
`ASM2`; `!` marks the one the frame was acquired on.

- The 32 digits are the expected symbols (0–3), one per 4-FSK tone
  (0/1/2/3 = 1350/1450/1550/1650 Hz). The digits are always the known sequence;
  the color of each digit shows how that symbol was received:
  - **green:** correct, with a margin of 6 dB or more;
  - **amber:** correct, but with a margin of 0–6 dB (another tone was nearly as
    strong);
  - **red:** wrong (another tone was stronger than the expected one).

  The margin is the level of the expected tone above the strongest other tone,
  in dB. A clean ASM is all green; amber and red show where it was weak or
  wrong.
- The number is how many of the 32 sync symbols were received correctly (not
  red). Measured with `channelsim`: 32/32 on a strong signal; 23–31 at the
  weakest steady signals that still decode (−9 dB SNR); on a fading path an
  ASM caught in a fade can drop much lower (11/32 on the poor channel at
  −6 dB) while the other one acquires the frame.
- The sync check itself uses two more measurements, not shown here: the **sync
  ratio**, the share of the sync-sequence tone magnitudes that fell on the
  expected tones (0–1, needs 0.40 or more; it reaches only about 0.88 even
  without noise, because the Gaussian shaping spreads a little of each symbol
  into the other tones), and whether the other three tones hold only noise. It
  needs the ratio and either 20 or more correct symbols or noise-only other
  tones. `rx` reports the ratio, and `--debug` prints it.
- **`!`** marks the ASM that acquisition used.

A frame has two ASMs, one at each end (split sync). If one is in a fade, the
other can still acquire the frame, and the two lines show this: for example, a
mostly red `ASM1` and a `!` on a clean `ASM2`. The method and its measured gain are described in
the `ep4v2` project's `docs/split-sync.md`.

If the other ASM had not been buffered in time to be scored, only the line for
the acquired one is shown.

### DEMOD

```
  DEMOD:     Es/N0 20.4 dB · fade 0.00/0
```

- **Es/N0:** the signal-to-noise ratio per symbol, in dB: the power of the
  transmitted tone over the noise in one tone bin. A symbol lasts 10 ms, so a
  tone bin is 100 Hz wide and Es/N0 is the SNR in 100 Hz. It is measured over
  the whole 13 s payload, with the decoded message as the reference: the noise
  comes from the tone bins that neither the symbol nor its neighbors use, so
  it is read in the same bins, through the same receive filter and AGC, as the
  signal. On a fading path it is the average over the frame, fades included.
  Measured with `channelsim`: within 0.2 dB from 5 to 34 dB on a steady
  channel, ±0.3 dB from frame to frame. With multipath delay, part of the
  signal's own energy lands in those bins and counts as noise, so strong
  signals read low: at a true 24.5 dB, 21.9 dB on the ITU moderate channel
  (1 ms) and 18.4 dB on the poor one (2 ms); the CHANNEL line's spill shows
  when this applies. Readings stop at 50 dB. It describes the signal that
  reached the demodulator, before error correction; the FEC line shows what
  decoding did with it. (`--debug` also prints the Es/N0 of the sync symbols
  alone, the figure used before the frame is decoded; it reads no higher than
  about 29.5 dB.) Conversions:
  - SNR in 2500 Hz (the WSJT-X and `channelsim` reference) = Es/N0 − 14.0 dB.
  - Eb/N0 (per information bit, the figure used to compare coded systems) =
    Es/N0 + 0.97 dB, since each symbol carries 0.8 information bits (2 coded
    bits at code rate 0.4).
- **fade:** shown as `depth/nulls`.
  - *depth* is the coefficient of variation of the signal power over the frame,
    corrected for noise. About 0 means a steady signal, about 1 means fading as
    deep as Rayleigh fading, and above 1 means deeper or burstier fading.
  - *nulls* is the number of times the signal fell more than 6 dB below the
    frame's mean during the frame.

How fast the channel changes is on the CHANNEL line (Doppler spread). The
receiver also estimates a fade rate (in the `rx` JSON), but it is not shown
here: it counts every crossing of the mean level, however small, so it reads
6–8 Hz on a steady signal at any SNR.

### CHANNEL

```
  CHANNEL:   Doppler 0.72 Hz · spill 0.8%
```

The propagation path, measured by comparing the received payload with the
payload modulated again from the decoded message.

- **Doppler:** the Doppler spread, in Hz: how far the received tones were
  smeared in frequency by the path changing during the frame. It is twice the
  standard deviation of the Doppler spectrum, the definition the ITU-R F.1487
  channel models use (good 0.1 Hz, moderate 0.5 Hz, poor 1 Hz; ep4v2's
  `channelsim` presets come out √2 times wider, so `--type moderate` reads about
  0.7 Hz). It is unrelated to Δf, which is where the signal sits, not how much
  it is smeared. Values below about 0.15 Hz mean only that the path changed
  little during the 13 s of the payload. A frequency drift during the frame also
  reads as spread (0.1 Hz/s drifts 1.3 Hz over the payload).
- **spill:** how much of the neighboring symbols' tones was still present in
  each symbol, as a percentage of the symbol's own tone power. Multipath causes
  it: a late copy of the signal carries the previous symbol into the next one.
  The share the GFSK shaping gives on its own is removed, so a clean channel
  reads about 0%. In simulation it is about 0.1% for 1 ms of delay between two
  paths, 1% for 2 ms and 2–3% for 3 ms; it varies from frame to frame with the
  strength of the two paths. Noise alone reads up to about 0.3% on very weak
  frames.

### FEC

```
  FEC:       Viterbi 1.000 · RS 0 · Errors 0.0% · GOOD
```

The two decoders. **Viterbi** is the confidence of the inner convolutional
decoder, its path metric normalized to 0–1 (about 1 on a clean signal). **RS** is
the outer Reed–Solomon decoder: the number of bytes it corrected, out of at
most 16 per frame. It is usually 0: the Viterbi decoder either corrects
every error or passes on a burst of wrong bytes, so a non-zero count means the
frame was close to failing. **Errors** is the share of
the 1286 payload symbols that were received as the wrong tone, found by encoding
the decoded message again and comparing. The last word is the decoder's grade:
GOOD, FAIR or POOR.

```
  FEC:       Viterbi 0.612 · RS 9 · Errors 21.4% · POOR · [108:0]
```

**[N:R]** appears when the first decode failed its CRC and the frame decoded on
the retry. The receiver tries every text length from 0 to 112; for each it takes
the length byte and the zero fill after the text as known, and decodes again. N
is the number of bytes it assumed: 108 for a 5-byte text, 1
for a full 112-byte one. A retry is taken only if RS and the CRC pass and the
decoded frame holds the bytes it assumed. Such a frame was below the level the
plain decoder handles; it shows how much a short message gains from the fill.

```
  FEC:       Viterbi 0.598 · RS 14 · Errors 24.1% · POOR · [1:7]
```

R is the list rank. It is 0 when the retry decoded the frame on the best path.
When the retry failed too, a list Viterbi decode keeps the 64 best paths for the
most likely text length (N is then that length's assumed bytes) and tries them
in order; R is the path that decoded, 1 being the second best. For a full
112-byte text the only assumed byte is the length, so the list does almost all
the work.

### FRAME and MSG

```
  FRAME:     W1ABC > PY2SDR · FN31pr · seq 21
  MSG:       PY2SDR de W1ABC gm
```

**FRAME** shows the frame's header: the addresses (from > to), the sender's
locator and the sequence number. **MSG** shows the decoded text, without
quotes. A text that does not fit in 68 columns is wrapped between words, and
the following lines start under its first character:

```
  MSG:       PY2SDR de W1ABC test 9: rig 100 W into a dipole, wx
             sunny 24 C. Thanks for the QSO, 73 and good DX!
```

A line break in the text is shown as ↵. Only frames that pass the 16-bit CRC
check appear in the Trace, so there is no CRC line.

### COLLISION

```
  COLLISION: on the air during our transmission 14:32:10–14:32:24
```

Shown, in red, when the frame was on the air for at least 0.5 s while Macuco
was transmitting; the times (UTC) are those of Macuco's transmission. Macuco
stops listening while it transmits (unless **Receive while transmitting** is
on, Config, General), so such a frame usually decoded from its ASM2, or despite the missing audio. The line counts the
collisions the carrier detect did not prevent: a station Macuco could not hear,
or a frame whose ASM1 it missed. A burst block gets the same line.

### ECHO

```
  ECHO:      our transmission 14:32:10–14:32:24, heard 3.4 s later
```

Shown under our own frame or burst heard back, when **Receive while
transmitting** is on (Config, General; `docs/full-duplex-design.md`): the
transmission it came from (UTC) and how long after its end the echo ended in
our audio. That is the delay of the receive path, about 0.25 s through QO-100.
It is good to about 0.5 s: our
transmission's end is taken when the audio output reports it. The block above
it is the measurement of our own signal over that path.

## A burst block

Pings, ACKs, requests for missed frames and "did you copy?" are supervisory
bursts (PING, ACK, REQ and QRY; see the `ep4v2` project's `docs/ack-design.md`
and `docs/segments-design.md`): 1.92 s, one preamble and a 126-symbol field.
Their blocks have the same stages, shorter:

```
2026-11-22 17:04:02Z
  DETECT:    1500 Hz · Δf +0.0 Hz · Δt -6.9 ms
  ASM:      !32/32 32231013320333110302022030011031
  DEMOD:     Es/N0 12.0 dB
  FEC:       Viterbi 0.715 · CRC ok
  BURST:     ACK PY2SDR > W1ABC · GG56tv · #0 · report 10 dB
```

- **ASM** is the burst's one sync sequence, colored as for frames.
- **DEMOD** is the Es/N0 over the 126 field symbols, measured as over a frame's
  payload.
- **FEC** is the Viterbi confidence and the burst's own CRC. A burst heard
  while Macuco waits for an ACK is also checked against the ACK it expects
  (the report and the sender's locator unknown). If that decode succeeds
  where the CRC check alone failed, the line reads `CRC fail · verified
  decode ok`. Any other burst that failed the CRC is tried as a PING or QRY to
  you, with your callsign, the type, the report (0) and the spare bits known,
  and the sender too for each station you have a QSO tab with; if that
  succeeds, the line reads `CRC fail · known-bit decode ok`.
- **BURST** is the type, from > to, the sender's locator, the frame number
  after `#`, and for an ACK the report it carries (whole dB, 0 to 63). A
  QRY's number is the frame it asks about. A REQ carries no locator but the
  frames it asks for, runs joined: `REQ PY2SDR > W1ABC · #1`, `#1, 3–5`, or
  `QST #1` for a QST's frames.
- **COLLISION** and **ECHO**, as for frames.

## What is not shown

The receiver also checks many candidates that are not EP4 frames: noise, carriers
and other signals near 1500 Hz that briefly look like a preamble but fail the
sync check. These "rejects" are not shown in the Trace or the log, since they
say nothing about EP4 traffic. The `rx` tool in the `ep4v2` project still
reports them, for testing the detector.

Frames and bursts that fail the CRC check are not shown either: they carry no usable
content, and a signal from another mode can occasionally pass the sync check and
then fail the CRC. Start Macuco with `--debug` to print every frame the
receiver delivered, including CRC failures, to the terminal with its sync ratio,
Es/N0, frequency offset and Viterbi confidence.

## Reading a log

- To group by frame, split on blank lines (`awk 'BEGIN{RS=""}'`).
- The date is in each block's first line and in the file name, so a file can be
  read on its own even if it is renamed or joined with others.
- To follow one measurement over time, search for its label, for example
  `grep 'DEMOD:'` or `grep 'ASM[12]:'`.

## See also

In the `ep4v2` project:

- `docs/split-sync.md`: the design with an acquisition tone and an ASM at each end and the measured detection and
  decoding results.
- `tools/pd-sweep.sh`: the test script that produced those measurements.
