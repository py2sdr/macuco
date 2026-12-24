// Author: Edson Pereira (PY2SDR).
#include "icons.h"

#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <cmath>
#include <functional>

namespace
{
using Draw = std::function<void(QPainter &)>; // paints on the 24 x 24 grid

constexpr double kPi = 3.14159265358979323846; // M_PI is not standard (MSVC)

// An icon engine that paints at the size and scale asked for, instead of
// scaling a stored bitmap. Disabled icons are drawn at 40% opacity.
class PaintedIcon : public QIconEngine
{
public:
  explicit PaintedIcon(Draw d) : draw_(std::move(d))
  {
  }

  void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State) override
  {
    const double side = std::min(rect.width(), rect.height());
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->translate(rect.x() + (rect.width() - side) / 2, rect.y() + (rect.height() - side) / 2);
    p->scale(side / 24.0, side / 24.0);
    if (mode == QIcon::Disabled)
      p->setOpacity(0.4);
    draw_(*p);
    p->restore();
  }

  QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
  {
    return scaledPixmap(size, mode, state, 1.0);
  }

  QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state,
                       qreal scale) override
  {
    QPixmap pm(size * scale);
    pm.setDevicePixelRatio(scale);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    paint(&p, QRect(QPoint(0, 0), size), mode, state);
    return pm;
  }

  QIconEngine *clone() const override
  {
    return new PaintedIcon(draw_);
  }

private:
  Draw draw_;
};

QIcon make(Draw d)
{
  return QIcon(new PaintedIcon(std::move(d)));
}

QPen roundPen(const QColor &c, double w)
{
  return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

// Gear outline: 8 tapered teeth, every corner rounded (a quadratic curve
// through each corner of the plain outline), and a center hole.
QPainterPath gearPath()
{
  constexpr int    kTeeth = 8;
  constexpr double kTip = 10.6, kRoot = 7.9;        // radii
  constexpr double kHalfTip = 10.0, kHalfRoot = 14.0; // half tooth width, degrees
  constexpr double kRound   = 1.25;                 // corner rounding, grid units

  QList<QPointF> v;
  for (int k = 0; k < kTeeth; ++k)
  {
    const double c = k * 360.0 / kTeeth - 90.0;
    const double ang[4] = {c - kHalfRoot, c - kHalfTip, c + kHalfTip, c + kHalfRoot};
    const double rad[4] = {kRoot, kTip, kTip, kRoot};
    for (int i = 0; i < 4; ++i)
    {
      const double a = ang[i] * kPi / 180.0;
      v.append(QPointF(12 + rad[i] * std::cos(a), 12 + rad[i] * std::sin(a)));
    }
  }
  // The point `d` from `from` towards `to`, at most half way.
  auto toward = [](QPointF from, QPointF to, double d) {
    const QPointF e = to - from;
    const double  f = std::min(d / std::hypot(e.x(), e.y()), 0.5);
    return from + e * f;
  };
  QPainterPath path;
  const int    n = v.size();
  for (int i = 0; i < n; ++i)
  {
    const QPointF prev = v[(i + n - 1) % n], cur = v[i], next = v[(i + 1) % n];
    const QPointF a = toward(cur, prev, kRound), b = toward(cur, next, kRound);
    if (i == 0)
      path.moveTo(a);
    else
      path.lineTo(a);
    path.quadTo(cur, b);
  }
  path.closeSubpath();
  path.addEllipse(QPointF(12, 12), 3.2, 3.2);
  path.setFillRule(Qt::OddEvenFill);
  return path;
}
} // namespace

namespace icons
{
QIcon gear()
{
  return make([](QPainter &p) { p.fillPath(gearPath(), QColor("#9aa3ad")); });
}

QIcon sun()
{
  return make([](QPainter &p) {
    const QColor c("#f5b301");
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(QPointF(12, 12), 4.6, 4.6);
    p.setPen(roundPen(c, 2.0));
    for (int k = 0; k < 8; ++k) // rays from radius 7.2 to 9.8
    {
      const double a = k * kPi / 4;
      p.drawLine(QPointF(12 + 7.2 * std::cos(a), 12 + 7.2 * std::sin(a)),
                 QPointF(12 + 9.8 * std::cos(a), 12 + 9.8 * std::sin(a)));
    }
  });
}

QIcon moon()
{
  return make([](QPainter &p) {
    QPainterPath disc, cut;
    disc.addEllipse(QPointF(11, 13), 8.5, 8.5);
    cut.addEllipse(QPointF(16, 8.5), 7.0, 7.0);
    p.fillPath(disc.subtracted(cut), QColor("#5b6b82"));
  });
}

QIcon help()
{
  return make([](QPainter &p) {
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#3a7bd5"));
    p.drawEllipse(QPointF(12, 12), 10.5, 10.5);
    // A question mark from the font, bold, centered.
    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(16);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRectF(0, 0, 24, 24), Qt::AlignCenter, QStringLiteral("?"));
  });
}

QIcon power()
{
  return make([](QPainter &p) {
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#d9473b"));
    p.drawEllipse(QPointF(12, 12), 10.5, 10.5);
    // Power symbol: a ring open at the top, and a bar through the gap.
    QPainterPath ring;
    ring.arcMoveTo(QRectF(12 - 5.6, 12.1 - 5.6, 11.2, 11.2), 131.4);
    ring.arcTo(QRectF(12 - 5.6, 12.1 - 5.6, 11.2, 11.2), 131.4, 277.2);
    p.setPen(roundPen(Qt::white, 2.2));
    p.setBrush(Qt::NoBrush);
    p.drawPath(ring);
    p.drawLine(QPointF(12, 5.6), QPointF(12, 11.6));
  });
}
} // namespace icons
