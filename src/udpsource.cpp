// Author: Edson Pereira (PY2SDR).
#include "udpsource.h"

#include <QNetworkDatagram>
#include <QUdpSocket>
#include <QtEndian>
#include <cstdio>

#include "diaglog.h"

UdpSource::UdpSource(quint16 port, QObject *parent) : AudioSource(parent), port_(port)
{
}

UdpSource::~UdpSource()
{
  stop();
}

void UdpSource::start()
{
  if (sock_)
    return;
  sock_ = new QUdpSocket(this);
  // Any address, so a program on another computer can send here too.
  if (!sock_->bind(QHostAddress::AnyIPv4, port_))
  {
    fprintf(stderr, "macuco: cannot receive UDP audio on port %u: %s\n", port_,
            sock_->errorString().toLocal8Bit().constData());
    delete sock_;
    sock_ = nullptr;
    return;
  }
  connect(sock_, &QUdpSocket::readyRead, this, &UdpSource::onReadyRead);
  if (diag::on())
    diag::line(QString("audio: UDP port %1, 48000 Hz 16-bit mono, resampled to 8000 Hz").arg(port_));
}

void UdpSource::stop()
{
  delete sock_; // closes the port; datagrams sent meanwhile are lost
  sock_ = nullptr;
}

void UdpSource::onReadyRead()
{
  QVector<float>     out;
  std::vector<float> x;
  while (sock_ && sock_->hasPendingDatagrams())
  {
    const QByteArray d = sock_->receiveDatagram().data();
    const int        n = d.size() / 2;
    x.resize(n);
    for (int i = 0; i < n; ++i)
      x[i] = qFromLittleEndian<qint16>(d.constData() + 2 * i) / 32768.0f;
    rs_.process(x.data(), n, out);
  }
  if (!out.isEmpty())
    emit samples(out);
}
