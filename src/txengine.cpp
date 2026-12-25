// Author: Edson Pereira (PY2SDR).
#include "txengine.h"

#include <cstring>
#include <string>
#include <algorithm>

#include "ep4.h"
#include "frame.h"
#include "crc16.h"
#include "callsign.h"
#include "addr.h"
#include "locator.h"
#include "burstfield.h"

// Compose one 128-byte block (header + payload + CRC-16 trailer) for `payload`
// (<= frame::TEXT_MAX bytes), mirroring the ep4v2 framer tool's emit_frame.
static void build_block(uint8_t block[ep4::BLOCK_BYTES], uint32_t src, uint32_t dst,
                        uint32_t loc, int seq, uint8_t seg, const std::string &payload)
{
  memset(block, 0, ep4::BLOCK_BYTES);
  frame::Header h{(uint8_t)frame::FORMAT_VERSION, frame::TYPE_DATA, loc, src, dst,
                  (uint8_t)(seq & 0xff), (uint8_t)payload.size(), seg};
  frame::put_header(block, h);
  memcpy(block + frame::HEADER_BYTES, payload.data(), payload.size());
  uint16_t crc                = crc16::compute(block, ep4::BLOCK_BYTES - ep4::CRC_BYTES);
  block[ep4::BLOCK_BYTES - 2] = (uint8_t)(crc >> 8);
  block[ep4::BLOCK_BYTES - 1] = (uint8_t)(crc & 0xff);
}

// The packed source, destination and locator, or an error in r.
static bool pack_ids(const QString &from, const QString &to, const QString &grid, uint32_t &src, uint32_t &dst,
                     uint32_t &loc, TxEngine::Result &r)
{
  if (!callsign::pack(from.toUpper().toLatin1().constData(), &src))
    r.error = QString("'%1' is not a standard callsign").arg(from);
  else if (!addr::pack(to.toUpper().toLatin1().constData(), &dst))
    r.error = QString("'%1' is not a callsign or known alias").arg(to);
  else if (!locator::pack(grid.toLatin1().constData(), &loc))
    r.error = QString("'%1' is not a valid 6-char Maidenhead locator").arg(grid);
  return r.error.isEmpty();
}

TxEngine::Result TxEngine::render(const QString &from, const QString &to, const QString &grid,
                                  int seq, const QString &text) const
{
  Result   r;
  uint32_t src, dst, loc;
  if (!pack_ids(from, to, grid, src, dst, loc, r))
    return r;

  // Split into frames of up to TEXT_MAX bytes, never inside a UTF-8 character
  // (same rule as the ep4v2 framer); at least one frame (even if empty).
  const std::string        msg = text.toUtf8().toStdString();
  std::vector<std::string> segs;
  size_t                   off = 0;
  do
  {
    const size_t len = frame::text_chunk_len(msg, off);
    segs.push_back(msg.substr(off, len));
    off += len;
  } while (off < msg.size());
  const int n = (int)segs.size();
  for (int i = 0; i < n; ++i)
  {
    uint8_t block[ep4::BLOCK_BYTES];
    build_block(block, src, dst, loc, seq + i, frame::seg_byte(i, i + 1 < n), segs[i]);
    std::vector<float> frameAudio = tx_.send_block(block);
    r.audio.insert(r.audio.end(), frameAudio.begin(), frameAudio.end());
    r.symbols.push_back(tx_.block_symbols(block));
  }
  r.frames  = n;
  r.seqLast = (seq + n - 1) & 0xff;
  return r;
}

TxEngine::Result TxEngine::renderFrame(const QString &from, const QString &to, const QString &grid, int seq,
                                       uint8_t seg, const std::string &payload) const
{
  Result   r;
  uint32_t src, dst, loc;
  if (!pack_ids(from, to, grid, src, dst, loc, r))
    return r;
  uint8_t block[ep4::BLOCK_BYTES];
  build_block(block, src, dst, loc, seq, seg, payload.substr(0, frame::TEXT_MAX));
  r.audio   = tx_.send_block(block);
  r.symbols = {tx_.block_symbols(block)};
  r.frames  = 1;
  r.seqLast = seq & 0xff;
  return r;
}

TxEngine::Result TxEngine::renderBurst(uint8_t type, const QString &from, const QString &to,
                                       const QString &grid, int seq, int report) const
{
  Result            r;
  const bool        ack = type == burstfield::TYPE_ACK;
  burstfield::Field f{type, 0, 0, (uint8_t)(seq & 0xff), (uint8_t)(ack ? report & burstfield::REPORT_MAX : 0), 0};
  if (!locator::pack(grid.toLatin1().constData(), &f.grid))
  {
    r.error = QString("'%1' is not a valid 6-char Maidenhead locator").arg(grid);
    return r;
  }
  if (!callsign::pack(from.toUpper().toLatin1().constData(), &f.src))
  {
    r.error = QString("'%1' is not a standard callsign").arg(from);
    return r;
  }
  if (!callsign::pack(to.toUpper().toLatin1().constData(), &f.dst))
  {
    r.error = QString("'%1' is not a standard callsign").arg(to);
    return r;
  }
  uint8_t info[burst::INFO_BYTES];
  burstfield::pack(f, info);
  r.audio   = tx_.send_burst(info);
  r.symbols = {tx_.burst_symbols(info)};
  r.seqLast = seq & 0xff;
  return r;
}

TxEngine::Result TxEngine::renderReq(const QString &from, const QString &to, int base, bool qst,
                                        uint32_t mask) const
{
  Result            r;
  burstfield::Field f{burstfield::TYPE_REQ, 0, 0, 0, 0, 0};
  f.base = (uint16_t)(base & 0xff); // 8-bit numbers in a 12-bit field (segments-design)
  f.qst  = qst;
  f.mask = mask;
  if (!callsign::pack(from.toUpper().toLatin1().constData(), &f.src) ||
      !callsign::pack(to.toUpper().toLatin1().constData(), &f.dst))
  {
    r.error = QString("REQ needs standard callsigns ('%1', '%2')").arg(from, to);
    return r;
  }
  uint8_t info[burst::INFO_BYTES];
  burstfield::pack(f, info);
  r.audio   = tx_.send_burst(info);
  r.symbols = {tx_.burst_symbols(info)};
  r.seqLast = base & 0xff;
  return r;
}
