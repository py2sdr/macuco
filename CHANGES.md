# Changes

Changes visible to the operator or on air, newest first. Macuco is in testing:
the protocol may change between versions, and stations are expected to run the
same version. The modem library's changes are in `ep4v2/CHANGES.md`.

## 1.60 (2026-12-17)

- **Receive while transmitting** (Config, General, off by default): the audio
  input keeps running during a transmission, for a receiver separate from the
  transmitter, such as the QO-100 downlink. Until now Macuco stopped the
  sound card or UDP input while it transmitted. With the option on:
  - Our own frame or burst heard back gets an `ECHO:` line in the Trace: the
    transmission it came from and how much later it was heard (`our
    transmission 14:32:10–14:32:24, heard 3.4 s later`), to about 0.5 s.
  - The wait for an ACK (or a QRY's answer) ends 5 s after our echo ends,
    instead of 5 s after our transmission, since the reply comes back through
    the same receiver. Macuco waits up to 10 s for the echo.
  - Leave it off with a single transceiver. The design is in
    `docs/full-duplex-design.md`.
- **`--profile NAME`:** a separate set of settings and data, so that several
  Macucos can run side by side, an HF station and a QO-100 one, say. The
  settings go to `~/.config/macuco/macuco-NAME.conf` (on Windows the registry
  key `macuco\macuco-NAME`) and the Trace logs, QSTs and diagnostic logs to
  `~/.local/share/macuco/profiles/NAME`. The window title shows the name:
  `Macuco ∴ PY2SDR [qo100]`. A new profile starts with default settings.
  Without `--profile`, nothing changes.

## 1.53 (2026-12-16)

- **TLM tab:** the station type, a new field of the telemetry format (ep4v2
  `docs/tlm-format.md`): fixed, portable, land vehicle, maritime, aircraft,
  balloon or spacecraft. It is in a new **Type** column and on a TYPE line at
  the top of the pane. A sender that does not give one, as every sender built
  before, shows `—` in the table and `not stated` in the pane. Frames with a
  type still decode in Macuco 1.50–1.52, which do not show it.

## 1.52 (2026-12-16)

- **CQ (F2):** a run of CQs, 3 by default (Config, Messages: **CQs per
  press**, 1 to 5), each one 15 s after the previous one ended, through the
  wait for a clear channel. The button stays pressed while the run lasts, and
  the left frame at the bottom shows `CQ 2/3`, or `CQ 2/3 · next in 0:12`
  between CQs. It stops after the last CQ, or on a frame or burst addressed to
  you, on traffic between two other stations, on Stop TX or CQ again, on any
  send of yours (BEACON included) and when Config opens. With 1 it sends one
  CQ, as before.
- **Config:** a new **Rig** tab holds the rig (model, port, speed, PTT, Test)
  and the transmitter (Transmit with, the Inhambu port and its Test); General
  keeps the station, the audio and Reporting.
- **Trace:** the first line of a block is now `DETECT:` (was `CANDIDATE:`).
  Every block shown is a frame or burst that decoded, so it is no longer a
  candidate; the line gives the frequency at which detection found it. Trace
  logs written before keep `CANDIDATE:`.
- **Audio level:** with audio that comes in large blocks (`--stdin`, 4096
  samples at a time), every second reading of 1.51 was 0 dB, so the meter
  showed 0 dB and a gray bar. Each reading now covers its own 256 ms, however
  the audio arrives.

## 1.51 (2026-12-14)

- **QSO tab:** the Status column is now **Es/N0**. Their messages show the
  Es/N0 measured here; yours show the report in the ACK, which is their Es/N0
  of your frame (sent in whole dB, so `12.0 dB`), in place of `ACK 12 dB` and
  `copied · ACK 9 dB`. Numbers have one decimal, as in the Monitor, and are in
  the normal text color, as is the row's ID, apart from the message's; the
  column is right-aligned. Until then the cell shows the state as before, and
  it and the ID are in the row's color: `sending`, `waiting`, `no ACK`,
  `asking`, `no answer`, `stopped` and so on.
- **Frequencies:** a new Config tab, **Frequencies**, keeps a list of dial
  frequencies with optional names (at first one per band, 3.740 MHz 80m to
  431.140 MHz 70cm). A click on the frequency display (left or right button)
  opens a menu: the saved frequencies (one click tunes there), **Other…** to
  type one, and **Edit list…**. The mouse wheel works as before.
- **Ping:** a ping that cannot go out now (a double-click on a BEACON while
  transmitting, waiting for an ACK, or while the beacon or a CQ waits for a
  clear channel) says why in amber at the bottom left, for example `Ping
  PY2SDR not sent: the beacon is waiting to send; try again`; it was ignored
  without a word.
- **Audio level:** the meter is at the top of the waterfall controls, under
  the frequency display, on the window's background; in the light theme its
  scale is a lighter gray. The status bar is now the two frames under the
  tabs, so the waterfall goes down to the window's edge. It is updated every
  256 ms (was 1.02 s); each reading is the mean square over those 256 ms.
- **Fonts:** Macuco brings its own fonts and uses them on every system,
  whatever the desktop's font setting: Noto Sans 9 pt for the window and
  DejaVu Sans Mono for the QSO, QST, TLM, Trace and frame text. On Windows they
  were Segoe UI and Courier New; on Linux they are usually the same as before.
- **Light theme on Windows:** it stays light when Windows is in dark mode; it
  came out dark with Qt 6.5 and newer. With Qt 6.8 and newer the title bar
  follows the theme too. On Linux nothing changes.
- **Help button:** a plain blue circle with a bold `?` from the font, in place
  of the drawn question mark.
- **Status bar:** a refused send or another problem (no beacon power or
  antenna set, no audio output, a rig error, `TX timed out`) is shown in amber
  in the left status frame for 10 s; it was only printed on the terminal, so a
  refused BEACON looked like nothing happened.
- **Monitor:** after a ping (a double-click on a BEACON row, or the row's
  menu) the Monitor follows new rows again when the ping ends, with its ACK or
  without it, instead of 5 minutes after the double-click.
- **QSO tab:** the time has its own column, **Time**, between ID and Message,
  colored as ID; a date row has the date in it, as YY-MM-DD.

## 1.50 (2026-12-12)

Telemetry: TLM frames from balloons and STEM experiments, in the binary format
of `ep4v2/docs/tlm-format.md` (time, position, motion, two temperatures,
battery, GPS state, and up to 82 bytes for the experiment), are decoded.

- **TLM tab** (after QST): one sub-tab per sending station, as in the QSO
  tab, made on its first frame. Each has a table of its telemetry frames (Time,
  Lat, Lon, Alt, T1, T2, Batt, and azimuth, elevation and distance from your
  grid) over a pane with every field of the selected frame: the sender's time,
  the time of fix and its age, position, heading, speed, climb or descent,
  temperatures, battery, resets, and the payload in hex. A frame without a GPS
  fix is amber, with its last position. The table and pane follow new frames as
  the Monitor does; Ctrl + and − scale them; the tab counts unread frames.
- **Monitor:** a telemetry frame is a row as before; its Message is the frame's
  bytes in hex (they are binary, not text). A text frame to TLM is shown as
  text, as before.
- Azimuth and elevation are from the centre of your 6-character grid, at sea
  level: up to about 5 km from where you are, so at 100 km the azimuth can be
  off by up to about 3°.
- **Monitor:** the Grid column is wide enough for every locator; one with wide
  letters (`GG67je`) was cut to `GG67…`.

## 1.41 (2026-12-11)

The 2.0 work so far (2.0 is not declared yet): QSTs of up to 32 frames,
requests for missed frames, "did you copy?" (QRY), and sequence numbers per
station, in the frame format of 1.30, so 1.41 and 1.30 read each other; 1.40
reads neither. The design is in `ep4v2/docs/segments-design.md`, with a table
of what changes from 1.30. `tests/segments.py` has the scenarios it must pass.

- **Long QSTs:** a QST may take up to 32 frames (3,584 bytes), sent frame by
  frame with a gap between (Config, Messages: 10–20 s, default 10), no longer
  back to back. A message to a callsign, CQ, BEACON, TLM, TEST and SOS stay one
  frame (112 bytes; typing stops there). Directed messages of up to 32 frames
  were built for 2.0 on 2026-12-07 and taken out again on 2026-12-08:
  `ep4v2/docs/segments-design.md` says why.
- **Hold while a QST goes on:** a QST frame that says more follow holds every
  station that hears it for 23 s.
- **QSO tab is a table:** ID (the frame's number), Message (time and text)
  and Status (for yours: `waiting`, `ACK 12 dB`, `no ACK`, `copied`, `no
  answer`, `missing, resending`), over a pane with the selected message's
  details: how it was received, or for yours what went out and the bursts
  that answered. Theirs green; yours gray until confirmed, blue once
  confirmed, amber when they need you. A missed message is an amber row; a
  double-click asks for it. A date row starts each UTC day. No header lines,
  no PING or ACK notes (those are in the Monitor and the Trace).
- **QST tab:** a table of every QST sent and received (time, sender, the
  sender's ID for it, frames received of the total, bytes, text) over a text
  frame that shows the selected QST, each missing frame a line of its own
  (`⚠ segment 2 of 3 missing`, `⚠ end missing`), gray while the QST may still
  come, amber once it has ended. Every QST frame is
  written to `~/.local/share/macuco/qst/` and read back at start.
- **Requests for missing frames:** a double-click on a missed message (QSO
  tab) or a click on an amber marker (QST tab)
  sends a REQ burst (first named STATUS) naming up to 32 frames. The sender resends the frames
  it still has: to a station, at once, each with its ACK (the last 32 frames
  to each station are kept); a QST after merging the requests of 30 s, once,
  from the QST files. Requests received for your QSTs show in the QST table.
  `--control` takes `request CALL [qst]`.
- **App icon:** `EP4` in yellow on dark blue, between a green bar and a white
  bar (was a 4-FSK tone pattern), the same on Linux and Windows.
- **Paste with an empty clipboard** (for example after the program the text
  was copied from has exited) no longer crashes Macuco in the message editor,
  the QST window or the CQ text: a crash in Qt 6.4, avoided by `TextEdit`.
- **Config, Messages:** Gap between QST frames; **Resend QSTs on request**;
  **Answer pings** moves here from the row above the message editor.
- **No automatic repeats.** A message to a station without its ACK is no
  longer sent again by itself (it was: up to 3 times). Its row in the QSO tab
  turns amber, `no ACK`; ask "did you copy?" (below) or resend it from the
  row's menu; the other station can ask for a message it missed, as before.
  Why: on air with 1.30, a repeat went out while the other station was
  already sending.
- **Monitor follows again** 5 minutes after you select an older row: the
  newest row is selected and the pane follows new frames as before.
- **Monitor:** the Text column is now Message, as in the QSO tab; Ctrl + and
  Ctrl - change the table's text too (they changed only the pane under it).
- **Your own frames heard back** (on a second receiver): a
  double-click on your own CQ or BEACON in the Monitor no longer opens a QSO
  tab with your callsign in To, or pings yourself. With your own callsign in
  To, Send says so.
- **Stopped messages:** a message or QRY ended by Stop TX, Esc or opening
  Config is amber, `stopped`, so it can be asked about or resent. Its row
  stayed at `sending` before.
- **"Did you copy?" (QRY):** a double-click on one of your messages without an
  ACK (amber in the QSO tab), or its right-click menu, sends a QRY burst. The
  station answers by itself 1.5 s later: an ACK (`copied`), or a REQ
  (`missing`) after which Macuco resends the message. A QRY to you is
  answered the same way unless Answer pings is off. 1.30 shows a QRY as
  "type 3" and does not answer. `--control qry CALL`.
- **To in the QSO tab is a station's callsign, or SOS.** CQ, BEACON and QST
  have their own buttons; a QSO message can no longer go to CQ by mistake and
  stop at 112 bytes. TLM and TEST stay for `--send` and `--control`. An SOS is
  one frame: the row shows the bytes left and typing stops at 112 bytes, as
  it now does in Config for the CQ text (it was refused on OK).
- **Ping:** the Ping button is gone; a double-click on a BEACON still pings
  its sender, and a right-click on any Monitor row from another station
  offers **Ping <CALL>**, also for stations that send no beacons.
- **Back to frame format 2, the format of 1.30:** 1.30 and 2.0 read each
  other's frames again; 1.40 (format 3) reads neither. A frame carries 112
  bytes of text again (1.40: 111). Sequence numbers are 8 bits, still one
  counter per destination; a QST can be requested only among the sender's
  last 256 QST frames, and QST IDs repeat after 256. A frame from a 1.30
  station is shown and ACKed as before, as a message of its own: no missing
  frame markers and no requests (its numbers count all its frames), and a
  repeat of it is not shown again. In the QST tab its QSTs show as `CALL
  (1.30)`, a row per frame. Older QST files are read with their numbers cut to
  8 bits. QSTs stay at 32 frames (3,584 bytes).
- **Trace:** a frame's sync lines are `ASM1` and `ASM2` (were `ASM PRE1` and
  `ASM PRE2`): the frame's two attached sync markers, each after an
  acquisition tone; `!` (was a triangle) marks the one the frame was acquired
  on. docs/trace.md says what an ASM is.
- **Help window:** larger text (2 points more by default); `Ctrl +`, `Ctrl −`
  and `Ctrl 0` change it, code blocks included; the size is kept.
- **BEACON goes off with a CQ** (F2), as it already did with a message to a
  callsign or a QST: you are at the station.
- **Monitor:** rows you transmitted have red text (the Type cell keeps its
  colors) and `TX` for Es/N0 (was `N/A`). An SOS you send stays white on red.
- **Status bar:** the frame that said why a send waits (`CQ waits: EP4 signal
  on the air`) is gone; Send's tooltip still says it. The beacon frame and
  the name frame share the width at the right of the audio frame equally.
- **Audio level as a bar:** the frame under the waterfall shows a bar (0 to
  90 dB, on a dark gray scale) and the number, centered; a white line marks the peak of the
  last 10 readings; red while that peak is over 85 dB, orange under 15 dB
  (WSJT-X's level meter on its side). The word "Audio" is gone.
- **Monitor:** the Type cell has a background of its own: a frame, `DATA`
  (was `data`), green, or blue to BEACON, coral to QST, magenta to TLM;
  `ACK` cyan, `PING` yellow, `REQ` amber, `QRY` purple. SOS rows stay red.
- **Status bar:** the audio level frame has the spectrogram's width and lines
  up with it at any window width. A narrow window squeezed every frame, this
  one too (10 px short at the narrowest); now the middle frame (a send's wait)
  gives way. It was also 1 px to the right. The name and version frame has
  8 px of padding at the sides.
- **REQ:** the request burst is named REQ (was STATUS) in the Monitor, the
  Trace and `--debug`. A PING's text in the Monitor is `report?` (was
  `report request`).
- **Sequence numbers per destination:** 16 bits, one counter per callsign and
  per to-all destination, kept in the config file (`[seq]`) and never reset.
  PINGs have their own 8-bit counter, not kept. The 1.40 counter
  (`link/txSeq`) is no longer used.

## 1.40 (2026-12-07; tag macuco-1.40 in macuco and ep4v2)

The first steps toward 2.0: the carrier detect and the new frame format.

- **Frame format 3** (ep4v2): a 16-bit sequence number in a 15-byte header, so
  a frame carries 111 bytes of text (was 112). **Not compatible with 1.30:**
  each shows the other's frames as another header format and does not read
  them. PINGs and their ACKs still work between the two.
- **Carrier detect (DCD).** Macuco does not start a message, ping, CQ, QST or
  beacon while it receives an EP4 frame or burst; carriers and other modes no
  longer make the channel busy.
- **The wait before a send:** the channel clear for 2 s, then a random 0–5 s,
  then checked again; at once on a channel already clear for 7 s. The status
  bar shows what waits and why; Stop TX cancels it. ACKs go at their fixed
  time. Before, only the TX hold delayed an operator's send.
- **The labels beside the buttons:** at the left `RX` (on green; amber while
  an EP4 signal is on the air) or `TX` (on dark red) over the transmit level; at
  the right the UTC date over the UTC time. While BEACON is on, the status bar
  shows the time to the next beacon.
- **The beacon turns off** when a message to a callsign or a QST is sent.
- **Collisions:** a received frame or burst that was on the air during
  Macuco's own transmission gets a `COLLISION:` line in the Trace.
- **Serial ports on Windows:** Config lists the COM ports for the rig (it
  listed only Linux devices); Inhambu's list already had them. Each port shows
  its description as a tooltip.
- **Waterfall min/max boxes:** with a large system font their text shrinks to
  fit the box instead of being cut off. The palette's label is now `Pal:`,
  for room.
- **Beacon interval:** a choice of Off, 5, 10 or 15 minutes (was 1–120). Off
  disables BEACON. A saved interval reads as the nearest of 5, 10 and 15.
- `--diag` logs carrier-detect changes, each transmission with its wait, and
  collisions. `--no-tx-wait` for tests.
- `--control FIFO` (tests, Linux): operator commands while running.
  `tests/segments.py` uses it to test long messages and missed frames with two
  or three stations; `ctest -C long` runs it.

## 1.30 (2026-12-06; macuco d080b46, ep4v2 08d4e4e)

- Config window (the gear button): callsign, locator, audio input and output,
  rig, CQ text, beacon power, antenna and interval.
- Audio input from a sound card or over UDP (48 kHz, 16-bit, mono). Every input
  is resampled to 8 kHz with a low-pass filter.
- Rig control through Hamlib, built into the program: the dial frequency is
  shown over the waterfall and tuned with the mouse wheel over a digit; PTT by
  VOX, CAT, RTS or DTR. Tested so far with Hamlib's simulated rig only.
- Buttons over the tabs: CQ (F2), BEACON (F3), QST (F4), Stop TX (Esc), Config,
  the dark/light theme, Help (F1) and Exit.
- BEACON is on/off: a beacon now and then at the set interval, each once the
  channel is clear.
- QST opens a window to write the bulletin.
- Stop TX ends a transmission at once and turns the beacon off.
- TX hold: after a message or ping between two other stations, Macuco waits
  4.9 s before transmitting, so as not to cover their ACK.
- Optional reporting of decoded CQs and beacons to PSK Reporter (off by
  default).
- Dark and light themes.
- A frame with another header format is reported, not misread.
- Pings show as PING (the ep4v2 tools still call the burst SOUND).
- Transmit level at the right of the buttons ("TX 0 dBFS"): the mouse wheel
  over the number sets it from 0 to -40 dBFS, at once, also during a
  transmission. RX (green) or TX (red) at the left.
- A double-click on a received BEACON in the Monitor pings its sender.
- The same look on Windows as on Linux: the button icons are drawn by the
  program, the display font (Noto Mono) is included, and the dark theme can be
  read (Qt's Fusion style everywhere).
- Inhambu, the EP4 serial transmitter (an RP2040 and an Si5351 that make the
  tones at RF): Config, "Transmit with". Macuco sends each frame or burst over
  the USB serial port, on the dial frequency + 1500 Hz; the rig still receives.
  The built-in CQ text then names it: "+ Inhambu 1.00 (RP2040)". Needs
  qt6-serialport-dev.
- The CQ text, the beacon power and antenna and the last QST bulletin are kept
  with the other settings (macuco.conf). cq.txt, qst.txt and beacon.conf are no
  longer read: enter their contents once in Config.
- The receiver (ep4v2) checks a possible frame's sync with far fewer FFTs, with
  the same results: on real band audio it takes about a third of the time it
  did. This matters on slow computers such as a Raspberry Pi.
- Macuco is now built optimized (it was not), and both Macuco and ep4v2 are
  built for the CPU of the machine that compiles them (-march=native or
  -mcpu=native; NEON on a 32-bit Raspberry Pi). -DEP4_NATIVE=OFF for generic
  code.
- --diag writes a diagnostic log, ~/.local/share/macuco/diag/: the decoder's
  time and lag behind the audio, slow calls, the GUI's delay, CPU use, and
  every sync reject, frame and burst, with times.

## Earlier versions

1.20 (2026-11-20), 1.10 and 1.00 (2026-11-16): not listed here; see the git
history.
