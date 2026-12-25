// Author: Edson Pereira (PY2SDR).
// QsoView -- one station's QSO as a table over a detail pane (ep4v2
// docs/segments-design.md, "Macuco"): a row per message, sent and received,
// in the order they happened. Columns: ID (the frame's number; blank on a date
// row), Time, Message (the text, wrapped) and Es/N0 (received: ours; sent:
// the ACK's report, or what became of the message: "waiting", "no ACK").
// Received messages are green; sent ones gray until confirmed, blue once
// confirmed (ACK, or copied after a QRY), amber when
// they need the operator (no ACK, no answer, missing). A message missed (a
// gap in the sender's numbers) has an amber row of its own; a double-click on
// it asks for it (requestClicked). A double-click on an amber sent message
// asks "did you copy?" (qryClicked); the right-click menu has both, and the
// resend. A click on a row shows its instrumentation in the pane below: the
// Trace block of a received frame; for a sent one, the bursts that answered it
// (empty until one does).
//
// Directed messages are one frame. Frames from Macuco 1.30 (no counter bit)
// have a stream of their own (RxStream::key) and never show a gap.
//
// rangeHtml() renders a stream's numbers as text with markers; the QST tab
// (QstView) uses it for QSTs, which keep their segments.
#ifndef MACUCO_QSOVIEW_H
#define MACUCO_QSOVIEW_H

#include <QMap>
#include <QWidget>
#include <QVector>
#include "decoderengine.h"
#include "rxstream.h"

class QSplitter;
class QTableWidget;
class QTextBrowser;

class QsoView : public QWidget
{
  Q_OBJECT
public:
  // What became of a sent message: gray while pending, blue when confirmed,
  // amber when it needs the operator.
  enum State
  {
    Sending,  // on the air
    Waiting,  // the reply window
    Asking,   // a QRY for it is out or waiting for its answer
    Acked,    // its ACK came
    Copied,   // a QRY was answered with an ACK
    NoAck,    // no ACK in the reply window
    NoAnswer, // a QRY got no answer
    Missing   // a QRY was answered with a REQ: it is being resent
  };

  explicit QsoView(const QString &call, QWidget *parent = nullptr);

  // Our frame `f` to this station (as echoed to the Monitor), now on the air.
  void addSent(const GuiFrame &f);
  // A sent message's state and its Es/N0 cell: the ACK's report (e.g. "12.0 dB",
  // the other station's Es/N0) or the state ("waiting", "no ACK"); `burst`, if
  // given, is shown in its pane (the ACK, the QRY or its answer).
  void setSent(int seq, State st, const QString &status, const GuiBurst *burst = nullptr);
  bool hasSent(int seq) const;
  // The numbers of our sent messages that need the operator (amber), oldest
  // first; the newest sent message's number, or -1.
  QList<int> unconfirmed() const;
  int        lastSent() const;
  // A frame from `f.from` to us; endMs: epoch ms the frame ended on the air.
  RxStream::Added addReceived(const GuiFrame &f, qint64 endMs);
  RxStream       *stream(const QString &from); // the frames from `from`, or null
  void            addMissing(const QString &from, qint64 first, uint32_t mask, qint64 ms);
  void            render();                    // rebuild the table (also after a theme change)
  void            zoom(int deltaPts);

  // The HTML of a stream's numbers a to b: its messages in number order, a
  // paragraph each, with a marker where numbers are missing; `who` starts each
  // message; `sent` colors it as ours.
  // Markers that can be asked for link to "req:<from>:<first number>".
  static QString rangeHtml(const RxStream &st, qint64 a, qint64 b, const QString &from, const QString &who,
                           bool sent);

signals:
  // Ask `from` for its missing frames starting at the unwrapped number `first`.
  void requestClicked(const QString &from, qint64 first);
  // Ask `to` whether it copied our message `seq` (QRY).
  void qryClicked(const QString &to, int seq);
  // Send our frames `seqs` to `to` again.
  void resendClicked(const QString &to, const QList<int> &seqs);

private:
  enum Kind
  {
    Sent,
    Received,
    Missed
  };
  struct Row
  {
    Kind            kind;
    QString         key;        // Received, Missed: the stream (RxStream::key)
    qint64          u   = 0;    // Received, Missed: the unwrapped number
    int             seq = 0;    // the frame's number on the air
    qint64          ms  = 0;    // epoch ms (sent, or ended on the air)
    QString         text;
    GuiFrame        f;          // Sent, Received: the frame
    State           st = Sending;
    QString         status;     // Sent: the Es/N0 cell (report or state)
    QList<GuiBurst> bursts;     // Sent: the ACK, QRY and answer bursts, in order
  };
  int     rowOfSent(int seq) const; // the newest Sent row with `seq`, or -1
  void    showDetail();
  void    onDoubleClick(int tableRow);
  void    onMenu(const QPoint &pos);
  bool    amber(const Row &r) const;

  QString                 call_;
  QSplitter              *split_;
  QTableWidget           *table_;
  QTextBrowser           *detail_;
  QVector<Row>            rows_;
  QVector<int>            shown_; // table row -> rows_ index (-1: a date row)
  QMap<QString, RxStream> streams_;
};

#endif // MACUCO_QSOVIEW_H
