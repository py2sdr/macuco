// Author: Edson Pereira (PY2SDR).
// PskReporter -- reports spots to PSK Reporter (report.pskreporter.info) as
// IPFIX datagrams over UDP. Ported from WSJT-X's Network/PSKReporter.cpp
// (implemented by Edson Pereira PY2SDR, updated by Bill Somerville G4WJS;
// GPLv3), without WSJT-X's Configuration, Boost logging, TCP option and eclipse
// handling. The IPFIX templates and records are WSJT-X's.
//
// Spots are queued by addSpot() and sent every kSendIntervalS seconds, and when
// the object is destroyed. A callsign is spotted at most once every 5 minutes.
// MACUCO_PSK_SERVER=host:port in the environment sends to another server (a
// test listener) instead.
#ifndef MACUCO_PSKREPORTER_H
#define MACUCO_PSKREPORTER_H

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QQueue>
#include <QString>

class QDataStream;
class QTimer;
class QUdpSocket;

class PskReporter : public QObject
{
  Q_OBJECT
public:
  explicit PskReporter(const QString &programInfo, QObject *parent = nullptr);
  ~PskReporter() override; // sends what is pending

  static QString server(); // "host:port" in use

  // This station: callsign, locator, antenna and rig descriptions.
  void setLocalStation(const QString &call, const QString &grid, const QString &antenna, const QString &rig);
  // Queue a spot: the station heard, its locator, the RF frequency (Hz), the
  // mode and the SNR (dB in 2500 Hz). False if the callsign was spotted in the
  // last 5 minutes.
  bool addSpot(const QString &call, const QString &grid, double freqHz, const QString &mode, int snr);
  void sendReport(); // send the queued spots now

signals:
  void errorOccurred(const QString &reason);

private:
  struct Spot
  {
    QString   call, grid, mode;
    int       snr;
    qint64    freq;
    QDateTime time;
  };
  void buildPreamble(QDataStream &message);

  QUdpSocket       *socket_;
  QTimer           *reportTimer_;
  QTimer           *descriptorTimer_;
  QString           host_;
  quint16           port_;
  quint32           sequenceNumber_ = 0;
  quint32           observationId_;
  int               sendDescriptors_ = 3; // templates in the next 3 datagrams (UDP may lose some)
  QString           rxCall_, rxGrid_, rxAnt_, rigInfo_, progId_;
  QQueue<Spot>      spots_;
  QHash<QString, qint64> lastSpot_; // callsign -> epoch s of its last spot
};

#endif // MACUCO_PSKREPORTER_H
