// Author: Edson Pereira (PY2SDR).
#include "pskreporter.h"

#include <QDataStream>
#include <QIODevice>
#include <QRandomGenerator>
#include <QTimer>
#include <QUdpSocket>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
const char *kHost              = "report.pskreporter.info";
constexpr quint16 kPort        = 4739;
constexpr int kSendIntervalS   = 300;  // pskdev.html: at most one datagram every 5 minutes
constexpr int kMaxPayload      = 10000; // bytes in one datagram
constexpr int kSpotRepeatS     = 300;  // a callsign is spotted at most once in this time
constexpr quint32 kEnterprise  = 30351u; // PSK Reporter's IPFIX enterprise number
constexpr quint16 kRxTemplate  = 0x50e2; // receiver information
constexpr quint16 kTxTemplate  = 0x50e3; // sender (spot) information

void writeUtfString(QDataStream &out, const QString &s)
{
  const QByteArray utf = s.toUtf8().left(254);
  out << quint8(utf.size());
  out.writeRawData(utf.constData(), utf.size());
}

int padBytes(int len)
{
  return (4 - len % 4) % 4; // sets are padded to a multiple of 4 bytes
}

// Pad the set in `b` (written through `out`) and put its length at offset 2.
void setLength(QDataStream &out, QByteArray &b)
{
  const int pad = padBytes(b.size());
  out.writeRawData(QByteArray(pad, '\0').constData(), pad);
  const qint64 pos = out.device()->pos();
  out.device()->seek(sizeof(quint16));
  out << quint16(b.size());
  out.device()->seek(pos);
}
} // namespace

PskReporter::PskReporter(const QString &programInfo, QObject *parent)
    : QObject(parent), socket_(new QUdpSocket(this)), reportTimer_(new QTimer(this)),
      descriptorTimer_(new QTimer(this)), host_(kHost), port_(kPort),
      observationId_(QRandomGenerator::global()->generate()), progId_(programInfo)
{
  const QString test = qEnvironmentVariable("MACUCO_PSK_SERVER");
  if (test.contains(':'))
  {
    host_ = test.section(':', 0, -2);
    port_ = (quint16)test.section(':', -1).toUInt();
  }
  // A pseudo connection, so write() sends one datagram to the server.
  socket_->connectToHost(host_, port_, QIODevice::WriteOnly);
  connect(socket_, &QUdpSocket::errorOccurred, this, [this] { emit errorOccurred(socket_->errorString()); });
  connect(reportTimer_, &QTimer::timeout, this, &PskReporter::sendReport);
  reportTimer_->start(kSendIntervalS * 1000);
  // The server may have restarted and lost the templates: send them again
  // hourly (WSJT-X does the same for UDP).
  connect(descriptorTimer_, &QTimer::timeout, this, [this] { sendDescriptors_ = 3; });
  descriptorTimer_->start(3600 * 1000);
}

// The last spots go out on exit; the server's address may still be being
// looked up just after the start, so wait for it a little.
PskReporter::~PskReporter()
{
  if (socket_->state() != QAbstractSocket::ConnectedState)
    socket_->waitForConnected(2000);
  sendReport();
  socket_->flush();
}

QString PskReporter::server()
{
  const QString test = qEnvironmentVariable("MACUCO_PSK_SERVER");
  return test.contains(':') ? test : QString("%1:%2").arg(kHost).arg(kPort);
}

void PskReporter::setLocalStation(const QString &call, const QString &grid, const QString &antenna,
                                  const QString &rig)
{
  if (call != rxCall_ || grid != rxGrid_ || antenna != rxAnt_ || rig != rigInfo_)
    sendDescriptors_ = 3;
  rxCall_  = call;
  rxGrid_  = grid;
  rxAnt_   = antenna;
  rigInfo_ = rig;
}

bool PskReporter::addSpot(const QString &call, const QString &grid, double freqHz, const QString &mode, int snr)
{
  const qint64 now = QDateTime::currentSecsSinceEpoch();
  if (lastSpot_.contains(call) && now - lastSpot_.value(call) < kSpotRepeatS)
    return false;
  lastSpot_[call] = now;
  for (auto it = lastSpot_.begin(); it != lastSpot_.end();) // forget calls not heard for 10 minutes
    it = now - it.value() > 2 * kSpotRepeatS ? lastSpot_.erase(it) : std::next(it);
  spots_.enqueue({call, grid, mode, snr, (qint64)std::llround(freqHz), QDateTime::currentDateTimeUtc()});
  return true;
}

