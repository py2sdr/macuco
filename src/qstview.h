// Author: Edson Pereira (PY2SDR).
// QstView -- the QST tab (ep4v2 docs/segments-design.md, "Macuco"): a table of
// every QST, sent and received, over a text frame. A row is one QST from one
// station: the UTC time of its first frame, the sender, its ID (the sender's
// message ID, the number both stations see), the frames received of the total
// ("2/3", or "2/?" while its last has not come), the bytes and the start of
// the text. Frames missed between two QSTs (whole bulletins not heard) are a row
// of their own. A row with missing frames is amber once its QST has ended; our
// own QSTs are blue. A click on a row shows that QST in the text frame, with
// the markers of QsoView::rangeHtml; a click on an amber marker asks the sender
// for the frames (requestClicked). A request received for one of our QSTs is
// shown in its row.
//
// Every QST frame sent or received is appended to a file, one JSON line per
// frame, ~/.local/share/macuco/qst/qst-YYYY-MM-DD.jsonl (UTC day): time, from,
// seq, segment byte, text, whether we sent it and the header format (2). load() reads all the files
// back at start, so the table, its missing frames and its resends survive
// restarts.
#ifndef MACUCO_QSTVIEW_H
#define MACUCO_QSTVIEW_H

#include <QMap>
#include <QPair>
#include <QSet>
#include <QSplitter>
#include <QVector>
#include "rxstream.h"

class QTableWidget;
class QTextBrowser;

class QstView : public QSplitter
{
  Q_OBJECT
public:
  explicit QstView(QWidget *parent = nullptr);

  void load(); // read every QST file into the table (at start)
  // A QST frame from `from`, received or (sent true) ours; ms: epoch ms it ended
  // on the air, or was sent. Written to the day's file unless a duplicate.
  RxStream::Added addFrame(const QString &from, int seq, uint8_t seg, const QString &text, qint64 ms, bool sent);
  // Senders whose last QST ended without its last segment, each with the first
  // missing number, once (as QsoView::checkEnds); ours are not checked.
  QVector<QPair<QString, int>> checkEnds(qint64 nowMs, qint64 waitMs);
  void render(); // the table colors and the text (after a theme change)
  void zoom(int deltaPts);
  RxStream *stream(const QString &from); // a sender's QST frames (ours too), or null
  // A request received for our QST frames from number `first`: shown in the
  // row of the QST it names ("requested by PY2SDR 14:32").
  void noteRequest(const QString &from, qint64 first, const QString &requester, qint64 ms);

  static QString dir(); // ~/.local/share/macuco/qst

signals:
  // An amber marker was clicked: ask `from` for its missing QST frames starting
  // at the unwrapped number `first`.
  void requestClicked(const QString &from, qint64 first);

private:
  struct Row
  {
    QString from;
    qint64  a = 0, b = -1; // the sender's numbers in this row
    bool    gap = false;   // frames missed between two QSTs
  };
  QVector<Row> rows(const QString &from) const; // one sender's rows, in number order
  void         rebuild();                       // the table from the streams
  void         showSelected();                  // the selected row in the text frame
  void         write(const QString &from, int seq, uint8_t seg, const QString &text, qint64 ms, bool sent);

  QTableWidget           *table_;
  QTextBrowser           *text_;
  QMap<QString, RxStream> streams_; // by sender
  QSet<QString>           mine_;    // senders whose QSTs we sent (our call, as it was)
  QVector<Row>            shown_;   // the table's rows, in table order
  QPair<QString, qint64>  selected_{QString(), 0}; // the selected row's sender and first number
  struct Request
  {
    QString from;  // whose QST (ours)
    qint64  first; // the first number asked for
    QString text;  // "requested by PY2SDR 14:32"
  };
  QVector<Request>        requests_; // requests received, shown in their rows
  bool                    loading_ = false;
};

#endif // MACUCO_QSTVIEW_H
