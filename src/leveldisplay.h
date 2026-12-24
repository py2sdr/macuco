// Author: Edson Pereira (PY2SDR).
// LevelDisplay -- the transmit level in dBFS ("TX -6 dBFS"), the peak of the
// transmit audio. The mouse wheel over the number steps it by 1 dB, from
// kMinDb to 0; changed() reports the new level and the owner applies it.
#ifndef MACUCO_LEVELDISPLAY_H
#define MACUCO_LEVELDISPLAY_H

#include <QLabel>

class LevelDisplay : public QLabel
{
  Q_OBJECT
public:
  static constexpr int kMinDb = -40;

  explicit LevelDisplay(QWidget *parent = nullptr);

  void setLevel(int db); // clamped to kMinDb..0
  // Fixed: 0 dBFS, grayed, the wheel does nothing (a transmitter with a fixed
  // output level, Inhambu).
  void setFixed(bool fixed);
  int  level() const
  {
    return db_;
  }
  static QString text(int db); // the label's text for `db`

signals:
  void changed(int db);

protected:
  void wheelEvent(QWheelEvent *e) override;

private:
  int db_    = 0;
  int accum_ = 0; // wheel angle not yet a whole notch (touchpads)
};

#endif // MACUCO_LEVELDISPLAY_H
