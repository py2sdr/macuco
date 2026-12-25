// Author: Edson Pereira (PY2SDR).
// TxEngine -- the transmit half of the app: build EP4 frame block(s) from a
// message, or a supervisory burst, and modulate them to audio. Wraps libep4's
// tx::Transmitter and the ep4frame header primitives; mirrors the ep4v2
// `framer` tool's block layout.
// The modem carries opaque 128-byte blocks, so framing (header + CRC) is done
// here before modulation. Qt-free apart from the QString edge for callsigns.
#ifndef MACUCO_TXENGINE_H
#define MACUCO_TXENGINE_H

#include <QString>
#include <string>
#include <vector>
#include "transmitter.h"

class TxEngine
{
public:
  TxEngine() = default;

  struct Result
  {
    std::vector<float> audio;             // mono float32 @ 8 kHz, all frames back to back
    std::vector<std::string> symbols;     // the same as tone symbols, one line per frame
                                          // or burst (Inhambu, the serial transmitter)
    int                frames  = 0;       // number of EP4 frames rendered
    int                seqLast = 0;       // sequence number of the last frame (8 bits)
    QString            error;             // non-empty on failure (audio is then empty)
  };

  // Render `text` from `from` to `to` with locator `grid`, starting at sequence
  // `seq`. `from` must be a standard callsign and `grid` a 6-char Maidenhead
  // locator; `to` is a callsign or a to-all alias (CQ/QST/BEACON/TLM/TEST/SOS).
  // Long text splits across frames, as segments of one message (seq increments,
  // wrapping at 256; each frame's segment byte holds its index, More and the
  // counter bit).
  Result render(const QString &from, const QString &to, const QString &grid, int seq,
                const QString &text) const;
  // Render one frame: `payload` (at most frame::TEXT_MAX bytes of UTF-8) with
  // sequence number `seq` and segment byte `seg` (frame::seg_byte).
  Result renderFrame(const QString &from, const QString &to, const QString &grid, int seq, uint8_t seg,
                     const std::string &payload) const;

  // Render a supervisory burst (ep4v2 docs/ack-design.md), 1.92 s, of `type`
  // (burstfield::TYPE_ACK, TYPE_SOUND or TYPE_QRY). SOUND: a request to `to`
  // for a signal report; `seq` is the burst's own. QRY: "did you copy up to
  // `seq`?". ACK: the answer to `to`'s frame, SOUND or QRY number `seq`, with
  // `report` the report code (burstfield::report_code, whole dB); the others
  // send no report. `grid` is the sender's 6-character locator. Both callsigns
  // must be standard calls. On success frames is 0 and seqLast is `seq`.
  Result renderBurst(uint8_t type, const QString &from, const QString &to, const QString &grid,
                     int seq, int report) const;

  // Render a REQ burst (ep4v2 docs/segments-design.md, "Requests"): `from`
  // asks `to` to resend the frames set in `mask`, the first being the one whose
  // sequence number is `base` (8 bits, in the field's 12); `qst`: from `to`'s
  // QST counter.
  Result renderReq(const QString &from, const QString &to, int base, bool qst, uint32_t mask) const;

private:
  tx::Transmitter tx_;
};

#endif // MACUCO_TXENGINE_H
