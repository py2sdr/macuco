# Macuco

Macuco is a Qt6 desktop program for operating EP4: it receives, displays and
sends EP4 text frames through your computer's sound card and your rig.

EP4 is a narrowband digital mode for short text messages on HF, one message at
a time, as in keyboard-to-keyboard chat. Its focus is reliability and
instrumentation, not speed. Each message is sent in a fixed-length frame
protected by forward error correction, so it either decodes intact or is marked
as failed, and a message to a callsign is acknowledged or reported as not
confirmed. The mode itself
(waveform, framing, FEC) is described in the README of the `ep4v2` project.

Besides the decoded text, Macuco displays the receiver's instrumentation for
every frame (signal-to-noise, sync quality, fading, errors corrected), so you can
see how the channel and the decoder are performing. This is deliberate. The ITU
Radio Regulations (RR 1.56) define the amateur service as one for self-training,
intercommunication and technical investigations; Macuco aims to serve all three,
not only the exchange of messages.

For more on EP4 and Macuco, see the [article](https://wabicafe.com.br/py2sdr/macuco/).

![Monitor tab showing received frames on 40 m](docs/screenshots/monitor.png)

![QSO tab with a conversation between PY2SDR and PY3OW](docs/screenshots/qso.png)

## Build

You need:

- a C++17 compiler, a C compiler, `make` and CMake 3.16 or newer (on
  Debian/Ubuntu: `build-essential cmake`);
- Qt6 Widgets, Multimedia, Network and SerialPort, development packages (on
  Debian/Ubuntu: `qt6-base-dev qt6-multimedia-dev qt6-serialport-dev`); on
  some systems Qt's CMake files also need `libxkbcommon-dev` (an error about
  `XKB_LIBRARY`);
- the `ep4v2` source tree next to this one (`../ep4v2`);
- network access for the first build, which downloads Hamlib (rig control).

```
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The first build downloads Hamlib 4.7.2 from its GitHub release, checks the
file's SHA-256, and compiles it as a static library inside `build/`. It is
linked into `macuco`, so Hamlib does not need to be installed to run it. To
link the system's Hamlib instead (`libhamlib-dev` on Debian/Ubuntu),
configure with `-DMACUCO_SYSTEM_HAMLIB=ON`.

The build is optimized (Release) and made for the CPU of the machine that
builds it (`-march=native` on x86, `-mcpu=native` on ARM); `-DEP4_NATIVE=OFF`
gives generic code for portable binaries. `appimage.sh` builds a portable
AppImage this way.

If `ep4v2` is not next to `macuco`, say where it is:

```
cmake -S . -B build -DEP4V2_DIR=/path/to/ep4v2
```

## First run

Start `build/macuco` and open the Config window (the gear button) to set your
callsign, 6-character Maidenhead locator, audio and rig. Without a callsign
and locator Macuco still receives, but cannot transmit.

The callsign and locator can also be given on the command line:

```
build/macuco --call <CALLSIGN> --grid <GRID>
```

## The window

The left panel has the rig's frequency (tuned with the mouse wheel over a digit),
the audio level meter and a waterfall spectrogram. The right panel has buttons
(CQ, BEACON, QST, Stop TX, Config, theme, Help, Exit) and five tabs.

**Monitor** — a table of every decoded frame and burst, with
`Time · Type · From · To · Grid · Seq · Es/N0 · Message`, and a pane with the
receiver's measurements for the selected frame. Filter buttons choose what the
table shows (ALL, CQ, QST, BEACON, TLM, your callsign).

**QSO** — one sub-tab per station you are in contact with: messages sent and
received, with their status (waiting, ACK, no ACK, copied). A message without
its ACK turns amber; double-click it to ask "did you copy?" (QRY), or resend
it from the right-click menu.

**QST** — bulletins sent and received, each up to 32 frames. Missing frames
are shown as amber markers; click one to request it.

**TLM** — telemetry from balloons and experiments, with position, altitude,
temperatures, battery, and azimuth/elevation/distance from your grid.

**Trace** — the decoder's measurements for every frame: detection, sync,
demodulation, channel, FEC and CRC, also written to a daily log. See
[docs/trace.md](docs/trace.md).

The status bar shows the beacon countdown while BEACON is on, and warnings
(amber, 10 s) for refused sends or rig errors.

## Sending

Type a callsign in `To`, write the message (up to 112 bytes, one frame) and
press Enter or Send. A message to a callsign waits for an ACK; a QST (F4)
may take up to 32 frames. CQ (F2) sends a run of CQs (1–5, set in Config).
Pings: double-click a BEACON row or right-click any row for Ping.

## Config

The gear button opens Config. Four tabs:

- **General:** callsign, locator, audio input and output, receive while
  transmitting (for a separate receiver), PSK Reporter.
- **Rig:** rig model (Hamlib), port, speed, PTT mode (VOX, CAT, RTS, DTR);
  Inhambu transmitter port.
- **Messages:** CQ text, CQs per press, beacon power/antenna/interval, QST
  gap, resend QSTs on request, answer pings.
- **Frequencies:** a list of dial frequencies for the frequency display's menu.

## See also

- [docs/trace.md](docs/trace.md): the Trace tab and what each measurement means.
- [docs/testing.md](docs/testing.md): command-line reference, testing without
  a radio, and file paths.
- [CHANGES.md](CHANGES.md): changes by version, also in the help window
  (Changes tab).
- `ep4v2`: the EP4 mode and the modem library Macuco is built on.

## License

Macuco is free software under the GNU General Public License, version 3 (see
`LICENSE`), as is ep4v2. The fonts in `fonts/` are bundled unmodified: Noto
Mono and Noto Sans (Google) under the SIL Open Font License 1.1
(`fonts/OFL.txt`), and DejaVu Sans Mono under the Bitstream Vera license
(`fonts/LICENSE-DejaVu.txt`).

## Author

Edson Pereira, PY2SDR.
