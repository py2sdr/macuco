// Author: Edson Pereira (PY2SDR).
// The dark and light themes: the application palette, and the text colors of
// the QSO, Trace and frame-detail views. The views are written with the light
// colors; color() gives the one to use now, and recolor() swaps the colors of
// text already shown when the theme changes.
#ifndef MACUCO_THEME_H
#define MACUCO_THEME_H

#include <QPalette>
#include <QString>

class QTextDocument;

namespace theme
{
bool     dark();
void     setDark(bool on);
QPalette palette(bool dark);                     // a fixed light palette, or a dark one
QString  color(const char *light);               // `light` (#rrggbb), or its dark counterpart
void     recolor(QTextDocument *doc, bool dark); // swap the view colors to `dark` or light
} // namespace theme

#endif
