// Author: Edson Pereira (PY2SDR).
#include "qsoview.h"

#include <QDateTime>
#include <QHeaderView>
#include <QMenu>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QApplication>
#include <QPainter>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <algorithm>

#include "theme.h"
#include "traceview.h"

namespace
{
constexpr char TX_COLOR[]    = "#1565c0"; // sent (blue)
constexpr char RX_COLOR[]    = "#2e7d32"; // received (green)
constexpr char AMBER_COLOR[] = "#f57f17"; // a marker that can be acted on; a note
constexpr char GRAY_COLOR[]  = "#9e9e9e"; // a marker while its message may still come

QString esc(const QString &t)
{
  return t.toHtmlEscaped().replace('\n', "<br>");
}

QString span(const char *color, const QString &html)
{
  return QStringLiteral("<span style='color:%1'>%2</span>").arg(theme::color(color), html);
}

// A marker for missing numbers first to last of `from`'s stream: gray while
// they may still come; amber once their message has ended, then a link that
// asks for them (QsoView::requestClicked), with when they were last asked for.
QString marker(const RxStream &st, const QString &from, qint64 first, qint64 last, bool ended, const QString &text)
{
  if (!ended)
    return span(GRAY_COLOR, text);
  const qint64  ms   = st.requestedMs(first, last);
  const QString when = ms ? QStringLiteral(" · requested %1")
                                .arg(QDateTime::fromMSecsSinceEpoch(ms).toUTC().toString("HH:mm"))
                          : QString();
  return QStringLiteral("<a href='req:%1:%2' style='color:%3; text-decoration:none'>%4%5</a>")
      .arg(from.toHtmlEscaped())
      .arg(first)
      .arg(theme::color(AMBER_COLOR), text, when);
}
// A cell with kPad px above and below its text, which is aligned to the top
// so a wrapped message's first line, its ID, time and Es/N0 stay level. The
// background (and the selection) fills the whole cell.
class PaddedDelegate : public QStyledItemDelegate
{
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  static constexpr int kPad = 3;
  QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    return QStyledItemDelegate::sizeHint(option, index) + QSize(0, 2 * kPad);
  }
  void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    QStyle *st = opt.widget ? opt.widget->style() : QApplication::style();
    const QString text = opt.text;
    opt.text.clear();
    st->drawControl(QStyle::CE_ItemViewItem, &opt, p, opt.widget); // background, selection
    opt.text = text;
    opt.rect.adjust(0, kPad, 0, -kPad);
    opt.state &= ~QStyle::State_HasFocus;
    st->drawControl(QStyle::CE_ItemViewItem, &opt, p, opt.widget); // the text, inset
  }
};
} // namespace

QsoView::QsoView(const QString &call, QWidget *parent) : QWidget(parent), call_(call)
{
  table_ = new QTableWidget(0, 4);
  table_->setHorizontalHeaderLabels({"ID", "Time", "Message", "Es/N0"});
  table_->verticalHeader()->setVisible(false);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setWordWrap(true);
  table_->setShowGrid(false);
  table_->setContextMenuPolicy(Qt::CustomContextMenu);
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  table_->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents); // wrapped text
  table_->setItemDelegate(new PaddedDelegate(table_));
  QFont mono("DejaVu Sans Mono");
  mono.setStyleHint(QFont::Monospace);
  table_->setFont(mono);
  detail_ = new QTextBrowser;
  detail_->setFont(mono);
  split_ = new QSplitter(Qt::Vertical);
  split_->addWidget(table_);
  split_->addWidget(detail_);
  split_->setStretchFactor(0, 3);
  split_->setStretchFactor(1, 1);
  split_->setChildrenCollapsible(false);
  auto *lay = new QVBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);
  lay->addWidget(split_);
  connect(table_, &QTableWidget::itemSelectionChanged, this, &QsoView::showDetail);
  connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { onDoubleClick(row); });
  connect(table_, &QTableWidget::customContextMenuRequested, this, &QsoView::onMenu);
}

bool QsoView::amber(const Row &r) const
{
  return r.kind == Missed || (r.kind == Sent && (r.st == NoAck || r.st == NoAnswer || r.st == Missing));
}

void QsoView::addSent(const GuiFrame &f)
{
  Row r{Sent};
  r.seq    = f.seq;
  r.ms     = QDateTime::currentMSecsSinceEpoch();
  r.text   = f.text;
  r.f      = f;
  r.st     = Sending;
  r.status = QStringLiteral("sending");
  rows_.push_back(r);
  render();
}

