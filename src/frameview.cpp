// Author: Edson Pereira (PY2SDR).
#include "frameview.h"

#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimer>

#include "theme.h"
#include "traceview.h" // TraceView::frameHtml, the block shown in the detail pane

// Who, to whom, what, and one signal figure. The other measurements are in the
// detail pane below the table and in the Trace.
static const QStringList kCols = {"Time", "Type", "From", "To", "Grid", "Seq", "Es/N0", "Message"};

// The Type cell's background, muted, with the theme's own text color. A frame
// by its destination: BEACON blue, QST coral, TLM magenta, the others (CQ,
// a callsign, TEST) green; a burst by its type: ACK cyan, PING yellow, REQ
// amber, QRY purple. None for a burst that failed its CRC (no type) or an SOS
// (red row).
static QColor typeColor(bool isBurst, const QString &to, const QString &type, bool dark)
{
  if (!isBurst)
  {
    if (to == "BEACON")
      return dark ? QColor(0x24, 0x40, 0x5e) : QColor(0xbb, 0xde, 0xfb); // blue
    if (to == "QST")
      return dark ? QColor(0x7a, 0x34, 0x20) : QColor(0xff, 0x8a, 0x65); // coral
    if (to == "TLM")
      return dark ? QColor(0x7a, 0x1f, 0x6a) : QColor(0xf0, 0x6b, 0xd6); // magenta
    return dark ? QColor(0x2e, 0x4d, 0x30) : QColor(0xc8, 0xe6, 0xc9); // green
  }
  if (type == "ACK")
    return dark ? QColor(0x14, 0x54, 0x5c) : QColor(0x80, 0xde, 0xea); // cyan
  if (type == "SOUND")
    return dark ? QColor(0x5a, 0x54, 0x20) : QColor(0xff, 0xf5, 0x9d); // yellow (PING)
  if (type == "REQ")
    return dark ? QColor(0x5a, 0x42, 0x20) : QColor(0xff, 0xe0, 0xb2); // amber
  if (type == "QRY")
    return dark ? QColor(0x4a, 0x2c, 0x55) : QColor(0xe1, 0xbe, 0xe7); // purple
  return {};
}

// The text of a row we transmitted: red, one shade per theme. The Type cell
// keeps the theme's text on its own background.
static QColor txColor(bool dark)
{
  return dark ? QColor(0xff, 0x6b, 0x6b) : QColor(0xc6, 0x28, 0x28);
}

static QString num(double v, int p)
{
  return QString::number(v, 'f', p);
}

FrameView::FrameView(QWidget *parent) : QWidget(parent)
{
  t_ = new QTableWidget(0, kCols.size(), this);
  t_->setHorizontalHeaderLabels(kCols);
  t_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  t_->setSelectionBehavior(QAbstractItemView::SelectRows);
  t_->verticalHeader()->setVisible(false);
  // A selected row selects every column, which would draw all the column titles
  // bold; keep them plain.
  t_->horizontalHeader()->setHighlightSections(false);
  // Rows one text line high plus 2 px above and below, instead of the style's
  // default height.
  t_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
  t_->verticalHeader()->setDefaultSectionSize(t_->fontMetrics().height() + 4);
  // Size the columns once, from a representative row, then leave them fixed
  // (Interactive: still draggable). ResizeToContents re-measures every row on
  // every insert, so inserts slow down as the table grows (measured ~17 ms/row at
  // 500 rows, ~50 ms at 2000, vs a flat ~7 ms with fixed widths). The grid is
  // the widest letters a locator can have (field A-R, subsquare a-x), so no
  // grid is cut.
  static const QStringList kTemplate = {"2026-10-01 20:00:00", "PING", "WW0WWW", "BEACON",
                                        "MM00mm", "255", "-10.0", ""};
  t_->insertRow(0);
  for (int c = 0; c < kTemplate.size(); ++c)
    t_->setItem(0, c, new QTableWidgetItem(kTemplate[c]));
  t_->resizeColumnsToContents();
  t_->removeRow(0);
  t_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  t_->horizontalHeader()->setStretchLastSection(true); // Message takes the rest
  connect(t_, &QTableWidget::itemDoubleClicked, this, [this](QTableWidgetItem *it) {
    const QTableWidgetItem *first = t_->item(it->row(), 0);
    const QString           call  = first->data(Qt::UserRole + 1).toString();
    if (call.isEmpty())
      return;
    if (first->data(Qt::UserRole).toString() == QLatin1String("BEACON"))
      emit pingRequested(call);
    else
      emit replyRequested(call);
  });
  connect(t_, &QTableWidget::itemSelectionChanged, this, &FrameView::showDetail);
  // An older row selected stops the following; 5 minutes after the last
  // selection the newest row of the view is selected again, and the pane follows.
  followTimer_ = new QTimer(this);
  followTimer_->setSingleShot(true);
  followTimer_->setInterval(5 * 60 * 1000);
  connect(followTimer_, &QTimer::timeout, this, &FrameView::follow);
  // Right-click on a row: ping its sender (the only way for a station that
  // sends no beacons).
  t_->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(t_, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
    const int row = t_->rowAt(pos.y());
    if (row < 0 || !t_->item(row, 2))
      return;
    const QString from = t_->item(row, 2)->text().trimmed().toUpper();
    if (from.isEmpty() || (!myCall_.isEmpty() && from == myCall_.toUpper()))
      return;
    QMenu    m(this);
    QAction *ping = m.addAction(QString("Ping %1").arg(from));
    ping->setToolTip("Ask for a signal report: a 1.92 s PING burst, answered with an ACK");
    if (m.exec(t_->viewport()->mapToGlobal(pos)) == ping)
      emit pingRequested(from);
  });

  // Detail pane: the selected frame's measurements, as in the Trace (monospace,
  // colored, on the palette's background).
  detail_ = new QTextBrowser(this);
  QFont mono("DejaVu Sans Mono");
  mono.setStyleHint(QFont::Monospace);
  detail_->setFont(mono);
  detail_->setLineWrapMode(QTextEdit::NoWrap);

  split_ = new QSplitter(Qt::Vertical, this);
  split_->addWidget(t_);
  split_->addWidget(detail_);
  split_->setStretchFactor(0, 3);
  split_->setStretchFactor(1, 1);
  split_->setChildrenCollapsible(false);
  const QByteArray st = QSettings().value("monitor/splitter").toByteArray();
  if (!st.isEmpty())
    split_->restoreState(st);
  connect(split_, &QSplitter::splitterMoved, this,
          [this] { QSettings().setValue("monitor/splitter", split_->saveState()); });

  auto *lay = new QHBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);
  lay->addWidget(split_);
}

