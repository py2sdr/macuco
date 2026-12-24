// Author: Edson Pereira (PY2SDR).
// FileSink -- transmit audio to a file instead of a sound card, for tests
// (macuco --tx-file PATH): each transmission is appended as float32 mono 8 kHz.
// Nothing is played, so nothing keys a rig. By default finished() follows at
// once. With realTime (--tx-realtime) it follows after the audio's duration plus
// the 0.5 s DeviceSink adds, as with a sound card; the file can then be a FIFO
// read by a link program (tests/two-stations.py).
#ifndef MACUCO_FILESINK_H
#define MACUCO_FILESINK_H

#include "audiosink.h"
#include <QFile>
#include <QString>

class QTimer;

class FileSink : public AudioSink
{
  Q_OBJECT
public:
  FileSink(const QString &path, bool realTime, QObject *parent = nullptr);

  bool play(const std::vector<float> &mono8k) override;
  void stop() override;

private:
  QFile   file_;
  bool    realTime_;
  QTimer *done_; // single-shot: the end of the current transmission
};

#endif // MACUCO_FILESINK_H
