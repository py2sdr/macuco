// Author: Edson Pereira (PY2SDR).
#include "qstview.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTextBrowser>
#include <QUrl>
#include <algorithm>
#include <limits>

#include "decoderengine.h" // oneLine
#include "profile.h"
#include "qsoview.h"
#include "theme.h"

namespace
{
const QStringList kCols = {"Time", "From", "ID", "Frames", "Bytes", "Text"};

constexpr char TX_COLOR[]    = "#1565c0"; // our QSTs (blue)
constexpr char AMBER_COLOR[] = "#f57f17"; // a QST with missing frames, ended
} // namespace

QstView::QstView(QWidget *parent) : QSplitter(Qt::Vertical, parent)
{
  table_ = new QTableWidget(0, kCols.size());
  table_->setHorizontalHeaderLabels(kCols);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->verticalHeader()->setVisible(false);
  table_->horizontalHeader()->setHighlightSections(false);
  table_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
  table_->verticalHeader()->setDefaultSectionSize(table_->fontMetrics().height() + 4);
  // Column widths from a representative row, then fixed (draggable), as the
  // Monitor does.
  static const QStringList kTemplate = {"2026-10-01 20:00:00", "WW0WWW", "65535", "32/32", "3552", ""};
  table_->insertRow(0);
  for (int c = 0; c < kTemplate.size(); ++c)
    table_->setItem(0, c, new QTableWidgetItem(kTemplate[c]));
  table_->resizeColumnsToContents();
  table_->removeRow(0);
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  table_->horizontalHeader()->setStretchLastSection(true);
  connect(table_, &QTableWidget::itemSelectionChanged, this, &QstView::showSelected);

  text_ = new QTextBrowser;
  text_->setOpenLinks(false);
  connect(text_, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
    const QStringList p = url.toString().split(':');
    if (p.size() == 3 && p[0] == "req")
      emit requestClicked(p[1], p[2].toLongLong());
  });
  QFont mono("DejaVu Sans Mono");
  mono.setStyleHint(QFont::Monospace);
  text_->setFont(mono);

  addWidget(table_);
  addWidget(text_);
  setChildrenCollapsible(false);
  setStretchFactor(0, 1);
  setStretchFactor(1, 1);
}

QString QstView::dir()
{
  // ~/.local/share/macuco/qst, or the profile's (profile.h), as for the Trace logs.
  return profile::dataDir() + "/qst";
}

void QstView::load()
{
  const QDir d(dir());
  loading_ = true;
  for (const QString &name : d.entryList({"qst-*.jsonl"}, QDir::Files, QDir::Name))
  {
    QFile f(d.filePath(name));
    if (!f.open(QIODevice::ReadOnly))
      continue;
    while (!f.atEnd())
    {
      const QJsonObject o = QJsonDocument::fromJson(f.readLine()).object();
      if (o.isEmpty())
        continue;
      const qint64 ms  = QDateTime::fromString(o.value("t").toString(), Qt::ISODateWithMs).toMSecsSinceEpoch();
      int          seq = o.value("seq").toInt();
      uint8_t      seg = (uint8_t)o.value("seg").toInt();
      // A line without "fmt" was written by the header format 3 builds (16-bit
      // numbers, no counter bit); 1.30 wrote no QST files (segments-design,
      // "Macuco").
      if (!o.contains("fmt"))
      {
        seq &= 0xff;
        seg |= frame::SEG_COUNTER;
      }
      addFrame(o.value("from").toString(), seq, seg, o.value("text").toString(), ms, o.value("sent").toBool());
    }
  }
  loading_ = false;
  rebuild();
}

void QstView::write(const QString &from, int seq, uint8_t seg, const QString &text, qint64 ms, bool sent)
{
  const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms).toUTC();
  QDir().mkpath(dir());
  QFile f(dir() + "/qst-" + t.toString("yyyy-MM-dd") + ".jsonl");
  if (!f.open(QIODevice::Append))
    return;
  QJsonObject o;
  o["t"]    = t.toString(Qt::ISODateWithMs);
  o["from"] = from;
  o["seq"]  = seq;
  o["seg"]  = seg;
  o["text"] = text;
  o["sent"] = sent;
  o["fmt"]  = frame::FORMAT_VERSION; // the header format the numbers come from
  f.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n");
}

RxStream::Added QstView::addFrame(const QString &from, int seq, uint8_t seg, const QString &text, qint64 ms,
                                  bool sent)
{
  if (sent)
    mine_.insert(from);
  RxStream::Added a = streams_[RxStream::key(from, seg)].add(seq, seg, text, ms);
  if (a.duplicate || loading_)
    return a;
  write(from, seq, seg, text, ms, sent);
  rebuild();
  return a;
}

QVector<QPair<QString, int>> QstView::checkEnds(qint64 nowMs, qint64 waitMs)
{
  QVector<QPair<QString, int>> out;
  for (auto it = streams_.begin(); it != streams_.end(); ++it)
    if (!mine_.contains(it.key()) && it->checkEnd(nowMs, waitMs))
      out.push_back({it.key(), RxStream::wire(it->newest() + 1)});
  if (!out.isEmpty())
    rebuild();
  return out;
}

