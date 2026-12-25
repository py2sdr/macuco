// Author: Edson Pereira (PY2SDR).
#include "inhambutx.h"

#include <QElapsedTimer>
#include <QLocale>
#include <QRegularExpression>
#include <QSerialPort>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kReplyMs  = 2000; // F, a symbol line, A: the board answers in ~20 ms
constexpr int kSymbolMs = 10;   // EP4 symbol, 100 baud
constexpr int kMarginMs = 2000; // PTT lead and tail, USB, and some slack

// Open `name` as the board expects: the baud rate is ignored by USB serial, but
// the firmware writes only while DTR is set.
bool openPort(QSerialPort &p, const QString &name, QString *err)
{
  p.setPortName(name);
  p.setBaudRate(115200);
  if (!p.open(QIODevice::ReadWrite))
  {
    *err = QString("cannot open %1: %2").arg(name, p.errorString());
    return false;
  }
  p.setDataTerminalReady(true);
  return true;
}

QString hz(long v)
{
  return QLocale(QLocale::English).toString((qlonglong)v) + " Hz";
}
} // namespace

InhambuTx::InhambuTx(const QString &port, QObject *parent) : QObject(parent), portName_(port)
{
  timer_ = new QTimer(this);
  timer_->setSingleShot(true);
  connect(timer_, &QTimer::timeout, this, [this] {
    if (state_ == State::Stopping)
      state_ = State::Idle; // no "TX end" after the abort: nothing more to wait for
    else
      fail("Inhambu did not answer");
  });
  QString err;
  open(&err); // a failure is reported by the first send()
}

InhambuTx::~InhambuTx()
{
  if (port_ && port_->isOpen() && state_ != State::Idle && state_ != State::WaitFreq)
  {
    port_->write("A\n"); // never leave the board transmitting
    port_->waitForBytesWritten(200);
  }
}

bool InhambuTx::open(QString *err)
{
  if (port_ && port_->isOpen())
    return true;
  delete port_;
  port_ = new QSerialPort(this);
  connect(port_, &QSerialPort::readyRead, this, &InhambuTx::onReadyRead);
  connect(port_, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError e) {
    // Only the faults that end the connection (unplugged, read or write
    // failed); not, for one, DTR on a port without it.
    if (e != QSerialPort::ResourceError && e != QSerialPort::ReadError && e != QSerialPort::WriteError)
      return;
    const QString why = port_->errorString();
    port_->close(); // reopened by the next send()
    if (state_ != State::Idle)
      fail("Inhambu port: " + why);
  });
  if (!openPort(*port_, portName_, err))
    return false;
  rx_.clear();
  return true;
}

bool InhambuTx::send(const std::vector<std::string> &lines, double f0Hz, QString *err)
{
  if (state_ != State::Idle)
  {
    *err = "Inhambu is still transmitting";
    return false;
  }
  if (lines.empty())
  {
    *err = "nothing to transmit";
    return false;
  }
  if (!open(err))
    return false;
  lines_ = lines;
  next_  = 0;
  hz_    = std::lround(f0Hz);
  port_->write(QString("F%1\n").arg(hz_).toLatin1());
  state_ = State::WaitFreq;
  arm(kReplyMs);
  return true;
}

void InhambuTx::stop()
{
  switch (state_)
  {
  case State::Idle:
  case State::Stopping:
    return;
  case State::WaitFreq: // no symbols sent yet: the frequency reply is ignored
    timer_->stop();
    state_ = State::Idle;
    return;
  case State::WaitAccepted:
  case State::WaitEnd:
    port_->write("A\n");
    state_ = State::Stopping;
    arm(kReplyMs);
    return;
  }
}

void InhambuTx::arm(int ms)
{
  timer_->start(ms);
}

void InhambuTx::fail(const QString &reason)
{
  timer_->stop();
  const bool keyed = state_ == State::WaitAccepted || state_ == State::WaitEnd;
  if (keyed && port_ && port_->isOpen())
    port_->write("A\n");
  state_ = State::Idle;
  emit failed(reason);
}

