// Author: Edson Pereira (PY2SDR).
#include "rig.h"

#include <QSettings>
#include <QTimer>
#include <algorithm>
#include <hamlib/rig.h>

namespace
{
constexpr int kPollMs = 1000;

// Apply the settings to a RIG made by rig_init. Short timeouts: the window
// waits for PTT, and a rig that does not answer should fail quickly.
void configure(RIG *r, const RigSettings &s)
{
  auto set = [r](const char *name, const QString &val) {
    rig_set_conf(r, rig_token_lookup(r, name), val.toLatin1().constData());
  };
  if (!s.port.isEmpty())
    set("rig_pathname", s.port);
  if (!Rig::isNetwork(s.model))
    set("serial_speed", QString::number(s.baud));
  set("timeout", "500");
  set("retry", "1");
  const QString ptt = s.ptt == "cat" ? "RIG" : s.ptt == "rts" ? "RTS" : s.ptt == "dtr" ? "DTR" : "None";
  set("ptt_type", ptt);
  if ((ptt == "RTS" || ptt == "DTR") && !s.port.isEmpty())
    set("ptt_pathname", s.port);
}

// The reason for a Hamlib error code. Newer Hamlib puts its recent debug log in
// front of the message; the message is the last line.
QString reason(int rc)
{
  const QStringList lines = QString::fromLatin1(rigerror(rc)).split('\n', Qt::SkipEmptyParts);
  return lines.isEmpty() ? QString("error %1").arg(rc) : lines.last().trimmed();
}

// Where the rig is, for messages: the port, or Hamlib's default.
QString where(const RigSettings &s)
{
  return s.port.isEmpty() ? QStringLiteral("the default port") : s.port;
}

// Hamlib's own trace would flood the terminal; errors come back as return codes.
void quiet()
{
  rig_set_debug(RIG_DEBUG_NONE);
}

int addModel(const struct rig_caps *c, rig_ptr_t data)
{
  auto *v = static_cast<QVector<RigModel> *>(data);
  v->push_back({(int)c->rig_model, QString("%1 %2").arg(c->mfg_name, c->model_name)});
  return 1; // continue
}
} // namespace

RigSettings RigSettings::load()
{
  QSettings   q;
  RigSettings s;
  s.model = q.value("rig/model", kDummy).toInt();
  if (s.model == 0)
    s.model = kDummy; // 0 was "None (VOX)" before the Dummy took its place
  s.port    = q.value("rig/port").toString();
  s.baud    = q.value("rig/baud", 9600).toInt();
  s.ptt     = q.value("rig/ptt", "vox").toString();
  s.dummyHz = q.value("rig/dummyHz", 7044000.0).toDouble();
  return s;
}

void RigSettings::save() const
{
  QSettings q;
  q.setValue("rig/model", model);
  q.setValue("rig/port", port);
  q.setValue("rig/baud", baud);
  q.setValue("rig/ptt", ptt);
}

Rig::Rig(QObject *parent) : QObject(parent)
{
}

Rig::~Rig()
{
  close();
}

QVector<RigModel> Rig::models()
{
  static QVector<RigModel> v;
  if (v.isEmpty())
  {
    quiet();
    rig_load_all_backends();
    rig_list_foreach(addModel, &v);
    std::sort(v.begin(), v.end(), [](const RigModel &a, const RigModel &b) {
      if (Rig::isDummy(a.model) != Rig::isDummy(b.model))
        return Rig::isDummy(a.model);
      return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
    });
    v.first().name = "Dummy (no rig control)";
  }
  return v;
}

bool Rig::isNetwork(int model)
{
  return model == RIG_MODEL_NETRIGCTL;
}

double Rig::test(const RigSettings &s, QString *err)
{
  quiet();
  RIG *r = rig_init(s.model);
  if (!r)
  {
    *err = "unknown rig model";
    return -1;
  }
  configure(r, s);
  double hz = -1;
  int    rc = rig_open(r);
  if (rc == RIG_OK)
  {
    freq_t f = 0;
    rc       = rig_get_freq(r, RIG_VFO_CURR, &f);
    if (rc == RIG_OK)
      hz = f;
    rig_close(r);
  }
  if (rc != RIG_OK)
    *err = QString("%1 (%2)").arg(reason(rc), where(s));
  rig_cleanup(r);
  return hz;
}

void Rig::open(const RigSettings &s)
{
  close();
  s_ = s;
  quiet();
  rig_ = rig_init(s.model);
  if (!rig_)
  {
    emit opened(false, "unknown rig model");
    return;
  }
  configure(rig_, s);
  const int rc = rig_open(rig_);
  if (rc != RIG_OK)
  {
    rig_cleanup(rig_);
    rig_ = nullptr;
    emit opened(false, QString("cannot open the rig on %1: %2").arg(where(s), reason(rc)));
    return;
  }
  if (isDummy(s.model)) // starts where it was left, not at Hamlib's 145 MHz
    rig_set_freq(rig_, RIG_VFO_CURR, s.dummyHz);
  emit opened(true, QString());
  if (!poll_)
  {
    poll_ = new QTimer(this);
    connect(poll_, &QTimer::timeout, this, &Rig::poll);
  }
  last_        = -1.0;
  pollFailing_ = false;
  poll();
  poll_->start(kPollMs);
}

void Rig::close()
{
  if (poll_)
    poll_->stop();
  if (!rig_)
    return;
  rig_close(rig_);
  rig_cleanup(rig_);
  rig_ = nullptr;
}

void Rig::poll()
{
  if (!rig_)
    return;
  freq_t    f  = 0;
  const int rc = rig_get_freq(rig_, RIG_VFO_CURR, &f);
  if (rc != RIG_OK)
  {
    if (!pollFailing_) // once, not every second
      emit failed(QString("reading the frequency: %1").arg(reason(rc)));
    pollFailing_ = true;
    return;
  }
  pollFailing_ = false;
  if (f != last_)
  {
    last_ = f;
    emit frequency(f);
  }
}

void Rig::setFrequency(double hz)
{
  if (!rig_)
    return;
  const int rc = rig_set_freq(rig_, RIG_VFO_CURR, hz);
  if (rc != RIG_OK)
    emit failed(QString("setting the frequency: %1").arg(reason(rc)));
  else
    last_ = hz; // the next poll reports only a change made at the rig
}

bool Rig::setPtt(bool on)
{
  if (!rig_ || s_.ptt == "vox")
    return true;
  const int rc = rig_set_ptt(rig_, RIG_VFO_CURR, on ? RIG_PTT_ON : RIG_PTT_OFF);
  if (rc != RIG_OK)
  {
    emit failed(QString("PTT %1: %2").arg(on ? "on" : "off", reason(rc)));
    return false;
  }
  return true;
}
