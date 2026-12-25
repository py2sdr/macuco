// Author: Edson Pereira (PY2SDR).
// RxStream -- the frames one station sent to us, or its QSTs, by sequence
// number (ep4v2 docs/segments-design.md, "Receiving"). A sender numbers the
// frames to each destination without gaps, so a gap here is frames we missed.
// The 8-bit numbers are unwrapped to a running count near the newest one
// received, so a late frame (a resend) keeps its place. add() reports what
// changed: a duplicate, the numbers newly found missing, and the messages newly
// complete; checkEnd() finds a message whose last segment never came.
//
// A frame without the counter bit comes from Macuco 1.30, which numbers all its
// frames with one counter: its numbers have gaps that are frames to others.
// Such frames go in a stream of their own (key()), each a one-frame message at
// the next local number, so they show no gaps; one with the same number and
// text as the one before is a repeat (segments-design, "Stations running
// 1.30").
#ifndef MACUCO_RXSTREAM_H
#define MACUCO_RXSTREAM_H

#include <QHash>
#include <QMap>
#include <QPair>
#include <QSet>
#include <QString>
#include <QVector>
#include <algorithm>
#include <cstdint>
#include "frame.h"

class RxStream
{
public:
  struct Frame
  {
    uint8_t seg = 0; // the segment byte (frame::seg_index, seg_more)
    QString text;
    qint64  ms  = 0; // epoch ms the frame ended on the air (or was sent)
  };
  struct Added
  {
    qint64 u         = 0;     // the frame's unwrapped number
    bool   duplicate = false; // already received: not shown again
    QVector<QPair<qint64, qint64>> missing;  // numbers newly found missing (first, last)
    QVector<QPair<qint64, QString>> complete; // messages newly complete: first number, text
  };

  // The low 8 bits of an unwrapped number: what the frame carries.
  static int wire(qint64 u)
  {
    return (int)(u & 0xff);
  }

  // The stream a frame from `from` belongs to: the sender, or for a frame from
  // Macuco 1.30 (no counter bit) the sender with kOneCounter.
  static QString key(const QString &from, uint8_t seg)
  {
    return frame::seg_counter(seg) ? from : from + kOneCounter;
  }
  static bool oneCounter(const QString &key)
  {
    return key.endsWith(kOneCounter);
  }
  static QString sender(const QString &key)
  {
    return oneCounter(key) ? key.chopped(kOneCounter.size()) : key;
  }
  static inline const QString kOneCounter = QStringLiteral(" (1.30)");

  Added add(int seq, uint8_t seg, const QString &text, qint64 endMs)
  {
    if (!frame::seg_counter(seg))
      return addOneCounter(seq, text, endMs);
    Added a;
    a.u = unwrap(seq);
    if (frames_.contains(a.u))
    {
      a.duplicate = true;
      return a;
    }
    const int idx = frame::seg_index(seg);
    if (newest_ == kNone)
    {
      if (idx > 0) // the start of this message was missed
        a.missing.push_back({a.u - idx, a.u - 1});
      newest_ = a.u;
    }
    else if (a.u > newest_)
    {
      if (a.u > newest_ + 1)
        a.missing.push_back({newest_ + 1, a.u - 1});
      newest_ = a.u;
    }
    frames_.insert(a.u, {seg, text, endMs});
    if (a.u == newest_)
    {
      lastEndMs_ = endMs;
      endOpen_   = false;
    }
    // The message this frame belongs to: complete once its segments from index
    // 0 to the one with More 0 are all here.
    const qint64 start = a.u - idx;
    QString      body;
    for (qint64 s = start; s < start + frame::SEG_MAX; ++s)
    {
      auto it = frames_.constFind(s);
      if (it == frames_.constEnd() || frame::seg_index(it->seg) != s - start)
        break;
      body += it->text;
      if (!frame::seg_more(it->seg))
      {
        if (!reported_.contains(start))
        {
          reported_.insert(start);
          a.complete.push_back({start, body});
        }
        break;
      }
    }
    return a;
  }

  // The newest frame has More 1 and nothing came for `waitMs` after it ended:
  // its message has ended without its last segment. True once, when that is
  // found; endOpen() stays true until the next frame.
  bool checkEnd(qint64 nowMs, qint64 waitMs)
  {
    if (newest_ == kNone || endOpen_ || !frame::seg_more(frames_.value(newest_).seg) || nowMs - lastEndMs_ < waitMs)
      return false;
    endOpen_ = true;
    return true;
  }