// The pane shows the selected row. With no row selected it keeps what
// addRow() last put there (the newest frame of the view), or stays empty
// after a view change.
void FrameView::showDetail()
{
  const QList<QTableWidgetSelectionRange> sel = t_->selectedRanges();
  if (!sel.isEmpty())
    showRow(sel.first().topRow());
  if (!sel.isEmpty() && sel.first().topRow() != newestVisibleRow())
    followTimer_->start();
  else
    followTimer_->stop();
}

void FrameView::follow()
{
  followTimer_->stop();
  const int row = newestVisibleRow();
  if (row < 0)
    return;
  t_->clearSelection();
  t_->selectRow(row); // showDetail() shows it
  t_->scrollToBottom();
}

void FrameView::showRow(int row)
{
  if (row >= 0 && row < (int)rows_.size())
    detail_->setHtml(rows_[row].isBurst ? TraceView::burstHtml(rows_[row].b)
                                        : TraceView::frameHtml(rows_[row].f));
}

int FrameView::newestVisibleRow() const
{
  for (int r = t_->rowCount() - 1; r >= 0; --r)
    if (!t_->isRowHidden(r))
      return r;
  return -1;
}

// Ctrl + / Ctrl -: the table (rows, header, columns scaled with the text, the
// operator's widths kept in proportion) and the detail pane.
void FrameView::zoom(int deltaPts)
{
  static const QString kRef = QStringLiteral("2026-10-01 20:00:00");
  const double before = QFontMetricsF(t_->font()).horizontalAdvance(kRef);
  QFont        f      = t_->font();
  f.setPointSizeF(std::max(4.0, f.pointSizeF() + deltaPts));
  t_->setFont(f);
  const double ratio = QFontMetricsF(f).horizontalAdvance(kRef) / before;
  colW_.resize(t_->columnCount() - 1);
  for (int c = 0; c < colW_.size(); ++c)
  {
    // The unrounded width from the last zoom, unless the operator has dragged
    // the column since: zooming in and back gives the same widths.
    const double w = std::lround(colW_[c]) == t_->columnWidth(c) ? colW_[c] : t_->columnWidth(c);
    colW_[c]       = w * ratio;
    t_->setColumnWidth(c, (int)std::lround(colW_[c]));
  }
  t_->verticalHeader()->setDefaultSectionSize(t_->fontMetrics().height() + 4);
  detail_->zoomIn(deltaPts);
}

void FrameView::hideByView(int row)
{
  bool show = true;
  if (view_ == "MINE")
  {
    const Row &r = rows_[row];
    show = !myCall_.isEmpty() && (r.from().toUpper() == myCall_ || r.to().toUpper() == myCall_);
  }
  else if (view_ != "ALL")
    show = t_->item(row, 0)->data(Qt::UserRole).toString() == view_;
  t_->setRowHidden(row, !show);
}

