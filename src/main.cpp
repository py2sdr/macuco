// Author: Edson Pereira (PY2SDR).
// macuco -- EP4 operator application (Qt6): receive and VOX transmit.
//
//   macuco --call PY2SDR --grid GG56tv        live, default audio input
//   macuco --device NAME                        a named input device
//   macuco --stdin                              float32 mono 8 kHz on stdin (test)
//   macuco --list-devices                       list audio inputs and exit
//   macuco --call PY2SDR --grid GG56tv --to W1ABC --tx-test "hi"
//                                               render one message to float32
//                                               @ 8 kHz on stdout and exit (test)
//   macuco --call PY2SDR --grid GG56tv --to W1ABC --seq 3 --tx-test-ping
//                                               the same for a PING burst
//
// --call sets your callsign (frames addressed to it appear under QSO). --grid is
// your Maidenhead locator, required to transmit. --no-trace turns off the Trace
// tab and its daily log (both on by default). --debug prints decoder detail to
// the terminal (every frame, including CRC failures, which the window does not
// show). --quit-on-eof exits when a --stdin stream ends (headless testing).
// --tx-file PATH writes every transmission to PATH (float32 mono 8 kHz) instead
// of the sound card, so a test never keys a rig; with --tx-realtime a
// transmission takes its own duration, as on a sound card (PATH can be a FIFO;
// tests/two-stations.py). --ping CALL sends a ping to CALL at startup, before
// receive starts (tests: the answer comes on --stdin); --send CALL TEXT sends a
// message the same way. --diag writes a diagnostic log (diaglog.h) to
// ~/.local/share/macuco/diag/; its path is printed at startup. --control FIFO
// (tests, Linux): operator commands, one per line, read from FIFO while Macuco
// runs (MainWindow::control; tests/segments.py).
#include <QApplication>
#ifdef Q_OS_UNIX
#include <QSocketNotifier>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <QAudioDevice>
#include <QFontDatabase>
#include <QIcon>
#include <QMediaDevices>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QSettings>
#include <QStyleFactory>
#include <QString>
#include <QTransform>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "profile.h"
#include "diaglog.h"
#include "mainwindow.h"
#include "stdinsource.h"
#include "audiosetup.h"
#include "devicesource.h"
#include "devicesink.h"
#include "filesink.h"
#include "txengine.h"
#include "burstfield.h"

#include "callsign.h"
#include "locator.h"

// App icon: "EP4" in yellow on a dark-blue rounded square, a green bar above it
// and a white bar below, in the bundled Noto Mono (registered before the icon
// is drawn), so it looks the same on every system. The text fills most of the
// width at every icon size; the bars are on whole pixels, so they stay sharp.
static QPixmap drawIcon(int s)
{
  QPixmap pm(s, s);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::TextAntialiasing, true);
  p.setBrush(QColor(10, 22, 66)); // dark blue
  p.setPen(Qt::NoPen);
  p.drawRoundedRect(QRectF(0.5, 0.5, s - 1.0, s - 1.0), s * 0.18, s * 0.18);

  // The letters as a path, stroked lightly as well as filled: Noto Mono has no
  // bold, and its regular strokes are thin at 16 px; a heavier stroke blurs.
  QPainterPath path;
  path.addText(0, 0, QFont(QStringLiteral("Noto Mono"), 100), QStringLiteral("EP4"));
  const QRectF b     = path.boundingRect();
  const double scale = s * 0.74 / b.width();
  QTransform   t;
  t.translate(s / 2.0, s / 2.0);
  t.scale(scale, scale);
  t.translate(-b.center().x(), -b.center().y());
  path = t.map(path);
  const QColor yellow(255, 210, 50);
  p.setBrush(yellow);
  const double stroke = s * 0.015;
  p.setPen(QPen(yellow, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p.drawPath(path);

  // The bars as wide as the drawn text, outline included.
  const QRectF tb    = path.boundingRect().adjusted(-stroke / 2, -stroke / 2, stroke / 2, stroke / 2);
  const double left  = std::round(tb.left());
  const double right = std::round(tb.right());
  const double th    = qMax(1.0, std::round(s * 0.05));
  const double gap   = qMax(1.0, std::round(s * 0.11));
  p.setRenderHint(QPainter::Antialiasing, false);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 156, 59)); // green
  p.drawRect(QRectF(left, std::floor(tb.top()) - gap - th, right - left, th));
  p.setBrush(Qt::white);
  p.drawRect(QRectF(left, std::ceil(tb.bottom()) + gap, right - left, th));
  return pm;
}