  // Requests (ep4v2 docs/segments-design.md, "Requests"): the frames to ask
  // for, starting at the missing number `first`: every missing number from
  // there to first + 31 that we know of (up to the newest, and after it when
  // the end is missing). Bit 31 is `first` (burstfield::mask_bit).
  uint32_t requestMask(qint64 first) const
  {
    uint32_t m = 0;
    for (int i = 0; i < 32; ++i)
      if (!frames_.contains(first + i) && (first + i <= newest_ || endOpen_))
        m |= 1u << (31 - i);
    return m;
  }
  // The first missing number a request without a marker starts at: the lowest
  // within the last 32 numbers heard, or the one after the newest when the end
  // is missing; kNone if nothing is missing.
  qint64 firstMissing() const
  {
    if (newest_ == kNone)
      return kNone;
    const qint64 start = frames_.firstKey() - frame::seg_index(frames_.first().seg);
    for (qint64 u = std::max(start, newest_ - 31); u <= newest_; ++u)
      if (!frames_.contains(u))
        return u;
    return endOpen_ ? newest_ + 1 : kNone;
  }
  // A QRY, "did you copy up to n?" (ep4v2 docs/ack-design.md rule 11): the
  // numbers missing from the first heard (at most 31 below n) to n, as a REQ
  // mask with its first number in *first; 0: all copied. With nothing heard
  // from this sender, n itself is missing.
  uint32_t qryMissing(int n, qint64 *first) const
  {
    const qint64 nu    = unwrap(n);
    const qint64 start = frames_.isEmpty() ? nu : std::max(nu - 31, std::min(frames_.firstKey(), nu));
    uint32_t     m     = 0;
    *first             = kNone;
    for (qint64 u = start; u <= nu; ++u)
      if (!frames_.contains(u))
      {
        if (*first == kNone)
          *first = u;
        m |= 1u << (31 - (int)(u - *first));
      }
    return m;
  }
  void markRequested(qint64 first, uint32_t mask, qint64 ms)
  {
    for (int i = 0; i < 32; ++i)
      if (mask & (1u << (31 - i)))
        requested_[first + i] = ms;
  }
  // When numbers a to b were last asked for (epoch ms), or 0.
  qint64 requestedMs(qint64 a, qint64 b) const
  {
    qint64 ms = 0;
    for (auto it = requested_.constBegin(); it != requested_.constEnd(); ++it)
      if (it.key() >= a && it.key() <= b)
        ms = std::max(ms, it.value());
    return ms;
  }
  static constexpr qint64 kNone = -(1LL << 40);

  bool endOpen() const
  {
    return endOpen_;
  }
  qint64 newest() const
  {
    return newest_;
  }
  bool empty() const
  {
    return newest_ == kNone;
  }
  const QMap<qint64, Frame> &frames() const
  {
    return frames_;
  }

private:
  qint64 unwrap(int seq) const
  {
    if (newest_ == kNone)
      return seq & 0xff;
    return newest_ + (int8_t)(uint8_t)(seq - (int)(newest_ & 0xff));
  }

  // A frame from Macuco 1.30: a one-frame message at the next local number,
  // unless it repeats the one before (the same number and text).
  Added addOneCounter(int seq, const QString &text, qint64 endMs)
  {
    Added a;
    if (newest_ != kNone && seq == lastSeq_ && text == frames_.value(newest_).text)
    {
      a.u         = newest_;
      a.duplicate = true;
      return a;
    }
    a.u        = newest_ == kNone ? 0 : newest_ + 1;
    newest_    = a.u;
    lastSeq_   = seq;
    lastEndMs_ = endMs;
    frames_.insert(a.u, {frame::seg_byte(0, false), text, endMs});
    reported_.insert(a.u);
    a.complete.push_back({a.u, text});
    return a;
  }

  QMap<qint64, Frame> frames_;
  qint64              newest_    = kNone; // highest number received
  qint64              lastEndMs_ = 0;     // epoch ms the newest frame ended
  bool                endOpen_   = false; // the newest frame's message ended without its last segment
  QSet<qint64>        reported_;          // messages already reported complete
  QHash<qint64, qint64> requested_;       // number -> epoch ms it was last asked for
  int                   lastSeq_ = -1;    // a 1.30 stream: the newest frame's own number
};

#endif // MACUCO_RXSTREAM_H
