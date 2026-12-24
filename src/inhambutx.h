// Author: Edson Pereira (PY2SDR).
// InhambuTx -- the Inhambu transmitter (an RP2040 and an Si5351 that make the
// EP4 tones at RF; firmware in ~/Projects/Inhambu), driven over its USB serial
// port. Each transmission is one line of tone symbols ('C' acquisition tone,
// '0'..'3' tones; libep4 tx::Transmitter::block_symbols). For each send():
//
//   F<hz>    -> "[FREQ] <hz> Hz ..."   f0, the signal's middle frequency, confirmed first
//   <line>   -> "[4GFSK] Accepted <n>" then "[4GFSK] TX end (overruns <k>)"
//
// one line after the other, then finished(). The board keys its own PTT pin.
// stop() sends "A" (abort) and drops the remaining lines. The firmware does not
// keep the frequency across a restart, so it is sent before every transmission.
#ifndef MACUCO_INHAMBUTX_H
#define MACUCO_INHAMBUTX_H

#include <QByteArray>
#include <QObject>
#include <QString>
#include <string>
#include <vector>

class QSerialPort;
class QTimer;

class InhambuTx : public QObject
{
  Q_OBJECT
public:
  explicit InhambuTx(const QString &port, QObject *parent = nullptr);
  ~InhambuTx() override;

  // Transmit `lines` at `f0Hz`, rounded to 1 Hz. False (and why in *err)
  // when the port cannot be opened or a transmission is still in progress.
  bool send(const std::vector<std::string> &lines, double f0Hz, QString *err);
  void stop(); // abort: RF off now; finished() is not emitted

  // The firmware version and the board from the banner the board prints when
  // the port is opened ("=== Inhambu 1.00 (RP2040 ...": "1.00", "RP2040");
  // empty until it has been seen, the version also with firmware before 1.00.
  QString version() const
  {
    return version_;
  }
  QString board() const
  {
    return board_;
  }

  // The board's crystal and f0, read from the banner it prints
  // when the port is opened ("Inhambu: crystal 25,002,935 Hz, ..."), or an
  // error. Blocks for up to about 2 s: for Config's Test, on a thread, while
  // no InhambuTx has the port open.
  static QString probe(const QString &port, bool *ok);

signals:
  void finished();                   // the last line's "TX end"
  void failed(const QString &reason); // the transmission ended early
  void warning(const QString &msg);   // late steps (overruns) reported by the board

private:
  enum class State
  {
    Idle,
    WaitFreq,     // F sent
    WaitAccepted, // a symbol line sent
    WaitEnd,      // keyed, until "TX end"
    Stopping      // A sent, until "TX end"
  };

  bool open(QString *err);
  void onReadyRead();
  void onLine(const QByteArray &line);
  void sendLine();                     // the next symbol line
  void fail(const QString &reason);
  void arm(int ms);                    // timeout for the current state

  QString                  portName_;
  QSerialPort             *port_  = nullptr;
  QTimer                  *timer_ = nullptr;
  QByteArray               rx_;      // bytes of an unfinished reply line
  State                    state_ = State::Idle;
  std::vector<std::string> lines_;   // the transmission's symbol lines
  size_t                   next_ = 0;
  long                     hz_   = 0;
  QString                  version_;
  QString                  board_;
};

#endif // MACUCO_INHAMBUTX_H
