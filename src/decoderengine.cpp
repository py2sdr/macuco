// Author: Edson Pereira (PY2SDR).
#include "decoderengine.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <algorithm>
#include <cstring>

#include "diaglog.h"

#include "receiver.h" // libep4
#include "frame.h" // ep4frame
#include "callsign.h"
#include "addr.h"
#include "locator.h"
#include "tlm.h"
#include "burstfield.h"

struct DecoderEngine::Impl
{
  rx::Receiver *rx  = nullptr;
  long          fed = 0; // samples passed to the receiver so far

  // Diagnostic log (--diag): time in feed() and the lag behind the audio, over
  // periods of kDiagPeriodMs.
  QElapsedTimer wall;          // since the first samples arrived
  qint64        periodStart = 0, busyNs = 0, slowestNs = 0;
  long          periodFed   = 0;
  long          slowestAt   = 0; // stream position of the slowest feed(), samples
  void          diagFeed(qint64 ns, int n);
};

namespace
{
constexpr int    kDiagPeriodMs = 10000;
constexpr qint64 kSlowFeedNs   = 100000000; // a feed() over 100 ms gets its own line

QString streamTime(long samples)
{
  return QString("t=%1 s").arg((double)samples / ep4::FS, 0, 'f', 2);
}
} // namespace

// After each feed() of n samples that took ns: a line for a slow one, and every
// kDiagPeriodMs the period's summary. The lag is the wall time since the first
// samples less the audio time fed: it grows while the decoder falls behind
// (or samples are lost), and is negative when the audio comes faster than real
// time (--stdin).
void DecoderEngine::Impl::diagFeed(qint64 ns, int n)
{
  busyNs += ns;
  periodFed += n;
  if (ns > slowestNs)
  {
    slowestNs = ns;
    slowestAt = fed - n;
  }
  if (ns > kSlowFeedNs)
    diag::line(QString("decoder: slow feed %1 ms for %2 ms of audio at %3")
                   .arg(ns / 1000000)
                   .arg(n * 1000 / ep4::FS)
                   .arg(streamTime(fed - n)));
  const qint64 now = wall.elapsed();
  if (now - periodStart < kDiagPeriodMs)
    return;
  const double audioS = (double)periodFed / ep4::FS;
  const double lagS   = now / 1000.0 - (double)fed / ep4::FS;
  diag::line(QString("decoder: %1 s of audio in %2 s, feed busy %3 ms (%4% of the audio time), "
                     "slowest feed %5 ms at %6, lag %7 s, stream %8")
                 .arg(audioS, 0, 'f', 1)
                 .arg((now - periodStart) / 1000.0, 0, 'f', 1)
                 .arg(busyNs / 1000000)
                 .arg(audioS > 0 ? 100.0 * busyNs / 1e9 / audioS : 0.0, 0, 'f', 1)
                 .arg(slowestNs / 1000000)
                 .arg(streamTime(slowestAt))
                 .arg(lagS, 0, 'f', 2)
                 .arg(streamTime(fed)));
  periodStart = now;
  busyNs = slowestNs = 0;
  periodFed          = 0;
}

DecoderEngine::DecoderEngine(QObject *parent) : QObject(parent), d_(new Impl) {}

DecoderEngine::~DecoderEngine()
{
  delete d_->rx;
  delete d_;
}

