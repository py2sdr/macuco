// Author: Edson Pereira (PY2SDR).
#include "tlmview.h"

#include <QDateTime>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QSettings>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimer>
#include <cmath>

#include "locator.h"
#include "theme.h"

// Station type, position, height, temperatures, battery and where it is from
// here. The times, satellites, heading, speed, climb and the payload are in the
// pane; the sender is the sub-tab.
static const QStringList kCols = {"Time",  "Type",   "Lat", "Lon", "Alt m", "T1 °C",
                                  "T2 °C", "Batt V", "Az",  "El",  "km"};

// The pane's colors, as the Trace's (theme::recolor swaps them).
static const char COL_INFO[]  = "#263238"; // values (slate)
static const char COL_FRAME[] = "#0d47a1"; // the header line (dark blue)
static const char COL_AMBER[] = "#f57f17"; // no fix

static const QString kDash = QStringLiteral("—");

static QString num(double v, int p)
{
  return QString::number(v, 'f', p);
}

static QString signedNum(double v, int p)
{
  return (v > 0 ? QStringLiteral("+") : QString()) + num(v, p);
}

// "23.11000° S", "48.39000° W".
static QString hemi(double deg, int p, char pos, char neg)
{
  return QStringLiteral("%1° %2").arg(num(std::fabs(deg), p)).arg(QChar(deg < 0 ? neg : pos));
}

// The station type (ep4v2 docs/tlm-format.md): its name, "—" for 0 (not
// stated), the number for a reserved type (8-15).
static QString typeText(const tlm::Info &t)
{
  if (const char *n = tlm::type_name(t.type()))
    return QString::fromLatin1(n);
  return t.type() == tlm::TYPE_NONE ? kDash : QString::number(t.type());
}

static QString utc(qint64 secs)
{
  return QDateTime::fromSecsSinceEpoch(secs, Qt::UTC).toString("yyyy-MM-dd HH:mm:ss");
}

// The sender's time if it has one, else when the frame arrived (Unix seconds).
static qint64 refTime(const GuiFrame &f, const tlm::Info &t)
{
  if (t.time != tlm::NA_TIME)
    return t.time;
  QDateTime rx = QDateTime::fromString(f.ts, "yyyy-MM-dd HH:mm:ss");
  rx.setTimeSpec(Qt::UTC);
  return rx.toSecsSinceEpoch();
}

// Where the sender is from the operator's grid; false with no fix or no grid.
static bool lookFrom(const QString &myGrid, const tlm::Info &t, tlm::Look *out)
{
  double lat0, lon0;
  if (!t.fix() || !locator::to_degrees(myGrid.toLatin1().constData(), &lat0, &lon0))
    return false;
  *out = tlm::look(lat0, lon0, tlm::lat_deg(t.lat), tlm::lon_deg(t.lon), t.alt != tlm::NA_U16 ? t.alt : 0.0);
  return true;
}

TlmStation::TlmStation(QWidget *parent) : QWidget(parent)
{
  t_ = new QTableWidget(0, kCols.size(), this);
  t_->setHorizontalHeaderLabels(kCols);
  t_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  t_->setSelectionBehavior(QAbstractItemView::SelectRows);
  t_->setSelectionMode(QAbstractItemView::SingleSelection);
  t_->verticalHeader()->setVisible(false);
  t_->horizontalHeader()->setHighlightSections(false);
  t_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
  t_->verticalHeader()->setDefaultSectionSize(t_->fontMetrics().height() + 4);
  // Column widths from a representative row, then fixed (as in the Monitor).
  static const QStringList kTemplate = {"2026-10-01 20:00:00", "land vehicle", "-23.1100", "-148.3900",
                                        "31250",               "-41.3",        "-41.3",    "3.712",
                                        "359",                 "-0.5",         "1999"};
  t_->insertRow(0);
  for (int c = 0; c < kTemplate.size(); ++c)
    t_->setItem(0, c, new QTableWidgetItem(kTemplate[c]));
  t_->resizeColumnsToContents();
  t_->removeRow(0);
  t_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive); // all numbers: none stretches
  connect(t_, &QTableWidget::itemSelectionChanged, this, &TlmStation::showDetail);
  followTimer_ = new QTimer(this);
  followTimer_->setSingleShot(true);
  followTimer_->setInterval(5 * 60 * 1000);
  connect(followTimer_, &QTimer::timeout, this, [this] {
    if (t_->rowCount() == 0)
      return;
    t_->clearSelection();
    t_->selectRow(t_->rowCount() - 1); // showDetail() shows it
    t_->scrollToBottom();
  });

  detail_ = new QTextBrowser(this);
  QFont mono("DejaVu Sans Mono");
  mono.setStyleHint(QFont::Monospace);
  detail_->setFont(mono);
  detail_->setLineWrapMode(QTextEdit::NoWrap);

  split_ = new QSplitter(Qt::Vertical, this);
  split_->addWidget(t_);
  split_->addWidget(detail_);
  split_->setStretchFactor(0, 3);
  split_->setStretchFactor(1, 2);
  split_->setChildrenCollapsible(false);
  const QByteArray st = QSettings().value("tlm/splitter").toByteArray();
  if (!st.isEmpty())
    split_->restoreState(st);
  connect(split_, &QSplitter::splitterMoved, this,
          [this] { QSettings().setValue("tlm/splitter", split_->saveState()); });

  auto *lay = new QHBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);
  lay->addWidget(split_);
}

