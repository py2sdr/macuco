// Author: Edson Pereira (PY2SDR).
// Rig control through Hamlib: the dial frequency and PTT. A Rig lives on its
// own thread (MainWindow), so a slow or silent rig never stalls the window; the
// window talks to it through queued calls and its signals. Settings (Config
// window):
//   rig/model    Hamlib model number; the default is Hamlib's Dummy (no rig
//                control: the frequency is only shown and set with the wheel)
//   rig/port     serial device, or host:port for Hamlib NET rigctl
//   rig/baud     serial speed
//   rig/ptt      "vox" (the rig keys itself on the audio), "cat", "rts", "dtr"
//   rig/dummyHz  the Dummy's frequency, kept between runs
#ifndef MACUCO_RIG_H
#define MACUCO_RIG_H

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QVector>

struct s_rig; // Hamlib's RIG
class QTimer;

struct RigSettings
{
  int     model = kDummy;
  QString port;
  int     baud    = 9600;
  QString ptt     = "vox";
  double  dummyHz = 7044000.0;

  static constexpr int kDummy = 1; // Hamlib's RIG_MODEL_DUMMY

  static RigSettings load(); // from QSettings
  void               save() const;
};

struct RigModel
{
  int     model;
  QString name; // "Icom IC-7300"
};

class Rig : public QObject
{
  Q_OBJECT
public:
  explicit Rig(QObject *parent = nullptr);
  ~Rig() override;

  static QVector<RigModel> models(); // the Dummy first, then every Hamlib model by name
  static bool              isNetwork(int model); // the port is host:port
  static bool              isDummy(int model)
  {
    return model == RigSettings::kDummy;
  }
  // Open, read the frequency and close: for the Config window's Test button.
  // Blocks; run it off the GUI thread. Returns the frequency in Hz, or < 0 with
  // the reason in *err.
  static double test(const RigSettings &s, QString *err);

public slots:
  void open(const RigSettings &s); // close any open rig first; opened() reports
  void close();
  void setFrequency(double hz);
  bool setPtt(bool on);            // true when done (or nothing to do)

signals:
  void opened(bool ok, const QString &message); // message: the reason on failure
  void frequency(double hz);                    // read once a second, sent on change
  void failed(const QString &message);          // a command failed (a failing poll: once)

private:
  void poll();

  s_rig      *rig_  = nullptr;
  QTimer     *poll_ = nullptr;
  RigSettings s_;
  double      last_        = -1.0;
  bool        pollFailing_ = false;
};

Q_DECLARE_METATYPE(RigSettings)

#endif // MACUCO_RIG_H
