// Author: Edson Pereira (PY2SDR).
// FrameView -- the Monitor: a table of decoded frames and supervisory bursts
// (who, to whom, what) above a detail pane with the selected row's receiver
// measurements, the same block the Trace shows. Frames that failed the CRC are
// not shown (see --debug). SOS rows are drawn red/white; the Type cell has a
// background per type (typeColor: DATA green, BEACON blue, QST coral, TLM
// magenta, ACK cyan, PING yellow, REQ amber, QRY purple). Each row carries a
// filter category and, for
// answerable frames, the callsign to reply to -- double-clicking such a row
// emits replyRequested(), or pingRequested() for a BEACON row; the context menu
// of any row from another station offers a ping to its sender.
#ifndef MACUCO_FRAMEVIEW_H
#define MACUCO_FRAMEVIEW_H

#include <QWidget>
#include <QSet>
#include <deque>
#include "decoderengine.h"

QT_BEGIN_NAMESPACE
class QTableWidget;
class QTextBrowser;
class QSplitter;
class QTimer;
QT_END_NAMESPACE

class FrameView : public QWidget
{
  Q_OBJECT
public:
  explicit FrameView(QWidget *parent = nullptr);

  // `category` tags the row for the Monitor views (CQ, QST, BEACON, TLM, ...).
  // `replyCall` is the callsign a double-click should answer (empty = not
  // answerable).
  void addFrame(const GuiFrame &f, const QString &category = QString(),
                const QString &replyCall = QString());
  // A supervisory burst (ACK or SOUND) as a row: Type ACK or PING, the sender's
  // grid, and in Text the report an ACK carries ("report request" for a SOUND).
  void addBurst(const GuiBurst &b, const QString &category = QString(),
                const QString &replyCall = QString());
  // The Monitor shows one view at a time: "ALL" (every frame), "CQ", "QST",
  // "BEACON" or "TLM" (frames with that category), or "MINE" (frames from or
  // to myCall).
  void setView(const QString &view, const QString &myCall);
  void zoom(int deltaPts); // font size of the table and the detail pane (Ctrl +/-)
  void recolor(bool dark);       // the detail pane's text colors and the burst cells, on a theme change
  // Back to following new rows now (as 5 minutes after the last selection):
  // the newest row of the view selected, the table scrolled to the bottom.
  void follow();

signals:
  void replyRequested(const QString &call);
  void pingRequested(const QString &call); // a BEACON row: ask its sender for a report

private:
  // One table row: a frame or a burst.
  struct Row
  {
    bool     isBurst = false;
    GuiFrame f;
    GuiBurst b;
    QString from() const
    {
      return isBurst ? b.from : f.from;
    }

    QString to() const
    {
      return isBurst ? b.to : f.to;
    }
  };
  void addRow(const Row &r, const QStringList &vals, const QString &category,
              const QString &replyCall, bool sos);
  void hideByView(int row);
  void trimRows();     // cap the table at a fixed number of rows (oldest dropped)
  void showDetail();   // on a selection change: the selected frame
  void showRow(int row);
  int  newestVisibleRow() const; // -1 if the view shows no rows

  QTableWidget        *t_;
  QTextBrowser        *detail_;
  QSplitter           *split_;
  std::deque<Row>      rows_; // one per table row, same order
  QString              view_ = QStringLiteral("ALL");
  QString              myCall_; // for the "MINE" view
  QTimer              *followTimer_; // back to the newest row after an older one was selected
  QVector<double>      colW_;   // column widths from the last zoom, unrounded
};

#endif // MACUCO_FRAMEVIEW_H
