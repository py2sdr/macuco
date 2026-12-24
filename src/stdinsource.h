// Author: Edson Pereira (PY2SDR).
// StdinSource -- reads a raw float32 mono 8 kHz stream from stdin in a worker
// thread, for driving the app from the ep4v2 pipeline during testing.
#ifndef MACUCO_STDINSOURCE_H
#define MACUCO_STDINSOURCE_H

#include "audiosource.h"
#include <atomic>
#include <thread>

class StdinSource : public AudioSource
{
  Q_OBJECT
public:
  explicit StdinSource(QObject *parent = nullptr);
  ~StdinSource() override;

  void start() override;
  void stop() override;

private:
  void run();
  std::thread       th_;
  std::atomic<bool> stop_{false};
};

#endif // MACUCO_STDINSOURCE_H
