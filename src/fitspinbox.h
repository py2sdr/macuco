// Author: Edson Pereira (PY2SDR).
// FitSpinBox -- a QSpinBox whose text font shrinks when the box is too narrow
// for its widest text (the range's ends with prefix and suffix, or the special
// value text), as with a large system font in a fixed-width panel. Only the
// line edit's font changes, so the box's size hint and the layout do not.
#ifndef MACUCO_FITSPINBOX_H
#define MACUCO_FITSPINBOX_H

#include <QFontMetrics>
#include <QLineEdit>
#include <QSpinBox>
#include <algorithm>

class FitSpinBox : public QSpinBox
{
public:
  using QSpinBox::QSpinBox;

protected:
  void resizeEvent(QResizeEvent *e) override
  {
    QSpinBox::resizeEvent(e);
    fit();
  }

private:
  void fit()
  {
    QStringList texts{prefix() + textFromValue(minimum()) + suffix(),
                      prefix() + textFromValue(maximum()) + suffix()};
    if (!specialValueText().isEmpty())
      texts << specialValueText();
    // QLineEdit keeps 2 px of margin at each side of its text.
    const int avail = lineEdit()->contentsRect().width() - 4;
    QFont     f     = font();
    auto      wide  = [&] {
      const QFontMetrics fm(f);
      int                w = 0;
      for (const QString &t : texts)
        w = std::max(w, fm.horizontalAdvance(t));
      return w;
    };
    // Down 0.5 pt at a time, to 60% of the box's own font at the least.
    const qreal pt = f.pointSizeF();
    if (pt > 0)
      while (wide() > avail && f.pointSizeF() - 0.5 >= pt * 0.6)
        f.setPointSizeF(f.pointSizeF() - 0.5);
    lineEdit()->setFont(f);
  }
};

#endif
