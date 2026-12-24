// Author: Edson Pereira (PY2SDR).
#include "audiosetup.h"
#include "devicesink.h"
#include "devicesource.h"
#include "udpsource.h"

#include <QMediaDevices>
#include <QSettings>
#include <cstdio>

namespace
{
QAudioDevice find(const QList<QAudioDevice> &all, const QAudioDevice &def, const QString &name,
                  const char *what)
{
  if (name.isEmpty())
    return def;
  for (const QAudioDevice &d : all)
    if (d.description() == name)
      return d;
  fprintf(stderr, "macuco: audio %s '%s' not found; using the system default\n", what,
          name.toLocal8Bit().constData());
  return def;
}
} // namespace

namespace audiosetup
{
QAudioDevice findInput(const QString &name)
{
  return find(QMediaDevices::audioInputs(), QMediaDevices::defaultAudioInput(), name, "input");
}

QAudioDevice findOutput(const QString &name)
{
  return find(QMediaDevices::audioOutputs(), QMediaDevices::defaultAudioOutput(), name, "output");
}

AudioSource *makeSource()
{
  QSettings s;
  if (s.value("audio/input").toString() == "udp")
    return new UdpSource((quint16)s.value("audio/udpPort", kDefaultUdpPort).toInt());
  const QAudioDevice dev = findInput(s.value("audio/inputDevice").toString());
  return dev.isNull() ? nullptr : new DeviceSource(dev);
}

AudioSink *makeSink()
{
  const QAudioDevice dev = findOutput(QSettings().value("audio/outputDevice").toString());
  return dev.isNull() ? nullptr : new DeviceSink(dev);
}
} // namespace audiosetup
