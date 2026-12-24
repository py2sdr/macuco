// Author: Edson Pereira (PY2SDR).
#include "filesink.h"

#include <QTimer>

// As DeviceSink's tail padding: a sound card reports the end of playback about
// this long after the last symbol.
constexpr int kTailPadMs = 500;

FileSink::FileSink(const QString &path, bool realTime, QObject *parent)
    : AudioSink(parent), file_(path), realTime_(realTime), done_(new QTimer(this))
{
  // Opened once for the whole run, so a FIFO stays connected; each run starts
  // with an empty file (a FIFO ignores the truncation).
  file_.open(QIODevice::WriteOnly | QIODevice::Truncate);
  done_->setSingleShot(true);
  connect(done_, &QTimer::timeout, this, [this] { emit finished(); });
}

bool FileSink::play(const std::vector<float> &mono8k)
{
  if (mono8k.empty() || !file_.isOpen())
    return false;
  std::vector<float> out(mono8k);
  for (float &v : out)
    v *= gain_;
  const qint64 n = (qint64)(out.size() * sizeof(float));
  if (file_.write(reinterpret_cast<const char *>(out.data()), n) != n || !file_.flush())
    return false;
  emit started();
  done_->start(realTime_ ? (int)(mono8k.size() / 8) + kTailPadMs : 0); // 8 samples per ms
  return true;
}

void FileSink::stop()
{
  done_->stop();
}