// IPFIX message header, the templates when due, and the receiver record
// (PSK Reporter wants the receiver record in every datagram).
void PskReporter::buildPreamble(QDataStream &message)
{
  message << quint16(10u)          // IPFIX version
          << quint16(0u)           // length, filled in when sent
          << quint32(0u)           // export time, filled in when sent
          << ++sequenceNumber_     // sequence number
          << observationId_;       // observation domain
  if (sendDescriptors_ > 0)
  {
    --sendDescriptors_;
    {
      // Sender information template: call, frequency, SNR, mode, locator,
      // information source, time.
      QByteArray  d;
      QDataStream out(&d, QIODevice::WriteOnly);
      out << quint16(2u) << quint16(0u) << kTxTemplate << quint16(7u)
          << quint16(0x8000 + 1u) << quint16(0xffff) << kEnterprise   // senderCallsign
          << quint16(0x8000 + 5u) << quint16(5u) << kEnterprise       // frequency
          << quint16(0x8000 + 6u) << quint16(1u) << kEnterprise       // sNR
          << quint16(0x8000 + 10u) << quint16(0xffff) << kEnterprise  // mode
          << quint16(0x8000 + 3u) << quint16(0xffff) << kEnterprise   // senderLocator
          << quint16(0x8000 + 11u) << quint16(1u) << kEnterprise      // informationSource
          << quint16(150u) << quint16(4u);                            // dateTimeSeconds
      setLength(out, d);
      message.writeRawData(d.constData(), d.size());
    }
    {
      // Receiver information options template: call, locator, software,
      // antenna, rig.
      QByteArray  d;
      QDataStream out(&d, QIODevice::WriteOnly);
      out << quint16(3u) << quint16(0u) << kRxTemplate << quint16(5u) << quint16(0u)
          << quint16(0x8000 + 2u) << quint16(0xffff) << kEnterprise   // receiverCallsign
          << quint16(0x8000 + 4u) << quint16(0xffff) << kEnterprise   // receiverLocator
          << quint16(0x8000 + 8u) << quint16(0xffff) << kEnterprise   // decodingSoftware
          << quint16(0x8000 + 9u) << quint16(0xffff) << kEnterprise   // antennaInformation
          << quint16(0x8000 + 13u) << quint16(0xffff) << kEnterprise; // rigInformation
      setLength(out, d);
      message.writeRawData(d.constData(), d.size());
    }
  }
  QByteArray  d;
  QDataStream out(&d, QIODevice::WriteOnly);
  out << kRxTemplate << quint16(0u);
  writeUtfString(out, rxCall_);
  writeUtfString(out, rxGrid_);
  writeUtfString(out, progId_);
  writeUtfString(out, rxAnt_);
  writeUtfString(out, rigInfo_);
  setLength(out, d);
  message.writeRawData(d.constData(), d.size());
}

// Send every queued spot, in as many datagrams as needed (at most kMaxPayload
// bytes each).
// Until the socket is connected (the server's address is looked up when the
// reporter starts) the spots stay queued; after a failed lookup, look it up
// again.
void PskReporter::sendReport()
{
  if (socket_->state() == QAbstractSocket::UnconnectedState)
    socket_->connectToHost(host_, port_, QIODevice::WriteOnly);
  if (socket_->state() != QAbstractSocket::ConnectedState)
    return;
  while (!spots_.isEmpty())
  {
    QByteArray  payload;
    QDataStream message(&payload, QIODevice::WriteOnly);
    buildPreamble(message);
    QByteArray  tx;
    QDataStream txOut(&tx, QIODevice::WriteOnly);
    txOut << kTxTemplate << quint16(0u);
    while (!spots_.isEmpty())
    {
      const Spot &s = spots_.head();
      QByteArray  rec;
      QDataStream r(&rec, QIODevice::WriteOnly);
      writeUtfString(r, s.call);
      for (int shift = 32; shift >= 0; shift -= 8) // 5-byte big-endian frequency
        r << quint8((s.freq >> shift) & 0xff);
      r << qint8(std::max(-128, std::min(127, s.snr)));
      writeUtfString(r, s.mode);
      writeUtfString(r, s.grid);
      r << quint8(1u) // informationSource: automatically extracted
        << quint32(s.time.toSecsSinceEpoch());
      if (tx.size() > 4 && payload.size() + tx.size() + rec.size() + 8 > kMaxPayload)
        break; // the rest goes in the next datagram
      txOut.writeRawData(rec.constData(), rec.size());
      spots_.dequeue();
    }
    setLength(txOut, tx);
    message.writeRawData(tx.constData(), tx.size());
    setLength(message, payload); // total length at offset 2
    message.device()->seek(2 * sizeof(quint16));
    message << quint32(QDateTime::currentSecsSinceEpoch()); // export time
    if (socket_->write(payload) < 0)
      emit errorOccurred(socket_->errorString());
  }
}