void InhambuTx::sendLine()
{
  const std::string &l = lines_[next_++];
  port_->write(l.data(), (qint64)l.size());
  port_->write("\n");
  state_ = State::WaitAccepted;
  arm(kReplyMs);
}

void InhambuTx::onReadyRead()
{
  rx_ += port_->readAll();
  int nl;
  while ((nl = rx_.indexOf('\n')) >= 0)
  {
    const QByteArray line = rx_.left(nl).trimmed();
    rx_.remove(0, nl + 1);
    if (!line.isEmpty())
      onLine(line);
  }
}

// Lines that do not answer the current step (the banner the board prints when
// the port opens, "[4GFSK] Aborted") are ignored, but for the banner's version.
void InhambuTx::onLine(const QByteArray &line)
{
  // "=== Inhambu 1.00 (RP2040 EP4 GFSK) ...": the version, then the board's
  // first word. Firmware before 1.00 prints no version.
  static const QRegularExpression banner("^=== Inhambu (?:(\\d+(?:\\.\\d+)*) )?\\((\\w+)");
  const auto b = banner.match(QString::fromLatin1(line));
  if (b.hasMatch())
  {
    version_ = b.captured(1);
    board_   = b.captured(2);
  }
  switch (state_)
  {
  case State::Idle:
    return;
  case State::WaitFreq:
    if (line.startsWith(QString("[FREQ] %1 Hz").arg(hz_).toLatin1()))
      sendLine();
    else if (line.startsWith("[FREQ] Rejected") || line.startsWith("[FREQ] Bad") ||
             line.startsWith("[4GFSK] Busy"))
      fail(QString("Inhambu refused %1: %2").arg(hz(hz_), QString::fromLatin1(line)));
    return;
  case State::WaitAccepted:
    if (line.startsWith("[4GFSK] Accepted"))
    {
      state_ = State::WaitEnd;
      arm((int)lines_[next_ - 1].size() * kSymbolMs + kMarginMs);
    }
    else if (line.startsWith("[4GFSK]"))
      fail("Inhambu refused the transmission: " + QString::fromLatin1(line));
    return;
  case State::WaitEnd:
  case State::Stopping:
    if (!line.startsWith("[4GFSK] TX end"))
      return;
    timer_->stop();
    if (state_ == State::Stopping)
    {
      state_ = State::Idle;
      return;
    }
    {
      static const QRegularExpression re("overruns (\\d+)");
      const auto m = re.match(QString::fromLatin1(line));
      if (m.hasMatch() && m.captured(1).toInt() > 0)
        emit warning(QString("Inhambu: %1 late steps in the transmission").arg(m.captured(1)));
    }
    if (next_ < lines_.size())
      sendLine();
    else
    {
      state_ = State::Idle;
      emit finished();
    }
    return;
  }
}

QString InhambuTx::probe(const QString &name, bool *ok)
{
  *ok = false;
  QSerialPort p;
  QString     err;
  if (!openPort(p, name, &err))
    return err;
  // The banner arrives once the port is open; ask for both values as well, in
  // case it was missed.
  p.write("X\nF\n");
  QString       xtal, freq;
  QByteArray    buf;
  QElapsedTimer t;
  t.start();
  while (t.elapsed() < 2000 && (xtal.isEmpty() || freq.isEmpty()))
  {
    if (p.waitForReadyRead(100))
      buf += p.readAll();
    int nl;
    while ((nl = buf.indexOf('\n')) >= 0)
    {
      const QString line = QString::fromLatin1(buf.left(nl)).trimmed();
      buf.remove(0, nl + 1);
      static const QRegularExpression num("^\\[(XTAL|FREQ)\\] (\\d+) Hz");
      const auto m = num.match(line);
      if (m.hasMatch())
        (m.captured(1) == "XTAL" ? xtal : freq) = hz(m.captured(2).toLong());
    }
  }
  if (xtal.isEmpty() || freq.isEmpty())
    return QString("no answer from Inhambu on %1").arg(name);
  *ok = true;
  return QString("Inhambu: crystal %1, f0 %2").arg(xtal, freq);
}
