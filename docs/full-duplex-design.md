# Receiving while transmitting (full duplex)

Status: implemented in Macuco 1.60 (2026-12-17). Section 3 changed in the
implementation: the reply window follows the echo of the transmission itself,
not the delay of the previous one.

## Purpose

Macuco keeps receiving while it transmits, when the receiver is separate from
the transmitter. The main use is **QO-100:** on the geostationary transponder
every station hears its own downlink about 250 ms after it transmits. Our own
frames then measure the transponder and the station, and frames from other
stations during our transmission are heard and marked.

The protocol stays half duplex: one frame at a time on a shared frequency,
the same channel gate, ACKs and holds. Only the receive audio keeps flowing.

## What Macuco does now

- Around every transmission the receive audio is stopped and started again:
  `playAudio` and the Inhambu send stop it when the source is `pausable()`
  (sound card and UDP; `--stdin` is not), and `onTxFinished` starts it
  (`mainwindow.cpp`). For UDP, stopping closes the port, so audio from a
  remote receiver, which arrives seconds later, is mostly lost.
- Our own frame or burst, when it is decoded (on a second receiver with
  `--stdin`), already gets no reply and no ping (`onFrame`: `replyCall`
  cleared), sets no hold, does not end a run of CQs, goes to no QSO or QST
  tab, and is not marked as a collision (`onFrame`, `onBurst`). It appears in
  the Monitor and the Trace.
- DCD (ep4v2 `rx::Dcd`) goes busy when a frame's ASM1 passes the sync check
  and clear when the whole frame is in our audio, before it decodes. The
  channel gate waits for 2 s of clear channel after the latest of DCD clear,
  our transmission's end and any hold, then a random 0–5 s.
- After our frame, QRY or ping, the reply window is 5 s from the end of our
  transmission (`kReplyWindowMs`).

## Proposal

### 1. The option

Config, General, in the audio group: **Receive while transmitting**
(`audio/fullDuplex`, default off). When on, the receive audio is not stopped
around a transmission, for the sound card, UDP and Inhambu alike. Off, Macuco
behaves as now, which is right for a single transceiver.

### 2. Our echo

A frame or burst decoded with our callsign as the sender, while the option is
on, is our echo. It is handled as our own frames are now (section above), and
in addition:

- The Trace adds a line under it: `ECHO: our transmission 14:32:10–14:32:24,
  heard 3.4 s later`. The match is the newest of our recent transmissions
  (`txSpans_`) that ended before the echo did, within 10 s.
- The Monitor keeps both rows: the red TX row (what we sent) and the received
  row (what came back, with its Es/N0). The second row is the measurement.

### 3. The receive delay

The echo gives the delay of the receive path: the echo's end in our audio
minus our transmission's end. About 0.25 s through QO-100.

The ACK of our frame comes back through the same receiver, so it arrives
that much later. Without allowing for it, an ACK heard through a receiver with
a delay over about 1.5 s falls outside the 5 s window and the message turns
amber although it was copied.

The reply window therefore ends 5 s after our echo ends in our audio. It
starts as now, 5 s after our transmission plus the last measured delay; the
echo of this transmission moves its end; and while that echo has not come,
the window keeps waiting, up to 10 s after our transmission (the longest
delay taken as an echo). An echo never heard ends the window there.

The delay is shown on the ECHO line and, with `--debug`, on the terminal. It
is good to about 0.5 s: our transmission's end is taken when the audio
output reports it, and a negative result is shown as 0.0 s. In the
simulation a 0.35 s path read 0.2 s and 0.0 s, and a 4.1 s path 4.4 s and
3.8 s (frame and ping).

### 4. DCD: no change

Our echo makes DCD busy during our own transmission, which changes nothing
(nothing is sent while we transmit), and clear at the echo's end, our end
plus the delay. The channel gate then counts its 2 s from there: the next
send waits the delay longer, 0.25 s through QO-100. Proposed: accept this.
At the remote receiver the channel really is busy until then, and it needs
no setting.

### 5. Collisions and holds: no change

- A frame from another station that overlaps our transmission keeps its
  COLLISION mark. With full duplex we may have decoded it, but the stations
  that heard us probably did not, so "on the air during our transmission"
  stays the useful fact.
- Holds are timed from the frame's end in our audio, so with a receive delay
  they end that much later. That is harmless.

## Limits

- **A remote receiver with a long delay** (answering other stations heard on
  it) is not what this makes possible. Our ACK to a frame heard with a delay
  of more than about 1.5 s starts after the sender expects it, so the sender
  may miss it. That is the same with or without this option.
- **One transceiver.** With the option on and a single rig, the receive audio
  during TX is muted or is our own signal at full level; the receiver sees
  silence or a strong frame. Nothing breaks, but there is nothing to gain.
- **No echo cancellation.** On the same frequency at the same site, our own
  signal covers other stations; their frames during our transmission are
  lost, as now.

## Not part of this

- Sending while another station is sending (a duplex protocol).
- Using the echo's Es/N0 elsewhere (the QSO tab, reports).
- A manual delay setting, for a receiver whose echo cannot be decoded.

## Tests

- **Simulation** (`tests/link.py`): feed each station's transmission back
  into its own receive stream after 0.25 s and after 4 s. Check that the echo
  is decoded, gets the ECHO line with the right delay, gets no reply; that the
  other station's ACK is accepted within the widened window; that the gate's
  wait after a transmission grows by the delay; that with the option off
  nothing changes.
- **On air:** tested through QO-100.