void DecoderEngine::init()
{
  d_->rx = new rx::Receiver(true);
  // After a failed CRC, retry with the fill after each possible text length
  // taken as known (ep4v2 frame::fill_guesses).
  d_->rx->set_guesses(frame::fill_guesses());
  // If that fails too, a list Viterbi decode (64 paths) on the most likely length.
  d_->rx->set_list(64);

  d_->rx->on_frame = [this](const rx::Frame &f) {
    GuiFrame g;
    g.ts        = QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd HH:mm:ss");
    g.grade     = QString::fromStdString(f.fec.grade);
    g.crc       = f.fec.crc_ok;
    g.esn0      = f.demod.esn0_db;
    g.esn0Pre   = f.demod.esn0_db;
    g.sync      = f.demod.sync_ratio;
    g.timingOff = f.demod.timing_off;
    g.fade      = f.demod.fade_depth;
    g.fadeNulls = f.demod.fade_nulls;
    g.foff      = f.demod.f_off_hz;
    g.chanValid = f.chan.valid;
    g.doppler   = f.chan.doppler_hz;
    g.spill     = f.chan.spill;
    // A decoded frame's Es/N0 is measured over the whole payload (ep4v2
    // ChannelTelem::esn0_db): 1,286 symbols instead of the 32 sync symbols, and
    // no ceiling near 29.5 dB.
    if (f.chan.valid)
      g.esn0 = f.chan.esn0_db;
    // Two ASM strips: the acquired bracket (asm_*, sync_ratio) plus the other
    // one scored for the diversity view (asm_other_*). Place them by position --
    // ASM1 leading, ASM2 trailing -- using the modem's `acquired` flag.
    auto fillAsm = [](QString &syms, QVector<double> &marg, const uint8_t *s, const float *m) {
      for (int i = 0; i < ep4::PREAMBLE_SYNC_SYMS; ++i)
      {
        syms.append(QChar('0' + (s[i] & 3)));
        marg.append(m[i]);
      }
    };
    g.acquired             = f.demod.acquired;
    QString         *aSyms = (f.demod.acquired == 2) ? &g.asm2Syms : &g.asm1Syms;
    QVector<double> *aMarg = (f.demod.acquired == 2) ? &g.asm2Margin : &g.asm1Margin;
    fillAsm(*aSyms, *aMarg, f.demod.asm_syms, f.demod.asm_margin_db);
    if (f.demod.acquired == 2)
    {
      g.asm2Ratio = f.demod.sync_ratio;
      g.asm2Valid = true;
    }
    else
    {
      g.asm1Ratio = f.demod.sync_ratio;
      g.asm1Valid = true;
    }
    if (f.demod.asm_other_valid)
    {
      QString         *oSyms = (f.demod.acquired == 2) ? &g.asm1Syms : &g.asm2Syms;
      QVector<double> *oMarg = (f.demod.acquired == 2) ? &g.asm1Margin : &g.asm2Margin;
      fillAsm(*oSyms, *oMarg, f.demod.asm_other_syms, f.demod.asm_other_margin_db);
      if (f.demod.acquired == 2)
      {
        g.asm1Ratio = f.demod.asm_other_ratio;
        g.asm1Valid = true;
      }
      else
      {
        g.asm2Ratio = f.demod.asm_other_ratio;
        g.asm2Valid = true;
      }
    }
    g.rs       = f.fec.rs_corrected;
    g.vit      = f.fec.vit;
    g.assumed  = f.fec.assumed;
    g.listRank = f.fec.list_rank;
    g.rawber   = f.fec.analyzed ? f.fec.raw_ber : -1.0;
    g.serPct   = f.fec.analyzed ? 100.0 * f.fec.err_syms / ep4::PAYLOAD_SYMS : -1.0;
    g.confTx   = f.fec.conf_tx;
    g.confRx   = f.fec.conf_rx;
    g.confN    = f.fec.conf_n;
    // The frame ends tone + ASM1 + payload + tone + ASM2 + trailer after its start (t0,
    // corrected by the timing the sync found); everything fed after that is
    // decode delay.
    constexpr long kFrameSyms = 2L * (ep4::PREAMBLE_TONE_SYMS + ep4::PREAMBLE_SYNC_SYMS) + ep4::PAYLOAD_SYMS +
                                ep4::TRAIL_SYMS;
    g.latency = (double)(d_->fed - (f.demod.t0 + f.demod.timing_off + kFrameSyms * ep4::SAMP_PER_SYM)) / ep4::FS;
    // Another header format is reported in the text, not read with this layout.
    if (f.fec.crc_ok && f.payload.size() >= (size_t)frame::HEADER_BYTES &&
        !frame::format_ok(frame::get_header(f.payload.data())))
      g.text = QString("EP4 header format %1; Macuco reads format %2")
                   .arg(frame::get_header(f.payload.data()).ver)
                   .arg(frame::FORMAT_VERSION);
    else if (f.fec.crc_ok && f.payload.size() >= (size_t)frame::HEADER_BYTES)
    {
      frame::Header h = frame::get_header(f.payload.data());
      char          src[7], dst[addr::STR_MAX], grid[7];
      callsign::unpack(h.src, src);
      addr::unpack(h.dst, dst);
      if (!locator::unpack(h.locator, grid))
        std::strcpy(grid, "??????");
      g.hasHeader = true;
      g.dstAlias  = addr::is_alias(h.dst);
      g.from      = src;
      g.to        = dst;
      g.grid      = grid;
      g.seq       = h.seq;
      g.seg       = h.seg;
      g.len       = h.len;
      int         len  = h.len > frame::TEXT_MAX ? frame::TEXT_MAX : h.len;
      const char *body = reinterpret_cast<const char *>(f.payload.data()) + frame::HEADER_BYTES;
      g.body           = QByteArray(body, len);
      g.text           = QString::fromUtf8(body, len);
      // A TLM frame in the telemetry format (or a later version of it) is
      // binary: its bytes in hex, as text would be noise. The TLM tab decodes it.
      tlm::Info ti;
      if (!std::strcmp(dst, "TLM") && tlm::decode(reinterpret_cast<const uint8_t *>(body), len, ti) != tlm::TEXT)
        g.text = QString::fromLatin1(g.body.toHex(' ').toUpper());
    }
    if (diag::on())
      diag::line(QString("frame: %1, %2, from %3, Es/N0 %4 dB, guess %5, list rank %6, decoded %7 s after its end")
                     .arg(streamTime(f.demod.t0))
                     .arg(g.crc ? "CRC ok" : "CRC failed")
                     .arg(g.from.isEmpty() ? QStringLiteral("?") : g.from)
                     .arg(g.esn0, 0, 'f', 1)
                     .arg(g.assumed)
                     .arg(g.listRank)
                     .arg(g.latency, 0, 'f', 2));
    emit frameDecoded(g);
  };
  d_->rx->on_burst = [this](const rx::Burst &b) {
    GuiBurst g;
    g.ts        = QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd HH:mm:ss");
    g.crc       = b.crc_ok;
    g.esn0      = b.crc_ok ? b.esn0_db : b.demod.esn0_db;
    g.sync      = b.demod.sync_ratio;
    g.foff      = b.demod.f_off_hz;
    g.timingOff = b.demod.timing_off;
    g.vit       = b.vit;
    for (int i = 0; i < ep4::PREAMBLE_SYNC_SYMS; ++i)
    {
      g.asmSyms.append(QChar('0' + (b.demod.asm_syms[i] & 3)));
      g.asmMargin.append(b.demod.asm_margin_db[i]);
    }
    // The burst ends burst::SYMS symbols after its start (t0, corrected by the
    // timing the sync found); everything fed after that is decode delay. The
    // sound card's own capture buffer is not counted.
    const long end = b.demod.t0 + b.demod.timing_off + (long)burst::SYMS * ep4::SAMP_PER_SYM;
    g.latency      = (double)(d_->fed - end) / ep4::FS;
    g.llrs         = QVector<float>(b.llrs.begin(), b.llrs.end());
    g.scale        = d_->rx->scale();
    if (b.crc_ok)
    {
      const burstfield::Field f = burstfield::unpack(b.info);
      char                    src[addr::STR_MAX], dst[addr::STR_MAX], grid[7];
      callsign::unpack(f.src, src);
      callsign::unpack(f.dst, dst);
      if (!locator::unpack(f.grid, grid))
        std::strcpy(grid, "??????");
      g.from = src;
      g.to   = dst;
      g.grid = grid;
      g.seq  = f.seq;
      g.type = f.type == burstfield::TYPE_ACK      ? QStringLiteral("ACK")
               : f.type == burstfield::TYPE_SOUND  ? QStringLiteral("SOUND")
               : f.type == burstfield::TYPE_REQ    ? QStringLiteral("REQ")
               : f.type == burstfield::TYPE_QRY    ? QStringLiteral("QRY")
                                                   : QStringLiteral("type %1").arg(f.type);
      if (f.type == burstfield::TYPE_ACK)
        g.report = f.report;
      if (f.type == burstfield::TYPE_REQ)
      {
        g.grid.clear(); // a REQ carries no locator
        g.base = f.base;
        g.qst  = f.qst;
        g.mask = f.mask;
      }
    }
    if (diag::on())
      diag::line(QString("burst: %1, %2 %3, from %4, Es/N0 %5 dB, decoded %6 s after its end")
                     .arg(streamTime(b.demod.t0))
                     .arg(g.crc ? "CRC ok" : "CRC failed")
                     .arg(g.type)
                     .arg(g.from.isEmpty() ? QStringLiteral("?") : g.from)
                     .arg(g.esn0, 0, 'f', 1)
                     .arg(g.latency, 0, 'f', 2));
    emit burstDecoded(g);
  };
  d_->rx->on_dcd = [this](const rx::Dcd &d) {
    if (diag::on())
      diag::line(QString("dcd: %1, %2 t=%3-%4 s")
                     .arg(d.busy ? "busy" : "clear", d.burst ? "burst" : "frame")
                     .arg(d.start_s, 0, 'f', 2)
                     .arg(d.end_s, 0, 'f', 2));
    emit dcdChanged(d.busy, d.burst);
  };
  if (diag::on()) // only for the log: rejects are not passed on to the window
    d_->rx->on_reject = [](const rx::Reject &r) {
      diag::line(QString("reject: %1, sync ratio %2 (gate %3)")
                     .arg(streamTime(r.t0))
                     .arg(r.sync_ratio, 0, 'f', 3)
                     .arg(r.gate, 0, 'f', 2));
    };
}

void DecoderEngine::feed(const QVector<float> &s)
{
  if (!d_->rx || s.isEmpty())
    return;
  d_->fed += s.size(); // before feed(): a burst event inside it sees the whole chunk
  if (!diag::on())
  {
    d_->rx->feed(s.constData(), s.size());
    return;
  }
  if (!d_->wall.isValid())
  {
    d_->wall.start();
    diag::line(QString("decoder: first audio, %1 samples").arg(s.size()));
  }
  QElapsedTimer t;
  t.start();
  d_->rx->feed(s.constData(), s.size());
  d_->diagFeed(t.nsecsElapsed(), s.size());
}

void DecoderEngine::finishStream()
{
  if (d_->rx)
    d_->rx->flush();
  emit flushed();
}
