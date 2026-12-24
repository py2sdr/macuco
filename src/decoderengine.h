// Author: Edson Pereira (PY2SDR).
// DecoderEngine -- runs libep4's rx::Receiver off the GUI thread. Emits decoded
// frames (header parsed with ep4frame), supervisory bursts and the carrier
// detect (EP4 signals only).
// Sync-gate rejects are not passed on: they are detector internals, not
// operator events (only the diagnostic log, diaglog.h, has them). The waterfall's FFT runs separately (SpectrumEngine), on its
// own thread.
#ifndef MACUCO_DECODERENGINE_H
#define MACUCO_DECODERENGINE_H

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QMetaType>

// Decoded-frame summary for the UI (worker thread -> GUI, queued).
struct GuiFrame
{
  QString ts, from, to, grid, grade, text;
  QByteArray body; // the frame's text bytes as received (a TLM frame's are binary)
  int     seq = 0, len = 0;
  int     seg = 0; // the header's segment byte (frame::seg_index, seg_more)
  bool    crc = false, hasHeader = false, dstAlias = false, outgoing = false;
  double  esn0 = 0, sync = 0, fade = 0, foff = 0, rawber = -1, vit = 0;
  double  esn0Pre   = 0; // Es/N0 over the sync symbols only (esn0: over the payload when decoded)
  int     timingOff = 0; // sync found vs. where acquisition expected it (samples)
  int     fadeNulls = 0; // deep-fade count over the frame
  // Channel measurements (ep4v2 ChannelTelem): Doppler spread (Hz) and spill
  // (fraction).
  bool    chanValid = false;
  double  doppler = 0, spill = 0;
  // Two ASM strips (ASM1 leading, ASM2 trailing): expected symbols ('0'..'3'),
  // per-symbol margins (dB), sync ratio, and which bracket acquisition used.
  QString         asm1Syms, asm2Syms;
  QVector<double> asm1Margin, asm2Margin;
  double          asm1Ratio = 0, asm2Ratio = 0;
  bool            asm1Valid = false, asm2Valid = false;
  int             acquired  = 0; // 1 = ASM1, 2 = ASM2
  double  serPct   = -1;                       // pre-FEC tone-error rate %, -1 if not analyzed
  int     rs       = 0;                        // RS corrected bytes; rs < 0 = exhausted
  int     assumed  = 0;                        // bytes assumed by the receiver's retry (0 = none)
  int     listRank = 0;                        // list Viterbi path that decoded (0 = not the list)
  int     confTx = -1, confRx = -1, confN = 0; // worst tone confusion (analyze; tooltip only)
  double  latency  = 0;                        // seconds from the end of the frame to its decode
  QString collision;                           // set by the window: our transmission it overlapped ("14:32:10–14:32:24")
  QString echo;                                // set by the window: our own frame heard back (docs/full-duplex-design.md)
};

// A supervisory burst for the UI (ACK or SOUND; ep4v2 docs/ack-design.md). The
// receiver passes up every burst that passed its sync gate; one that failed the
// CRC has no fields, only the measurements and the soft values, which the link
// layer can still check against an ACK it expects (the verified decode).
struct GuiBurst
{
  QString         ts, type, from, to, grid; // type "ACK", "SOUND", "REQ" or "type N"; empty if !crc
  bool            crc = false, outgoing = false;
  int             seq       = 0;
  int             base      = 0;     // REQ: low 12 bits of the first seq asked for
  bool            qst       = false; // REQ: the sender's QST counter
  quint32         mask      = 0;     // REQ: the frames asked for (burstfield::mask_bit)
  int             report    = -1; // ACK: the report code, whole dB (burstfield::report_code); -1 = none
  double          esn0      = 0;  // over the field when crc, else over the sync symbols
  double          sync = 0, foff = 0, vit = 0;
  int             timingOff = 0;  // samples
  QString         asmSyms;        // the sync sequence ('0'..'3') and per-symbol margins (dB)
  QVector<double> asmMargin;
  double          latency = 0;    // seconds from the end of the burst to its decode
  QString         collision;      // set by the window: our transmission it overlapped
  QString         echo;           // set by the window: our own burst heard back
  QString         matched;        // set by the link layer: what it answers ("PING seq 17")
  bool            knownToUs = false; // set by the link layer: a PING or QRY to us decoded
                                     // with our callsign known, after the CRC failed
  QVector<float>  llrs;           // for the verified decode, with scale
  float           scale = 0;
};

// The message text for one-line displays (Monitor row, Trace,
// terminal): each newline shown as "↵". The QSO transcript shows real breaks.
inline QString oneLine(const QString &s)
{
  return QString(s).replace('\n', QChar(0x21B5));
}

Q_DECLARE_METATYPE(GuiFrame)
Q_DECLARE_METATYPE(GuiBurst)

class DecoderEngine : public QObject
{
  Q_OBJECT
public:
  explicit DecoderEngine(QObject *parent = nullptr);
  ~DecoderEngine() override;

public slots:
  void init();
  void feed(const QVector<float> &s);
  void finishStream();

signals:
  void frameDecoded(const GuiFrame &f);
  void burstDecoded(const GuiBurst &b);
  // Carrier detect (ep4v2 rx::Dcd): an EP4 frame or burst started being received
  // (busy), or is all in (not busy).
  void dcdChanged(bool busy, bool burst);
  void flushed();

private:
  struct Impl;
  Impl *d_;
};

#endif // MACUCO_DECODERENGINE_H
