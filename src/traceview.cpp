// Author: Edson Pereira (PY2SDR).
#include "traceview.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QScrollBar>
#include <QStandardPaths>
#include <cmath>

#include "ep4.h" // TONE_CENTER
#include "burstfield.h"
#include "profile.h"
#include "theme.h"

namespace
{
constexpr char COL_INFO[]  = "#263238"; // normal stage line (dark slate)
constexpr char COL_OK[]    = "#2e7d32"; // success / strong-correct ASM symbol (green)
constexpr char COL_AMBER[] = "#f57f17"; // marginal-correct ASM symbol (deep amber)
constexpr char COL_FAIL[]  = "#c62828"; // failure / ASM symbol error (red)
constexpr char COL_FRAME[] = "#0d47a1"; // frame header and message text (dark blue)

constexpr double ASM_MARGIN_GREEN_DB = 6.0; // >= green, [0, this) amber, < 0 red

QString f1(double v)
{
  return QString::number(v, 'f', 1);
}

QString f2(double v)
{
  return QString::number(v, 'f', 2);
}

QString f3(double v)
{
  return QString::number(v, 'f', 3);
}

// Stage label ("DETECT:") padded so the values align in a column across lines.
QString lbl(const QString &l)
{
  return l.leftJustified(11);
}

QString span(const char *color, const QString &text)
{
  return QStringLiteral("<span style='color:%1'>%2</span>").arg(theme::color(color), text.toHtmlEscaped());
}

// The burst type as shown: a SOUND burst is a ping.
QString shownType(const GuiBurst &b)
{
  return b.type == "SOUND" ? QStringLiteral("PING") : b.type;
}

// A burst's type, callsigns (`arrow` between them) and fields: a REQ names
// the frames it asks for (no locator); the others carry the sender's locator
// and a frame number.
QString burstWhat(const GuiBurst &b, const QString &arrow)
{
  if (b.type == "REQ")
    return QStringLiteral("REQ %1 %2 %3 · %4").arg(b.from, arrow, b.to, TraceView::reqFrames(b));
  return QStringLiteral("%1 %2 %3 %4 · %5 · #%6").arg(shownType(b), b.from, arrow, b.to, b.grid).arg(b.seq);
}

// One body line as (plain-text for the log, HTML for the colored view), indented
// two spaces under the frame's datetime header.
using Line = QPair<QString, QString>;
Line mk(const QString &text, const char *color)
{
  const QString plain = "  " + text;
  return {plain, span(color, plain)};
}

// An ASM strip: an attached sync marker's 32 *expected* symbols printed as digits, each
// colored by its per-symbol decision margin (green strong-correct / amber
// marginal / red error), prefixed by the label, an acquired marker (!) and how
// many symbols were received correctly (margin >= 0 dB, i.e. not red), e.g.
// "29/32". Label/count stay info-colored; only the digits vary. The label pads
// to 10 so the count aligns with the other stages' values, the ! protruding.
Line mkAsm(const QString &label, bool acquired, const QString &syms, const QVector<double> &margins)
{
  int correct = 0;
  for (double m : margins)
    correct += m >= 0.0;
  const QString lead = "  " + label.leftJustified(10) +
                       (acquired ? QStringLiteral("!") : QStringLiteral(" ")) +
                       QString::asprintf("%2d/%d ", correct, (int)margins.size());
  QString html = span(COL_INFO, lead);
  for (int i = 0; i < syms.size(); ++i)
  {
    const double m = (i < margins.size()) ? margins[i] : 0.0;
    const char  *c = (m >= ASM_MARGIN_GREEN_DB) ? COL_OK : (m >= 0.0) ? COL_AMBER : COL_FAIL;
    html += span(c, QString(syms[i]));
  }
  return {lead + syms, html};
}

// The message under the MSG label, without quotes, word-wrapped so no line
// passes kMsgCols columns; continuation lines start under the first one. A
// word longer than a whole line is cut.
constexpr int kMsgCols = 68;
QVector<Line> mkMsg(const QString &text)
{
  const int     width = kMsgCols - 2 - lbl("").size(); // after the indent and label column
  QVector<Line> L;
  QString       rest = oneLine(text);
  QString       label = lbl("MSG:");
  while (rest.size() > width)
  {
    const int sp  = rest.lastIndexOf(' ', width); // a space at [width] still fits
    const int cut = sp > 0 ? sp : width;
    L << mk(label + rest.left(cut), COL_FRAME);
    rest  = rest.mid(sp > 0 ? cut + 1 : cut);
    label = lbl("");
  }
  L << mk(label + rest, COL_FRAME);
  return L;
}
} // namespace

TraceView::TraceView(QWidget *parent) : QTextBrowser(parent)
{
  QFont mono("DejaVu Sans Mono");
  mono.setStyleHint(QFont::Monospace);
  setFont(mono);
  // The background is the palette's; the text colors follow the theme (span).
  // Log-style: never wrap, so the monospace columns line up (with white-space:pre
  // on each block, below) and long lines scroll horizontally instead of folding.
  setLineWrapMode(QTextEdit::NoWrap);
  // Bound the on-screen trace (each frame is one block; the oldest are
  // dropped). The daily log file still keeps everything.
  document()->setMaximumBlockCount(10000);
}

