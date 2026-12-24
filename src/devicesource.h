// Author: Edson Pereira (PY2SDR).
// DeviceSource -- live sound-card capture via QAudioSource: downmix to mono,
// convert to float, resample to 8 kHz (Resampler).
#ifndef MACUCO_DEVICESOURCE_H
#define MACUCO_DEVICESOURCE_H

#include "audiosource.h"
#include "resampler.h"
#include <QAudioDevice>
#include <QAudioFormat>
#include <vector>

QT_BEGIN_NAMESPACE
class QAudioSource;
class QIODevice;
QT_END_NAMESPACE

class DeviceSource : public AudioSource
{
  Q_OBJECT
public:
  explicit DeviceSource(const QAudioDevice &dev, QObject *parent = nullptr);
  ~DeviceSource() override;

  void start() override;
  void stop() override;
  bool pausable() const override
  {
    return true;
  }

private slots:
  void onReadyRead();

private:
  QAudioDevice       dev_;
  QAudioFormat       fmt_;
  QAudioSource      *src_ = nullptr;
  QIODevice         *io_  = nullptr;
  Resampler          rs_;
  std::vector<float> mono_; // one read, downmixed
};

#endif // MACUCO_DEVICESOURCE_H
