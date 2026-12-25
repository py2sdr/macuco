// Author: Edson Pereira (PY2SDR).
// UdpSource -- receive audio over UDP: raw signed 16-bit little-endian mono
// samples at 48 kHz, no header, one datagram after another (port 7355 by
// default). Resampled to 8 kHz with Resampler. Paused around a transmit like a
// sound card, so a receiver that hears our own signal does not decode it.
#ifndef MACUCO_UDPSOURCE_H
#define MACUCO_UDPSOURCE_H

#include "audiosource.h"
#include "resampler.h"

class QUdpSocket;

class UdpSource : public AudioSource
{
  Q_OBJECT
public:
  explicit UdpSource(quint16 port, QObject *parent = nullptr);
  ~UdpSource() override;

  void start() override; // bind the port; a failure is printed on the terminal
  void stop() override;
  bool pausable() const override
  {
    return true;
  }

private:
  void onReadyRead();

  quint16     port_;
  QUdpSocket *sock_ = nullptr;
  Resampler   rs_{48000.0};
};

#endif // MACUCO_UDPSOURCE_H