void FrameView::addFrame(const GuiFrame &f, const QString &category, const QString &replyCall)
{
  const QString dash = "—";
  // Es/N0 is a receive measurement; a frame we transmitted has none, so show
  // "TX" rather than a misleading 0.0.
  const bool        tx   = f.outgoing;
  const QStringList vals = {f.ts,
                            QStringLiteral("DATA"),
                            f.hasHeader ? f.from : dash,
                            f.hasHeader ? f.to : dash,
                            f.hasHeader ? f.grid : dash,
                            f.hasHeader ? QString::number(f.seq) : dash,
                            tx ? QStringLiteral("TX") : num(f.esn0, 1),
                            oneLine(f.text)};

  Row r;
  r.f = f;
  addRow(r, vals, category, replyCall, f.to == "SOS");
}

void FrameView::addBurst(const GuiBurst &b, const QString &category, const QString &replyCall)
{
  // A SOUND burst is a ping: the Type column says so.
  const QStringList vals = {b.ts,
                            b.type == "SOUND" ? QStringLiteral("PING") : b.type,
                            b.from,
                            b.to,
                            b.grid.isEmpty() ? QStringLiteral("—") : b.grid,
                            QString::number(b.type == "REQ" ? b.base : b.seq),
                            b.outgoing ? QStringLiteral("TX") : num(b.esn0, 1),
                            b.report >= 0 ? QStringLiteral("report %1").arg(TraceView::reportText(b.report))
                            : b.type == "SOUND" ? QStringLiteral("report?")
                            : b.type == "QRY"   ? QStringLiteral("copy? up to %1").arg(b.seq)
                            : b.type == "REQ"
                                ? TraceView::reqFrames(b)
                                : QString()};
  Row r;
  r.isBurst = true;
  r.b       = b;
  addRow(r, vals, category, replyCall, false);
}

void FrameView::addRow(const Row &r, const QStringList &vals, const QString &category,
                       const QString &replyCall, bool sos)
{
  int row = t_->rowCount();
  // The pane follows new frames of the current view while no row is selected,
  // or while the newest row of the view is selected (the selection then moves
  // to the new row). With an older row selected it stays on that frame.
  const QList<QTableWidgetSelectionRange> sel = t_->selectedRanges();
  const bool onNewest = !sel.isEmpty() && sel.first().topRow() == newestVisibleRow();
  const bool follow   = sel.isEmpty() || onNewest;
  rows_.push_back(r);
  t_->insertRow(row);
  const bool tx = r.isBurst ? r.b.outgoing : r.f.outgoing;
  for (int c = 0; c < vals.size(); ++c)
  {
    auto *it = new QTableWidgetItem(vals[c]);
    if (sos)
    {
      it->setBackground(QColor(196, 0, 0)); // emergency: whole row red/white
      it->setForeground(Qt::white);
    }
    else if (tx && c != 1)
      it->setForeground(txColor(theme::dark()));
    t_->setItem(row, c, it);
  }
  if (!sos)
  {
    const QColor bg = typeColor(r.isBurst, r.f.to, r.b.type, theme::dark());
    if (bg.isValid())
      t_->item(row, 1)->setBackground(bg);
  }
  t_->item(row, 0)->setData(Qt::UserRole, category);      // filter category
  t_->item(row, 0)->setData(Qt::UserRole + 1, replyCall); // callsign to answer
  hideByView(row);
  trimRows();
  row = t_->rowCount() - 1; // trimRows() may have dropped rows above it
  if (follow && !t_->isRowHidden(row))
  {
    t_->scrollToBottom();
    if (onNewest)
    {
      t_->clearSelection();
      t_->selectRow(row); // showDetail() shows it
    }
    else
      showRow(row);
  }
}

// Keep the Monitor bounded: past kMaxRows, drop the oldest kTrim rows in one call
// (batched so the cost is paid once per kTrim inserts, not on every insert).
void FrameView::trimRows()
{
  constexpr int kMaxRows = 5000;
  constexpr int kTrim    = 500;
  if (t_->rowCount() > kMaxRows)
  {
    t_->model()->removeRows(0, kTrim);
    rows_.erase(rows_.begin(), rows_.begin() + kTrim);
  }
}

void FrameView::setView(const QString &view, const QString &myCall)
{
  view_   = view;
  myCall_ = myCall.toUpper();
  for (int r = 0; r < t_->rowCount(); ++r)
    hideByView(r);
  // A new view starts with an empty pane; the next frame of the view fills it.
  t_->clearSelection();
  detail_->clear();
}

void FrameView::recolor(bool dark)
{
  theme::recolor(detail_->document(), dark);
  for (int row = 0; row < t_->rowCount() && row < (int)rows_.size(); ++row)
    if (rows_[row].isBurst || rows_[row].f.to != "SOS")
    {
      const QColor bg = typeColor(rows_[row].isBurst, rows_[row].f.to, rows_[row].b.type, dark);
      if (bg.isValid())
        t_->item(row, 1)->setBackground(bg);
      if (rows_[row].isBurst ? rows_[row].b.outgoing : rows_[row].f.outgoing)
        for (int c = 0; c < t_->columnCount(); ++c)
          if (c != 1)
            t_->item(row, c)->setForeground(txColor(dark));
    }
}
