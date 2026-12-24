// Author: Edson Pereira (PY2SDR).
#include "profile.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QStandardPaths>

namespace
{
QString g_name;
}

bool profile::valid(const QString &name)
{
  static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));
  return re.match(name).hasMatch();
}

void profile::set(const QString &name)
{
  g_name = name;
  QCoreApplication::setApplicationName(name.isEmpty() ? QStringLiteral("macuco") : "macuco-" + name);
}

QString profile::name()
{
  return g_name;
}

QString profile::dataDir()
{
  // GenericDataLocation is ~/.local/share (no org/app nesting), so the
  // single-level "macuco" dir matches the config side.
  const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/macuco";
  return g_name.isEmpty() ? base : base + "/profiles/" + g_name;
}
