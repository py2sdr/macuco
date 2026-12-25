// Author: Edson Pereira (PY2SDR).
// The control bar's icons, drawn in code so they look the same on every system
// (a desktop icon theme exists on Linux only) and stay sharp at any size and
// screen scaling. Each is drawn on a 24 x 24 grid and scaled to the size asked.
#ifndef MACUCO_ICONS_H
#define MACUCO_ICONS_H

#include <QIcon>

namespace icons
{
QIcon gear();  // Config
QIcon sun();   // switch to the light theme
QIcon moon();  // switch to the dark theme
QIcon help();  // Help
QIcon power(); // Exit
} // namespace icons

#endif
