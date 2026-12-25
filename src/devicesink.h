// Author: Edson Pereira (PY2SDR).
// DeviceSink -- sound-card playback via QAudioSink. Takes mono float32 @ 8 kHz
// (the modem's output rate), upsamples to the device rate (linear), fans the
// mono signal out to every output channel, and converts to the device sample
// format. Pull mode: the whole frame is staged in a buffer the sink drains;
// setGain rewrites the part of it not yet read.
#ifndef MACUCO_DEVICESINK_H
#define MACUCO_DEVICESINK_H

#include "audiosink.h"
#include <QAudioDevice>
#include <QAudioFormat>
#include <QByteArray>

QT_BEGIN_NAMESPACE
class QAudioSink;
class QBuffer;
QT_END_NAMESPACE

class DeviceSink : public AudioSink
{
  Q_OBJECT
public:
  explicit DeviceSink(const QAudioDevice &dev, QObject *parent = nullptr);
  ~DeviceSink() override;

  bool play(const std::vector<float> &mono8k) override;
  void stop() override
  {
    teardown();
  }
  void setGain(float g) override;

private slots:
  void onStateChanged(int state); // QAudio::State

private:
  void teardown();
  void render(qsizetype fromFrame); // mono_ * gain_ into bytes_, from this frame on

  QAudioDevice dev_;
  QAudioFormat fmt_;
  QAudioSink  *sink_ = nullptr;
  QBuffer     *buf_  = nullptr;
  QByteArray   bytes_;
  std::vector<float> mono_; // the audio at the device rate, before the gain
};

#endif // MACUCO_DEVICESINK_H
