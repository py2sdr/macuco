// Author: Edson Pereira (PY2SDR).
#include "configdialog.h"
#include "audiosetup.h"
#include "inhambutx.h"
#include "rig.h"
#include "textedit.h"

#include "beacon.h"
#include "callsign.h"
#include "frame.h"
#include "locator.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMediaDevices>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QThread>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSerialPortInfo>
#include <QSettings>
#include <QHeaderView>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>

namespace
{
const QString kUdp = QStringLiteral("udp"); // the input combo's data for UDP audio
constexpr int kNoPower = beacon::PWR_MIN_DBM - 1; // the power box's "not sent"

#ifdef Q_OS_WIN
const QString kPortExample = QStringLiteral("e.g. COM3");
#else
const QString kPortExample = QStringLiteral("e.g. /dev/ttyUSB0");
#endif

// The serial ports for the rig and Inhambu combos, each with its description
// as a tooltip. Windows: the COM names (COM3, COM10), which Hamlib and
// QSerialPort open as they are. Elsewhere: the USB ports only (the many legacy
// ttyS ports left out), then the stable /dev/serial/by-id names.
void addSerialPorts(QComboBox *box)
{
  for (const QSerialPortInfo &p : QSerialPortInfo::availablePorts())
  {
#ifdef Q_OS_WIN
    box->addItem(p.portName());
#else
    if (!p.hasVendorIdentifier())
      continue;
    box->addItem(p.systemLocation());
#endif
    QString tip = p.description();
    if (!p.manufacturer().isEmpty() && !tip.contains(p.manufacturer()))
      tip += QStringLiteral(" (%1)").arg(p.manufacturer());
    box->setItemData(box->count() - 1, tip, Qt::ToolTipRole);
  }
#ifndef Q_OS_WIN
  for (const QFileInfo &f : QDir("/dev/serial/by-id").entryInfoList(QDir::System | QDir::Files))
    box->addItem(f.absoluteFilePath());
#endif
}

} // namespace

int ConfigDialog::beaconInterval()
{
  const int m = QSettings().value("beacon/intervalMin", 10).toInt();
  return m <= 0 ? 0 : m < 8 ? 5 : m < 13 ? 10 : 15;
}

int ConfigDialog::cqCount()
{
  return std::clamp(QSettings().value("messages/cqCount", 3).toInt(), 1, kCqCountMax);
}

// Saved as an array, frequencies/N/hz and frequencies/N/name. Until the list
// is first saved (OK in Config), the defaults below; a list emptied by the
// operator stays empty (frequencies/size=0).
QList<ConfigDialog::Freq> ConfigDialog::frequencies()
{
  QSettings s;
  if (!s.contains("frequencies/size"))
    return {{3740000, "80m"},   {7044000, "40m"},   {10140000, "30m"},  {14140000, "20m"},
            {18140000, "17m"},  {21140000, "15m"},  {24940000, "12m"},  {28140000, "10m"},
            {50140000, "6m"},   {144360000, "2m"},  {221140000, "1.2m"}, {431140000, "70cm"}};
  QList<Freq> out;
  const int   n = s.beginReadArray("frequencies");
  for (int i = 0; i < n; ++i)
  {
    s.setArrayIndex(i);
    const qint64 hz = s.value("hz").toLongLong();
    if (hz > 0)
      out.append({hz, s.value("name").toString()});
  }
  s.endArray();
  return out;
}