static QIcon makeAppIcon()
{
  QIcon ic;
  for (int s : {16, 32, 48, 64, 128, 256})
    ic.addPixmap(drawIcon(s));
  return ic;
}

// Headless transmit test: render one message (--tx-test) or one SOUND burst
// (--tx-test-ping) to float32 @ 8 kHz on stdout and exit. Runs before QApplication so it works with no display (CI / pipes). Feed
// the output back through channelsim | macuco --stdin to check a round trip.
static int runTxTest(int argc, char **argv)
{
  const char *txMsg = nullptr;
  bool        sound = false;
  for (int i = 1; i < argc; ++i)
  {
    if (!strcmp(argv[i], "--tx-test") && i + 1 < argc)
      txMsg = argv[i + 1];
    if (!strcmp(argv[i], "--tx-test-ping"))
      sound = true;
  }
  if (!txMsg && !sound)
    return -1; // not a tx-test invocation

  QString call = "PY2SDR", grid, to = "CQ";
  int     seq = 0;
  for (int i = 1; i < argc; ++i)
  {
    if (!strcmp(argv[i], "--call") && i + 1 < argc)
      call = QString::fromLocal8Bit(argv[++i]);
    else if (!strcmp(argv[i], "--grid") && i + 1 < argc)
      grid = QString::fromLocal8Bit(argv[++i]);
    else if (!strcmp(argv[i], "--to") && i + 1 < argc)
      to = QString::fromLocal8Bit(argv[++i]);
    else if (!strcmp(argv[i], "--seq") && i + 1 < argc)
      seq = atoi(argv[++i]);
  }
  if (grid.isEmpty())
  {
    fprintf(stderr, "macuco: --tx-test and --tx-test-ping need --grid (your Maidenhead locator)\n");
    return 1;
  }
  TxEngine eng;
  if (sound)
  {
    const TxEngine::Result r = eng.renderBurst(burstfield::TYPE_SOUND, call, to, grid, seq, 0);
    if (!r.error.isEmpty())
    {
      fprintf(stderr, "macuco: %s\n", r.error.toLocal8Bit().constData());
      return 1;
    }
    if (fwrite(r.audio.data(), sizeof(float), r.audio.size(), stdout) != r.audio.size())
      return 1;
    fflush(stdout);
    fprintf(stderr, "macuco: PING burst from %s to %s, grid %s, seq %d\n", call.toLocal8Bit().constData(),
            to.toLocal8Bit().constData(), grid.toLocal8Bit().constData(), seq & 0xff);
    return 0;
  }

  TxEngine::Result r = eng.render(call, to, grid, seq, QString::fromLocal8Bit(txMsg));
  if (!r.error.isEmpty())
  {
    fprintf(stderr, "macuco: %s\n", r.error.toLocal8Bit().constData());
    return 1;
  }
  if (fwrite(r.audio.data(), sizeof(float), r.audio.size(), stdout) != r.audio.size())
    return 1;
  fflush(stdout);
  fprintf(stderr, "macuco: %d frame(s), %zu byte(s), from %s to %s, grid %s, seq %d..%d\n",
          r.frames, (size_t)strlen(txMsg), call.toLocal8Bit().constData(),
          to.toLocal8Bit().constData(), grid.toLocal8Bit().constData(), seq & 0xff,
          r.seqLast);
  return 0;
}

