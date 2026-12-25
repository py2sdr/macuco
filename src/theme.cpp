// Author: Edson Pereira (PY2SDR).
#include "theme.h"

#include <QApplication>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QVector>

namespace
{
bool gDark = false;

// Each view color (light theme) and the lighter one used on the dark background.
constexpr const char *kPairs[][2] = {
    {"#000000", "#e0e0e0"}, // QSO message text
    {"#1565c0", "#64b5f6"}, // QSO sent header (blue)
    {"#2e7d32", "#81c784"}, // QSO received header, Trace success (green)
    {"#263238", "#cfd8dc"}, // Trace stage line (slate)
    {"#f57f17", "#ffb74d"}, // Trace marginal (amber)
    {"#c62828", "#ef5350"}, // Trace failure (red)
    {"#0d47a1", "#90caf9"}, // Trace frame header and message (dark blue)
};

// The counterpart of `from` in the `dark` set, or empty if `from` is not a view color.
QString counterpart(const QString &from, bool dark)
{
  for (const auto &p : kPairs)
    if (from == QLatin1String(p[dark ? 0 : 1]))
      return QLatin1String(p[dark ? 1 : 0]);
  return QString();
}
} // namespace

namespace theme
{
bool dark()
{
  return gDark;
}

void setDark(bool on)
{
  gDark = on;
}

QPalette palette(bool dark)
{
  // The light palette is fixed: Fusion's standard palette as Qt 6.4 gives it
  // (measured). Since Qt 6.5 the standard palette follows the system, so on a
  // Windows in dark mode the light theme came out dark. Every role is set, so
  // nothing is taken from the system's palette.
  QPalette pal;
  const QColor black(0, 0, 0), white(255, 255, 255), gray(239, 239, 239),
      grayed(190, 190, 190);
  for (QPalette::ColorGroup g : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
  {
    const bool dis = g == QPalette::Disabled;
    pal.setColor(g, QPalette::WindowText, dis ? grayed : black);
    pal.setColor(g, QPalette::Button, gray);
    pal.setColor(g, QPalette::Light, white);
    pal.setColor(g, QPalette::Midlight, QColor(202, 202, 202));
    pal.setColor(g, QPalette::Dark, dis ? grayed : QColor(159, 159, 159));
    pal.setColor(g, QPalette::Mid, QColor(184, 184, 184));
    pal.setColor(g, QPalette::Text, dis ? grayed : black);
    pal.setColor(g, QPalette::BrightText, white);
    pal.setColor(g, QPalette::ButtonText, dis ? grayed : black);
    pal.setColor(g, QPalette::Base, dis ? gray : white);
    pal.setColor(g, QPalette::Window, gray);
    pal.setColor(g, QPalette::Shadow, dis ? QColor(177, 177, 177) : QColor(118, 118, 118));
    pal.setColor(g, QPalette::Highlight, dis ? QColor(145, 145, 145) : QColor(48, 140, 198));
    pal.setColor(g, QPalette::HighlightedText, white);
    pal.setColor(g, QPalette::Link, QColor(0, 0, 255));
    pal.setColor(g, QPalette::LinkVisited, QColor(255, 0, 255));
    pal.setColor(g, QPalette::AlternateBase, QColor(247, 247, 247));
    pal.setColor(g, QPalette::NoRole, black);
    pal.setColor(g, QPalette::ToolTipBase, QColor(255, 255, 220));
    pal.setColor(g, QPalette::ToolTipText, black);
    pal.setColor(g, QPalette::PlaceholderText, QColor(0, 0, 0, 128));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    pal.setColor(g, QPalette::Accent, dis ? QColor(145, 145, 145) : QColor(48, 140, 198));
#endif
  }
  if (!dark)
    return pal;
  const QColor window(53, 53, 53), base(35, 35, 35), text(224, 224, 224), off(127, 127, 127);
  pal.setColor(QPalette::Window, window);
  pal.setColor(QPalette::WindowText, text);
  pal.setColor(QPalette::Base, base);
  pal.setColor(QPalette::AlternateBase, window);
  pal.setColor(QPalette::ToolTipBase, window);
  pal.setColor(QPalette::ToolTipText, text);
  pal.setColor(QPalette::Text, text);
  pal.setColor(QPalette::PlaceholderText, off);
  pal.setColor(QPalette::Button, window);
  pal.setColor(QPalette::ButtonText, text);
  pal.setColor(QPalette::BrightText, Qt::red);
  pal.setColor(QPalette::Link, QColor(100, 181, 246));
  pal.setColor(QPalette::Highlight, QColor(58, 110, 165));
  pal.setColor(QPalette::HighlightedText, Qt::white);
  pal.setColor(QPalette::Disabled, QPalette::WindowText, off);
  pal.setColor(QPalette::Disabled, QPalette::Text, off);
  pal.setColor(QPalette::Disabled, QPalette::ButtonText, off);
  return pal;
}

QString color(const char *light)
{
  if (gDark)
  {
    const QString d = counterpart(QLatin1String(light), true);
    if (!d.isEmpty())
      return d;
  }
  return QLatin1String(light);
}

void recolor(QTextDocument *doc, bool dark)
{
  // Collect the ranges first: changing a format can merge fragments and
  // invalidate the iteration.
  struct Range
  {
    int     pos, len;
    QString to;
  };
  QVector<Range> ranges;
  for (QTextBlock b = doc->begin(); b.isValid(); b = b.next())
    for (auto it = b.begin(); !it.atEnd(); ++it)
    {
      const QTextFragment fr = it.fragment();
      if (!fr.isValid())
        continue;
      const QBrush fg = fr.charFormat().foreground();
      if (fg.style() == Qt::NoBrush)
        continue;
      const QString to = counterpart(fg.color().name(), dark);
      if (!to.isEmpty())
        ranges.append({fr.position(), fr.length(), to});
    }
  QTextCursor c(doc);
  c.beginEditBlock();
  for (const Range &r : ranges)
  {
    QTextCharFormat f;
    f.setForeground(QColor(r.to));
    c.setPosition(r.pos);
    c.setPosition(r.pos + r.len, QTextCursor::KeepAnchor);
    c.mergeCharFormat(f);
  }
  c.endEditBlock();
}
} // namespace theme