int QsoView::rowOfSent(int seq) const
{
  for (int i = rows_.size() - 1; i >= 0; --i)
    if (rows_[i].kind == Sent && rows_[i].seq == seq)
      return i;
  return -1;
}

bool QsoView::hasSent(int seq) const
{
  return rowOfSent(seq) >= 0;
}

void QsoView::setSent(int seq, State st, const QString &status, const GuiBurst *burst)
{
  const int i = rowOfSent(seq);
  if (i < 0)
    return;
  rows_[i].st     = st;
  rows_[i].status = status;
  if (burst)
    rows_[i].bursts.push_back(*burst);
  render();
}

QList<int> QsoView::unconfirmed() const
{
  QList<int> out;
  for (const Row &r : rows_)
    if (r.kind == Sent && amber(r) && !out.contains(r.seq))
      out << r.seq;
  return out;
}

int QsoView::lastSent() const
{
  for (int i = rows_.size() - 1; i >= 0; --i)
    if (rows_[i].kind == Sent)
      return rows_[i].seq;
  return -1;
}

RxStream::Added QsoView::addReceived(const GuiFrame &f, qint64 endMs)
{
  const QString   key = RxStream::key(f.from.toUpper(), (uint8_t)f.seg); // a 1.30 sender's frames apart
  RxStream       &st  = streams_[key];
  RxStream::Added a   = st.add(f.seq, (uint8_t)f.seg, f.text, endMs);
  if (a.duplicate)
    return a;
  // A frame that was missed (and now resent) takes its row's place.
  for (Row &r : rows_)
    if (r.kind == Missed && r.key == key && r.u == a.u)
    {
      r.kind = Received;
      r.seq  = f.seq;
      r.ms   = endMs;
      r.text = f.text;
      r.f    = f;
      render();
      return a;
    }
  // Numbers newly found missing: a row each, before this frame.
  for (const auto &m : a.missing)
    for (qint64 u = m.first; u <= m.second; ++u)
    {
      Row r{Missed};
      r.key = key;
      r.u   = u;
      r.seq = RxStream::wire(u);
      r.ms  = endMs;
      rows_.push_back(r);
    }
  Row r{Received};
  r.key  = key;
  r.u    = a.u;
  r.seq  = f.seq;
  r.ms   = endMs;
  r.text = f.text;
  r.f    = f;
  rows_.push_back(r);
  render();
  return a;
}

RxStream *QsoView::stream(const QString &from)
{
  auto it = streams_.find(from);
  return it == streams_.end() ? nullptr : &it.value();
}

void QsoView::addMissing(const QString &from, qint64 first, uint32_t mask, qint64 ms)
{
  const QString key = RxStream::key(from, frame::SEG_COUNTER);
  bool changed = false;
  for (int i = 0; i < 32; ++i)
    if (mask & (1u << (31 - i)))
    {
      const qint64 u = first + i;
      bool exists = false;
      for (const Row &r : rows_)
        if (r.kind == Missed && r.key == key && r.u == u)
        {
          exists = true;
          break;
        }
      if (!exists)
      {
        Row r{Missed};
        r.key = key;
        r.u   = u;
        r.seq = RxStream::wire(u);
        r.ms  = ms;
        rows_.push_back(r);
        changed = true;
      }
    }
  if (changed)
    render();
}

