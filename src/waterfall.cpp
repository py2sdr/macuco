// Author: Edson Pereira (PY2SDR).
#include "waterfall.h"
#include "colormaps.h"

#include <QPainter>
#include <QResizeEvent>
#include <algorithm>

WaterfallWidget::WaterfallWidget(QWidget *parent) : QWidget(parent)
{
  setAttribute(Qt::WA_PaintOnScreen, false);
  setAttribute(Qt::WA_OpaquePaintEvent, true);
  setAttribute(Qt::WA_NoSystemBackground, true);
  setAutoFillBackground(false);
  setFixedWidth(kWidth);
  setMinimumHeight(200);
  cmap::fill(lut_, "gqrx");
}

void WaterfallWidget::setColormap(int index)
{
  cmap::fill(lut_, cmap::names().value(index, "gqrx"));
  update();
}

void WaterfallWidget::setMinDb(int dbfs)
{
  minDb_ = dbfs;
}

void WaterfallWidget::setMaxDb(int dbfs)
{
  maxDb_ = dbfs;
}

void WaterfallWidget::ensureImage()
{
  const int w   = width();
  const int wfh = height() - kScaleH;
  if (w <= 0 || wfh <= 0)
    return;
  if (wf_.width() != w || wf_.height() != wfh)
  {
    wf_ = QImage(w, wfh, QImage::Format_RGB32);
    wf_.fill(Qt::black);
    offset_ = -1;
  }
}

void WaterfallWidget::resizeEvent(QResizeEvent *)
{
  ensureImage();
}

void WaterfallWidget::addLine(const QVector<float> &db)
{
  if (db.isEmpty())
    return;
  ensureImage();
  if (wf_.isNull())
    return;
  const int    w    = wf_.width();
  const int    wfh  = wf_.height();
  const double span = (maxDb_ > minDb_) ? (maxDb_ - minDb_) : 1.0;

  offset_ = (offset_ <= 0) ? wfh - 1 : offset_ - 1;

  const int bins = db.size();
  QRgb     *row  = reinterpret_cast<QRgb *>(wf_.scanLine(offset_));
  for (int x = 0; x < w; ++x)
  {
    int b = (int)((qint64)x * bins / w);
    if (b >= bins)
      b = bins - 1;
    // Interpolate between adjacent LUT entries so a narrow dB window doesn't
    // band into 256 discrete steps.
    double f  = std::clamp((db[b] - minDb_) / span, 0.0, 1.0) * 255.0;
    int    i0 = (int)f;
    int    i1 = (i0 < 255) ? i0 + 1 : 255;
    double fr = f - i0;
    QRgb   c0 = lut_[i0], c1 = lut_[i1];
    row[x]    = qRgb((int)(qRed(c0) + fr * (qRed(c1) - qRed(c0)) + 0.5),
                     (int)(qGreen(c0) + fr * (qGreen(c1) - qGreen(c0)) + 0.5),
                     (int)(qBlue(c0) + fr * (qBlue(c1) - qBlue(c0)) + 0.5));
  }
  update();
}

void WaterfallWidget::paintEvent(QPaintEvent *)
{
  QPainter  p(this);
  const int w   = width();
  const int h   = height();
  const int wfh = h - kScaleH; // waterfall sits below the top scale strip

  if (wf_.isNull() || offset_ < 0)
  {
    p.fillRect(0, kScaleH, w, wfh, Qt::black);
  }
  else
  {
    const int first = wf_.height() - offset_;
    p.drawImage(QRect(0, kScaleH, w, first), wf_, QRect(0, offset_, w, first));
    if (offset_ > 0)
      p.drawImage(QRect(0, kScaleH + first, w, offset_), wf_, QRect(0, 0, w, offset_));
  }

  // Frequency scale strip at the TOP (ticks along its bottom edge, labels above).
  p.fillRect(QRect(0, 0, w, kScaleH), QColor(20, 20, 20));
  // Fixed-pixel monospace, no antialiasing -> crisp labels that don't reflow
  // with DPI/point-size rounding.
  QFont f = p.font();
  f.setPixelSize(11);
  f.setStyleHint(QFont::Monospace);
  f.setStyleStrategy(QFont::NoAntialias);
  p.setFont(f);
  p.setRenderHint(QPainter::TextAntialiasing, false);
  auto xOf = [&](double hz) { return (int)(hz / kSpanHz * w); };
  for (int hz = 500; hz <= 2500; hz += 500)
  {
    int x = xOf(hz);
    p.setPen(QColor(140, 140, 140));
    p.drawLine(x, kScaleH - 4, x, kScaleH);
    p.setPen(QColor(70, 150, 255)); // scale font in azure blue, centered on the tick
    p.drawText(QRect(x - 24, 0, 48, kScaleH - 4), Qt::AlignHCenter | Qt::AlignBottom,
               QString::number(hz));
  }
  // Tone-position markers (1350/1450/1550/1650 Hz).
  p.setPen(QColor(255, 220, 60));
  static const int tones[4] = {1350, 1450, 1550, 1650};
  for (int t : tones)
    p.drawLine(xOf(t), kScaleH - 4, xOf(t), kScaleH);
}