void TlmStation::addFrame(const GuiFrame &f, const tlm::Info &t, const QString &myGrid)
{
  tlm::Look         l;
  const bool        az   = lookFrom(myGrid, t, &l);
  const tlm::Info  &v    = t;
  const QStringList vals = {
      f.ts,
      typeText(v),
      v.fix() ? num(tlm::lat_deg(v.lat), 4) : kDash,
      v.fix() ? num(tlm::lon_deg(v.lon), 4) : kDash,
      v.fix() && v.alt != tlm::NA_U16 ? QString::number(v.alt) : kDash,
      v.t1 != tlm::NA_S16 ? num(v.t1 / 10.0, 1) : kDash,
      v.t2 != tlm::NA_S16 ? num(v.t2 / 10.0, 1) : kDash,
      v.battery != tlm::NA_U16 ? num(v.battery / 1000.0, 3) : kDash,
      az ? num(l.az, 0) : kDash,
      az ? num(l.el, 1) : kDash,
      az ? num(l.km, 0) : kDash};

  const QList<QTableWidgetSelectionRange> sel = t_->selectedRanges();
  const bool onNewest = !sel.isEmpty() && sel.first().topRow() == t_->rowCount() - 1;
  const bool follow   = sel.isEmpty() || onNewest;
  rows_.push_back({f, t, myGrid});
  int row = t_->rowCount();
  t_->insertRow(row);
  for (int c = 0; c < vals.size(); ++c)
  {
    auto *it = new QTableWidgetItem(vals[c]);
    if (c >= 2)
      it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter); // numbers
    t_->setItem(row, c, it);
  }
  // Bounded as the Monitor: past 5000 rows, the oldest 500 go.
  if (t_->rowCount() > 5000)
  {
    t_->model()->removeRows(0, 500);
    rows_.erase(rows_.begin(), rows_.begin() + 500);
  }
  row = t_->rowCount() - 1;
  if (follow)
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

void TlmStation::showDetail()
{
  const QList<QTableWidgetSelectionRange> sel = t_->selectedRanges();
  if (!sel.isEmpty())
    showRow(sel.first().topRow());
  if (!sel.isEmpty() && sel.first().topRow() != t_->rowCount() - 1)
    followTimer_->start();
  else
    followTimer_->stop();
}

void TlmStation::showRow(int row)
{
  if (row >= 0 && row < (int)rows_.size())
    detail_->setHtml(html(rows_[row]));
}

