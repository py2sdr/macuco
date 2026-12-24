// Author: Edson Pereira (PY2SDR).
// FreqDisplay -- the dial frequency in MHz with 1 Hz resolution ("7.044000 MHz")
// in a fixed-width font. With a rig, the mouse wheel over a digit steps that
// digit (one notch: one unit of it, carrying into the next digits); stepped()
// reports the change and the owner decides what to do with it. While no
// frequency is shown (the rig failed, or has not answered yet) the wheel does
// nothing. A click (left or right) asks for the menu,
// menuRequested(); the menu is the owner's (MainWindow::freqMenu).
#ifndef MACUCO_FREQDISPLAY_H
#define MACUCO_FREQDISPLAY_H

#include <QLabel>

class FreqDisplay : public QLabel
{
  Q_OBJECT
public:
  explicit FreqDisplay(QWidget *parent = nullptr);

  void   setFrequency(double hz); // show it, and let the wheel tune
  void   setMessage(const QString &text, const QString &tip = QString()); // no frequency
  double frequency() const
  {
    return hz_;
  }

signals:
  void stepped(double deltaHz);
  void menuRequested(const QPoint &pos); // a click on the display

protected:
  void wheelEvent(QWheelEvent *e) override;
  void mousePressEvent(QMouseEvent *e) override;

private:
  double hz_    = -1.0; // < 0: no frequency shown
  int    accum_ = 0;    // wheel angle not yet a whole notch (touchpads)
};

#endif // MACUCO_FREQDISPLAY_H
