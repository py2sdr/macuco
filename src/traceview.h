// Author: Edson Pereira (PY2SDR).
// TraceView -- the receiver's decoder trace: a running, per-frame narrative of
// the pipeline (candidate -> sync -> demod -> FEC -> CRC). Each frame is a block:
// a single UTC-datetime header line, then the indented, color-coded stage lines.
// Text only, like QsoView -- monospace, colored by verdict (info / pass / fail).
// The same blocks are appended to a daily UTC log file for later analysis (config
// vs data: logs live under the app *data* dir, not ~/.config).
#ifndef MACUCO_TRACEVIEW_H
#define MACUCO_TRACEVIEW_H

#include <QTextBrowser>
#include <QVector>
#include <QPair>
#include "decoderengine.h"

QT_BEGIN_NAMESPACE
class QFile;
QT_END_NAMESPACE

class TraceView : public QTextBrowser
{
  Q_OBJECT
public:
  explicit TraceView(QWidget *parent = nullptr);
  ~TraceView() override;

  void addFrame(const GuiFrame &f);                             // a full decode story
  void addBurst(const GuiBurst &b);                             // a supervisory burst

  // One frame's block as colored HTML (the datetime line and the stage lines),
  // exactly as the Trace shows it. Used by the Monitor's detail pane. A frame we
  // transmitted gets a short block without receive measurements.
  static QString frameHtml(const GuiFrame &f);
  static QString burstHtml(const GuiBurst &b); // the same for a burst
  // A report code as text: "14 dB"; the end codes are bounds ("≤0 dB", "≥63 dB").
  static QString reportText(int code);
  static QString reqFrames(const GuiBurst &b);

private:
  // A decoded frame: the datetime header + the body lines (each a (plain-log,
  // HTML) pair). Writes the colored view and the log, then a blank separator.
  void emitLines(const QString &ts, const QVector<QPair<QString, QString>> &lines);
  // Low-level: wrap inner HTML in a block, append to the view and write the log
  // body (which already carries its own newlines), then the blank separator.
  void writeBlock(const QString &innerHtml, const QString &utcDate, const QByteArray &logBody);
  void ensureLog(const QString &utcDate); // (re)open the daily log on a date change

  QFile  *log_ = nullptr;
  QString logDate_;
};

#endif // MACUCO_TRACEVIEW_H
