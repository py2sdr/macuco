// Author: Edson Pereira (PY2SDR).
// profile -- the --profile NAME option: a separate set of settings and data, so
// that several Macucos (an HF station and a QO-100 one, say) can run side by
// side. Without it, settings are in ~/.config/macuco/macuco.conf (the registry
// key macuco\macuco on Windows) and data in ~/.local/share/macuco. With it,
// settings are in ~/.config/macuco/macuco-NAME.conf (macuco\macuco-NAME) and
// data in ~/.local/share/macuco/profiles/NAME.
#ifndef MACUCO_PROFILE_H
#define MACUCO_PROFILE_H

#include <QString>

namespace profile
{
// 1 to 32 letters, digits, '-' or '_'.
bool valid(const QString &name);
// Set at startup, before any QSettings is made; sets the application name that
// QSettings uses.
void set(const QString &name);
QString name(); // empty: the default profile
// Where the data files go: ~/.local/share/macuco, or .../macuco/profiles/NAME.
QString dataDir();
} // namespace profile

#endif // MACUCO_PROFILE_H