// The selected frame, one field group per line, labels in a column as in the
// Trace:
//   2026-12-12 13:45:20Z  W1ABC > TLM · GG56tv · seq 0
//     TYPE:      balloon
//     TIME:      2026-12-12 13:45:12 UTC
//     FIX:       13:45:07 UTC · 5 s old · 9 satellites
//     POSITION:  23.11000° S · 48.39000° W · 31250 m
//     ...
QString TlmStation::html(const Row &r)
{
  const tlm::Info &t = r.t;
  auto line = [](const QString &label, const QString &value, const char *color = COL_INFO) {
    const QString text = "  " + label.leftJustified(11) + value;
    return QStringLiteral("<br><span style='color:%1'>%2</span>").arg(theme::color(color), text.toHtmlEscaped());
  };
  const QString dot = QStringLiteral(" · ");

  QString h = QStringLiteral("<span style='color:%1'>%2</span>")
                  .arg(theme::color(COL_FRAME),
                       QStringLiteral("%1Z  %2 > TLM · %3 · seq %4 · format %5")
                           .arg(r.f.ts, r.f.from, r.f.grid)
                           .arg(r.f.seq)
                           .arg(t.version)
                           .toHtmlEscaped());

  h += line("TYPE:", t.type() == tlm::TYPE_NONE ? QStringLiteral("not stated") : typeText(t));
  h += line("TIME:", t.time != tlm::NA_TIME ? utc(t.time) + " UTC" : QStringLiteral("not set"));

  const qint64 fx = tlm::fix_unix(t.fix_time, refTime(r.f, t));
  QStringList  fix;
  if (fx >= 0)
  {
    fix << QDateTime::fromSecsSinceEpoch(fx, Qt::UTC).toString("HH:mm:ss") + " UTC";
    fix << QStringLiteral("%1 s old").arg(refTime(r.f, t) - fx);
  }
  if (!t.fix())
    fix.prepend(QStringLiteral("no fix"));
  fix << (t.sats != tlm::NA_U8 ? QStringLiteral("%1 satellites").arg(t.sats) : QStringLiteral("satellites —"));
  h += line("FIX:", fix.join(dot), t.fix() ? COL_INFO : COL_AMBER);

  const QString alt = t.alt != tlm::NA_U16 ? QStringLiteral("%1 m").arg(t.alt) : QStringLiteral("altitude —");
  if (t.fix() || t.lat != 0 || t.lon != 0)
    h += line(t.fix() ? "POSITION:" : "LAST FIX:",
              hemi(tlm::lat_deg(t.lat), 5, 'N', 'S') + dot + hemi(tlm::lon_deg(t.lon), 5, 'E', 'W') + dot + alt,
              t.fix() ? COL_INFO : COL_AMBER);
  else
    h += line("POSITION:", QStringLiteral("none"), COL_AMBER);

  QStringList mo;
  mo << (t.heading != tlm::NA_U16 ? QStringLiteral("heading %1°").arg(num(t.heading / 10.0, 1))
                                  : QStringLiteral("heading —"));
  mo << (t.speed != tlm::NA_U8 ? QStringLiteral("%1 m/s").arg(t.speed) : QStringLiteral("speed —"));
  if (t.vspeed == tlm::NA_S16)
    mo << QStringLiteral("climb —");
  else
    mo << QStringLiteral("%1 %2 m/s")
              .arg(t.vspeed < 0 ? "descending" : "climbing", num(std::abs(t.vspeed) / 100.0, 2));
  h += line("MOTION:", mo.join(dot));

  auto temp = [](int16_t v) {
    return v != tlm::NA_S16 ? signedNum(v / 10.0, 1) + " °C" : kDash;
  };
  h += line("TEMP:", QStringLiteral("T1 %1").arg(temp(t.t1)) + dot + QStringLiteral("T2 %1").arg(temp(t.t2)));
  h += line("BATTERY:", t.battery != tlm::NA_U16 ? num(t.battery / 1000.0, 3) + " V" : kDash);
  h += line("RESETS:", QString::number(t.resets));

  tlm::Look l;
  if (lookFrom(r.myGrid, t, &l))
    h += line("AZ/EL:", QStringLiteral("%1° / %2°").arg(num(l.az, 1), num(l.el, 1)) + dot +
                            QStringLiteral("%1 km  (from %2)").arg(num(l.km, 0), r.myGrid));
  else
    h += line("AZ/EL:", r.myGrid.isEmpty() ? QStringLiteral("— (no locator set)") : QStringLiteral("— (no fix)"));

  QStringList hex;
  for (uint8_t b : t.payload)
    hex << QStringLiteral("%1").arg(b, 2, 16, QChar('0')).toUpper();
  // 16 bytes per line, continuation lines under the first.
  if (hex.isEmpty())
    h += line("PAYLOAD:", QStringLiteral("none"));
  for (int i = 0; i < hex.size(); i += 16)
    h += line(i == 0 ? QStringLiteral("PAYLOAD:") : QString(), hex.mid(i, 16).join(' '));
  if (!hex.isEmpty())
    h += line(QString(), QStringLiteral("(%1 bytes)").arg(hex.size()));
  return QStringLiteral("<div style='white-space:pre'>%1</div>").arg(h);
}

// Ctrl + / Ctrl -: as the Monitor (columns scaled with the text).
void TlmStation::zoom(int deltaPts)
{
  static const QString kRef   = QStringLiteral("2026-10-01 20:00:00");
  const double         before = QFontMetricsF(t_->font()).horizontalAdvance(kRef);
  QFont                f      = t_->font();
  f.setPointSizeF(std::max(4.0, f.pointSizeF() + deltaPts));
  t_->setFont(f);
  const double ratio = QFontMetricsF(f).horizontalAdvance(kRef) / before;
  colW_.resize(t_->columnCount());
  for (int c = 0; c < colW_.size(); ++c)
  {
    const double w = std::lround(colW_[c]) == t_->columnWidth(c) ? colW_[c] : t_->columnWidth(c);
    colW_[c]       = w * ratio;
    t_->setColumnWidth(c, (int)std::lround(colW_[c]));
  }
  t_->verticalHeader()->setDefaultSectionSize(t_->fontMetrics().height() + 4);
  detail_->zoomIn(deltaPts);
}

void TlmStation::recolor(bool dark)
{
  theme::recolor(detail_->document(), dark);
}

TlmView::TlmView(QWidget *parent) : QWidget(parent)
{
  tabs_     = new QTabWidget(this);
  auto *lay = new QHBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);
  lay->addWidget(tabs_);
}

void TlmView::addFrame(const GuiFrame &f, const tlm::Info &t, const QString &myGrid)
{
  const QString call = f.from.toUpper();
  TlmStation   *s    = stations_.value(call);
  if (!s)
  {
    s = new TlmStation;
    if (zoom_)
      s->zoom(zoom_); // match the current zoom level
    tabs_->addTab(s, call);
    stations_.insert(call, s);
  }
  s->addFrame(f, t, myGrid);
}

void TlmView::zoom(int deltaPts)
{
  zoom_ += deltaPts;
  for (TlmStation *s : std::as_const(stations_))
    s->zoom(deltaPts);
}

void TlmView::recolor(bool dark)
{
  for (TlmStation *s : std::as_const(stations_))
    s->recolor(dark);
}
