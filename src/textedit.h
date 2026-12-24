// Author: Edson Pereira (PY2SDR).
// TextEdit -- a QPlainTextEdit that ignores a paste when the clipboard holds no
// data at all. Qt 6.4 (QWidgetTextControl::insertFromMimeData) crashes on such
// a paste; on Linux the clipboard is empty, for example, after the program the
// text was copied from has exited. setMaxBytes keeps the text within a number
// of UTF-8 bytes as it is typed or pasted (one frame: the CQ text, an SOS).
#ifndef MACUCO_TEXTEDIT_H
#define MACUCO_TEXTEDIT_H

#include <QMimeData>
#include <QPlainTextEdit>
#include <QTextCursor>

class TextEdit : public QPlainTextEdit
{
public:
  using QPlainTextEdit::QPlainTextEdit;

  // At most `bytes` of UTF-8 (0: no limit). What is typed or pasted beyond it
  // is cut at a character boundary; the rest of the text is kept. Text already
  // longer when the limit is set stays as it is (the caller shows it).
  void setMaxBytes(int bytes)
  {
    if (!limitOn_)
    {
      limitOn_ = true;
      last_    = toPlainText();
      connect(this, &QPlainTextEdit::textChanged, this, [this] { enforce(); });
    }
    maxBytes_ = bytes;
  }

protected:
  void insertFromMimeData(const QMimeData *source) override
  {
    if (source && !source->formats().isEmpty())
      QPlainTextEdit::insertFromMimeData(source);
  }

private:
  void enforce()
  {
    const QString now = toPlainText();
    if (cutting_ || maxBytes_ <= 0 || now.toUtf8().size() <= maxBytes_)
    {
      last_ = now;
      return;
    }
    // The edit replaced last_[p, size - q) with now[p, size - q).
    int p = 0;
    while (p < last_.size() && p < now.size() && last_[p] == now[p])
      ++p;
    int q = 0;
    while (q < last_.size() - p && q < now.size() - p && last_[last_.size() - 1 - q] == now[now.size() - 1 - q])
      ++q;
    const QString inserted = now.mid(p, now.size() - p - q);
    const int     room     = maxBytes_ - (int)(now.left(p) + now.right(q)).toUtf8().size();
    int           n = 0, used = 0;
    while (n < inserted.size())
    {
      const int len = inserted[n].isHighSurrogate() && n + 1 < inserted.size() ? 2 : 1;
      const int b   = (int)inserted.mid(n, len).toUtf8().size();
      if (used + b > room)
        break;
      used += b;
      n += len;
    }
    cutting_      = true; // the cut below changes the text again
    QTextCursor c = textCursor();
    c.setPosition(p + n);
    c.setPosition(now.size() - q, QTextCursor::KeepAnchor);
    c.removeSelectedText();
    setTextCursor(c);
    cutting_ = false;
    last_    = toPlainText();
  }

  int     maxBytes_ = 0;
  bool    limitOn_  = false;
  bool    cutting_  = false;
  QString last_;
};

#endif // MACUCO_TEXTEDIT_H
