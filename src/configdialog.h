// Author: Edson Pereira (PY2SDR).
// The Config window (the gear button), four tabs:
//   General   callsign, locator, audio input (a sound card or UDP audio),
//             audio output, reporting CQs to PSK Reporter
//   Rig       rig (Dummy or a Hamlib model, port, speed, PTT; Test), the
//             transmitter (the rig's audio, or Inhambu on a serial port; Test)
//   Messages  the CQ text and the CQs per press, the beacon's power and
//             antenna and its interval, the QST gap, Resend QSTs, Answer pings
//   Frequencies  dial frequencies with a name, for the frequency display's
//             menu (a default list until first saved)
// OK checks the fields, then writes the settings; the caller applies them
// (MainWindow::openConfig).
#ifndef MACUCO_CONFIGDIALOG_H
#define MACUCO_CONFIGDIALOG_H

#include <QDialog>
#include <QList>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class TextEdit;

class ConfigDialog : public QDialog
{
  Q_OBJECT
public:
  enum Tab
  {
    General,
    Rig,
    Messages,
    Frequencies
  };
  // `tab` is shown first; `dialHz` (if >= 0) is what Add puts in a new
  // Frequencies row.
  explicit ConfigDialog(QWidget *parent = nullptr, Tab tab = General, double dialHz = -1);

  // A saved dial frequency (Frequencies tab), in the operator's order.
  struct Freq
  {
    qint64  hz;
    QString name; // may be empty
  };
  static QList<Freq> frequencies();

  // After OK: whether the audio input or output choice changed.
  bool inputChanged() const
  {
    return inputChanged_;
  }
  bool outputChanged() const
  {
    return outputChanged_;
  }
  // The beacon interval in minutes: 0 (off), 5, 10 or 15. An older saved
  // value (1-120) reads as the nearest of 5, 10 and 15.
  static int beaconInterval();
  // CQs sent per press of CQ (F2): 1 to kCqCountMax, default 3.
  static constexpr int kCqCountMax = 5;
  static int           cqCount();

private:
  QWidget *buildGeneral();
  QWidget *buildRig();
  QWidget *buildMessages();
  QWidget *buildFrequencies();
  void     moveFreq(int delta); // the selected row up (-1) or down (+1)
  void     accept() override;
  void     updateCqRoom();
  void     updateWatts();
  void     updateRig();   // enable the rig fields the model needs
  void     testRig();     // open the rig on a thread, read the frequency
  void     testInhambu(); // open Inhambu's port on a thread, read its settings

  QLineEdit      *call_;
  QLineEdit      *grid_;
  QComboBox      *input_;  // "System default", the inputs, "UDP audio"
  QSpinBox       *port_;   // UDP port
  QComboBox      *output_; // "System default", the outputs
  QComboBox      *rig_;      // model: the Dummy, then Hamlib's
  QComboBox      *rigPort_;  // editable: serial devices, or host:port
  QComboBox      *rigBaud_;
  QComboBox      *rigPtt_;
  QPushButton    *rigTest_;
  QLabel         *rigResult_;
  QComboBox      *txOut_;         // "audio" (the rig) or "inhambu"
  QComboBox      *inhambuPort_;   // editable: serial ports
  QPushButton    *inhambuTest_;
  QLabel         *inhambuResult_;
  QCheckBox      *psk_;      // report CQs to PSK Reporter
  QCheckBox      *fullDuplex_; // receive while transmitting
  TextEdit       *cq_;      // at most one frame (setMaxBytes)
  QLabel         *cqRoom_; // bytes left in the CQ text
  QSpinBox       *power_;  // dBm; the minimum means "not sent"
  QLabel         *watts_;
  QLineEdit      *antenna_;
  QComboBox      *interval_; // beacon interval: Off, 5, 10 or 15 min
  QSpinBox       *cqCount_;  // CQs per press of CQ (F2)
  QSpinBox       *qstGap_;   // seconds between the frames of a QST
  QCheckBox      *answerPings_; // answer a PING addressed to us with an ACK
  QCheckBox      *resendQst_;   // answer requests for our QSTs on the air
  QTableWidget   *freqs_;       // Frequency (MHz), Name
  double          dialHz_;
  bool            inputChanged_  = false;
  bool            outputChanged_ = false;
};

#endif // MACUCO_CONFIGDIALOG_H
