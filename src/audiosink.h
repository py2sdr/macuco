// Author: Edson Pereira (PY2SDR).
// AudioSink -- interface for a sink that plays mono float32 samples at 8 kHz (the
// modem's native output rate). Implementations: DeviceSink (sound-card playback
// via QAudioSink) and FileSink (--tx-file, tests). Mirror of AudioSource on the
// transmit side. A sink does not key the rig: with VOX the rig keys on the
// audio; with CAT, RTS or DTR MainWindow keys it through Rig.
#ifndef MACUCO_AUDIOSINK_H
#define MACUCO_AUDIOSINK_H

#include <QObject>
#include <vector>

class AudioSink : public QObject
{
  Q_OBJECT
public:
  using QObject::QObject;
  ~AudioSink() override = default;

  // Play one buffer of mono float32 @ 8 kHz. Returns false if playback could not
  // start (no device / bad format); in that case finished() is not emitted.
  virtual bool play(const std::vector<float> &mono8k) = 0;
  // Abandon the current playback, if any. finished() is not emitted.
  virtual void stop() = 0;
  // Scale the samples by `g` (1.0: as given). A sound card applies it at once,
  // to the part of the current playback not yet handed to the sound system; a
  // file takes it from the next play().
  virtual void setGain(float g)
  {
    gain_ = g;
  }

signals:
  void started();
  void finished(); // the buffer has drained

protected:
  float gain_ = 1.0f;
};

#endif // MACUCO_AUDIOSINK_H
