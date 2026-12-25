// Author: Edson Pereira (PY2SDR).
#include "leveldisplay.h"

#include <QFontMetrics>
#include <QStyle>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

LevelDisplay::LevelDisplay(QWidget *parent) : QLabel(parent)
{
  setFixed(false);
  setLevel(0);
}

void LevelDisplay::setFixed(bool fixed)
{
  setEnabled(!fixed); // a disabled widget gets no wheel events
  if (fixed)
  {
    setLevel(0);
    setToolTip("Inhambu transmits at a fixed level: the transmit level does not apply.");
  }
  else
    setToolTip("Transmit level: the peak of the transmit audio, 0 dBFS = full scale.\n"
               "The mouse wheel over the number steps it by 1 dB, also during a transmission.");
}

QString LevelDisplay::text(int db)
{
  return QString("TX %1 dBFS").arg(db);
}

void LevelDisplay::setLevel(int db)
{
  db_ = std::clamp(db, kMinDb, 0);
  setText(text(db_));
}

// The number under the pointer: every character has the same width, so the
// column gives the character; the number is the text between the two spaces.
void LevelDisplay::wheelEvent(QWheelEvent *e)
{
  accum_ += e->angleDelta().y();
  const int notches = accum_ / 120;
  accum_ %= 120;
  e->accept();
  if (notches == 0)
    return;
  const QString      t = QLabel::text();
  const QFontMetrics fm(font());
  const QRect        tr = QStyle::alignedRect(layoutDirection(), alignment(),
                                              QSize(fm.horizontalAdvance(t), fm.height()), contentsRect());
  const double       cw = fm.horizontalAdvance(QLatin1Char('0'));
  const int          i  = (int)std::floor((e->position().x() - tr.left()) / cw);
  if (i <= t.indexOf(' ') || i >= t.lastIndexOf(' '))
    return;
  const int db = std::clamp(db_ + notches, kMinDb, 0);
  if (db == db_)
    return;
  setLevel(db);
  emit changed(db_);
}