TraceView::~TraceView()
{
  if (log_)
    log_->close();
  delete log_;
}

void TraceView::ensureLog(const QString &utcDate)
{
  if (log_ && logDate_ == utcDate)
    return;
  delete log_; // closes the previous day's file
  log_ = nullptr;

  // ~/.local/share/macuco/traces, or the profile's (profile.h).
  const QString dir = profile::dataDir() + "/traces";
  QDir().mkpath(dir);
  log_ = new QFile(dir + "/trace-" + utcDate + ".log");
  log_->open(QIODevice::Append | QIODevice::Text);
  logDate_ = utcDate;
}

void TraceView::writeBlock(const QString &innerHtml, const QString &utcDate,
                           const QByteArray &logBody)
{
  append(QStringLiteral("<div style='margin-bottom:6px; white-space:pre'>%1</div>").arg(innerHtml));
  verticalScrollBar()->setValue(verticalScrollBar()->maximum());

  // ts/date names the daily file; logBody already ends each line with '\n', and
  // we add one more for the blank separator between blocks.
  ensureLog(utcDate);
  if (log_ && log_->isOpen())
  {
    log_->write(logBody);
    log_->write("\n");
    log_->flush();
  }
}

// The stage lines of one decoded frame, each as (plain text for the log, HTML).
static QVector<Line> frameLines(const GuiFrame &f)
{
  QVector<Line> L;

  // 1. Detection -- the center frequency acquisition settled on (audio Hz), its
  // offset from the nominal 1500 Hz, and how far the sync was from where
  // acquisition expected it, in ms. (Which ASM acquired the frame is the ! on
  // the ASM lines.)
  L << mk(lbl("DETECT:") + QStringLiteral("%1 Hz · Δf %2 Hz · Δt %3 ms")
                                  .arg((int)std::lround(ep4::TONE_CENTER + f.foff))
                                  .arg(QString::asprintf("%+.1f", f.foff))
                                  .arg(QString::asprintf("%+.1f", 1000.0 * f.timingOff / ep4::FS)),
          COL_INFO);

  // 2b. ASM -- the frame's two attached sync markers (ASM1 at the start, ASM2 at
  // the end), their 32 expected symbols colored by per-symbol margin; the count
  // received correctly and a ! on the one acquisition used. The split-sync
  // diversity, made visible: a faded ASM1 rescued by a clean ASM2, etc.
  if (f.asm1Valid)
    L << mkAsm("ASM1:", f.acquired == 1, f.asm1Syms, f.asm1Margin);
  if (f.asm2Valid)
    L << mkAsm("ASM2:", f.acquired == 2, f.asm2Syms, f.asm2Margin);

  // 3. Demod -- signal quality and fading: depth/nulls. (The receiver's fade
  // rate is not shown: it reads 6-8 Hz on a steady signal, so the CHANNEL line's
  // Doppler spread stands for how fast the channel changes.)
  L << mk(lbl("DEMOD:") + QStringLiteral("Es/N0 %1 dB · fade %2/%3")
                              .arg(f1(f.esn0), f2(f.fade))
                              .arg(f.fadeNulls),
          COL_INFO);

  // 3a. Channel -- Doppler spread and spill from the neighboring symbols,
  // measured against the payload modulated again from the decoded bits.
  if (f.chanValid)
    L << mk(lbl("CHANNEL:") + QStringLiteral("Doppler %1 Hz · spill %2%")
                                  .arg(f2(f.doppler), f1(100.0 * f.spill)),
            COL_INFO);

  // 4. FEC -- Viterbi (inner) then RS (outer), the share of payload symbols
  // received wrong before correction, and the decoder's grade; then, if the
  // frame decoded only on the retry, [bytes the retry assumed : list rank]
  // (rank 0 = the plain best path, i.e. no list).
  QString toneErr = f.serPct < 0 ? QStringLiteral("—") : QString::number(f.serPct, 'f', 1) + "%";
  QString fec     = QStringLiteral("Viterbi %1 · RS %2 · Errors %3 · %4")
                    .arg(f3(f.vit))
                    .arg(f.rs)
                    .arg(toneErr, f.grade);
  if (f.assumed > 0)
    fec += QStringLiteral(" · [%1:%2]").arg(f.assumed).arg(f.listRank);
  L << mk(lbl("FEC:") + fec, COL_INFO);

  // 5. The header (only frames that pass the CRC reach the Trace), then the
  // message on its own line.
  L << mk(lbl("FRAME:") + QStringLiteral("%1 > %2 · %3 · #%4").arg(f.from, f.to, f.grid).arg(f.seq),
          COL_FRAME);
  if (!f.text.isEmpty())
    L << mkMsg(f.text);
  if (!f.collision.isEmpty())
    L << mk(lbl("COLLISION:") + QStringLiteral("on the air during our transmission %1").arg(f.collision), COL_FAIL);
  if (!f.echo.isEmpty())
    L << mk(lbl("ECHO:") + f.echo, COL_INFO);
  return L;
}

