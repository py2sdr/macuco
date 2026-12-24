// Author: Edson Pereira (PY2SDR).
#include "freqdisplay.h"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QWheelEvent>
#include <cmath>

FreqDisplay::FreqDisplay(QWidget *parent) : QLabel(parent)
{
}

void FreqDisplay::setFrequency(double hz)
{
  hz_ = hz;
  setText(QString::number(hz / 1e6, 'f', 6) + " MHz");
  setToolTip("Dial frequency. The mouse wheel over a digit tunes the rig;\n"
             "click for the saved frequencies.");
}

void FreqDisplay::mousePressEvent(QMouseEvent *e)
{
  if (e->button() == Qt::LeftButton || e->button() == Qt::RightButton)
  {
    emit menuRequested(e->pos());
    e->accept();
    return;
  }
  QLabel::mousePressEvent(e);
}

void FreqDisplay::setMessage(const QString &text, const QString &tip)
{
  hz_ = -1.0;
  setText(text);
  setToolTip(tip);
}

// The digit under the pointer: the text is centered and every character has the
// same width, so the column gives the character, and its distance from the
// decimal point gives the digit's value in Hz.
void FreqDisplay::wheelEvent(QWheelEvent *e)
{
  if (hz_ < 0)
    return;
  accum_ += e->angleDelta().y();
  const int notches = accum_ / 120;
  accum_ %= 120;
  e->accept();
  if (notches == 0)
    return;
  const QString     t  = text();
  const QFontMetrics fm(font());
  const QRect       cr = contentsRect();
  const double      cw = fm.horizontalAdvance(QLatin1Char('0'));
  const double      x0 = cr.left() + (cr.width() - fm.horizontalAdvance(t)) / 2.0;
  const int         i  = (int)std::floor((e->position().x() - x0) / cw);
  const int         dot = t.indexOf('.');
  if (i < 0 || i >= t.size() || !t.at(i).isDigit() || dot < 0)
    return;
  const int    exp  = i < dot ? 6 + (dot - i - 1) : 6 - (i - dot); // Hz = 10^exp
  const double step = std::pow(10.0, exp);
  emit stepped(notches * step);
}