int main(int argc, char **argv)
{
  if (int rc = runTxTest(argc, argv); rc >= 0)
    return rc;

  QApplication app(argc, argv);
  // Fusion on every system: it draws with the application palette, so the dark
  // theme works. Windows' native style draws its own light buttons, tabs and
  // boxes under the dark theme's light text, which then cannot be read. Linux
  // already uses Fusion.
  QApplication::setStyle(QStyleFactory::create("Fusion"));
  // App-scoped, single-level paths: config in ~/.config/macuco/ (QSettings ->
  // macuco/macuco.conf, the messages included), data in ~/.local/share/macuco/
  // (see traceview). Org == app keeps QSettings inside a macuco/ dir rather
  // than a bare ~/.config/macuco.conf.
  QCoreApplication::setOrganizationName("macuco");
  QCoreApplication::setApplicationName("macuco");
  // --profile NAME: its own settings and data (profile.h), set before any
  // QSettings is made.
  for (int i = 1; i < argc; ++i)
    if (!strcmp(argv[i], "--profile"))
    {
      const QString name = i + 1 < argc ? QString::fromLocal8Bit(argv[i + 1]) : QString();
      if (!profile::valid(name))
      {
        fprintf(stderr, "macuco: --profile needs a name of 1 to 32 letters, digits, '-' or '_'\n");
        return 1;
      }
      profile::set(name);
    }
  // The fonts are bundled so Macuco looks the same on every system, whatever
  // the desktop's font setting: Noto Sans 9 pt for the window, DejaVu Sans Mono
  // for the text views (and the HTML views' code text, which asks for
  // "monospace"), Noto Mono for the display labels (frequency, RX/TX, transmit
  // level, the app icon). Licenses: fonts/OFL.txt, fonts/LICENSE-DejaVu.txt.
  for (const char *f : {"NotoMono-Regular", "NotoSans-Regular", "NotoSans-Bold",
                        "DejaVuSansMono", "DejaVuSansMono-Bold"})
    QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/%1.ttf").arg(QLatin1String(f)));
  QFont::insertSubstitution(QStringLiteral("monospace"), QStringLiteral("DejaVu Sans Mono"));
  QApplication::setFont(QFont(QStringLiteral("Noto Sans"), 9));
  app.setWindowIcon(makeAppIcon());
  qRegisterMetaType<GuiFrame>("GuiFrame");
  qRegisterMetaType<GuiBurst>("GuiBurst");
  qRegisterMetaType<QVector<float>>("QVector<float>");

  // Dev helper: render the icon to a PNG and exit.
  for (int i = 1; i < argc; ++i)
    if (!strcmp(argv[i], "--dump-icon") && i + 1 < argc)
    {
      drawIcon(256).save(argv[i + 1], "PNG");
      return 0;
    }

  bool    useStdin = false, quitOnEof = false, listDevices = false, trace = true;
  bool    debug = false, txRealtime = false, diagLog = false, txWait = true;
  QString devName, call, grid, txFile, pingCall, sendCall, sendText, controlPath;
  for (int i = 1; i < argc; ++i)
  {
    QString a = QString::fromLocal8Bit(argv[i]);
    if (a == "--stdin")
      useStdin = true;
    else if (a == "--profile" && i + 1 < argc)
      ++i; // read above, before the settings
    else if (a == "--trace")
      trace = true; // the default; kept so existing commands still work
    else if (a == "--no-trace")
      trace = false; // no Trace tab and no daily log
    else if (a == "--quit-on-eof")
      quitOnEof = true;
    else if (a == "--debug")
      debug = true; // decoder detail on the terminal: every frame, CRC failures too
    else if (a == "--diag")
      diagLog = true;
    else if (a == "--list-devices")
      listDevices = true;
    else if (a == "--device" && i + 1 < argc)
      devName = QString::fromLocal8Bit(argv[++i]);
    else if (a == "--call" && i + 1 < argc)
      call = QString::fromLocal8Bit(argv[++i]);
    else if (a == "--grid" && i + 1 < argc)
      grid = QString::fromLocal8Bit(argv[++i]);
    else if (a == "--tx-realtime")
      txRealtime = true;
    else if (a == "--no-tx-wait")
      txWait = false; // tests: no clear time and no random wait before a send
    else if (a == "--tx-file" && i + 1 < argc)
      txFile = QString::fromLocal8Bit(argv[++i]);
    else if (a == "--ping" && i + 1 < argc)
      pingCall = QString::fromLocal8Bit(argv[++i]);
    else if (a == "--control" && i + 1 < argc)
      controlPath = QString::fromLocal8Bit(argv[++i]);
    else if (a == "--send" && i + 2 < argc)
    {
      sendCall = QString::fromLocal8Bit(argv[++i]);
      sendText = QString::fromLocal8Bit(argv[++i]);
    }
  }

  if (listDevices)
  {
    for (const QAudioDevice &d : QMediaDevices::audioInputs())
      printf("%s\n", d.description().toUtf8().constData());
    return 0;
  }

  // Station identity: --call / --grid are startup config. A passed flag updates
  // the persisted value; when omitted we fall back to what was stored, so it
  // only needs setting once. Whatever we end up with is validated here (a typo'd
  // callsign or locator is a hard error, not a silently-disabled Send). Both may
  // still be empty -- receive works without them; transmit stays disabled.
  QSettings settings;
  if (call.isEmpty())
    call = settings.value("station/call").toString();
  if (grid.isEmpty())
    grid = settings.value("station/grid").toString();
  call = call.trimmed().toUpper();
  grid = grid.trimmed();

  uint32_t packed;
  if (!call.isEmpty() && !callsign::pack(call.toLatin1().constData(), &packed))
  {
    fprintf(stderr, "macuco: --call '%s' is not a standard callsign\n",
            call.toLatin1().constData());
    return 1;
  }
  if (!grid.isEmpty() && !locator::pack(grid.toLatin1().constData(), &packed))
  {
    fprintf(stderr, "macuco: --grid '%s' is not a valid 6-char Maidenhead locator\n",
            grid.toLatin1().constData());
    return 1;
  }
  if (!call.isEmpty())
    settings.setValue("station/call", call);
  if (!grid.isEmpty())
    settings.setValue("station/grid", grid);

  if (diagLog)
  {
    QString err;
    if (diag::open(&err))
      fprintf(stderr, "macuco: diagnostic log %s\n", diag::path().toLocal8Bit().constData());
    else
      fprintf(stderr, "macuco: no diagnostic log: %s\n", err.toLocal8Bit().constData());
  }

  // Input: --stdin, else --device, else the Config window's choice (a sound
  // card or UDP audio; audiosetup).
  AudioSource *src = nullptr;
  if (useStdin)
    src = new StdinSource;
  else if (!devName.isEmpty())
  {
    const QAudioDevice dev = audiosetup::findInput(devName);
    src                    = dev.isNull() ? nullptr : new DeviceSource(dev);
  }
  else
    src = audiosetup::makeSource();
  if (!src)
  {
    fprintf(stderr, "macuco: no audio input device available; try --stdin\n");
    return 1;
  }

  // Output for transmit (VOX keys the rig off the audio): --tx-file, else the
  // Config window's choice. No output device just disables Send.
  AudioSink *sink = nullptr;
  if (!txFile.isEmpty())
    sink = new FileSink(txFile, txRealtime);
  else
    sink = audiosetup::makeSink();

  MainWindow w(src, sink, call, grid, quitOnEof, trace, debug);
  w.setAudioFixed(useStdin, !txFile.isEmpty());
  w.setTxWait(txWait);
  w.show();
  if (!pingCall.isEmpty())
    w.whenRigReady([&w, pingCall] { w.ping(pingCall); });
  else if (!sendCall.isEmpty())
    w.whenRigReady([&w, sendCall, sendText] { w.sendTo(sendCall, sendText); });
#ifdef Q_OS_UNIX
  // --control: the FIFO opened read-write, so it never reports end of file when
  // a writer closes it; whole lines go to MainWindow::control.
  if (!controlPath.isEmpty())
  {
    const int fd = ::open(controlPath.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK);
    if (fd < 0)
    {
      fprintf(stderr, "macuco: --control %s: cannot open\n", controlPath.toLocal8Bit().constData());
      return 1;
    }
    auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, &w);
    auto *pending  = new QByteArray;
    QObject::connect(notifier, &QSocketNotifier::activated, &w, [&w, fd, pending] {
      char          buf[4096];
      const ssize_t n = ::read(fd, buf, sizeof buf);
      if (n <= 0)
        return;
      pending->append(buf, (int)n);
      int nl;
      while ((nl = pending->indexOf('\n')) >= 0)
      {
        const QString line = QString::fromUtf8(pending->left(nl)).trimmed();
        pending->remove(0, nl + 1);
        w.control(line);
      }
    });
  }
#else
  if (!controlPath.isEmpty())
    fprintf(stderr, "macuco: --control works on Linux only\n");
#endif
  w.startReceive();
  return app.exec();
}