void QsoView::render()
{
  QScrollBar *sb     = table_->verticalScrollBar();
  const bool  bottom = sb->value() >= sb->maximum() - 4;
  const int   keep   = sb->value();
  int         selIdx = -1;
  const auto  sel    = table_->selectedRanges();
  if (!sel.isEmpty() && sel.first().topRow() < shown_.size())
    selIdx = shown_[sel.first().topRow()];

  const QSignalBlocker block(table_);
  table_->setRowCount(0);
  shown_.clear();
  QDate day;
  int   select = -1;
  for (int i = 0; i < rows_.size(); ++i)
  {
    const Row  &r = rows_[i];
    const QDate d = QDateTime::fromMSecsSinceEpoch(r.ms).toUTC().date();
    // A date row when the day changes (UTC), the date in Time as YY-MM-DD,
    // as wide as the time.
    if (d != day)
    {
      day           = d;
      const int row = table_->rowCount();
      table_->insertRow(row);
      for (int c = 0; c < 4; ++c)
        table_->setItem(row, c, new QTableWidgetItem(c == 1 ? d.toString("yy-MM-dd") : QString()));
      shown_.push_back(-1);
    }
    const QString time = QDateTime::fromMSecsSinceEpoch(r.ms).toUTC().toString("HH:mm:ss");
    QString       msg, status;
    const char   *color = RX_COLOR;
    if (r.kind == Missed)
    {
      const RxStream &st = streams_[r.key];
      const qint64    ms = st.requestedMs(r.u, r.u);
      msg = QStringLiteral("⚠ message missed%1")
                .arg(ms ? QStringLiteral(" · requested %1")
                              .arg(QDateTime::fromMSecsSinceEpoch(ms).toUTC().toString("HH:mm"))
                        : QString());
      color = AMBER_COLOR;
    }
    else
    {
      msg = r.text;
      if (r.kind == Sent)
      {
        status = r.status; // the ACK's report (their Es/N0), or the state
        color  = amber(r) ? AMBER_COLOR : (r.st == Acked || r.st == Copied) ? TX_COLOR : GRAY_COLOR;
      }
      else
        status = QString::asprintf("%3.1f dB", r.f.esn0); // measured here
    }
    const int row = table_->rowCount();
    table_->insertRow(row);
    const QStringList vals = {QString::number(r.seq), time, msg, status};
    // ID, Time and Es/N0 are in the normal text color when Es/N0 is a number,
    // apart from a long message's color; with a state word they keep the row's
    // color (it is the state).
    const bool number = r.kind == Received || (r.kind == Sent && (r.st == Acked || r.st == Copied));
    for (int c = 0; c < 4; ++c)
    {
      auto *it = new QTableWidgetItem(vals[c]);
      if (!(c != 2 && number))
        it->setForeground(QColor(theme::color(color)));
      // Every cell at the top: a wrapped message's first line, its ID, time
      // and Es/N0 on one line. Es/N0 is right-aligned, as numbers.
      it->setTextAlignment((c == 3 ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignTop);
      if (amber(r))
        it->setToolTip(r.kind == Missed ? QStringLiteral("Double-click: ask %1 for it (REQ)").arg(call_)
                                        : QStringLiteral("Double-click: did %1 copy? (QRY)").arg(call_));
      table_->setItem(row, c, it);
    }
    shown_.push_back(i);
    if (i == selIdx)
      select = row;
  }
  if (select >= 0)
    table_->selectRow(select);
  sb->setValue(bottom ? sb->maximum() : keep);
  if (bottom)
    table_->scrollToBottom();
  showDetail();
}

void QsoView::showDetail()
{
  const auto sel = table_->selectedRanges();
  if (sel.isEmpty() || sel.first().topRow() >= shown_.size() || shown_[sel.first().topRow()] < 0)
  {
    detail_->clear();
    return;
  }
  const Row &r = rows_[shown_[sel.first().topRow()]];
  QString    html;
  if (r.kind == Missed)
    html = QStringLiteral("<p>Message number %1 from %2 was not received.</p>"
                          "<p>Double-click the row, or use its menu, to ask for it (REQ).</p>")
               .arg(r.seq)
               .arg(RxStream::sender(r.key).toHtmlEscaped());
  else
  {
    // A sent row shows only what came back (the ACK, a QRY's answer): what
    // we sent is in its row and in the Monitor and the Trace.
    if (r.kind == Received)
      html = TraceView::frameHtml(r.f);
    for (const GuiBurst &b : r.bursts)
      if (!b.outgoing)
        html += TraceView::burstHtml(b);
  }
  detail_->setHtml(html);
}

void QsoView::onDoubleClick(int tableRow)
{
  if (tableRow < 0 || tableRow >= shown_.size() || shown_[tableRow] < 0)
    return;
  const Row &r = rows_[shown_[tableRow]];
  if (r.kind == Missed)
    emit requestClicked(RxStream::sender(r.key), r.u);
  else if (r.kind == Sent && amber(r)) // a blue row: its ACK already said it was copied
    emit qryClicked(call_, r.seq);
}

void QsoView::onMenu(const QPoint &pos)
{
  const int tableRow = table_->rowAt(pos.y());
  if (tableRow < 0 || tableRow >= shown_.size() || shown_[tableRow] < 0)
    return;
  const Row &r = rows_[shown_[tableRow]];
  QMenu      m(this);
  if (r.kind == Missed)
  {
    const QString from  = RxStream::sender(r.key);
    const qint64  first = r.u;
    m.addAction(QStringLiteral("Ask %1 for it (REQ)").arg(from), this,
                [this, from, first] { emit requestClicked(from, first); });
  }
  else if (r.kind == Sent)
  {
    const int seq = r.seq;
    QAction  *q   = m.addAction(QStringLiteral("Did %1 copy? (QRY)").arg(call_), this,
                                [this, seq] { emit qryClicked(call_, seq); });
    QAction  *s   = m.addAction(QStringLiteral("Resend"), this, [this, seq] { emit resendClicked(call_, {seq}); });
    q->setEnabled(amber(r));
    s->setEnabled(amber(r));
  }
  if (!m.isEmpty())
    m.exec(table_->viewport()->mapToGlobal(pos));
}

void QsoView::zoom(int deltaPts)
{
  for (QWidget *w : {static_cast<QWidget *>(table_), static_cast<QWidget *>(detail_)})
  {
    QFont f = w->font();
    f.setPointSizeF(std::max(4.0, f.pointSizeF() + deltaPts));
    w->setFont(f);
  }
  render();
}

QString QsoView::rangeHtml(const RxStream &st, qint64 a, qint64 b, const QString &from, const QString &who,
                           bool sent)
{
  const QMap<qint64, RxStream::Frame> &fr = st.frames();
  // A message has ended at or after a number once a later frame closes a
  // message (More 0), or the newest message has timed out.
  qint64 lastDone = a - 1;
  for (auto it = fr.constBegin(); it != fr.constEnd(); ++it)
    if (!frame::seg_more(it->seg))
      lastDone = std::max(lastDone, it.key());

  QStringList paras;
  QString     cur;
  bool        prevMore = false;           // the frame just before had More 1
  qint64      msgStart = RxStream::kNone; // the number of the current message's segment 0
  for (qint64 s = a; s <= b;)
  {
    auto it = fr.constFind(s);
    if (it != fr.constEnd())
    {
      if (frame::seg_index(it->seg) == 0 && !cur.isEmpty())
      {
        paras << cur;
        cur.clear();
      }
      if (cur.isEmpty())
        cur = who;
      cur += esc(it->text);
      prevMore = frame::seg_more(it->seg);
      msgStart = s - frame::seg_index(it->seg);
      if (!prevMore)
      {
        paras << cur;
        cur.clear();
      }
      ++s;
      continue;
    }
    // A run of missing numbers, s to t: one line each. Inside a message (the
    // frame before says more follow, or the frame after is not a segment 0)
    // a line names the segment; between messages, the number.
    qint64 t = s;
    while (t + 1 <= b && !fr.contains(t + 1))
      ++t;
    auto         next   = fr.constFind(t + 1);
    const bool   goesOn = next != fr.constEnd() && frame::seg_index(next->seg) > 0; // the message goes on after the run
    const bool   inside = prevMore || goesOn;
    const qint64 start  = prevMore ? msgStart : goesOn ? next.key() - frame::seg_index(next->seg) : RxStream::kNone;
    int          total  = 0; // the message's segments, once its More 0 frame is here
    for (auto e = next; start != RxStream::kNone && e != fr.constEnd(); ++e)
    {
      if (e.key() - start != frame::seg_index(e->seg))
        break;
      if (!frame::seg_more(e->seg))
      {
        total = frame::seg_index(e->seg) + 1;
        break;
      }
    }
    const bool  ended = st.endOpen() || lastDone > t;
    QStringList lines;
    for (qint64 u = s; u <= t; ++u)
    {
      const qint64  i     = start == RxStream::kNone ? -1 : u - start;
      const QString label = i >= 0 && i < frame::SEG_MAX
                                ? (total ? QStringLiteral("⚠ segment %1 of %2 missing").arg(i + 1).arg(total)
                                         : QStringLiteral("⚠ segment %1 missing").arg(i + 1))
                                : QStringLiteral("⚠ frame missed (number %1)").arg(RxStream::wire(u));
      lines << marker(st, from, u, u, ended, label);
    }
    if (inside)
    {
      cur += (cur.isEmpty() ? who : QStringLiteral("<br>")) + lines.join("<br>");
      if (goesOn)
        cur += "<br>";
      else
      {
        paras << cur; // the run ends the message
        cur.clear();
      }
    }
    else
    {
      if (!cur.isEmpty())
        paras << cur;
      paras << lines.join("<br>");
      cur.clear();
    }
    prevMore = false;
    s        = t + 1;
  }
  if (!cur.isEmpty())
  {
    if (b == st.newest() && st.endOpen())
      cur += "<br>" + marker(st, from, b + 1, b + 32, true, QStringLiteral("⚠ end missing"));
    paras << cur;
  }
  QString html;
  for (const QString &p : std::as_const(paras))
    html += QStringLiteral("<p style='margin:0 0 10px 0'>%1</p>").arg(span(sent ? TX_COLOR : RX_COLOR, p));
  return html;
}