ConfigDialog::ConfigDialog(QWidget *parent, Tab tab, double dialHz) : QDialog(parent), dialHz_(dialHz)
{
  setWindowTitle("Config");
  auto *tabs = new QTabWidget;
  tabs->addTab(buildGeneral(), "General");
  tabs->addTab(buildRig(), "Rig");
  tabs->addTab(buildMessages(), "Messages");
  tabs->addTab(buildFrequencies(), "Frequencies");
  tabs->setCurrentIndex(tab);
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  connect(buttons, &QDialogButtonBox::accepted, this, &ConfigDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  auto *lay = new QVBoxLayout(this);
  lay->addWidget(tabs);
  lay->addWidget(buttons);
}

QWidget *ConfigDialog::buildGeneral()
{
  QSettings s;
  call_ = new QLineEdit(s.value("station/call").toString());
  call_->setPlaceholderText("e.g. PY2SDR");
  grid_ = new QLineEdit(s.value("station/grid").toString());
  grid_->setPlaceholderText("6 characters, e.g. GG56tv");
  grid_->setMaxLength(6);

  input_ = new QComboBox;
  input_->addItem("System default", QString());
  for (const QAudioDevice &d : QMediaDevices::audioInputs())
    input_->addItem(d.description(), d.description());
  input_->addItem("UDP audio (48 kHz, 16-bit, mono)", kUdp);
  const bool udp = s.value("audio/input").toString() == kUdp;
  int        i   = udp ? input_->findData(kUdp) : input_->findData(s.value("audio/inputDevice").toString());
  input_->setCurrentIndex(std::max(0, i));
  port_ = new QSpinBox;
  port_->setRange(1, 65535);
  port_->setValue(s.value("audio/udpPort", audiosetup::kDefaultUdpPort).toInt());
  port_->setToolTip("Raw signed 16-bit little-endian mono samples at 48 kHz, no header");
  port_->setEnabled(udp);
  connect(input_, &QComboBox::currentIndexChanged, this,
          [this] { port_->setEnabled(input_->currentData().toString() == kUdp); });

  output_ = new QComboBox;
  output_->addItem("System default", QString());
  for (const QAudioDevice &d : QMediaDevices::audioOutputs())
    output_->addItem(d.description(), d.description());
  output_->setCurrentIndex(std::max(0, output_->findData(s.value("audio/outputDevice").toString())));

  auto *w = new QWidget;
  auto *f = new QFormLayout(w);
  f->addRow("Callsign:", call_);
  f->addRow("Locator:", grid_);
  f->addRow("Audio input:", input_);
  f->addRow("UDP port:", port_);
  f->addRow("Audio output:", output_);
  fullDuplex_ = new QCheckBox("Receive while transmitting");
  fullDuplex_->setChecked(s.value("audio/fullDuplex", false).toBool());
  fullDuplex_->setToolTip("Keep the audio input running during a transmission, for a receiver separate\n"
                          "from the transmitter (QO-100, for example). Our own frames heard back get\n"
                          "an ECHO line in the Trace, and their delay extends the wait for an ACK.\n"
                          "Leave it off with a single transceiver.");
  f->addRow("", fullDuplex_);
  psk_ = new QCheckBox("Report CQs and beacons to PSK Reporter");
  psk_->setChecked(s.value("report/psk", false).toBool());
  psk_->setToolTip("Each CQ or beacon decoded is sent to pskreporter.info with your callsign and locator,\n"
                   "the dial frequency plus the signal's audio frequency, and the SNR.");
  f->addRow("Reporting:", psk_);
  return w;
}

// The rig (Hamlib: the dial frequency and the PTT) and the transmitter (the
// rig's audio, or Inhambu).
QWidget *ConfigDialog::buildRig()
{
  QSettings s;
  // Rig: the Dummy (no rig control), then Hamlib's models.
  const RigSettings rs = RigSettings::load();
  rig_                 = new QComboBox;
  for (const RigModel &m : Rig::models())
    rig_->addItem(m.name, m.model);
  rig_->setCurrentIndex(std::max(0, rig_->findData(rs.model)));
  rig_->setToolTip("Dummy: no rig control; the frequency is set with the mouse wheel and kept.\n"
                   "With PTT by RTS or DTR it still keys the rig through the port.");
  rigPort_ = new QComboBox;
  rigPort_->setEditable(true);
  addSerialPorts(rigPort_);
  rigPort_->setCurrentText(rs.port);
  rigBaud_ = new QComboBox;
  for (int b : {4800, 9600, 19200, 38400, 57600, 115200})
    rigBaud_->addItem(QString::number(b), b);
  rigBaud_->setCurrentIndex(std::max(0, rigBaud_->findData(rs.baud)));
  rigPtt_ = new QComboBox;
  rigPtt_->addItem("VOX (the rig keys itself)", "vox");
  rigPtt_->addItem("CAT command", "cat");
  rigPtt_->addItem("RTS line of the port", "rts");
  rigPtt_->addItem("DTR line of the port", "dtr");
  rigPtt_->setCurrentIndex(std::max(0, rigPtt_->findData(rs.ptt)));
  rigTest_   = new QPushButton("Test");
  rigResult_ = new QLabel;
  rigResult_->setWordWrap(true);
  connect(rig_, &QComboBox::currentIndexChanged, this, &ConfigDialog::updateRig);
  connect(rigPtt_, &QComboBox::currentIndexChanged, this, &ConfigDialog::updateRig);
  connect(rigTest_, &QPushButton::clicked, this, &ConfigDialog::testRig);
  updateRig();
  auto *testRow = new QHBoxLayout;
  testRow->addWidget(rigTest_);
  testRow->addWidget(rigResult_, 1);

  // Transmitter: the rig, from the audio output, or Inhambu (the EP4 serial
  // transmitter), which makes the tones itself and keys its own PTT; the rig
  // above still receives and gives the dial frequency.
  txOut_ = new QComboBox;
  txOut_->addItem("Rig audio (audio output, the rig's PTT)", "audio");
  txOut_->addItem("Inhambu (EP4 serial transmitter)", "inhambu");
  txOut_->setCurrentIndex(std::max(0, txOut_->findData(s.value("tx/output", "audio").toString())));
  txOut_->setToolTip("Inhambu transmits on the dial frequency + 1500 Hz, where the rig in USB\n"
                     "hears the signal; the rig is not keyed.");
  inhambuPort_ = new QComboBox;
  inhambuPort_->setEditable(true);
  addSerialPorts(inhambuPort_);
  inhambuPort_->setCurrentText(s.value("tx/inhambuPort").toString());
  inhambuPort_->lineEdit()->setPlaceholderText(kPortExample);
  inhambuTest_   = new QPushButton("Test");
  inhambuResult_ = new QLabel;
  inhambuResult_->setWordWrap(true);
  auto updateTx = [this] {
    const bool on = txOut_->currentData().toString() == QLatin1String("inhambu");
    inhambuPort_->setEnabled(on);
    inhambuTest_->setEnabled(on);
    inhambuResult_->clear();
  };
  connect(txOut_, &QComboBox::currentIndexChanged, this, updateTx);
  connect(inhambuTest_, &QPushButton::clicked, this, &ConfigDialog::testInhambu);
  updateTx();
  auto *inhambuRow = new QHBoxLayout;
  inhambuRow->addWidget(inhambuTest_);
  inhambuRow->addWidget(inhambuResult_, 1);

  auto *w = new QWidget;
  auto *f = new QFormLayout(w);
  f->addRow("Rig:", rig_);
  f->addRow("Port:", rigPort_);
  f->addRow("Speed:", rigBaud_);
  f->addRow("PTT:", rigPtt_);
  f->addRow("", testRow);
  f->addRow("Transmit with:", txOut_);
  f->addRow("Inhambu port:", inhambuPort_);
  f->addRow("", inhambuRow);
  return w;
}

QWidget *ConfigDialog::buildMessages()
{
  QSettings st;
  cq_ = new TextEdit(st.value("messages/cq").toString());
  cq_->setPlaceholderText("Empty: the built-in text, \"Anyone copy? Macuco …\" (and Inhambu) and the beacon fields");
  cq_->setTabChangesFocus(true);
  cq_->setMaxBytes(frame::TEXT_MAX); // a CQ is one frame: typing stops there
  cqRoom_ = new QLabel;
  connect(cq_, &QPlainTextEdit::textChanged, this, &ConfigDialog::updateCqRoom);
  updateCqRoom();
  cqCount_ = new QSpinBox;
  cqCount_->setRange(1, kCqCountMax);
  cqCount_->setValue(cqCount());
  cqCount_->setToolTip("CQ (F2) sends this many CQs, 15 s apart. A frame or burst to you, Stop TX,\n"
                       "your own send, traffic between two other stations or CQ again stops them.");

  power_ = new QSpinBox;
  power_->setRange(kNoPower, beacon::PWR_MAX_DBM);
  power_->setSpecialValueText("not sent");
  power_->setSuffix(" dBm");
  const int p = st.value("beacon/powerDbm", kNoPower).toInt();
  power_->setValue(beacon::valid_power(p) ? p : kNoPower);
  watts_ = new QLabel;
  connect(power_, qOverload<int>(&QSpinBox::valueChanged), this, &ConfigDialog::updateWatts);
  updateWatts();
  auto *pwRow = new QHBoxLayout;
  pwRow->addWidget(power_);
  pwRow->addWidget(watts_, 1);

  antenna_ = new QLineEdit(st.value("beacon/antenna").toString());
  antenna_->setMaxLength(beacon::ANT_MAX);
  antenna_->setValidator(new QRegularExpressionValidator(QRegularExpression("[!-~]*"), antenna_));
  antenna_->setPlaceholderText("not sent; e.g. DIPOLE, VERT, 3EL-YAGI (no spaces)");

  qstGap_ = new QSpinBox;
  qstGap_->setRange(10, 20);
  qstGap_->setSuffix(" s");
  qstGap_->setValue(st.value("messages/qstGapS", 10).toInt());
  qstGap_->setToolTip("A QST of several frames is sent with this pause between frames, so the\n"
                      "transmitter can cool. Other stations hold their own sends meanwhile.");

  resendQst_ = new QCheckBox("Resend QSTs on request");
  resendQst_->setChecked(st.value("messages/resendQst", true).toBool());
  resendQst_->setToolTip("A station that missed frames of one of your QSTs can ask for them. On:\n"
                         "Macuco resends them, for any QST in its files, without your action.\n"
                         "Off: the request is only shown in the QST tab.");
  answerPings_ = new QCheckBox("Answer pings");
  answerPings_->setChecked(st.value("link/answerPings", true).toBool());
  answerPings_->setToolTip("Answer a ping addressed to you with an ACK, 1.5 s after it ends.\n"
                           "The ACK transmits without your action.");

  interval_ = new QComboBox;
  interval_->addItem("Off", 0);
  for (int m : {5, 10, 15})
    interval_->addItem(QString("%1 min").arg(m), m);
  interval_->setCurrentIndex(std::max(0, interval_->findData(beaconInterval())));
  interval_->setToolTip("Time from one beacon to the next while BEACON is on.\n"
                        "Off: no beacons; the BEACON button is disabled.");

  auto *w = new QWidget;
  auto *f = new QFormLayout(w);
  f->addRow("CQ text (F2):", cq_);
  f->addRow("", cqRoom_);
  f->addRow("CQs per press (F2):", cqCount_);
  f->addRow("Beacon power (F3):", pwRow);
  f->addRow("Beacon antenna (F3):", antenna_);
  f->addRow("Beacon interval (F3):", interval_);
  f->addRow("Gap between QST frames:", qstGap_);
  f->addRow("", resendQst_);
  f->addRow("", answerPings_);
  return w;
}

QWidget *ConfigDialog::buildFrequencies()
{
  freqs_ = new QTableWidget(0, 2);
  freqs_->setHorizontalHeaderLabels({"Frequency (MHz)", "Name"});
  freqs_->verticalHeader()->setVisible(false);
  freqs_->setSelectionBehavior(QAbstractItemView::SelectRows);
  freqs_->setSelectionMode(QAbstractItemView::SingleSelection);
  freqs_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  freqs_->horizontalHeader()->setStretchLastSection(true);
  freqs_->setToolTip("Dial frequencies for the frequency display's menu (click it), in this order.\n"
                     "Double-click a cell to edit it. The name is optional, e.g. 40 m.");
  for (const Freq &q : frequencies())
  {
    const int r = freqs_->rowCount();
    freqs_->insertRow(r);
    freqs_->setItem(r, 0, new QTableWidgetItem(QString::number(q.hz / 1e6, 'f', 6)));
    freqs_->setItem(r, 1, new QTableWidgetItem(q.name));
  }

  auto *add  = new QPushButton("Add");
  auto *del  = new QPushButton("Remove");
  auto *up   = new QPushButton("Up");
  auto *down = new QPushButton("Down");
  add->setToolTip("A new row with the dial frequency (as it was when Config opened)");
  connect(add, &QPushButton::clicked, this, [this] {
    const int r = freqs_->rowCount();
    freqs_->insertRow(r);
    freqs_->setItem(r, 0, new QTableWidgetItem(dialHz_ >= 0 ? QString::number(dialHz_ / 1e6, 'f', 6) : QString()));
    freqs_->setItem(r, 1, new QTableWidgetItem);
    freqs_->selectRow(r);
    freqs_->editItem(freqs_->item(r, dialHz_ >= 0 ? 1 : 0));
  });
  connect(del, &QPushButton::clicked, this, [this] {
    const int r = freqs_->currentRow();
    if (r >= 0)
      freqs_->removeRow(r);
  });
  connect(up, &QPushButton::clicked, this, [this] { moveFreq(-1); });
  connect(down, &QPushButton::clicked, this, [this] { moveFreq(+1); });

  auto *buttons = new QVBoxLayout;
  for (QPushButton *b : {add, del, up, down})
    buttons->addWidget(b);
  buttons->addStretch(1);
  auto *w   = new QWidget;
  auto *lay = new QHBoxLayout(w);
  lay->addWidget(freqs_, 1);
  lay->addLayout(buttons);
  return w;
}

void ConfigDialog::moveFreq(int delta)
{
  const int r = freqs_->currentRow();
  const int t = r + delta;
  if (r < 0 || t < 0 || t >= freqs_->rowCount())
    return;
  for (int c = 0; c < 2; ++c)
  {
    QTableWidgetItem *a = freqs_->takeItem(r, c);
    QTableWidgetItem *b = freqs_->takeItem(t, c);
    freqs_->setItem(r, c, b);
    freqs_->setItem(t, c, a);
  }
  freqs_->selectRow(t);
}

void ConfigDialog::updateRig()
{
  // The Dummy uses the port only for PTT by RTS or DTR.
  const int     model = rig_->currentData().toInt();
  const bool    net   = Rig::isNetwork(model);
  const bool    dummy = Rig::isDummy(model);
  const QString ptt   = rigPtt_->currentData().toString();
  rigPort_->setEnabled(!dummy || ptt == "rts" || ptt == "dtr");
  rigPort_->lineEdit()->setPlaceholderText(net ? "host:port, e.g. localhost:4532" : kPortExample);
  rigBaud_->setEnabled(!dummy && !net);
  rigResult_->clear();
}

// Open Inhambu's port, read its crystal and f0, close it. On a
// thread: the board is given up to 2 s to answer.
void ConfigDialog::testInhambu()
{
  const QString port = inhambuPort_->currentText().trimmed();
  inhambuTest_->setEnabled(false);
  inhambuResult_->setText("Testing…");
  auto     result = std::make_shared<QPair<bool, QString>>();
  QThread *t      = QThread::create([port, result] { result->second = InhambuTx::probe(port, &result->first); });
  connect(t, &QThread::finished, this, [this, result] {
    inhambuResult_->setText(result->first ? "OK: " + result->second : "Failed: " + result->second);
    inhambuTest_->setEnabled(true);
  });
  connect(t, &QThread::finished, t, &QObject::deleteLater);
  t->start();
}

// Open the rig with the fields as they are, read the frequency, close it. On a
// thread, because a rig that does not answer takes a few seconds to time out.
void ConfigDialog::testRig()
{
  RigSettings s;
  s.model = rig_->currentData().toInt();
  s.port  = rigPort_->currentText().trimmed();
  s.baud  = rigBaud_->currentData().toInt();
  s.ptt   = rigPtt_->currentData().toString();
  rigTest_->setEnabled(false);
  rigResult_->setText("Testing…");
  auto     result = std::make_shared<QPair<double, QString>>();
  QThread *t      = QThread::create([s, result] { result->first = Rig::test(s, &result->second); });
  connect(t, &QThread::finished, this, [this, result] {
    rigResult_->setText(result->first >= 0 ? QString("OK: %1 MHz").arg(result->first / 1e6, 0, 'f', 6)
                                           : QString("Failed: %1").arg(result->second));
    rigTest_->setEnabled(true);
  });
  connect(t, &QThread::finished, t, &QObject::deleteLater);
  t->start();
}

void ConfigDialog::updateCqRoom()
{
  const int left = frame::TEXT_MAX - (int)cq_->toPlainText().trimmed().toUtf8().size();
  cqRoom_->setText(left >= 0 ? QString("%1 bytes left").arg(left)
                             : QString("%1 bytes too long").arg(-left));
}

void ConfigDialog::updateWatts()
{
  const int v = power_->value();
  if (v == kNoPower)
  {
    watts_->clear();
    return;
  }
  const double w = std::pow(10.0, (v - 30) / 10.0);
  watts_->setText(QString("%1 W").arg(w < 1 ? QString::number(w, 'g', 2) : QString::number(std::lround(w))));
}

// Check every field; on a problem say which and keep the window open.
void ConfigDialog::accept()
{
  auto fail = [this](const QString &why) { QMessageBox::warning(this, "Config", why); };
  const QString call = call_->text().trimmed().toUpper();
  const QString grid = grid_->text().trimmed();
  uint32_t      v;
  if (!call.isEmpty() && !callsign::pack(call.toLatin1().constData(), &v))
    return fail(QString("'%1' is not a standard callsign.").arg(call));
  if (!grid.isEmpty() && !locator::pack(grid.toLatin1().constData(), &v))
    return fail(QString("'%1' is not a 6-character Maidenhead locator.").arg(grid));
  const QString cq = cq_->toPlainText().trimmed();
  if (cq.toUtf8().size() > frame::TEXT_MAX)
    return fail(QString("The CQ text is longer than %1 bytes.").arg(frame::TEXT_MAX));
  const QString ant = antenna_->text().trimmed();
  if (!ant.isEmpty() && !beacon::valid_antenna(ant.toStdString()))
    return fail("The antenna must be 1 to 20 characters without spaces.");
  const bool inhambu = txOut_->currentData().toString() == QLatin1String("inhambu");
  if (inhambu && inhambuPort_->currentText().trimmed().isEmpty())
    return fail("Inhambu needs its serial port.");
  // Frequencies: MHz with a point or a comma; a row with both cells empty is
  // dropped.
  QList<Freq> freqs;
  for (int r = 0; r < freqs_->rowCount(); ++r)
  {
    const QString mhz  = freqs_->item(r, 0) ? freqs_->item(r, 0)->text().trimmed() : QString();
    const QString name = freqs_->item(r, 1) ? freqs_->item(r, 1)->text().trimmed() : QString();
    if (mhz.isEmpty() && name.isEmpty())
      continue;
    bool         ok;
    const double v = QString(mhz).replace(',', '.').toDouble(&ok);
    if (!ok || v <= 0 || v > 10000)
      return fail(QString("Frequencies, row %1: '%2' is not a frequency in MHz.").arg(r + 1).arg(mhz));
    freqs.append({std::llround(v * 1e6), name});
  }

  QSettings     s;
  const QString in   = input_->currentData().toString();
  const QString prev = s.value("audio/input").toString() == kUdp ? kUdp : s.value("audio/inputDevice").toString();
  inputChanged_      = in != prev || (in == kUdp && port_->value() != s.value("audio/udpPort", audiosetup::kDefaultUdpPort).toInt());
  outputChanged_     = output_->currentData().toString() != s.value("audio/outputDevice").toString();

  s.setValue("station/call", call);
  s.setValue("station/grid", grid);
  s.setValue("audio/input", in == kUdp ? kUdp : QStringLiteral("device"));
  if (in != kUdp)
    s.setValue("audio/inputDevice", in);
  s.setValue("audio/udpPort", port_->value());
  s.setValue("audio/outputDevice", output_->currentData().toString());
  s.setValue("audio/fullDuplex", fullDuplex_->isChecked());
  s.setValue("messages/cq", cq);
  if (power_->value() == kNoPower)
    s.remove("beacon/powerDbm");
  else
    s.setValue("beacon/powerDbm", power_->value());
  s.setValue("beacon/antenna", ant);
  s.setValue("beacon/intervalMin", interval_->currentData().toInt());
  s.setValue("messages/cqCount", cqCount_->value());
  s.setValue("messages/qstGapS", qstGap_->value());
  s.setValue("messages/resendQst", resendQst_->isChecked());
  s.setValue("link/answerPings", answerPings_->isChecked());
  s.setValue("report/psk", psk_->isChecked());
  s.setValue("tx/output", txOut_->currentData().toString());
  s.setValue("tx/inhambuPort", inhambuPort_->currentText().trimmed());
  s.remove("frequencies");
  s.beginWriteArray("frequencies", freqs.size());
  for (int i = 0; i < freqs.size(); ++i)
  {
    s.setArrayIndex(i);
    s.setValue("hz", freqs[i].hz);
    s.setValue("name", freqs[i].name);
  }
  s.endArray();
  RigSettings rs;
  rs.model = rig_->currentData().toInt();
  rs.port  = rigPort_->currentText().trimmed();
  rs.baud  = rigBaud_->currentData().toInt();
  rs.ptt   = rigPtt_->currentData().toString();
  rs.save();
  QDialog::accept();
}
