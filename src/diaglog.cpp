// Author: Edson Pereira (PY2SDR).
#include "diaglog.h"
#include "profile.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QStandardPaths>
#include <QSysInfo>
#include <QThread>
#include <QtGlobal>

#ifdef Q_OS_UNIX
#include <sys/resource.h>
#endif

namespace
{
QMutex  mutex;
QFile  *file = nullptr;
QString filePath;

// What the compiler was allowed to use: the flags of the build (EP4_NATIVE).
QString buildInfo()
{
  QStringList f;
#if defined(__AVX2__)
  f << "AVX2";
#endif
#if defined(__FMA__)
  f << "FMA";
#endif
#if defined(__SSE4_2__)
  f << "SSE4.2";
#endif
#if defined(__aarch64__)
  f << "AArch64";
#endif
#if defined(__ARM_ARCH)
  f << QString("ARMv%1").arg(__ARM_ARCH);
#endif
#if defined(__ARM_NEON)
  f << "NEON";
#endif
#if defined(__VERSION__)
  const QString cc = QStringLiteral(__VERSION__);
#else
  const QString cc = QStringLiteral("unknown compiler");
#endif
#if defined(NDEBUG)
  const QString opt = QStringLiteral("optimized");
#else
  const QString opt = QStringLiteral("not optimized");
#endif
  return QString("%1, %2, %3").arg(cc, opt, f.isEmpty() ? QStringLiteral("no CPU extensions") : f.join(' '));
}
} // namespace

namespace diag
{
bool open(QString *err)
{
  const QString dir = profile::dataDir() + "/diag";
  if (!QDir().mkpath(dir))
  {
    *err = "cannot create " + dir;
    return false;
  }
  const QString p = dir + "/diag-" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss") + ".log";
  auto *f = new QFile(p);
  if (!f->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
  {
    *err = QString("cannot write %1: %2").arg(p, f->errorString());
    delete f;
    return false;
  }
  {
    QMutexLocker lock(&mutex);
    file     = f;
    filePath = p;
  }
  line(QString("start: Qt %1; %2, %3, kernel %4; %5 CPUs; build: %6")
           .arg(qVersion(), QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(),
                QSysInfo::kernelVersion())
           .arg(QThread::idealThreadCount())
           .arg(buildInfo()));
  return true;
}

bool on()
{
  QMutexLocker lock(&mutex);
  return file != nullptr;
}

QString path()
{
  QMutexLocker lock(&mutex);
  return filePath;
}

void line(const QString &text)
{
  const QByteArray b =
      (QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd HH:mm:ss.zzz") + ' ' + text + '\n').toUtf8();
  QMutexLocker lock(&mutex);
  if (!file)
    return;
  file->write(b);
  file->flush();
}

double cpuSeconds()
{
#ifdef Q_OS_UNIX
  rusage u;
  if (getrusage(RUSAGE_SELF, &u) != 0)
    return -1;
  return u.ru_utime.tv_sec + u.ru_utime.tv_usec * 1e-6 + u.ru_stime.tv_sec + u.ru_stime.tv_usec * 1e-6;
#else
  return -1;
#endif
}
} // namespace diag
