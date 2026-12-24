// Author: Edson Pereira (PY2SDR).
#include "devicesink.h"

#include <QAudioSink>
#include <QBuffer>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

DeviceSink::DeviceSink(const QAudioDevice &dev, QObject *parent)
    : AudioSink(parent), dev_(dev)
{
}

DeviceSink::~DeviceSink() { teardown(); }

// Write one mono sample, already resampled to the device rate, into `out` in the
// device sample format, replicated across `channels` channels.
static void write_sample(char *out, float v, int channels, int bytesPerSample,
                         QAudioFormat::SampleFormat sf)
{
  v = std::clamp(v, -1.0f, 1.0f);
  for (int c = 0; c < channels; ++c)
  {
    char *s = out + c * bytesPerSample;
    switch (sf)
    {
    case QAudioFormat::Float:
      *reinterpret_cast<float *>(s) = v;
      break;
    case QAudioFormat::Int16:
      *reinterpret_cast<qint16 *>(s) = (qint16)std::lround(v * 32767.0f);
      break;
    case QAudioFormat::Int32:
      *reinterpret_cast<qint32 *>(s) = (qint32)std::llround((double)v * 2147483647.0);
      break;
    case QAudioFormat::UInt8:
      *reinterpret_cast<quint8 *>(s) = (quint8)std::clamp((int)std::lround(v * 127.0f) + 128, 0, 255);
      break;
    default:
      break;
    }
  }
}

// Silence appended after the audio. Qt reports the end of playback (IdleState)
// when the last samples have been handed to the sound system, not when they have
// been played; the sound server and card still hold some audio then, and
// stopping the output at that point drops it. Without this padding a station
// measured on air lost the 40 ms guard and the last 3 symbols of ASM2. The
// silence keys nothing (VOX) and only delays the return to receive.
constexpr int kTailPadMs = 500;

bool DeviceSink::play(const std::vector<float> &audio8k)
{
  if (audio8k.empty())
    return false;
  std::vector<float> mono8k = audio8k;
  mono8k.resize(mono8k.size() + kTailPadMs * 8, 0.0f); // 8 samples per ms at 8 kHz

  teardown(); // one playback at a time

  QAudioFormat want;
  want.setSampleRate(8000);
  want.setChannelCount(1);
  want.setSampleFormat(QAudioFormat::Float);
  fmt_ = dev_.isFormatSupported(want) ? want : dev_.preferredFormat();

  const int    channels = std::max(1, fmt_.channelCount());
  const int    bps      = fmt_.bytesPerSample();
  const int    bpf      = bps * channels;
  const double outRate  = fmt_.sampleRate() > 0 ? fmt_.sampleRate() : 8000.0;
  if (bpf <= 0)
    return false;

  // Upsample 8 kHz -> outRate by linear interpolation.
  const double step     = 8000.0 / outRate;
  const int    inLen    = (int)mono8k.size();
  const int    outFrames = (int)std::floor((inLen - 1) / step) + 1;
  mono_.resize(outFrames);
  for (int j = 0; j < outFrames; ++j)
  {
    double pos = j * step;
    int    i   = (int)pos;
    double f   = pos - i;
    mono_[j]   = (i + 1 < inLen) ? (float)(mono8k[i] * (1.0 - f) + mono8k[i + 1] * f) : mono8k[i];
  }
  bytes_.resize((qsizetype)outFrames * bpf);
  render(0);

  buf_ = new QBuffer(&bytes_, this);
  buf_->open(QIODevice::ReadOnly);
  sink_ = new QAudioSink(dev_, fmt_, this);
  connect(sink_, &QAudioSink::stateChanged, this,
          [this](QAudio::State s) { onStateChanged((int)s); });
  sink_->start(buf_);
  if (sink_->error() != QAudio::NoError && sink_->state() != QAudio::ActiveState &&
      sink_->state() != QAudio::IdleState)
  {
    teardown();
    return false;
  }
  emit started();
  return true;
}

void DeviceSink::render(qsizetype fromFrame)
{
  const int channels = std::max(1, fmt_.channelCount());
  const int bpf      = fmt_.bytesPerSample() * channels;
  char     *p        = bytes_.data(); // in place: the QBuffer reads this array
  for (qsizetype j = fromFrame; j < (qsizetype)mono_.size(); ++j)
    write_sample(p + j * bpf, mono_[j] * gain_, channels, fmt_.bytesPerSample(), fmt_.sampleFormat());
}

void DeviceSink::setGain(float g)
{
  gain_ = g;
  if (!buf_)
    return;
  const int bpf = fmt_.bytesPerSample() * std::max(1, fmt_.channelCount());
  render((buf_->pos() + bpf - 1) / bpf); // the first frame not yet read whole
}

void DeviceSink::onStateChanged(int state)
{
  // IdleState = source buffer fully consumed; StoppedState may follow an error.
  if (state == QAudio::IdleState || state == QAudio::StoppedState)
  {
    teardown();
    emit finished();
  }
}

void DeviceSink::teardown()
{
  if (sink_)
  {
    sink_->disconnect(this);
    sink_->stop();
    sink_->deleteLater();
    sink_ = nullptr;
  }
  if (buf_)
  {
    buf_->close();
    buf_->deleteLater();
    buf_ = nullptr;
  }
}