// One sender's rows: each QST (from its index-0 number to its More 0 frame, or
// up to the next QST when its end is missing), and the numbers between two
// QSTs that belong to none we heard.
QVector<QstView::Row> QstView::rows(const QString &from) const
{
  const QMap<qint64, RxStream::Frame> &fr = streams_.constFind(from)->frames();
  QVector<qint64>                      starts;
  for (auto it = fr.constBegin(); it != fr.constEnd(); ++it)
    starts.push_back(it.key() - frame::seg_index(it->seg));
  std::sort(starts.begin(), starts.end());
  starts.erase(std::unique(starts.begin(), starts.end()), starts.end());

  QVector<Row> out;
  for (int i = 0; i < starts.size(); ++i)
  {
    const qint64 a    = starts[i];
    const bool   last = i + 1 == starts.size();
    const qint64 next = last ? std::numeric_limits<qint64>::max() : starts[i + 1];
    qint64       b = a, end = -1;
    for (auto it = fr.lowerBound(a); it != fr.constEnd() && it.key() < next; ++it)
    {
      b = it.key();
      if (!frame::seg_more(it->seg) && frame::seg_index(it->seg) == it.key() - a)
      {
        end = it.key();
        break;
      }
    }
    if (end >= 0)
      b = end;
    else if (!last)
      b = next - 1; // its end is missing: up to the next QST
    out.push_back({from, a, b, false});
    if (end >= 0 && !last && end + 1 < next)
      out.push_back({from, end + 1, next - 1, true});
  }
  return out;
}

void QstView::rebuild()
{
  if (loading_)
    return;
  // Every sender's rows, by the time of their first frame (a gap row: the frame
  // after it, which revealed it).
  struct Timed
  {
    qint64 ms;
    Row    row;
  };
  QVector<Timed> all;
  for (auto it = streams_.constBegin(); it != streams_.constEnd(); ++it)
  {
    const QMap<qint64, RxStream::Frame> &fr = it->frames();
    for (const Row &r : rows(it.key()))
    {
      auto f = fr.lowerBound(r.a);
      all.push_back({f != fr.constEnd() ? f->ms : 0, r});
    }
  }
  std::stable_sort(all.begin(), all.end(), [](const Timed &x, const Timed &y) { return x.ms < y.ms; });

  const QSignalBlocker block(table_);
  table_->setRowCount(0);
  shown_.clear();
  int select = -1;
  for (const Timed &t : std::as_const(all))
  {
    const Row                           &r  = t.row;
    const RxStream                      &st = streams_[r.from];
    const QMap<qint64, RxStream::Frame> &fr = st.frames();
    int                                  got = 0, bytes = 0;
    bool                                 closed = false; // its More 0 frame is here
    QString                              body;
    for (auto it = fr.lowerBound(r.a); it != fr.constEnd() && it.key() <= r.b; ++it)
    {
      ++got;
      bytes += (int)it->text.toUtf8().size();
      body += it->text;
      closed = closed || !frame::seg_more(it->seg);
    }
    const qint64 n       = r.b - r.a + 1;
    const bool   missing = got < n || !closed;
    const bool   ended   = closed || r.b < st.newest() || st.endOpen(); // no more frames will come
    QStringList  vals;
    if (r.gap)
      vals = {QString(), r.from, QString(), QStringLiteral("0/%1").arg(n), QString(),
              QStringLiteral("⚠ %1 frame%2 missed").arg(n).arg(n == 1 ? "" : "s")};
    else
      vals = {QDateTime::fromMSecsSinceEpoch(t.ms).toUTC().toString("yyyy-MM-dd HH:mm:ss"), r.from,
              RxStream::oneCounter(r.from) ? QString() : QString::number(RxStream::wire(r.a)),
              QStringLiteral("%1/%2").arg(got).arg(closed ? QString::number(n) : QStringLiteral("?")),
              QString::number(bytes), oneLine(body)};
    for (const Request &q : std::as_const(requests_))
      if (q.from == r.from && q.first >= r.a && q.first <= r.b)
        vals.last() = q.text + " · " + vals.last();
    const int row = table_->rowCount();
    table_->insertRow(row);
    const QColor color = mine_.contains(r.from)      ? QColor(theme::color(TX_COLOR))
                         : missing && (ended || r.gap) ? QColor(theme::color(AMBER_COLOR))
                                                       : QColor();
    for (int c = 0; c < vals.size(); ++c)
    {
      auto *item = new QTableWidgetItem(vals[c]);
      if (color.isValid())
        item->setForeground(color);
      table_->setItem(row, c, item);
    }
    shown_.push_back(r);
    if (r.from == selected_.first && r.a == selected_.second)
      select = row;
  }
  if (select >= 0)
    table_->selectRow(select);
  showSelected();
}

void QstView::showSelected()
{
  const QList<QTableWidgetSelectionRange> sel = table_->selectedRanges();
  if (sel.isEmpty() || sel.first().topRow() >= shown_.size())
  {
    text_->clear();
    return;
  }
  const Row &r = shown_[sel.first().topRow()];
  selected_    = {r.from, r.a};
  const bool mine = mine_.contains(r.from);
  text_->setHtml(QsoView::rangeHtml(streams_[r.from], r.a, r.b, r.from,
                                    QStringLiteral("<b>%1:</b> ").arg(r.from.toHtmlEscaped()), mine));
}

RxStream *QstView::stream(const QString &from)
{
  auto it = streams_.find(from);
  return it == streams_.end() ? nullptr : &it.value();
}

void QstView::noteRequest(const QString &from, qint64 first, const QString &requester, qint64 ms)
{
  requests_.push_back({from, first,
                       QStringLiteral("requested by %1 %2")
                           .arg(requester, QDateTime::fromMSecsSinceEpoch(ms).toUTC().toString("HH:mm"))});
  rebuild();
}

void QstView::render()
{
  rebuild();
}

void QstView::zoom(int deltaPts)
{
  text_->zoomIn(deltaPts);
}