// The frames a REQ asks for, from its base and mask (bit 31 the base itself),
// runs joined: "#4", "#4, 6–8", "QST #4".
QString TraceView::reqFrames(const GuiBurst &b)
{
  QStringList parts;
  for (int i = 0; i < 32; ++i)
  {
    if (!(b.mask & burstfield::mask_bit(i)))
      continue;
    int j = i;
    while (j + 1 < 32 && (b.mask & burstfield::mask_bit(j + 1)))
      ++j;
    const int first = (b.base + i) & 0xff, last = (b.base + j) & 0xff;
    parts << (j > i ? QStringLiteral("%1–%2").arg(first).arg(last) : QString::number(first));
    i = j;
  }
  return (b.qst ? QStringLiteral("QST #") : QStringLiteral("#")) + parts.join(QStringLiteral(", "));
}

QString TraceView::reportText(int code)
{
  const int db = (int)burstfield::report_db((uint8_t)code);
  if (code <= 0)
    return QStringLiteral("≤%1 dB").arg(db);
  if (code >= burstfield::REPORT_MAX)
    return QStringLiteral("≥%1 dB").arg(db);
  return QStringLiteral("%1 dB").arg(db);
}

// The stage lines of one decoded supervisory burst: the same measurements as a
// frame's, for its one preamble and its 126-symbol field.
static QVector<Line> burstLines(const GuiBurst &b)
{
  QVector<Line> L;
  L << mk(lbl("DETECT:") + QStringLiteral("%1 Hz · Δf %2 Hz · Δt %3 ms")
                                  .arg((int)std::lround(ep4::TONE_CENTER + b.foff))
                                  .arg(QString::asprintf("%+.1f", b.foff))
                                  .arg(QString::asprintf("%+.1f", 1000.0 * b.timingOff / ep4::FS)),
          COL_INFO);
  L << mkAsm("ASM:", true, b.asmSyms, b.asmMargin);
  L << mk(lbl("DEMOD:") + QStringLiteral("Es/N0 %1 dB").arg(f1(b.esn0)), COL_INFO);
  L << mk(lbl("FEC:") + QStringLiteral("Viterbi %1 · %2")
                            .arg(f3(b.vit), b.crc         ? QStringLiteral("CRC ok")
                                            : b.knownToUs ? QStringLiteral("CRC fail · known-bit decode ok")
                                                          : QStringLiteral("CRC fail · verified decode ok")),
          COL_INFO);
  QString what = burstWhat(b, QStringLiteral(">"));
  if (b.report >= 0)
    what += QStringLiteral(" · report %1").arg(TraceView::reportText(b.report));
  L << mk(lbl("BURST:") + what, COL_FRAME);
  if (!b.collision.isEmpty())
    L << mk(lbl("COLLISION:") + QStringLiteral("on the air during our transmission %1").arg(b.collision), COL_FAIL);
  if (!b.echo.isEmpty())
    L << mk(lbl("ECHO:") + b.echo, COL_INFO);
  return L;
}

QString TraceView::burstHtml(const GuiBurst &b)
{
  QVector<Line> L;
  if (b.outgoing)
  {
    QString what = burstWhat(b, QStringLiteral(">"));
    if (b.report >= 0)
      what += QStringLiteral(" · report %1").arg(reportText(b.report));
    L << mk(lbl("SENT:") + what, COL_INFO);
  }
  else
    L = burstLines(b);
  QString html = span(COL_INFO, b.ts + "Z");
  for (const auto &ln : L)
    html += QStringLiteral("<br>") + ln.second;
  return QStringLiteral("<div style='white-space:pre'>%1</div>").arg(html);
}

void TraceView::addBurst(const GuiBurst &b)
{
  emitLines(b.ts + "Z", burstLines(b));
}

QString TraceView::frameHtml(const GuiFrame &f)
{
  QVector<Line> L;
  if (f.outgoing)
  {
    L << mk(lbl("SENT:") + QStringLiteral("%1 > %2 · %3 · #%4").arg(f.from, f.to, f.grid).arg(f.seq),
            COL_INFO);
    if (!f.text.isEmpty())
      L << mkMsg(f.text);
  }
  else
    L = frameLines(f);
  QString html = span(COL_INFO, f.ts + "Z");
  for (const auto &ln : L)
    html += QStringLiteral("<br>") + ln.second;
  return QStringLiteral("<div style='white-space:pre'>%1</div>").arg(html);
}

void TraceView::emitLines(const QString &ts, const QVector<QPair<QString, QString>> &lines)
{
  // A frame block: the datetime header line, then the indented body lines.
  QString    html = span(COL_INFO, ts);
  QByteArray body = (ts + "\n").toUtf8();
  for (const auto &ln : lines)
  {
    html += QStringLiteral("<br>") + ln.second;
    body += (ln.first + "\n").toUtf8();
  }
  writeBlock(html, ts.left(10), body);
}

void TraceView::addFrame(const GuiFrame &f)
{
  emitLines(f.ts + "Z", frameLines(f)); // f.ts is a full UTC datetime; mark it as UTC
}
