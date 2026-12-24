// Author: Edson Pereira (PY2SDR).
// AudioSource -- interface for a source of mono float32 samples at 8 kHz (the
// modem's native input rate). Implementations: StdinSource (a float32 pipe, for
// testing) and DeviceSource (live sound-card capture via QAudioSource).
#ifndef MACUCO_AUDIOSOURCE_H
#define MACUCO_AUDIOSOURCE_H

#include <QObject>
#include <QVector>

class AudioSource : public QObject
{
  Q_OBJECT
public:
  using QObject::QObject;
  ~AudioSource() override = default;

  virtual void start() = 0;
  virtual void stop()  = 0;

  // True if capture should be paused (stop/start) around a transmit -- live
  // sound-card input. A stdin test stream cannot be meaningfully restarted.
  virtual bool pausable() const
  {
    return false;
  }

signals:
  void samples(const QVector<float> &s); // mono float32 @ 8 kHz
  void ended();
};

#endif // MACUCO_AUDIOSOURCE_H
