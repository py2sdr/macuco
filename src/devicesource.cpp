// Author: Edson Pereira (PY2SDR).
#include "devicesource.h"

#include <QAudioSource>
#include <QIODevice>
#include <QtGlobal>

#include "diaglog.h"

DeviceSource::DeviceSource(const QAudioDevice &dev, QObject *parent)
    : AudioSource(parent), dev_(dev)
{
}

DeviceSource::~DeviceSource() { stop(); }

void DeviceSource::start()
{
  QAudioFormat want;
  want.setSampleRate(8000);
  want.setChannelCount(1);
  want.setSampleFormat(QAudioFormat::Float);
  fmt_ = dev_.isFormatSupported(want) ? want : dev_.preferredFormat();

  rs_ = Resampler(fmt_.sampleRate());
  if (diag::on())
    diag::line(QString("audio: input %1, %2 Hz, %3 channel(s), sample format %4%5")
                   .arg(dev_.description())
                   .arg(fmt_.sampleRate())
                   .arg(fmt_.channelCount())
                   .arg((int)fmt_.sampleFormat())
                   .arg(fmt_.sampleRate() == 8000 ? QString() : QStringLiteral(", resampled to 8000 Hz")));

  src_ = new QAudioSource(dev_, fmt_, this);
  io_  = src_->start();
  if (io_)
    connect(io_, &QIODevice::readyRead, this, &DeviceSource::onReadyRead);
}

void DeviceSource::stop()
{
  if (src_)
  {
    src_->stop();
    src_->deleteLater();
    src_ = nullptr;
    io_  = nullptr;
  }
}

static float frame_to_mono(const char *p, int channels, int bytesPerSample,
                           QAudioFormat::SampleFormat sf)
{
  double acc = 0.0;
  for (int c = 0; c < channels; ++c)
  {
    const char *s = p + c * bytesPerSample;
    switch (sf)
    {
    case QAudioFormat::Float:
      acc += *reinterpret_cast<const float *>(s);
      break;
    case QAudioFormat::Int16:
      acc += *reinterpret_cast<const qint16 *>(s) / 32768.0;
      break;
    case QAudioFormat::Int32:
      acc += *reinterpret_cast<const qint32 *>(s) / 2147483648.0;
      break;
    case QAudioFormat::UInt8:
      acc += (*reinterpret_cast<const quint8 *>(s) - 128) / 128.0;
      break;
    default:
      break;
    }
  }
  return (float)(acc / (channels > 0 ? channels : 1));
}

void DeviceSource::onReadyRead()
{
  if (!io_)
    return;
  QByteArray data = io_->readAll();
  if (data.isEmpty())
    return;

  const int channels = fmt_.channelCount();
  const int bps      = fmt_.bytesPerSample();
  const int bpf      = bps * channels;
  if (bpf <= 0)
    return;
  const int   nframes = data.size() / bpf;
  const char *p       = data.constData();
  mono_.resize(nframes);
  for (int i = 0; i < nframes; ++i)
    mono_[i] = frame_to_mono(p + i * bpf, channels, bps, fmt_.sampleFormat());

  QVector<float> out;
  rs_.process(mono_.data(), nframes, out);
  if (!out.isEmpty())
    emit samples(out);
}
