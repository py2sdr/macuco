// Author: Edson Pereira (PY2SDR).
#include "mainwindow.h"
#include "aboutdialog.h"
#include "audiosink.h"
#include "audiosource.h"
#include "audiosetup.h"
#include "colormaps.h"
#include "configdialog.h"
#include "diaglog.h"
#include "fitspinbox.h"
#include "frameview.h"
#include "freqdisplay.h"
#include "leveldisplay.h"
#include "profile.h"
#include "pskreporter.h"
#include "qsoview.h"
#include "qstview.h"
#include "tlmview.h"
#include "textedit.h"
#include "spectrumengine.h"
#include "icons.h"
#include "inhambutx.h"
#include "theme.h"
#include "traceview.h"
#include "txengine.h"
#include "waterfall.h"

#include "addr.h"
#include "frame.h"
#include "beacon.h"
#include "burst.h"
#include "burstfield.h"
#include "callsign.h"
#include "locator.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QFontInfo>
#include <QFrame>
#include <QMenu>
#include <QInputDialog>
#include <QShortcut>
#include <QSignalBlocker>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QMessageBox>
#include <QDialogButtonBox>
#include <QDebug>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPalette>
#include <QPainter>
#include <QPlainTextEdit>
#include <QQueue>
#include <QProgressBar>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QStyleHints>
#include <QTabWidget>
#include <QTextCursor>
#include <QThread>
#include <QElapsedTimer>
#include <QTimer>
#include <memory>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <utility>
#include <cstdio>
#include <functional>

namespace
{
// The message editor: Enter sends, Shift+Enter starts a new line ('\n', one
// byte of the frame). Its size hint is three lines, the editor's starting
// height under the QSO splitter.
class MsgEdit : public TextEdit
{
public:
  std::function<void()> onEnter;

  QSize sizeHint() const override
  {
    const int h = 3 * fontMetrics().lineSpacing() + 2 * (int)document()->documentMargin() +
                  2 * frameWidth();
    return {QPlainTextEdit::sizeHint().width(), h};
  }

protected:
  void keyPressEvent(QKeyEvent *e) override
  {
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
    {
      if (e->modifiers() & Qt::ShiftModifier)
        insertPlainText(QStringLiteral("\n"));
      else if (onEnter)
        onEnter();
      return;
    }
    QPlainTextEdit::keyPressEvent(e);
  }
};
} // namespace

// Macuco's version, shown under the tabs and sent in the default CQ.
static const QString kVersion = QStringLiteral("1.60");
static const QString kName = QStringLiteral("Macuco EP4 v%1 by PY2SDR").arg(kVersion); // right status frame

// Supervisory bursts (ep4v2 docs/ack-design.md). The ACK to a frame or SOUND
// burst starts kAckDelayMs after it ended. After our own transmission ends (the
// sink reports it about 0.5 s after the last symbol, see DeviceSink), the ACK
// starts within about 2.5 s, lasts 1.92 s and decodes in under 0.5 s: a reply
// window of kReplyWindowMs covers it. With full duplex the window ends
// kReplyWindowMs after our echo ends in our audio, since the ACK comes back
// through the same receiver (docs/full-duplex-design.md). A frame without an ACK is not repeated:
// it is marked not confirmed, and the operator may ask "did you copy?" (QRY)
// or resend it; a resend of several frames is given up after kGiveUpRun in a
// row without an ACK (ep4v2 docs/segments-design.md, "Why no automatic
// repeats"). A QRY is answered at kAckDelayMs, as an ACK is.
constexpr int kAckDelayMs    = 1500;
constexpr int kReplyWindowMs = 5000;
// Full duplex: the longest delay at which a frame or burst of ours is taken as
// our echo; the reply window waits this long for the echo (onReplyTimeout).
constexpr int kEchoMaxMs = 10000;
constexpr int kGiveUpRun     = 3;
// Requests: a sender keeps the last kKeepFrames frames to each station for
// resends; a QST sender merges the requests that come within kQstMergeMs of
// the first and resends once.
constexpr int kKeepFrames = 32;
constexpr int kQstMergeMs = 30000;
// With PTT (CAT, RTS or DTR), the audio starts with this much silence while the
// rig switches to transmit.
constexpr int kPttLeadMs = 100;
// TX hold: after a frame or PING between two other stations ends, its ACK
// starts kAckDelayMs later and lasts 1.92 s; the hold covers that with margin
// (ack-design rule 9: 4.9 s after the frame or PING ends).
constexpr int kHoldMs = 4900;
// A QST segment with More 1 holds every station that decodes it until the next
// segment has started, after the gap (at most 20 s; segments-design
// "Holding"). Directed messages are one frame and add no hold.
constexpr int kMoreHoldQstMs = 23000;
// A receiver takes a QST whose newest segment has More 1 as ended (its end
// missing) after this long without a frame from the sender, counted from that
// frame's end: one lost segment allowed for, two gaps (up to 20 s each) and two
// frames, up to 68 s.
constexpr int kEndWaitQstMs = 71000;
// QST: the gap between segments (Config, Messages), so the transmitter cools.
constexpr int kQstGapMinS = 10, kQstGapMaxS = 20, kQstGapDefaultS = 10;
// The channel gate (ep4v2 docs/segments-design.md, "Carrier detect"): before a
// send, the channel stays clear for kClearMs, then a random wait of up to
// kRandomWaitMs, so stations that waited for the same signal do not all key at
// once; then it is checked again. A channel already clear for both goes at once.
// Auto CQ: the listening time from the end of one CQ of a run to the next.
constexpr int kCqGapMs = 15000;
constexpr int kClearMs      = 2000;
constexpr int kRandomWaitMs = 5000;
constexpr int kGateTickMs   = 200;
// A received frame or burst that was on the air at least this long during our
// own transmission is marked as a collision. The margin absorbs the inexact
// times: our span includes the audio's tail and PTT lead, and the received
// signal's is taken back from its decode time.
constexpr qint64 kCollisionMinMs = 500;
// On-air lengths, for marking collisions with our own transmissions.
constexpr double kFrameS = (2.0 * (ep4::PREAMBLE_TONE_SYMS + ep4::PREAMBLE_SYNC_SYMS) + ep4::PAYLOAD_SYMS +
                            ep4::TRAIL_SYMS) / ep4::SYMBOL_RATE; // 14.16 s
constexpr double kBurstS = (double)burst::SYMS / ep4::SYMBOL_RATE; // 1.92 s

// The left status frame's tooltip while it shows no warning.
static const char kBeaconTip[] = "BEACON is on: the time to the next beacon. It is sent once the\n"
                                 "channel is clear.";

static QString utcNow()
{
  return QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd HH:mm:ss");
}

// The frames a message takes (at most frame::SEG_MAX are sent).
static int msgFrames(const std::string &m)
{
  int frames = 0;
  for (size_t off = 0; off < m.size(); off += frame::text_chunk_len(m, off))
    ++frames;
  return frames;
}

// The audio frame: a bar graph of the receive level with the number at the
// right, WSJT-X's MeterWidget (widgets/meterwidget.cpp, also by Edson Pereira
// PY2SDR) turned on its side: 0 to 90 dB above one 16-bit count (a full-scale
// sine is 87.3 dB), filled from the left over a gray scale; green, red when the peak of the last
// 10 readings is over 85 dB, orange when it is under 15 dB; a vertical line
// marks that peak. The bar (60% of the frame) and the number are centered
// together: QLabel draws the frame and the number, placed by its indent, and
// the bar is drawn to the number's left.
class AudioBar : public QLabel
{
public:
  AudioBar()
  {
    setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    setText(QStringLiteral("— dB"));
    for (int i = 0; i < 10; i++)
      queue_.enqueue(0);
  }
  void setLevel(double db)
  {
    signal_ = std::clamp((int)std::lround(db), 0, kMaxDb);
    queue_.enqueue(signal_);
    queue_.dequeue();
    peak_ = *std::max_element(queue_.cbegin(), queue_.cend());
    setText(QStringLiteral("%1 dB").arg((int)std::lround(db)));
  }

protected:
  void resizeEvent(QResizeEvent *e) override
  {
    QLabel::resizeEvent(e);
    const QRect c    = contentsRect();
    const int   numW = fontMetrics().horizontalAdvance(QStringLiteral("88 dB"));
    const int   barW = c.width() * 6 / 10;
    const int   left = c.left() + (c.width() - barW - kGap - numW) / 2;
    bar_             = QRect(left, c.top() + 3, barW, c.height() - 6);
    setIndent(left - c.left() + barW + kGap);
  }
  void paintEvent(QPaintEvent *e) override
  {
    QLabel::paintEvent(e);
    const QRect target = bar_;
    if (target.width() <= 0 || target.height() <= 0)
      return;
    QPainter p(this);
    p.setPen(Qt::NoPen);
    // The scale: dark gray on a dark background, a lighter gray on a light
    // one (both under the white peak line).
    const bool light = palette().color(QPalette::Window).lightness() > 128;
    p.fillRect(target, light ? QColor(0xa0, 0xa0, 0xa0) : QColor(0x40, 0x40, 0x40));
    p.setBrush(peak_ > 85 ? QColor(Qt::red) : peak_ < 15 ? QColor(232, 81, 0) : QColor(85, 170, 85));
    p.drawRect(QRect(target.left(), target.top(), (int)std::lround(signal_ / (double)kMaxDb * target.width()),
                     target.height()));
    if (peak_)
    {
      // The peak hold: a vertical line 2 px wide, the bar's height.
      const int x = target.left() + (int)std::lround(peak_ / (double)kMaxDb * target.width());
      p.setBrush(Qt::white); // seen on the gray and on the bar
      p.drawRect(QRect(x - 1, target.top(), 2, target.height()));
    }
  }

private:
  static constexpr int kMaxDb = 90;
  static constexpr int kGap   = 8; // between the bar and the number
  QRect                bar_;
  QQueue<int>          queue_; // the last 10 readings, for the peak
  int                  signal_ = 0, peak_ = 0;
};

// The name and version frame: the other frames' style with 8 px of padding at
// the sides, so the text never touches the border in a narrow window.
static QString nameStyle(const QString &sbStyle)
{
  return QString(sbStyle).replace(QLatin1String(" }"), QLatin1String(" padding:0px 8px; }"));
}

// The size of a message: "120 bytes · 2 frames".
static QString msgSize(const std::string &m)
{
  const int frames = msgFrames(m);
  return m.empty() ? QString("0 bytes")
                   : QString("%1 bytes · %2 frame%3").arg(m.size()).arg(frames).arg(frames == 1 ? "" : "s");
}

MainWindow::MainWindow(AudioSource *src, AudioSink *sink, const QString &call,
                       const QString &grid, bool quitOnEof, bool trace, bool debug,
                       QWidget *parent)
    : QMainWindow(parent), sink_(sink), src_(src), myCall_(call.trimmed().toUpper()),
      myGrid_(grid.trimmed()), quitOnEof_(quitOnEof), traceEnabled_(trace),
      debug_(debug)
{
  setTitle();
  txEngine_ = new TxEngine;

  // Fixed-width left panel + stretching traffic side. A plain HBox (not a
  // QSplitter) so the fixed width is honored from the first paint -- a splitter
  // only settles the sizes after a resize.
  auto *central = new QWidget;
  auto *h       = new QHBoxLayout(central);
  h->setContentsMargins(0, 0, 0, 0);
  h->setSpacing(0); // deterministic column boundary at the left-panel width
  h->addWidget(buildLeftPanel()); // fixed width
  h->addWidget(buildTraffic(), 1);
  setCentralWidget(central);
  const int barH = std::max(freqBar_->sizeHint().height(), ctlBar_->sizeHint().height());
  freqBar_->setFixedHeight(barH);
  ctlBar_->setFixedHeight(barH);

  applyTheme(QSettings().value("ui/dark", false).toBool());
  if (diag::on())
    startDiag();
  updateRoom();

  // Font zoom for the QSO transcript and compose fields: Ctrl+ / Ctrl- / Ctrl0,
  // persisted. Window-wide shortcuts so they work regardless of focus.
  new QShortcut(QKeySequence::ZoomIn, this, [this] { zoomFont(1); });
  new QShortcut(QKeySequence("Ctrl+="), this, [this] { zoomFont(1); }); // '+' without Shift
  new QShortcut(QKeySequence::ZoomOut, this, [this] { zoomFont(-1); });
  new QShortcut(QKeySequence("Ctrl+0"), this, [this] { resetFontZoom(); });
  // F1 opens the help (the About window), as in most programs. Function-key
  // canned messages (the ham convention): F2 = CQ, F3 = BEACON (on/off, like
  // its button), F4 = QST. Each reads its text file and transmits to the
  // matching to-all alias. Esc is Stop TX. Global shortcuts -- they fire from
  // any tab/focus (a dialog takes Esc for itself while it is open).
  new QShortcut(QKeySequence(Qt::Key_F1), this, [this] { showAbout(); });
  new QShortcut(QKeySequence(Qt::Key_F2), this, [this] { cqBtn_->toggle(); });
  new QShortcut(QKeySequence(Qt::Key_F3), this, [this] { beaconBtn_->toggle(); });
  new QShortcut(QKeySequence(Qt::Key_F4), this, [this] { sendQst(); });
  new QShortcut(QKeySequence(Qt::Key_Escape), this, [this] { stopTx(); });
  fontZoom_ = QSettings().value("qso/fontZoom", 0).toInt();
  if (fontZoom_)
    applyZoomDelta(fontZoom_); // apply the restored zoom to the compose fields

  if (sink_)
  {
    sink_->setParent(this);
    connect(sink_, &AudioSink::finished, this, &MainWindow::onTxFinished);
  }
  applyLevel(QSettings().value("tx/levelDb", 0).toInt());
  txGuard_ = new QTimer(this);
  txGuard_->setSingleShot(true);
  connect(txGuard_, &QTimer::timeout, this, &MainWindow::onTxTimeout);
  replyTimer_ = new QTimer(this);
  replyTimer_->setSingleShot(true);
  connect(replyTimer_, &QTimer::timeout, this, &MainWindow::onReplyTimeout);
  contTimer_ = new QTimer(this);
  contTimer_->setSingleShot(true);
  connect(contTimer_, &QTimer::timeout, this, &MainWindow::continueMessage);
  endTimer_ = new QTimer(this);
  connect(endTimer_, &QTimer::timeout, this, &MainWindow::checkEnds);
  endTimer_->start(1000);
  qstMergeTimer_ = new QTimer(this);
  qstMergeTimer_->setSingleShot(true);
  connect(qstMergeTimer_, &QTimer::timeout, this, &MainWindow::resendQst);
  connect(qstView_, &QstView::requestClicked, this,
          [this](const QString &from, qint64 first) { request(from, true, first); });
  ackTimer_ = new QTimer(this);
  ackTimer_->setSingleShot(true);
  connect(ackTimer_, &QTimer::timeout, this, &MainWindow::sendAck);
  beaconTimer_ = new QTimer(this);
  connect(beaconTimer_, &QTimer::timeout, this, &MainWindow::sendBeacon);
  beaconRetry_ = new QTimer(this);
  beaconRetry_->setSingleShot(true);
  connect(beaconRetry_, &QTimer::timeout, this, &MainWindow::sendBeacon);
  cqTimer_ = new QTimer(this);
  cqTimer_->setSingleShot(true);
  connect(cqTimer_, &QTimer::timeout, this, &MainWindow::nextCq);
  gateTimer_ = new QTimer(this);
  gateTimer_->setInterval(kGateTickMs);
  connect(gateTimer_, &QTimer::timeout, this, &MainWindow::gateTick);
  startMs_ = QDateTime::currentMSecsSinceEpoch();
  refreshSendEnabled();

  engineThread_ = new QThread(this);
  engine_       = new DecoderEngine;
  engine_->moveToThread(engineThread_);
  connect(engineThread_, &QThread::finished, engine_, &QObject::deleteLater);
  connect(engine_, &DecoderEngine::frameDecoded, this, &MainWindow::onFrame);
  connect(engine_, &DecoderEngine::burstDecoded, this, &MainWindow::onBurst);
  connect(engine_, &DecoderEngine::dcdChanged, this, &MainWindow::onDcd);
  connect(engine_, &DecoderEngine::flushed, this, &MainWindow::onEnded);

  // The waterfall's FFT runs on its own thread: a frame decode or a sync search
  // keeps the decoder busy for ~120 ms, and the display must not wait for it.
  spectrumThread_ = new QThread(this);
  spectrum_       = new SpectrumEngine;
  spectrum_->moveToThread(spectrumThread_);
  connect(spectrumThread_, &QThread::finished, spectrum_, &QObject::deleteLater);
  connect(spectrum_, &SpectrumEngine::spectrumLine, waterfall_, &WaterfallWidget::addLine);
  connect(spectrum_, &SpectrumEngine::audioLevel, this, [this](double audio) {
    static_cast<AudioBar *>(audioLbl_)->setLevel(audio);
  });

  connectSource();

  engineThread_->start();
  spectrumThread_->start();
  QMetaObject::invokeMethod(engine_, "init", Qt::BlockingQueuedConnection);
  QMetaObject::invokeMethod(spectrum_, "init", Qt::BlockingQueuedConnection);

  // Rig control on its own thread: Hamlib's serial calls block.
  qRegisterMetaType<RigSettings>();
  Rig::models(); // load Hamlib's backends here, before the rig thread uses them
  rigThread_ = new QThread(this);
  rig_       = new Rig;
  rig_->moveToThread(rigThread_);
  connect(rigThread_, &QThread::finished, rig_, &QObject::deleteLater);
  connect(rig_, &Rig::opened, this, &MainWindow::onRigOpened);
  connect(rig_, &Rig::frequency, this, [this](double hz) {
    if (!lastTune_.isValid() || lastTune_.elapsed() > 1500) // not a reading from before a wheel step
      freqLbl_->setFrequency(hz);
    if (rigReady_)
    {
      std::exchange(rigReady_, nullptr)();
      maybeQuit(); // --quit-on-eof: the stream may have ended meanwhile
    }
  });
  connect(rig_, &Rig::failed, this, [this](const QString &m) { warn("rig: " + m); });
  tuneTimer_ = new QTimer(this);
  tuneTimer_->setSingleShot(true);
  connect(tuneTimer_, &QTimer::timeout, this, [this] {
    const double hz = freqLbl_->frequency();
    QMetaObject::invokeMethod(rig_, [this, hz] { rig_->setFrequency(hz); });
    if (Rig::isDummy(rigSet_.model)) // the Dummy's frequency is kept between runs
      QSettings().setValue("rig/dummyHz", hz);
  });
  rigThread_->start();
  openRig();
  applyReporting();
  applyBeaconInterval();

  // Restore the last window geometry; fall back to a sensible default size.
  const QByteArray geo = QSettings().value("window/geometry").toByteArray();
  if (!geo.isEmpty())
    restoreGeometry(geo);
  else
    resize(1180, 640);
}

// Diagnostic log (--diag): every 100 ms a timer on the GUI thread notes how late
// it fires (the event loop busy: painting, a slow slot); every 10 s a line with
// the worst delay and the process's CPU use, all threads together.
void MainWindow::startDiag()
{
  diag::line(QString("macuco %1: %2").arg(kVersion, QCoreApplication::arguments().join(' ')));
  struct State
  {
    QElapsedTimer clock;
    qint64        last = 0, periodStart = 0, worst = 0;
    double        cpu0 = 0;
  };
  auto st = std::make_shared<State>();
  st->clock.start();
  st->cpu0  = diag::cpuSeconds();
  auto *tick = new QTimer(this);
  tick->setTimerType(Qt::PreciseTimer);
  connect(tick, &QTimer::timeout, this, [st] {
    const qint64 now = st->clock.elapsed();
    st->worst        = std::max(st->worst, now - st->last - 100);
    st->last         = now;
    if (now - st->periodStart < 10000)
      return;
    const double cpu = diag::cpuSeconds();
    const double s   = (now - st->periodStart) / 1000.0;
    diag::line(QString("gui: event loop late by up to %1 ms; process CPU %2")
                   .arg(st->worst)
                   .arg(cpu < 0 || st->cpu0 < 0 ? QStringLiteral("not available")
                                                : QString("%1% of one core").arg(100.0 * (cpu - st->cpu0) / s, 0, 'f', 0)));
    st->periodStart = now;
    st->worst       = 0;
    st->cpu0        = cpu;
  });
  tick->start(100);
}

void MainWindow::startReceive()
{
  if (src_)
    src_->start();
}

void MainWindow::connectSource()
{
  if (!src_)
    return;
  src_->setParent(this);
  connect(src_, &AudioSource::samples, engine_, &DecoderEngine::feed);
  connect(src_, &AudioSource::samples, spectrum_, &SpectrumEngine::feed);
  connect(src_, &AudioSource::ended, engine_, &DecoderEngine::finishStream);
}

void MainWindow::replaceSource(AudioSource *s)
{
  if (src_)
  {
    src_->stop();
    src_->disconnect();
    src_->deleteLater();
  }
  src_ = s;
  if (!src_)
  {
    warn("no audio input device");
    return;
  }
  connectSource();
  if (txBusy_ && rxPaused_ && src_->pausable()) // paused for the transmission: onTxFinished starts it
    return;
  rxPaused_ = false;
  src_->start();
}

void MainWindow::replaceSink(AudioSink *s)
{
  if (txBusy_)
    stopTx();
  if (sink_)
  {
    sink_->stop();
    sink_->disconnect(this);
    sink_->deleteLater();
  }
  sink_ = s;
  if (sink_)
  {
    sink_->setParent(this);
    connect(sink_, &AudioSink::finished, this, &MainWindow::onTxFinished);
    applyLevel(levelLbl_->level());
  }
  else
    warn("no audio output device; transmit is off");
  refreshSendEnabled();
}

// The Config window. OK has written the settings; apply the station and the
// audio here. The messages are read on each F2/F3 anyway.
void MainWindow::openConfig(int tab)
{
  const double dial = freqLbl_->frequency(); // for the Frequencies tab's Add
  // The rig is closed while the window is open, so its Test can use the port;
  // it is opened again afterwards, with the new settings after OK. A run of CQs
  // ends: its next CQ would find the rig closed.
  stopCq(QStringLiteral("Config opened"));
  if (txBusy_)
    stopTx();
  QMetaObject::invokeMethod(rig_, [this] { rig_->close(); }, Qt::BlockingQueuedConnection);
  rigOpen_ = false;
  freqLbl_->setMessage("…");
  delete inhambu_; // the same for Inhambu's port
  inhambu_ = nullptr;
  ConfigDialog dlg(this, ConfigDialog::Tab(tab), dial);
  const bool   ok = dlg.exec() == QDialog::Accepted;
  openRig();
  applyTxOutput();
  if (!ok)
    return;
  QSettings s;
  setStation(s.value("station/call").toString(), s.value("station/grid").toString());
  applyReporting();
  applyBeaconInterval();
  if (dlg.inputChanged())
  {
    if (inputFixed_)
      warn("the audio input is set by the command line; the new choice applies at the next start");
    else
      replaceSource(audiosetup::makeSource());
  }
  if (dlg.outputChanged())
  {
    if (outputFixed_)
      warn("the audio output is set by the command line; the new choice applies at the next start");
    else
      replaceSink(audiosetup::makeSink());
  }
}

// Open the rig in the settings on the rig thread (closing any open one);
// onRigOpened reports. The Dummy (no rig control) opens like any other.
void MainWindow::openRig()
{
  rigSet_  = RigSettings::load();
  rigOpen_ = false;
  freqLbl_->setMessage("…", "Opening the rig");
  const RigSettings s = rigSet_;
  QMetaObject::invokeMethod(rig_, [this, s] { rig_->open(s); });
}

void MainWindow::onRigOpened(bool ok, const QString &message)
{
  rigOpen_ = ok;
  if (!ok)
  {
    freqLbl_->setMessage("Rig error", message);
    warn("rig: " + message);
    if (rigReady_) // it goes ahead, and says why it cannot transmit
    {
      std::exchange(rigReady_, nullptr)();
      maybeQuit(); // --quit-on-eof: the stream may have ended meanwhile
    }
  }
}

void MainWindow::whenRigReady(std::function<void()> f)
{
  if (!inhambu_ || freqLbl_->frequency() >= 0) // audio does not need the frequency
    f();
  else
    rigReady_ = std::move(f);
}

// One wheel step: show the new frequency at once; tuneTimer_ sends the newest
// one to the rig at most every 100 ms, so a fast spin does not queue up slow
// serial commands.
void MainWindow::onTuneStep(double deltaHz)
{
  if (!rigOpen_)
    return;
  freqLbl_->setFrequency(std::max(0.0, freqLbl_->frequency() + deltaHz));
  lastTune_.restart();
  if (!tuneTimer_->isActive())
    tuneTimer_->start(100);
}

// Set the dial to `hz` now, as a wheel step does (tuneTimer_ sends it to the
// rig, or keeps it for the Dummy).
void MainWindow::tuneTo(double hz)
{
  if (!rigOpen_ || hz <= 0)
    return;
  freqLbl_->setFrequency(hz);
  lastTune_.restart();
  tuneTimer_->start(0);
}

// A click on the frequency display: the saved frequencies (Config,
// Frequencies; the current one ticked), a frequency typed in, and the list.
void MainWindow::freqMenu(const QPoint &pos)
{
  QMenu        m(this);
  const double now  = freqLbl_->frequency();
  const auto   list = ConfigDialog::frequencies();
  for (const ConfigDialog::Freq &q : list)
  {
    const QString mhz = QString::number(q.hz / 1e6, 'f', 6) + " MHz";
    QAction      *a   = m.addAction(q.name.isEmpty() ? mhz : mhz + "   " + q.name);
    a->setCheckable(true);
    a->setChecked(now >= 0 && std::abs(now - q.hz) < 0.5);
    a->setEnabled(rigOpen_);
    const double hz = q.hz;
    connect(a, &QAction::triggered, this, [this, hz] { tuneTo(hz); });
  }
  if (list.isEmpty())
    m.addAction("No saved frequencies")->setEnabled(false);
  m.addSeparator();
  QAction *other = m.addAction("Other…");
  other->setEnabled(rigOpen_);
  connect(other, &QAction::triggered, this, [this] {
    bool         ok;
    const double now = freqLbl_->frequency();
    const double mhz = QInputDialog::getDouble(this, "Frequency", "Dial frequency (MHz):",
                                               now >= 0 ? now / 1e6 : 7.0, 0.000001, 10000, 6, &ok);
    if (ok)
      tuneTo(std::round(mhz * 1e6));
  });
  connect(m.addAction("Edit list…"), &QAction::triggered, this,
          [this] { QTimer::singleShot(0, this, [this] { openConfig(ConfigDialog::Frequencies); }); });
  m.exec(freqLbl_->mapToGlobal(pos));
}

// A frame or PING between two other stations, or a segment with More 1, was
// decoded `latency` s after it ended: hold my transmissions until `ms` after
// that end, waiting for `why`.
void MainWindow::startHold(const QString &why, double latency, int ms)
{
  const qint64 until = QDateTime::currentMSecsSinceEpoch() + ms - (qint64)std::lround(latency * 1000.0);
  if (until <= holdUntilMs_)
    return;
  holdUntilMs_ = until;
  holdWhy_     = why;
  if (debug_)
    qInfo().noquote() << QString("[%1] TX hold %2 ms for %3").arg(utcNow()).arg(holdLeftMs()).arg(why);
}

int MainWindow::holdLeftMs() const
{
  return (int)std::max<qint64>(0, holdUntilMs_ - QDateTime::currentMSecsSinceEpoch());
}

// A message, CQ, QST, beacon or PING waits at the channel gate (one at a time):
// gateTick sends it once the channel allows. Returns false when the gate has
// just opened for it, so the caller sends now.
bool MainWindow::deferUntilClear(const Held &h)
{
  if (gatePassed_)
  {
    gatePassed_ = false;
    return false;
  }
  // Any send of ours other than the run's own CQs ends a run of CQs.
  if (h.ping || h.qry || h.req || h.resend || h.to.trimmed().toUpper() != QLatin1String("CQ"))
    stopCq(h.ping ? QString("a ping to %1").arg(h.to)
           : h.qry ? QString("a QRY to %1").arg(h.to)
           : h.req ? QString("a request to %1").arg(h.to)
           : h.resend ? QString("a resend to %1").arg(h.to)
                      : QString("a send to %1").arg(h.to.trimmed().toUpper()));
  held_         = h;
  held_.valid   = true;
  held_.sinceMs = QDateTime::currentMSecsSinceEpoch();
  keyAtMs_      = 0;
  gateTimer_->start();
  refreshSendEnabled();
  gateTick(); // with --no-tx-wait on a clear channel it goes out now
  return true;
}

// Why nothing may be sent now (empty: nothing stops it). ACKs are not gated, but
// a send waits for the ACK we owe.
QString MainWindow::txBlocker() const
{
  if (txBusy_)
    return QStringLiteral("transmitting");
  if (ackTimer_->isActive())
    return QString("our ACK to %1 first").arg(ackOut_.to);
  if (dcdBusy_)
    return QStringLiteral("EP4 signal on the air");
  if (holdLeftMs() > 0)
    return QString("holding for %1").arg(holdWhy_);
  return QString();
}

qint64 MainWindow::clearSinceMs() const
{
  return std::max({startMs_, dcdClearMs_, txEndMs_, holdUntilMs_});
}

// One step of the gate: clear for kClearMs, then the random wait, then send if
// it is all still clear; anything in between starts it over.
void MainWindow::gateTick()
{
  if (!held_.valid)
  {
    gateTimer_->stop();
    showWait(QString());
    return;
  }
  const qint64  now     = QDateTime::currentMSecsSinceEpoch();
  const QString blocker = txBlocker();
  const qint64  clear   = blocker.isEmpty() ? now - clearSinceMs() : 0;
  QString       state;
  if (!blocker.isEmpty())
    state = blocker;
  else if (txWait_ && clear < kClearMs)
    state = QString("channel clear %1 of %2 s").arg(clear / 1000.0, 0, 'f', 1).arg(kClearMs / 1000);
  if (!state.isEmpty())
  {
    keyAtMs_ = 0;
    showWait(state);
    return;
  }
  // The random wait spreads stations that waited for the same signal. After
  // kClearMs + kRandomWaitMs of clear channel nobody is still waiting for it,
  // so a send then goes at once.
  if (keyAtMs_ == 0)
    keyAtMs_ = now + (txWait_ && clear < kClearMs + kRandomWaitMs
                          ? QRandomGenerator::global()->bounded(kRandomWaitMs + 1)
                          : 0);
  if (now < keyAtMs_)
  {
    showWait(QString("sending in %1 s").arg((keyAtMs_ - now + 999) / 1000));
    return;
  }
  const Held h = held_;
  held_        = Held();
  gateTimer_->stop();
  showWait(QString());
  gateWaitS_  = (now - h.sinceMs) / 1000.0;
  gatePassed_ = true;
  if (h.req)
    sendReq(h);
  else if (h.resend)
  {
    out_ = pendingResend_;
    sendSegment();
  }
  else if (h.ping)
    ping(h.to);
  else if (h.qry)
    qry(h.to, (int)h.first);
  else
    transmit(h.to, h.text);
  gatePassed_ = false; // in case it was refused before reaching the gate
  refreshSendEnabled();
  maybeQuit();
}

// Why the send held at the gate waits, for the Send button's tooltip.
void MainWindow::showWait(const QString &state)
{
  gateState_ = state;
  refreshSendEnabled();
}

void MainWindow::onDcd(bool busy, bool burst)
{
  if (dcdBusy_ && !busy)
    dcdClearMs_ = QDateTime::currentMSecsSinceEpoch();
  dcdBusy_ = busy;
  showTxState();
  if (debug_)
    qInfo().noquote() << QString("[%1] DCD %2 (%3)").arg(utcNow(), busy ? "busy" : "clear", burst ? "burst" : "frame");
}

// "Macuco ∴ PY2SDR", with the profile's name when there is one:
// "Macuco ∴ PY2SDR [qo100]".
void MainWindow::setTitle()
{
  QString t = myCall_.isEmpty() ? QStringLiteral("Macuco") : QStringLiteral("Macuco ∴ %1").arg(myCall_);
  if (!profile::name().isEmpty())
    t += QStringLiteral(" [%1]").arg(profile::name());
  setWindowTitle(t);
}

bool MainWindow::fullDuplex() const
{
  return QSettings().value("audio/fullDuplex", false).toBool();
}

void MainWindow::pauseRx()
{
  if (src_ && src_->pausable() && !fullDuplex())
  {
    src_->stop();
    rxPaused_ = true;
  }
}

void MainWindow::resumeRx()
{
  if (rxPaused_ && src_)
    src_->start();
  rxPaused_ = false;
}

// The newest of our transmissions that ended up to 1 s after the echo's end and
// not more than kEchoMaxMs before it (the 1 s allows for the sink reporting the
// end late, see kReplyWindowMs). The echo of the transmission we await a reply
// to moves the end of the reply window to kReplyWindowMs after the echo.
QString MainWindow::echoOf(double latencyS)
{
  const qint64 end = QDateTime::currentMSecsSinceEpoch() - (qint64)std::lround(latencyS * 1000.0);
  for (int i = txSpans_.size() - 1; i >= 0; --i)
  {
    const auto  &s     = txSpans_[i];
    const qint64 delay = end - s.second;
    if (delay < -1000 || delay > kEchoMaxMs)
      continue;
    rxDelayMs_   = std::max<qint64>(0, delay);
    echoTxEndMs_ = s.second;
    if (await_.seq >= 0 && await_.txDone && s.second == txEndMs_ && replyTimer_->isActive())
      replyTimer_->start((int)std::max<qint64>(0, end + kReplyWindowMs - QDateTime::currentMSecsSinceEpoch()));
    auto hms   = [](qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).toUTC().toString("HH:mm:ss"); };
    if (debug_)
      qInfo().noquote() << QString("[%1] echo of our transmission %2-%3, delay %4 ms")
                               .arg(utcNow(), hms(s.first), hms(s.second))
                               .arg(delay);
    return QString("our transmission %1–%2, heard %3 s later")
        .arg(hms(s.first), hms(s.second))
        .arg(rxDelayMs_ / 1000.0, 0, 'f', 1); // to about 0.5 s: our end is when the sink reports it
  }
  return QString();
}

void MainWindow::logTxStart(const QString &what, double waitedS)
{
  const QString line = QString("%1, waited %2 s, DCD %3")
                           .arg(what)
                           .arg(waitedS, 0, 'f', 1)
                           .arg(dcdBusy_ ? "busy" : "clear");
  if (diag::on())
    diag::line("tx: " + line);
  if (debug_)
    qInfo().noquote() << QString("[%1] TX start: %2").arg(utcNow(), line);
}

// Our transmission that a frame or burst `lengthS` long, decoded `latencyS`
// after its end, was on the air during, for at least kCollisionMinMs
// ("14:32:10–14:32:24"), or empty.
QString MainWindow::collisionWith(double latencyS, double lengthS) const
{
  const qint64 end   = QDateTime::currentMSecsSinceEpoch() - (qint64)std::lround(latencyS * 1000.0);
  const qint64 start = end - (qint64)std::lround(lengthS * 1000.0);
  QList<QPair<qint64, qint64>> spans = txSpans_;
  if (txBusy_)
    spans << qMakePair(txStartMs_, QDateTime::currentMSecsSinceEpoch());
  for (const auto &s : std::as_const(spans))
    if (std::min(end, s.second) - std::max(start, s.first) > kCollisionMinMs)
    {
      auto hms = [](qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).toUTC().toString("HH:mm:ss"); };
      return QString("%1–%2").arg(hms(s.first), hms(s.second));
    }
  return QString();
}

// PSK Reporter runs when it is on in Config and the callsign and locator are
// set. Not with --stdin (a test stream), unless MACUCO_PSK_SERVER points the
// reports at a test server.
void MainWindow::applyReporting()
{
  QSettings  s;
  const bool on = s.value("report/psk", false).toBool() && !myCall_.isEmpty() && !myGrid_.isEmpty() &&
                  (!inputFixed_ || !qEnvironmentVariable("MACUCO_PSK_SERVER").isEmpty());
  if (!on)
  {
    delete psk_; // sends what is pending
    psk_ = nullptr;
    return;
  }
  if (!psk_)
  {
    psk_ = new PskReporter(QString("Macuco EP4 %1").arg(kVersion), this); // the program id in every report
    connect(psk_, &PskReporter::errorOccurred, this, [this](const QString &e) { warn("PSK Reporter: " + e); });
    if (debug_)
      qInfo().noquote() << QString("[%1] PSK Reporter on, to %2").arg(utcNow(), PskReporter::server());
  }
  // The beacon's antenna (Config); the rig's Hamlib name (none for the Dummy).
  const QString antenna = s.value("beacon/antenna").toString();
  QString       rig;
  if (!Rig::isDummy(rigSet_.model))
    for (const RigModel &m : Rig::models())
      if (m.model == rigSet_.model)
        rig = m.name;
  psk_->setLocalStation(myCall_, myGrid_, antenna, rig);
}

// A decoded CQ or beacon: the sender's call and locator, the RF frequency (the dial plus
// the signal's audio frequency, USB) and the SNR in 2500 Hz (Es/N0 - 14.0 dB).
// No spot without a dial frequency or a valid locator.
void MainWindow::reportSpot(const GuiFrame &f)
{
  if (!psk_ || freqLbl_->frequency() < 0 || f.grid.startsWith('?'))
    return;
  const double hz  = freqLbl_->frequency() + ep4::TONE_CENTER + f.foff;
  const int    snr = (int)std::lround(f.esn0 - 14.0);
  if (psk_->addSpot(f.from, f.grid, hz, QStringLiteral("EP4"), snr) && debug_)
    qInfo().noquote() << QString("[%1] PSK Reporter spot %2 %3 %4 Hz SNR %5 dB")
                             .arg(utcNow(), f.from, f.grid)
                             .arg((qint64)std::llround(hz))
                             .arg(snr);
}

bool MainWindow::pttNeeded() const
{
  return !inhambu_ && rigSet_.ptt != "vox" && !outputFixed_;
}

// A new callsign or locator: the title, the Monitor's own view, the send gates.
void MainWindow::setStation(const QString &call, const QString &grid)
{
  myCall_ = call.trimmed().toUpper();
  myGrid_ = grid.trimmed();
  setTitle();
  mineBtn_->setText(myCall_.isEmpty() ? QStringLiteral("MYCALL") : myCall_);
  mineBtn_->setEnabled(!myCall_.isEmpty());
  if (mineBtn_->isChecked())
    raw_->setView("MINE", myCall_);
  refreshSendEnabled();
  updateRoom();
}

void MainWindow::closeEvent(QCloseEvent *e)
{
  QSettings().setValue("window/geometry", saveGeometry());
  QMainWindow::closeEvent(e);
}

MainWindow::~MainWindow()
{
  if (keyed_) // never leave the rig transmitting
    QMetaObject::invokeMethod(rig_, [this] { rig_->setPtt(false); }, Qt::BlockingQueuedConnection);
  QMetaObject::invokeMethod(rig_, [this] { rig_->close(); }, Qt::BlockingQueuedConnection);
  rigThread_->quit();
  rigThread_->wait();
  if (src_)
    src_->stop();
  engineThread_->quit();
  spectrumThread_->quit();
  engineThread_->wait();
  spectrumThread_->wait();
  delete txEngine_;
}

QWidget *MainWindow::buildLeftPanel()
{
  waterfall_    = new WaterfallWidget;
  auto *palette = new QComboBox;
  palette->addItems(cmap::names());
  palette->setToolTip("Waterfall palette");
  // Palette and dBFS pins persist across runs (QSettings; defaults gqrx, -100 / 0).
  QSettings settings;
  const int minVal = settings.value("waterfall/minDb", -100).toInt();
  const int maxVal = settings.value("waterfall/maxDb", 0).toInt();
  auto     *minSpin = new FitSpinBox; // a smaller font if a large one does not fit
  minSpin->setRange(-140, 0);
  minSpin->setSuffix(" dBFS");
  minSpin->setToolTip("Waterfall floor (dBFS)");
  minSpin->setValue(minVal);
  auto *maxSpin = new FitSpinBox;
  maxSpin->setRange(-140, 0);
  maxSpin->setSuffix(" dBFS");
  maxSpin->setToolTip("Waterfall ceiling (dBFS)");
  maxSpin->setValue(maxVal);
  waterfall_->setMinDb(minVal);
  waterfall_->setMaxDb(maxVal);
  // The palette persists by name, so reordering the list keeps the user's choice.
  const int palIdx = std::max(0, (int)palette->findText(settings.value("waterfall/palette").toString()));
  palette->setCurrentIndex(palIdx);
  waterfall_->setColormap(palIdx);
  connect(palette, &QComboBox::currentIndexChanged, this, [this, palette](int i) {
    waterfall_->setColormap(i);
    QSettings().setValue("waterfall/palette", palette->itemText(i));
  });
  connect(minSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int v) {
    waterfall_->setMinDb(v);
    QSettings().setValue("waterfall/minDb", v);
  });
  connect(maxSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int v) {
    waterfall_->setMaxDb(v);
    QSettings().setValue("waterfall/maxDb", v);
  });
  auto *wfCtl = new QHBoxLayout;
  // The spare width goes between the palette and the dBFS pins, so the max box
  // ends at the waterfall's right edge.
  wfCtl->addWidget(new QLabel("Pal:"));
  wfCtl->addWidget(palette);
  wfCtl->addStretch(1);
  wfCtl->addWidget(new QLabel("min:"));
  wfCtl->addWidget(minSpin);
  wfCtl->addWidget(new QLabel("max:"));
  wfCtl->addWidget(maxSpin);

  // The audio level, over the waterfall controls and as wide as the
  // spectrogram; framed on the theme's background (applyTheme).
  audioLbl_ = new AudioBar;
  audioLbl_->setToolTip("Level of the receive audio, all of it: the mean square in dB above\n"
                        "one count of a 16-bit converter. A full-scale sine reads 87 dB.\n"
                        "The bar goes from 0 to 90 dB; the line is the peak of the last\n"
                        "10 readings. Red: that peak is over 85 dB (near the converter's\n"
                        "limit); orange: under 15 dB.\n"
                        "Updated every 256 ms.");
  audioLbl_->setFont(QApplication::font());
  audioLbl_->setFixedWidth(WaterfallWidget::spectrogramWidth());
  audioLbl_->setMinimumHeight(audioLbl_->sizeHint().height() + 4); // as the frames under the tabs

  auto *w = new QWidget;
  auto *v = new QVBoxLayout(w);
  v->setContentsMargins(4, 4, 4, 3); // the bottom as the right panel's
  v->addWidget(buildFreqBar());
  v->addWidget(audioLbl_);
  v->addLayout(wfCtl);
  v->addWidget(waterfall_, 1);
  w->setFixedWidth(WaterfallWidget::spectrogramWidth() + 8); // waterfall + margins
  return w;
}

QWidget *MainWindow::buildTraffic()
{
  // Monitor tab: every frame, full telemetry, with a segmented filter.
  raw_ = new FrameView;
  connect(raw_, &FrameView::replyRequested, this, &MainWindow::onReplyRequested);
  connect(raw_, &FrameView::pingRequested, this, &MainWindow::ping);
  auto *monW = new QWidget;
  auto *mv   = new QVBoxLayout(monW);
  mv->setContentsMargins(0, 0, 0, 0);
  mv->setSpacing(2);
  mv->addWidget(buildMonitorFilter());
  mv->addWidget(raw_, 1);

  // QSO tab: the per-peer conversations over the compose area, with a splitter
  // between them. The transcripts take the extra height. Transmit lives here.
  qsoTabs_   = new QTabWidget;
  auto *qsoW = new QSplitter(Qt::Vertical);
  qsoW->setChildrenCollapsible(false);
  qsoW->addWidget(qsoTabs_);
  qsoW->addWidget(buildCompose());
  qsoW->setStretchFactor(0, 1);
  qsoW->setStretchFactor(1, 0);

  tabs_ = new QTabWidget;
  // Tabs centered over the pages. By object name, so the QSO tab's own peer
  // tabs (a QTabWidget inside) keep their place.
  tabs_->setObjectName("mainTabs");
  tabs_->setStyleSheet("QTabWidget#mainTabs::tab-bar { alignment: center; } "
                       "QTabWidget#mainTabs > QTabBar::tab { color:#888888; } "
                       "QTabWidget#mainTabs > QTabBar::tab:selected { color:palette(window-text); }");
  tabs_->addTab(monW, "Monitor");
  tabs_->addTab(qsoW, "QSO");
  // QST tab: every QST sent and received, from the QST files (QstView).
  qstView_ = new QstView;
  qstView_->load();
  tabs_->addTab(qstView_, "QST");
  // TLM tab: telemetry frames, decoded (TlmView, ep4v2 docs/tlm-format.md).
  tlmView_ = new TlmView;
  tabs_->addTab(tlmView_, "TLM");
  tabBase_ = {"Monitor", "QSO", "QST", "TLM"};
  // Trace tab (on by default, --no-trace turns it off): the decoder's per-frame
  // narrative (candidate -> sync -> demod -> FEC -> CRC), text only, also logged
  // to a daily file.
  if (traceEnabled_)
  {
    trace_ = new TraceView;
    tabs_->addTab(trace_, "Trace");
    tabBase_ << "Trace";
  }
  unread_ = QVector<int>(tabBase_.size(), 0);
  connect(tabs_, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

  // The frames under the tabs (there is no status bar, so the waterfall goes
  // down to the window's edge): the time to the next beacon while BEACON is
  // on, and warnings for 10 s (updateClock); the name and version (or an SOS
  // until clicked). They share the width equally and their text does not
  // widen them (a long warning is cut; the tooltip has all of it).
  beaconLbl_ = new QLabel;
  beaconLbl_->setAlignment(Qt::AlignCenter);
  beaconLbl_->setToolTip(kBeaconTip);
  auto *nameLbl = new QLabel(kName);
  nameLbl_      = nameLbl;
  nameLbl->setCursor(Qt::PointingHandCursor);
  nameLbl->setToolTip("About Macuco and EP4");
  nameLbl->installEventFilter(this); // a click opens the About window, or clears an SOS
  nameLbl->setAlignment(Qt::AlignCenter);
  auto *frames = new QHBoxLayout;
  frames->setSpacing(4);
  // The frames' fill, border and text colors are a style sheet (applyTheme).
  for (QLabel *l : {beaconLbl_, nameLbl})
  {
    l->setFont(QApplication::font());
    // Taller frame with the extra 2 px above and below *inside* the border: grow
    // the widget height and keep default margins, so the frame stays at the
    // widget edge and the centered text gains the breathing room. (Bumping
    // contentsMargins instead pushes the border inward, leaving the space outside.)
    l->setMinimumHeight(l->sizeHint().height() + 4);
    l->setSizePolicy(QSizePolicy::Ignored, l->sizePolicy().verticalPolicy());
    frames->addWidget(l, 1);
  }

  auto *w = new QWidget;
  auto *v = new QVBoxLayout(w);
  // Top margin as the left panel's, so the two bars start on one line; the
  // bottom one too, so the frames end where the waterfall does.
  v->setContentsMargins(4, 4, 4, 3);
  v->addWidget(buildControlBar());
  v->addWidget(tabs_, 1);
  v->addLayout(frames);
  return w;
}

// The frequency display: a raised frame with the rig's dial frequency in MHz;
// the mouse wheel over a digit tunes it (onTuneStep).
QWidget *MainWindow::buildFreqBar()
{
  freqLbl_ = new FreqDisplay;
  connect(freqLbl_, &FreqDisplay::stepped, this, &MainWindow::onTuneStep);
  connect(freqLbl_, &FreqDisplay::menuRequested, this, &MainWindow::freqMenu);
  freqLbl_->setAlignment(Qt::AlignCenter);
  // A fixed-width font with a plain zero: Noto Mono (DejaVu, Liberation and
  // Ubuntu Mono have a dot in it, Noto Sans Mono a line), bundled with Macuco
  // (fonts/, loaded in main) so it is the same on every system. It has a
  // Regular weight only; Qt draws the bold.
  QFont f("Noto Mono");
  f.setStyleHint(QFont::Monospace);
  f.setPointSizeF(freqLbl_->font().pointSizeF() * 2.8);
  f.setBold(true);
  freqLbl_->setFont(f);

  auto *bar = new QFrame;
  bar->setObjectName("topBar"); // the dark theme's border (applyTheme)
  bar->setFrameStyle(QFrame::StyledPanel | QFrame::Raised);
  auto *v = new QVBoxLayout(bar);
  v->setContentsMargins(6, 6, 6, 6);
  v->addWidget(freqLbl_);
  freqBar_ = bar;
  return bar;
}

// Control buttons in two centered rows over the tabs. Row 1, transmit: CQ,
// BEACON, QST (the same as F2, F3 and F4) and Stop TX (Esc). Row 2, the
// program: Config, the dark/light theme switch, Help and Exit. At the far left
// RX or TX; at the far right the transmit level, which the wheel sets.
QWidget *MainWindow::buildControlBar()
{
  auto *cq     = new QPushButton("CQ");
  auto *qst    = new QPushButton("QST");
  auto *beacon = new QPushButton("BEACON");
  cq->setToolTip("Call CQ: the number of CQs set in Config (Messages), 15 s apart, with the\n"
                 "text in Config or a built-in text. A station's answer stops them; press\n"
                 "again to stop (F2)");
  cq->setCheckable(true);
  cq->setStyleSheet("QPushButton:checked { background:palette(highlight); color:palette(highlighted-text); }");
  cqBtn_ = cq;
  qst->setToolTip("Write and transmit a QST bulletin (F4)");
  // Its tooltip and enabled state: applyBeaconInterval.
  beacon->setCheckable(true);
  beacon->setStyleSheet("QPushButton:checked { background:palette(highlight); color:palette(highlighted-text); }");
  beaconBtn_ = beacon;
  connect(cq, &QPushButton::toggled, this, &MainWindow::setCq);
  connect(qst, &QPushButton::clicked, this, &MainWindow::sendQst);
  connect(beacon, &QPushButton::toggled, this, &MainWindow::setBeacon);
  auto *stop = new QPushButton("Stop TX");
  stop->setToolTip("Stop the transmission now; no ACK, repeat or ACK wait follows it (Esc)");
  connect(stop, &QPushButton::clicked, this, &MainWindow::stopTx);

  // Row 2: Macuco's own icons (icons.cpp), the same on every system.
  auto *config = new QPushButton(icons::gear(), QString());
  auto *help   = new QPushButton(icons::help(), QString());
  auto *exit   = new QPushButton(icons::power(), QString());
  config->setToolTip("Config: station, audio, rig, messages");
  help->setToolTip("Help: the About window");
  exit->setToolTip("Exit Macuco");
  connect(help, &QPushButton::clicked, this, &MainWindow::showAbout);
  connect(exit, &QPushButton::clicked, this, &MainWindow::close);
  connect(config, &QPushButton::clicked, this, [this] { openConfig(); });
  // Icon and tooltip set by applyTheme: the button shows the theme it switches to.
  themeBtn_ = new QPushButton;
  connect(themeBtn_, &QPushButton::clicked, this, [this] { applyTheme(!dark_); });

  const QList<QPushButton *> btns = {cq, qst, beacon, stop, config, themeBtn_, help, exit};
  int                        wmax = 0;
  for (auto *b : btns)
  {
    b->setFocusPolicy(Qt::NoFocus); // keep the keyboard in the message editor
    wmax = std::max(wmax, b->sizeHint().width());
  }
  for (auto *b : btns)
    b->setFixedWidth(wmax);

  auto *bar = new QFrame;
  bar->setObjectName("topBar"); // the dark theme's border (applyTheme)
  bar->setFrameStyle(QFrame::StyledPanel | QFrame::Raised);
  auto *g = new QGridLayout(bar);
  g->setContentsMargins(6, 4, 6, 4);
  g->setSpacing(4);
  // Column 1 holds the two rows of buttons, each centered; columns 0 and 2 hold
  // the labels and share the spare width.
  auto *row0 = new QHBoxLayout;
  auto *row1 = new QHBoxLayout;
  row0->setSpacing(4);
  row1->setSpacing(4);
  row0->addStretch(1);
  row1->addStretch(1);
  for (QPushButton *b : {cq, beacon, qst, stop})
    row0->addWidget(b);
  for (QPushButton *b : {config, themeBtn_, help, exit})
    row1->addWidget(b);
  row0->addStretch(1);
  row1->addStretch(1);
  g->addLayout(row0, 0, 1);
  g->addLayout(row1, 1, 1);
  // The labels: RX/TX over the transmit level at the left, the UTC date over
  // the UTC time at the right. The frequency display's font, smaller, all the
  // same width, so the buttons stay centered.
  rxtxLbl_  = new QLabel;
  levelLbl_ = new LevelDisplay;
  dateLbl_  = new QLabel;
  clockLbl_ = new QLabel;
  QFont lf("Noto Mono");
  lf.setStyleHint(QFont::Monospace);
  lf.setPointSizeF(levelLbl_->font().pointSizeF() * 1.6);
  lf.setBold(true);
  for (QLabel *l : {rxtxLbl_, static_cast<QLabel *>(levelLbl_), dateLbl_, clockLbl_})
    l->setFont(lf);
  dateLbl_->setToolTip("UTC date");
  clockLbl_->setToolTip("UTC time");
  // Their background (sideLabelStyle) is set with the theme; RX/TX's by showTxState.
  rxtxLbl_->setToolTip("RX (green): receiving; amber while an EP4 frame or burst is on the air\n"
                       "(the carrier detect: Macuco does not start a transmission then).\n"
                       "TX (dark red): transmitting.");
  int lw = 0;
  for (const QString &t : {LevelDisplay::text(LevelDisplay::kMinDb), QStringLiteral("00:00:00"),
                           QStringLiteral("0000-00-00")})
    lw = std::max(lw, QFontMetrics(lf).horizontalAdvance(t) + 8);
  for (QLabel *l : {rxtxLbl_, static_cast<QLabel *>(levelLbl_), dateLbl_, clockLbl_})
  {
    l->setFixedWidth(lw);
    l->setAlignment(Qt::AlignCenter);
  }
  connect(levelLbl_, &LevelDisplay::changed, this, &MainWindow::applyLevel);
  g->addWidget(rxtxLbl_, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
  g->addWidget(levelLbl_, 1, 0, Qt::AlignLeft | Qt::AlignVCenter);
  g->addWidget(dateLbl_, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
  g->addWidget(clockLbl_, 1, 2, Qt::AlignRight | Qt::AlignVCenter);
  auto *clock = new QTimer(this);
  connect(clock, &QTimer::timeout, this, &MainWindow::updateClock);
  clock->start(250);
  updateClock();
  g->setColumnStretch(0, 1);
  g->setColumnStretch(2, 1);
  ctlBar_ = bar;
  return bar;
}

// Segmented, centered view bar for the Monitor: same-width toggle buttons, one
// per view; the checked one is shown.
QWidget *MainWindow::buildMonitorFilter()
{
  // One view at a time (exclusive buttons), ALL at start. The last button is
  // your callsign: frames from or to you. Without a callsign it is disabled.
  const QList<QPair<QString, QString>> views = {
      {"ALL", "ALL"}, {"CQ", "CQ"},    {"QST", "QST"},
      {"BEACON", "BEACON"}, {"TLM", "TLM"}, {myCall_.isEmpty() ? QStringLiteral("MYCALL") : myCall_, "MINE"}};
  auto *group = new QButtonGroup(this);
  group->setExclusive(true);

  auto *row = new QHBoxLayout;
  row->setContentsMargins(4, 2, 4, 2);
  row->setSpacing(4);
  row->addStretch(1);
  QList<QPushButton *> btns;
  int                  wmax = 0;
  for (const auto &v : views)
  {
    auto *b = new QPushButton(v.first);
    b->setCheckable(true);
    b->setChecked(v.second == "ALL");
    b->setEnabled(v.second != "MINE" || !myCall_.isEmpty());
    b->setStyleSheet("QPushButton { padding: 2px 12px; } "
                     "QPushButton:checked { background:palette(highlight); color:palette(highlighted-text); }");
    const QString view = v.second;
    connect(b, &QPushButton::toggled, this, [this, view](bool on) {
      if (on)
        raw_->setView(view, myCall_);
    });
    group->addButton(b);
    btns << b;
    if (v.second == "MINE")
      mineBtn_ = b;
    wmax = std::max(wmax, b->sizeHint().width());
    row->addWidget(b);
  }
  for (auto *b : btns)
    b->setFixedWidth(wmax); // uniform width -> segmented look
  row->addStretch(1);

  auto *wrap = new QWidget;
  wrap->setLayout(row);
  return wrap;
}

// The bottom of the QSO tab: a control row (To, bytes left, Send) over a
// multi-line message editor.
QWidget *MainWindow::buildCompose()
{
  toEdit_ = new QLineEdit;
  toEdit_->setPlaceholderText("To");
  toEdit_->setText("CQ");
  toEdit_->setAlignment(Qt::AlignCenter);
  auto *edit = new MsgEdit;
  edit->onEnter = [this] { onSend(); };
  msgEdit_      = edit;
  msgEdit_->setPlaceholderText("Message…  (Enter to send, Shift+Enter for a new line)");
  msgEdit_->setTabChangesFocus(true);
  roomLbl_ = new QLabel;
  sendBtn_ = new QPushButton("Send");
  toEdit_->setFixedWidth(sendBtn_->sizeHint().width());    // match the Send button
  sendBtn_->setFixedHeight(toEdit_->sizeHint().height());  // match the line-edit height

  connect(sendBtn_, &QPushButton::clicked, this, &MainWindow::onSend);
  connect(toEdit_, &QLineEdit::textChanged, this, &MainWindow::refreshSendEnabled);
  connect(msgEdit_, &QPlainTextEdit::textChanged, this, &MainWindow::refreshSendEnabled);
  connect(toEdit_, &QLineEdit::textChanged, this, &MainWindow::updateRoom);
  // A message to a station, or an SOS, is one frame: typing stops there.
  edit->setMaxBytes(frame::TEXT_MAX);
  connect(msgEdit_, &QPlainTextEdit::textChanged, this,
          [this] { updateRoom(); });
  // Entering a real callsign in To opens (and switches to) its QSO conversation
  // tab. To-all aliases (CQ/QST/BEACON/TLM/TEST/SOS) don't get a tab.
  connect(toEdit_, &QLineEdit::editingFinished, this, [this] {
    const QString call = toEdit_->text().trimmed().toUpper();
    uint32_t      v;
    if (!call.isEmpty() && call != myCall_ && addr::pack(call.toLatin1().constData(), &v) && !addr::is_alias(v))
      qsoTabs_->setCurrentWidget(qsoPeer(call));
  });
  // Selecting a QSO peer tab pre-fills the destination with that station.
  connect(qsoTabs_, &QTabWidget::currentChanged, this, [this](int i) {
    if (i >= 0)
      toEdit_->setText(qsoTabs_->tabText(i));
  });

  auto *box = new QWidget;
  auto *vb  = new QVBoxLayout(box);
  // The gap above the To row is the QSO splitter's handle (no top margin). A
  // spacing of the handle's width plus 1 px gives the same gap below the row,
  // to the editor's border (measured: 5 px each with the Fusion style).
  vb->setContentsMargins(6, 0, 6, 6);
  vb->setSpacing(style()->pixelMetric(QStyle::PM_SplitterWidth) + 1);
  auto *hb = new QHBoxLayout;
  txLbl_   = new QLabel("To");
  hb->addWidget(txLbl_);
  hb->addWidget(toEdit_);
  hb->addStretch(1);
  hb->addWidget(roomLbl_);
  hb->addWidget(sendBtn_);
  vb->addLayout(hb);
  vb->addWidget(msgEdit_, 1);
  return box;
}

QsoView *MainWindow::qsoPeer(const QString &call)
{
  auto it = peers_.find(call);
  if (it != peers_.end())
    return it.value();
  auto *v = new QsoView(call);
  connect(v, &QsoView::requestClicked, this,
          [this](const QString &from, qint64 first) { request(from, false, first); });
  connect(v, &QsoView::qryClicked, this, &MainWindow::qry);
  connect(v, &QsoView::resendClicked, this, &MainWindow::resendTo);
  if (fontZoom_)
    v->zoom(fontZoom_); // match the current zoom level
  qsoTabs_->addTab(v, call);
  peers_.insert(call, v);
  return v;
}

void MainWindow::bumpUnread(int idx)
{
  if (idx == tabs_->currentIndex())
    return;
  unread_[idx]++;
  tabs_->setTabText(idx, QString("%1 (%2)").arg(tabBase_[idx]).arg(unread_[idx]));
}

void MainWindow::onTabChanged(int idx)
{
  if (idx >= 0 && idx < unread_.size())
  {
    unread_[idx] = 0;
    tabs_->setTabText(idx, tabBase_[idx]);
  }
}

// Double-click on an answerable row (a CQ, a frame directed to us, an SOS): open
// the QSO tab for that station and pre-fill the destination.
void MainWindow::onReplyRequested(const QString &call)
{
  tabs_->setCurrentIndex(1); // QSO tab
  qsoTabs_->setCurrentWidget(qsoPeer(call));
  toEdit_->setText(call);
  msgEdit_->setFocus();
}

// An SOS takes the name frame, red, until clicked: "SOS from CALL GRID". No
// sound: on a VOX setup, a beep on the radio's audio output would transmit. A
// later SOS replaces an earlier one; the text is in the Monitor and the Trace.
void MainWindow::triggerSos(const GuiFrame &f)
{
  nameLbl_->setText(QString("SOS from %1 %2").arg(f.from, f.grid));
  nameLbl_->setStyleSheet("QLabel { background:#c00000; color:#ffffff; border:none; padding:0px 8px; }");
  nameLbl_->setToolTip("Click to clear");
  sosShown_ = true;
}

// The whole window follows the application palette: the fixed light one, or
// the dark one (theme::palette). The QSO, Trace and frame-detail views take the palette's
// background, and their colored text, including text already shown, switches
// to the theme's colors. The waterfall is dark in both.
void MainWindow::applyTheme(bool dark)
{
  dark_ = dark;
  QSettings().setValue("ui/dark", dark);
  theme::setDark(dark);
  const QPalette pal = theme::palette(dark);
  QApplication::setPalette(pal);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
  // Tell Qt which scheme the window has, whatever the system's: on Windows the
  // title bar follows it. Earlier Qt versions have no such call.
  QGuiApplication::styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark
                                                     : Qt::ColorScheme::Light);
#endif
  // Widgets with a style sheet (the Monitor filter buttons) keep the palette they
  // were polished with: set the sheet again to take the new one.
  for (QWidget *w : findChildren<QWidget *>())
    if (!w->styleSheet().isEmpty())
      w->setStyleSheet(w->styleSheet());
  // The two bars over the spectrogram and the tabs: the style's frame in the
  // light theme, a dark green border in the dark one (the style draws it black).
  // By object name, so the labels inside (also QFrames) are not affected.
  const QString barStyle = dark ? "QFrame#topBar { border:1px solid #2e5a2e; border-radius:2px; }" : "";
  freqBar_->setStyleSheet(barStyle);
  ctlBar_->setStyleSheet(barStyle);
  freqLbl_->setStyleSheet(dark ? "QLabel { color:#ffcc80; }"   // pale orange
                               : "QLabel { color:#424242; }"); // dark gray
  for (QLabel *l : {static_cast<QLabel *>(levelLbl_), dateLbl_, clockLbl_})
    l->setStyleSheet(sideLabelStyle()); // rxtxLbl_: showTxState

  // The frames under the tabs, with the top bars' border (the gray the style draws them
  // in the light theme): green with black text, or dark green with yellow text.
  const QString sbStyle = dark ? "QLabel { background:#1c2e1c; color:#f0dc9c; border:1px solid #2e5a2e; border-radius:2px; }"
                               : "QLabel { background:#9cc89c; color:#000000; border:1px solid #b8b8b8; border-radius:2px; }";
  beaconLbl_->setStyleSheet(sbStyle);
  // The audio meter over the waterfall controls: the same border on the
  // theme's background.
  audioLbl_->setStyleSheet(dark ? "QLabel { background:palette(window); color:palette(window-text); border:1px solid #2e5a2e; border-radius:2px; }"
                                : "QLabel { background:palette(window); color:palette(window-text); border:1px solid #b8b8b8; border-radius:2px; }");
  if (!sosShown_)
    nameLbl_->setStyleSheet(nameStyle(sbStyle)); // an SOS stays red until clicked
  for (QsoView *v : std::as_const(peers_))
    v->render(); // in the new theme's colors
  if (qstView_)
    qstView_->render();
  if (trace_)
    theme::recolor(trace_->document(), dark);
  raw_->recolor(dark);
  tlmView_->recolor(dark);
  showTxState();
  themeBtn_->setIcon(dark ? icons::sun() : icons::moon());
  themeBtn_->setToolTip(dark ? "Light theme" : "Dark theme");
  updateRoom(); // its color is taken from the palette
}

void MainWindow::clearSos()
{
  sosShown_ = false;
  nameLbl_->setText(kName);
  nameLbl_->setToolTip("About Macuco and EP4");
  nameLbl_->setStyleSheet(nameStyle(beaconLbl_->styleSheet())); // back to the frames' green
}

void MainWindow::onFrame(const GuiFrame &in)
{
  GuiFrame f = in;
  if (f.crc && f.from.toUpper() != myCall_)
    f.collision = collisionWith(f.latency, kFrameS);
  if (f.crc && fullDuplex() && !myCall_.isEmpty() && f.from.toUpper() == myCall_)
    f.echo = echoOf(f.latency);
  if (!f.collision.isEmpty())
  {
    const QString line = QString("collision: frame from %1 seq=%2 was on the air during our transmission %3")
                             .arg(f.from)
                             .arg(f.seq)
                             .arg(f.collision);
    if (diag::on())
      diag::line(line);
    if (debug_)
      qInfo().noquote() << QString("[%1] %2").arg(f.ts, line);
  }
  if (debug_)
    printDebug(f);
  // A frame that failed the CRC has no usable content and may not have been an
  // EP4 frame at all (other signals on the band can pass the sync check). It is
  // decoder detail, printed to the terminal with --debug, not shown here.
  if (!f.crc)
    return;

  // Category (for the Monitor filter) + the callsign a double-click should answer.
  QString category, replyCall;
  bool    toMe = false;
  if (f.hasHeader)
  {
    toMe = !myCall_.isEmpty() && f.to.toUpper() == myCall_;
    if (f.to == "SOS")
    {
      category  = "SOS";
      replyCall = f.from; // respond to the station in distress
    }
    else if (f.dstAlias)
    {
      category = f.to; // CQ / QST / BEACON / TLM / TEST (TEST: ALL view only)
      if (f.to == "CQ" || f.to == "BEACON")
        replyCall = f.from; // anyone can answer a CQ, or ping a beacon
    }
    else
    {
      category = "directed";
      if (toMe)
        replyCall = f.from; // reply to a station calling us
    }
  }
  if (!myCall_.isEmpty() && f.from.toUpper() == myCall_)
    replyCall.clear(); // our own frame heard back (a second receiver): no reply, no ping
  raw_->addFrame(f, category, replyCall); // Monitor: every decoded frame
  if (trace_)
    trace_->addFrame(f); // Trace: the decode narrative
  bumpUnread(0);
  // A telemetry frame: decoded into the TLM tab as well.
  tlm::Info tlmInfo;
  if (f.hasHeader && f.to == "TLM" &&
      tlm::decode(reinterpret_cast<const uint8_t *>(f.body.constData()), f.body.size(), tlmInfo) == tlm::DECODED)
  {
    tlmView_->addFrame(f, tlmInfo, myGrid_);
    bumpUnread(tabs_->indexOf(tlmView_));
  }

  if (f.hasHeader && f.to == "SOS")
    triggerSos(f);
  if (f.hasHeader && (f.to == "CQ" || f.to == "BEACON"))
    reportSpot(f);
  const bool fromOther = f.from.toUpper() != myCall_;
  // A frame between two other stations: hold my transmissions over its ACK.
  uint32_t dstCall;
  if (f.hasHeader && !f.dstAlias && !toMe && fromOther &&
      callsign::pack(f.to.toUpper().toLatin1().constData(), &dstCall))
  {
    startHold(f.to.toUpper() + "'s ACK", f.latency, kHoldMs);
    stopCq(QString("a frame from %1 to %2").arg(f.from.toUpper(), f.to.toUpper())); // the frequency is in use
  }
  if (f.hasHeader && toMe && fromOther)
    stopCq(QString("a frame from %1").arg(f.from.toUpper())); // an answer
  // A QST segment with More 1: its next segment follows after the gap, so
  // every station that hears it holds.
  if (f.hasHeader && fromOther && f.to == "QST" && frame::seg_more((uint8_t)f.seg))
    startHold(f.from.toUpper() + "'s next segment", f.latency, kMoreHoldQstMs);
  // A frame to us, or a QST: into its message, in the station's QSO tab or the
  // QST tab (ep4v2 docs/segments-design.md, "Receiving").
  if (f.hasHeader && fromOther && ((toMe && !f.dstAlias) || f.to == "QST"))
  {
    const QString         from  = f.from.toUpper();
    const QString         dest  = toMe ? myCall_ : QStringLiteral("QST");
    const qint64          endMs = QDateTime::currentMSecsSinceEpoch() - (qint64)std::lround(f.latency * 1000.0);
    const RxStream::Added a =
        toMe ? qsoPeer(from)->addReceived(f, endMs)
             : qstView_->addFrame(from, f.seq, (uint8_t)f.seg, f.text, endMs, false);
    if (!a.duplicate)
      bumpUnread(toMe ? 1 : 2);
    if (debug_)
    {
      if (a.duplicate)
        qInfo().noquote() << QString("[%1] frame %2->%3 seq=%4: a repeat, not shown again")
                                 .arg(f.ts, f.from, f.to)
                                 .arg(f.seq);
      for (const auto &m : a.missing)
        qInfo().noquote() << QString("[%1] missing %2->%3 seq=%4..%5")
                                 .arg(f.ts, from, dest)
                                 .arg(RxStream::wire(m.first))
                                 .arg(RxStream::wire(m.second));
      for (const auto &c : a.complete)
        qInfo().noquote() << QString("[%1] message %2->%3 id=%4: complete \"%5\"")
                                 .arg(f.ts, from, dest)
                                 // a 1.30 frame: its own number, not the local one
                                 .arg(frame::seg_counter((uint8_t)f.seg) ? RxStream::wire(c.first) : f.seq)
                                 .arg(oneLine(c.second));
    }
  }
  if (f.hasHeader && toMe && !f.dstAlias) // directed to us: an ACK
  {
    const QString from = f.from.toUpper();
    // Every frame to us is answered, a repeat too (our ACK may have been lost).
    // The ACK starts kAckDelayMs after the frame ended; the decode has already
    // taken `latency` of that.
    ackOut_.to     = from;
    ackOut_.seq    = f.seq;
    ackOut_.report = burstfield::report_code(f.esn0);
    ackOut_.frame  = true;
    ackTimer_->start(std::max(0, kAckDelayMs - (int)std::lround(f.latency * 1000.0)));
  }
}

// --debug: one terminal line per frame the receiver delivered, decoded or not,
// with the measurements that explain the result.
void MainWindow::printDebug(const GuiFrame &f)
{
  const QString meas = QString("ASM%1 · sync %2 · Es/N0 %3 dB (ASM %4) · Δf %5 Hz · Viterbi %6")
                           .arg(f.acquired)
                           .arg(f.sync, 0, 'f', 2)
                           .arg(f.esn0, 0, 'f', 1)
                           .arg(f.esn0Pre, 0, 'f', 1)
                           .arg(f.foff, 0, 'f', 1)
                           .arg(f.vit, 0, 'f', 3);
  if (f.crc)
    qInfo().noquote() << QString("[%1] %2->%3 seq=%4 %5 \"%6\"   (%7)")
                             .arg(f.ts, f.from, f.to)
                             .arg(f.seq)
                             .arg(f.grade, oneLine(f.text), meas);
  else
    qInfo().noquote() << QString("[%1] CRC fail   (%2)").arg(f.ts, meas);
}

void MainWindow::onEnded()
{
  eof_ = true;
  maybeQuit();
}

// --quit-on-eof (tests): quit once the stream has ended and no transmission, ACK,
// reply window or send at the channel gate is pending.
void MainWindow::maybeQuit()
{
  if (quitOnEof_ && eof_ && !txBusy_ && !ackTimer_->isActive() && await_.seq < 0 && !out_.active && !held_.valid &&
      !rigReady_)
    qApp->quit();
}

// Control row: the bytes left in the message's one frame, red when over (a
// paste the editor did not cut).
void MainWindow::updateRoom()
{
  if (!roomLbl_)
    return;
  const std::string m = msgEdit_ ? msgEdit_->toPlainText().toUtf8().toStdString() : std::string();
  const QString text = QString("%1 bytes left").arg(frame::TEXT_MAX - (int)m.size());
  const bool    over = (int)m.size() > frame::TEXT_MAX;
  QPalette p = roomLbl_->palette();
  p.setColor(QPalette::WindowText, over ? QColor(196, 0, 0) : QApplication::palette().color(QPalette::WindowText));
  roomLbl_->setPalette(p);
  roomLbl_->setText(text);
}

// To as a standard callsign, not ours (a QSO is with one station), or SOS
// (one frame, to all). CQ, BEACON and QST have their own buttons; TLM and TEST
// are for programs and tests (--send, --control).
QString MainWindow::composeTo() const
{
  const QString to = toEdit_ ? toEdit_->text().trimmed().toUpper() : QString();
  uint32_t      v;
  if (to == QLatin1String("SOS"))
    return to;
  if (to.isEmpty() || to == myCall_ || !addr::pack(to.toLatin1().constData(), &v) || addr::is_alias(v) ||
      !callsign::pack(to.toLatin1().constData(), &v))
    return QString();
  return to;
}

// A problem the operator should know about (a send refused, a device
// missing): on the terminal, and for 10 s in the left frame under the tabs.
void MainWindow::warn(const QString &msg)
{
  fprintf(stderr, "macuco: %s\n", msg.toLocal8Bit().constData());
  warnText_    = msg;
  warnUntilMs_ = QDateTime::currentMSecsSinceEpoch() + 10000;
  updateClock();
}

// A click on the name under the tabs opens the About window; while it shows
// an SOS, a click clears the SOS instead.
bool MainWindow::eventFilter(QObject *obj, QEvent *ev)
{
  if (obj == nameLbl_ && ev->type() == QEvent::MouseButtonRelease)
  {
    if (sosShown_)
      clearSos();
    else
      showAbout();
    return true;
  }
  return QMainWindow::eventFilter(obj, ev);
}

void MainWindow::showAbout()
{
  AboutDialog dlg(kVersion, this);
  dlg.exec();
}

// Apply a point-size delta to the QSO, QST, TLM and Trace text, the Monitor and
// the compose widgets.
// The control row regrows to fit the larger font automatically (Qt geometry).
void MainWindow::applyZoomDelta(int deltaPts)
{
  if (deltaPts == 0)
    return;
  for (QsoView *v : peers_)
    v->zoom(deltaPts);
  if (qstView_)
    qstView_->zoom(deltaPts);
  if (trace_)
    trace_->zoomIn(deltaPts);
  raw_->zoom(deltaPts);
  tlmView_->zoom(deltaPts);
  auto bump = [deltaPts](QWidget *w) {
    QFont  f  = w->font();
    double pt = f.pointSizeF() > 0 ? f.pointSizeF() : QFontInfo(f).pointSizeF();
    f.setPointSizeF(pt + deltaPts);
    w->setFont(f);
  };
  bump(txLbl_);
  bump(toEdit_);
  bump(msgEdit_);
  bump(roomLbl_);
  bump(sendBtn_);
  toEdit_->setFixedWidth(sendBtn_->sizeHint().width());   // keep "To" matched to Send
  sendBtn_->setFixedHeight(toEdit_->sizeHint().height()); // keep Send matched to line-edit height
}

void MainWindow::zoomFont(int step)
{
  const int nw = std::clamp(fontZoom_ + step, -4, 12);
  applyZoomDelta(nw - fontZoom_);
  fontZoom_ = nw;
  QSettings().setValue("qso/fontZoom", fontZoom_);
}

void MainWindow::resetFontZoom()
{
  applyZoomDelta(-fontZoom_);
  fontZoom_ = 0;
  QSettings().setValue("qso/fontZoom", 0);
}

void MainWindow::refreshSendEnabled()
{
  const bool haveId  = !myCall_.isEmpty() && !myGrid_.isEmpty();
  const bool haveTo  = !composeTo().isEmpty();
  const bool haveMsg = haveTo && msgEdit_ && !msgEdit_->toPlainText().isEmpty();
  // It fits in one frame (a message to a station, or an SOS).
  const std::string m    = msgEdit_ ? msgEdit_->toPlainText().toUtf8().toStdString() : std::string();
  const bool        fits = (int)m.size() <= frame::TEXT_MAX;
  const bool ok = txReady() && !txBusy_ && haveId && haveMsg && fits && await_.seq < 0 && !out_.active &&
                  !held_.valid;
  if (sendBtn_)
  {
    sendBtn_->setEnabled(ok);
    sendBtn_->setToolTip(!txReady()          ? "No audio output device"
                         : myCall_.isEmpty()  ? "No callsign set"
                         : myGrid_.isEmpty()  ? "No locator set"
                         : out_.active        ? QString("Sending to %1: frame %2 of %3")
                                                    .arg(out_.to)
                                                    .arg(out_.next)
                                                    .arg(out_.frames.size())
                         : await_.seq >= 0    ? QString("Waiting for the ACK from %1").arg(await_.peer)
                         : held_.valid        ? QString("Waiting to send: %1").arg(gateState_)
                         : !haveTo            ? QStringLiteral("To: a station's callsign, or SOS (CQ, BEACON and QST "
                                                               "have their own buttons)")
                         : !fits              ? QStringLiteral("Too long: a message is one frame, 112 bytes")
                                              : QString());
  }
}

// Shared transmit core: validate, render, pause RX, play, echo. Returns true if
// the transmit started (playback under way). The compose Send and the F2-F4
// keys all go through here; the caller owns any field cleanup.
bool MainWindow::transmit(const QString &to_, const QString &text)
{
  if (txBusy_ || await_.seq >= 0 || out_.active || held_.valid || !txReady() || !txEngine_)
    return false;
  const QString to = to_.trimmed();
  if (to.isEmpty() || text.isEmpty() || myCall_.isEmpty() || myGrid_.isEmpty())
    return false;

  // Validate the destination here so we know whether it is a to-all alias for
  // the echo routing; render() re-packs it internally.
  uint32_t dst;
  if (!addr::pack(to.toUpper().toLatin1().constData(), &dst))
  {
    warn(QString("bad dest '%1'").arg(to));
    return false;
  }
  const bool toAlias = addr::is_alias(dst);

  // A QST has up to SEG_MAX segments; a message to a callsign, CQ, BEACON,
  // TLM, TEST and SOS one frame (ep4v2 docs/segments-design.md).
  const QString            upper = to.toUpper();
  const std::string        m     = text.toUtf8().toStdString();
  std::vector<std::string> segs;
  for (size_t off = 0; off < m.size();)
  {
    const size_t len = frame::text_chunk_len(m, off);
    segs.push_back(m.substr(off, len));
    off += len;
  }
  if (segs.empty())
    segs.push_back(std::string());
  const int maxSegs = upper == "QST" ? frame::SEG_MAX : 1;
  if ((int)segs.size() > maxSegs)
  {
    warn(maxSegs == 1 ? QString("%1: text is %2 bytes; the limit is %3").arg(upper).arg(m.size()).arg(frame::TEXT_MAX)
                      : QString("%1: text needs %2 frames; the limit is %3").arg(upper).arg(segs.size()).arg(maxSegs));
    return false;
  }
  Held h;
  h.to   = to;
  h.text = text;
  if (deferUntilClear(h))
    return true; // checked; sent when the channel gate opens

  uint32_t call;
  out_          = OutMsg();
  out_.active   = true;
  out_.to       = upper;
  out_.directed = !toAlias && callsign::pack(upper.toLatin1().constData(), &call);
  const int seq0 = takeSeq(upper, (int)segs.size());
  for (int i = 0; i < (int)segs.size(); ++i)
    out_.frames.push_back({(seq0 + i) & 0xff, frame::seg_byte(i, i + 1 < (int)segs.size()), segs[(size_t)i]});
  // A message in a QSO, a CQ or a QST means the operator is at the station:
  // the periodic beacon goes off, as with Stop TX.
  if ((!toAlias || upper == "QST" || upper == "CQ") && beaconBtn_->isChecked())
  {
    beaconBtn_->setChecked(false);
    if (debug_)
      qInfo().noquote() << QString("[%1] BEACON off: a %2 was sent").arg(utcNow(), toAlias ? upper : "message");
  }
  return sendSegment();
}

// The next segment of out_, now. A directed segment waits for its ACK (await_;
// not repeated without one); the others go on after the transmission
// (onTxFinished).
bool MainWindow::sendSegment()
{
  const int       n   = (int)out_.frames.size();
  const int       i   = out_.next;
  const OutFrame &f   = out_.frames[(size_t)i];
  const int       seq = f.seq;
  const uint8_t   seg = f.seg;
  const TxEngine::Result r = txEngine_->renderFrame(myCall_, out_.to, myGrid_, seq, seg, f.payload);
  if (!r.error.isEmpty())
    warn(r.error);
  if (!r.error.isEmpty() || !startTx(r))
  {
    endMessage(QStringLiteral("not sent"));
    return false;
  }
  logTxStart(out_.resend ? QString("frame to %1 seq=%2, resend %3/%4").arg(out_.to).arg(seq).arg(i + 1).arg(n)
             : n > 1     ? QString("frame to %1 seq=%2, segment %3/%4").arg(out_.to).arg(seq).arg(i + 1).arg(n)
                         : QString("frame to %1 seq=%2").arg(out_.to).arg(seq),
             i == 0 ? gateWaitS_ : 0);
  if (out_.resend && debug_)
    qInfo().noquote() << QString("[%1] resend %2->%3 seq=%4").arg(utcNow(), myCall_, out_.to).arg(seq);
  uint32_t      dst;
  const QString text = QString::fromUtf8(f.payload.data(), (int)f.payload.size());
  // Frames to a station are kept for resends (the last kKeepFrames).
  if (out_.directed && !out_.resend)
  {
    std::vector<OutFrame> &keep = sentKeep_[out_.to];
    keep.push_back(f);
    if ((int)keep.size() > kKeepFrames)
      keep.erase(keep.begin());
  }
  const GuiFrame echo =
      echoOutgoing(out_.to, text, seq, addr::pack(out_.to.toLatin1().constData(), &dst) && addr::is_alias(dst));
  // A message to a station: a row in its QSO table (a resend updates its row).
  if (out_.directed)
  {
    QsoView *v = qsoPeer(out_.to);
    if (out_.resend && v->hasSent(seq))
      v->setSent(seq, QsoView::Sending, QStringLiteral("resending"));
    else
      v->addSent(echo);
  }
  if (out_.to == "QST")
    qstView_->addFrame(myCall_, seq, seg, text, QDateTime::currentMSecsSinceEpoch(), true);
  ++out_.next;
  out_.onAir = true;
  if (out_.directed)
  {
    await_            = Await();
    await_.peer       = out_.to;
    await_.text       = text;
    await_.seq        = seq;
    await_.seg        = seg;
    await_.frame      = true;
  }
  refreshSendEnabled();
  return true;
}

// contTimer_: the next segment, once nothing is on the air and no hold runs.
// A continuation send skips the clear time and the random wait: the channel is
// already this exchange's (segments-design "Continuation sends").
void MainWindow::continueMessage()
{
  if (!out_.active || out_.next >= (int)out_.frames.size())
    return;
  if (txBusy_ || dcdBusy_ || holdLeftMs() > 0 || ackTimer_->isActive() || await_.seq >= 0)
  {
    contTimer_->start(500);
    return;
  }
  sendSegment();
}

// A directed segment's reply window closed, with or without its ACK: on to the
// next segment, or give up after kGiveUpRun in a row without an ACK.
void MainWindow::segmentEnded(bool acked)
{
  if (!out_.active)
    return;
  if (acked)
    out_.noAckRun = 0;
  else
  {
    out_.noAck.push_back(out_.next - 1);
    ++out_.noAckRun;
  }
  if (out_.next >= (int)out_.frames.size())
    endMessage(out_.noAck.isEmpty() ? QStringLiteral("all ACKed") : QStringLiteral("sent"));
  else if (out_.noAckRun >= kGiveUpRun)
    endMessage(QString("given up: %1 segments in a row without an ACK").arg(kGiveUpRun));
  else
    contTimer_->start(0);
}

// out_ is over: a --debug line.
void MainWindow::endMessage(const QString &result)
{
  if (!out_.active)
    return;
  if (debug_)
    qInfo().noquote() << QString("[%1] %2 to %3 seq=%4..%5: %6")
                             .arg(utcNow(), out_.resend ? "resend" : "message", out_.to)
                             .arg(out_.frames.front().seq)
                             .arg(out_.frames.back().seq)
                             .arg(result);
  // Frames without an ACK are amber in the station's QSO table (setSent, in
  // onReplyTimeout); the operator asks "did you copy?" or resends from there.
  out_ = OutMsg();
  contTimer_->stop();
  refreshSendEnabled();
  maybeQuit();
}

void MainWindow::request(const QString &from, bool qst, qint64 first)
{
  // Our own transmission (an ACK, say) and an ACK we owe are waited for at the
  // channel gate; another send of ours in progress or waiting is not.
  if (await_.seq >= 0 || out_.active || held_.valid)
  {
    warn(QString("request to %1: another send is in progress or waiting; try again").arg(from));
    return;
  }
  QsoView  *v  = qst ? nullptr : peers_.value(from);
  RxStream *st = qst ? qstView_->stream(from) : v ? v->stream(from) : nullptr;
  if (!st)
    return;
  if (first == RxStream::kNone)
    first = st->firstMissing();
  const uint32_t mask = first == RxStream::kNone ? 0 : st->requestMask(first);
  if (!mask)
  {
    warn(QString("request to %1: nothing missing").arg(from));
    return;
  }
  Held h;
  h.req    = true;
  h.to     = from;
  h.first  = first;
  h.mask   = mask;
  h.qst    = qst;
  if (!deferUntilClear(h))
    sendReq(h);
}

// The REQ burst, once the channel gate has opened: the requester's side.
void MainWindow::sendReq(const Held &h)
{
  const int              base = RxStream::wire(h.first);
  const TxEngine::Result r    = txEngine_->renderReq(myCall_, h.to, base, h.qst, h.mask);
  if (!r.error.isEmpty())
  {
    warn(r.error);
    return;
  }
  if (!startTx(r))
    return;
  logTxStart(QString("REQ to %1 base=%2%3").arg(h.to).arg(base).arg(h.qst ? " (QST)" : ""), gateWaitS_);
  GuiBurst e;
  e.ts   = utcNow();
  e.type = QStringLiteral("REQ");
  e.from = myCall_;
  e.to   = h.to;
  e.base = base;
  e.qst  = h.qst;
  e.mask = h.mask;
  echoBurst(e);
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (h.qst)
  {
    if (RxStream *st = qstView_->stream(h.to))
      st->markRequested(h.first, h.mask, now);
    qstView_->render();
  }
  else if (QsoView *v = peers_.value(h.to))
  {
    if (RxStream *st = v->stream(h.to))
      st->markRequested(h.first, h.mask, now);
    v->render();
  }
  if (debug_)
    qInfo().noquote() << QString("[%1] REQ sent %2->%3 base=%4 qst=%5 mask=%6")
                             .arg(e.ts, myCall_, h.to)
                             .arg(base)
                             .arg(h.qst ? 1 : 0)
                             .arg(h.mask, 8, 16, QChar('0'));
}

// A REQ to us: the frames it asks for, by the most recent number on that
// counter (the requester's, or QST) with the low 12 bits of its base.
void MainWindow::onReq(const GuiBurst &b)
{
  const QString from = b.from.toUpper();
  if (debug_)
    qInfo().noquote() << QString("[%1] REQ from %2 base=%3 qst=%4 mask=%5")
                             .arg(b.ts, from)
                             .arg(b.base)
                             .arg(b.qst ? 1 : 0)
                             .arg(b.mask, 8, 16, QChar('0'));
  // The base is the first number itself (8 bits; the field's upper 4 are 0);
  // each number names the newest frame sent with it (resendQst, sentKeep_).
  const int     first = b.base & 0xff;
  QSet<int>     asked;
  for (int i = 0; i < 32; ++i)
    if (b.mask & burstfield::mask_bit(i))
      asked.insert((first + i) & 0xff);

  if (b.qst)
  {
    RxStream *mine = qstView_->stream(myCall_);
    if (!mine)
      return;
    // The request is shown in the row of the QST it names, at its newest copy.
    for (auto it = mine->frames().constEnd(); it != mine->frames().constBegin();)
    {
      --it;
      if (RxStream::wire(it.key()) == first)
      {
        qstView_->noteRequest(myCall_, it.key(), from, QDateTime::currentMSecsSinceEpoch());
        break;
      }
    }
    if (!QSettings().value("messages/resendQst", true).toBool())
      return; // Config, Messages: shown only
    // Merged with the requests of the next kQstMergeMs; a resend that finds us
    // sending (our QST, say) waits for it to end (startResend).
    qstAsked_ |= asked;
    if (!qstMergeTimer_->isActive())
      qstMergeTimer_->start(kQstMergeMs);
    return;
  }
  // Directed: the frames still kept for that station.
  OutMsg m;
  m.to       = from;
  m.directed = true;
  m.resend   = true;
  for (const OutFrame &f : sentKeep_.value(from))
    if (asked.contains(f.seq))
      m.frames.push_back(f);
  if (m.frames.empty())
  {
    if (debug_)
      qInfo().noquote() << QString("[%1] REQ from %2: none of those frames kept").arg(b.ts, from);
    return;
  }
  startResend(m);
}

// qstMergeTimer_: the QST frames asked for since the first request, each once,
// as found in our QST stream (the newest copy of each number).
void MainWindow::resendQst()
{
  RxStream *mine = qstView_->stream(myCall_);
  if (!mine || qstAsked_.isEmpty())
    return;
  QMap<int, OutFrame> byWire;
  for (auto it = mine->frames().constBegin(); it != mine->frames().constEnd(); ++it)
  {
    const int w = RxStream::wire(it.key());
    if (qstAsked_.contains(w))
      byWire[w] = {w, it->seg, it->text.toUtf8().toStdString()};
  }
  qstAsked_.clear();
  OutMsg m;
  m.to     = QStringLiteral("QST");
  m.resend = true;
  for (const OutFrame &f : std::as_const(byWire))
    m.frames.push_back(f);
  if (!m.frames.empty())
    startResend(m);
}


// The operator resends our frames `seqs` to `to` (a "resend" link, or
// --control resend): those still kept, each with its ACK, as a request does.
void MainWindow::resendTo(const QString &to, const QList<int> &seqs)
{
  OutMsg m;
  m.to       = to;
  m.directed = true;
  m.resend   = true;
  for (const OutFrame &f : sentKeep_.value(to))
    if (seqs.contains(f.seq))
      m.frames.push_back(f);
  if (m.frames.empty())
  {
    warn(QString("resend to %1: those frames are no longer kept").arg(to));
    return;
  }
  if (debug_)
    qInfo().noquote() << QString("[%1] resend to %2 asked: %3 frame%4")
                             .arg(utcNow(), to)
                             .arg(m.frames.size())
                             .arg(m.frames.size() == 1 ? "" : "s");
  startResend(m);
}

// A resend goes out as a message of its own: the first frame through the
// channel gate, the rest as continuation sends (directed: each waits for its
// ACK, not sent again without one; QST: with the gap).
void MainWindow::startResend(const OutMsg &m)
{
  if (await_.seq >= 0 || out_.active || held_.valid) // our own TX and an ACK we owe: the gate waits
  {
    if (m.to == "QST") // try again shortly, with any requests that come meanwhile
    {
      for (const OutFrame &f : m.frames)
        qstAsked_.insert(f.seq);
      qstMergeTimer_->start(5000);
      return;
    }
    if (debug_)
      qInfo().noquote() << QString("[%1] resend to %2 not sent: busy").arg(utcNow(), m.to);
    return;
  }
  pendingResend_        = m;
  pendingResend_.active = true;
  Held h;
  h.resend = true;
  h.to     = m.to;
  if (!deferUntilClear(h))
  {
    out_ = pendingResend_;
    sendSegment();
  }
}

int MainWindow::takeSeq(const QString &dest, int n)
{
  QSettings     s;
  const QString key   = QStringLiteral("seq/") + dest;
  const int     first = s.value(key, 0).toInt() & 0xff;
  s.setValue(key, (first + n) & 0xff); // written to disk when the temporary QSettings is destroyed
  return first;
}

// endTimer_: a QST whose last segment never came has ended once kEndWaitQstMs
// has passed without a frame from its sender.
void MainWindow::checkEnds()
{
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  QVector<QPair<QString, QString>> ends; // sender, destination
  QVector<int>                     firsts;
  for (const auto &e : qstView_->checkEnds(now, kEndWaitQstMs))
  {
    ends.push_back({e.first, QStringLiteral("QST")});
    firsts.push_back(e.second);
  }
  for (int i = 0; debug_ && i < ends.size(); ++i)
    qInfo().noquote() << QString("[%1] missing %2->%3 seq=%4..?").arg(utcNow(), ends[i].first, ends[i].second).arg(firsts[i]);
}

void MainWindow::sendTo(const QString &call, const QString &text)
{
  transmit(call, text);
}

void MainWindow::control(const QString &line)
{
  const QString cmd  = line.section(' ', 0, 0, QString::SectionSkipEmpty).toLower();
  const QString arg  = line.section(' ', 1, 1, QString::SectionSkipEmpty);
  const QString rest = line.section(' ', 2, -1, QString::SectionSkipEmpty);
  if (debug_)
    qInfo().noquote() << QString("[%1] control: %2").arg(utcNow(), line);
  if (cmd == "send" && !arg.isEmpty())
    transmit(arg, rest);
  else if (cmd == "qst")
    transmit(QStringLiteral("QST"), line.section(' ', 1, -1, QString::SectionSkipEmpty));
  else if (cmd == "ping" && !arg.isEmpty())
    ping(arg);
  else if (cmd == "request" && !arg.isEmpty())
    request(arg.toUpper(), rest == "qst", RxStream::kNone);
  else if (cmd == "cq") // tests: CQ, as the button (again: stop the run)
    cqBtn_->toggle();
  else if (cmd == "quit")
    close();
  else if (cmd == "resend" && !arg.isEmpty()) // tests: our messages not confirmed (amber)
    resendTo(arg.toUpper(), peers_.contains(arg.toUpper()) ? peers_.value(arg.toUpper())->unconfirmed() : QList<int>());
  else if (cmd == "qry" && !arg.isEmpty()) // tests: did CALL copy our newest message not confirmed (or newest)?
  {
    const QsoView   *v = peers_.value(arg.toUpper());
    const QList<int> u = v ? v->unconfirmed() : QList<int>();
    qry(arg.toUpper(), !u.isEmpty() ? u.last() : v ? v->lastSent() : -1);
  }
  else if (!cmd.isEmpty())
    warn(QString("control: unknown command '%1'").arg(line));
}

void MainWindow::setAudioFixed(bool input, bool output)
{
  inputFixed_  = input;
  outputFixed_ = output;
  applyTxOutput();
}

// The transmitter in the settings: Inhambu (tx/output "inhambu"), unless the
// command line fixed the output (--tx-file), else the audio output. Inhambu
// transmits at a fixed level, so the level shows 0 dBFS and cannot be changed;
// the saved audio level comes back with the audio output.
void MainWindow::applyTxOutput()
{
  if (txBusy_)
    stopTx();
  delete inhambu_;
  inhambu_ = nullptr;
  QSettings s;
  if (!outputFixed_ && s.value("tx/output").toString() == QLatin1String("inhambu"))
  {
    inhambu_ = new InhambuTx(s.value("tx/inhambuPort").toString(), this);
    connect(inhambu_, &InhambuTx::finished, this, &MainWindow::onTxFinished);
    connect(inhambu_, &InhambuTx::warning, this, &MainWindow::warn);
    connect(inhambu_, &InhambuTx::failed, this, [this](const QString &why) {
      warn(why);
      if (txBusy_)
        stopTx();
    });
  }
  levelLbl_->setFixed(inhambu_ != nullptr);
  if (!inhambu_)
    applyLevel(s.value("tx/levelDb", 0).toInt());
  refreshSendEnabled();
}

// Transmit a rendered frame or burst: Inhambu's symbol lines, centered on the
// dial + 1500 Hz (the tone center, where an USB receiver on the dial hears
// them), or the audio. Inhambu keys its own PTT, so the rig is not keyed.
bool MainWindow::startTx(const TxEngine::Result &r)
{
  if (!inhambu_)
    return playAudio(r.audio);
  if (txBusy_)
    return false;
  const double dial = freqLbl_->frequency();
  if (dial < 0)
  {
    warn("the dial frequency is not known, so Inhambu's frequency cannot be set: not transmitting");
    return false;
  }
  pauseRx();
  QString err;
  if (!inhambu_->send(r.symbols, dial + ep4::TONE_CENTER, &err))
  {
    warn(err + ": not transmitting");
    resumeRx();
    return false;
  }
  txBusy_    = true;
  txStartMs_ = QDateTime::currentMSecsSinceEpoch();
  showTxState();
  size_t syms = 0;
  for (const std::string &l : r.symbols)
    syms += l.size();
  txGuard_->start((int)syms * 10 + (int)r.symbols.size() * 1000 + 5000); // 10 ms per symbol
  refreshSendEnabled();
  return true;
}

// Play rendered audio: pause capture, start playback, mark the transmitter busy
// until the sink reports the end (onTxFinished).
bool MainWindow::playAudio(const std::vector<float> &audio)
{
  if (txBusy_ || !sink_)
    return false;
  const bool ptt = pttNeeded();
  if (ptt && !rigOpen_)
  {
    warn("the rig is not open, so it cannot be keyed: not transmitting");
    return false;
  }
  pauseRx();

  // Key the rig and wait for it (the call returns once the rig answered), then
  // play kPttLeadMs of silence first while it switches to transmit.
  std::vector<float> keyed;
  if (ptt)
  {
    bool ok = false;
    QMetaObject::invokeMethod(rig_, [this] { return rig_->setPtt(true); }, Qt::BlockingQueuedConnection, &ok);
    if (!ok)
    {
      resumeRx();
      return false; // Rig::failed has said why
    }
    keyed_ = true;
    keyed.assign(kPttLeadMs * 8, 0.0f);
    keyed.insert(keyed.end(), audio.begin(), audio.end());
  }
  if (!sink_->play(ptt ? keyed : audio))
  {
    warn("playback failed");
    if (keyed_)
    {
      keyed_ = false;
      QMetaObject::invokeMethod(rig_, [this] { rig_->setPtt(false); });
    }
    resumeRx();
    return false;
  }
  txBusy_    = true;
  txStartMs_ = QDateTime::currentMSecsSinceEpoch();
  showTxState();
  // Watchdog: if playback hasn't reported finishing by the audio's length plus a
  // margin, recover (onTxTimeout) rather than leave Send disabled until restart.
  txGuard_->start((int)(audio.size() / 8) + 5000); // 8 samples per ms at 8 kHz
  refreshSendEnabled();
  return true;
}

void MainWindow::onSend()
{
  const QString to = composeTo();
  if (to.isEmpty())
  {
    const QString typed = toEdit_->text().trimmed();
    if (!myCall_.isEmpty() && typed.toUpper() == myCall_)
      warn(QString("'%1' in To is your own callsign").arg(typed));
    else
      warn(QString("'%1' in To is not a station's callsign or SOS: CQ, BEACON and QST have their own buttons")
               .arg(typed));
    return;
  }
  if (transmit(to, msgEdit_->toPlainText()))
    msgEdit_->clear();
}

// F4's QST: a send to a to-all alias, gated like the Send button and
// independent of the compose box (it never touches what the operator has typed
// there). Empty `text` means there is nothing to send.
void MainWindow::cannedSend(const QString &to, const QString &text)
{
  if (txBusy_ || await_.seq >= 0 || out_.active || held_.valid)
    return; // transmitting, waiting for an ACK, sending a message, or one already waiting; ignore the keypress
  if (!txReady() || myCall_.isEmpty() || myGrid_.isEmpty())
  {
    warn(!txReady() ? "no audio output" : "set --call and --grid to transmit");
    return;
  }
  if (text.isEmpty())
  {
    warn(QString("%1: nothing to send").arg(to));
    return;
  }
  if (transmit(to, text))
    tabs_->setCurrentIndex(0); // to-all echo lands in the Monitor -- show it
}

// The CQ text from Config, else a built-in default. The callsign and grid
// travel in the header, so the default carries what the header does not: the
// software (and Inhambu, when it transmits) and, when set, the station's power
// and antenna in the beacon fields' format
// ("Anyone copy? Macuco 1.60 + Inhambu 1.00 (RP2040) PWR:43dBm ANT:DIPOLE").
QString MainWindow::cqText() const
{
  QString t = QSettings().value("messages/cq").toString().trimmed();
  if (t.isEmpty())
  {
    const QString station = beaconText(); // empty when neither is set
    t = QString("Anyone copy? Macuco %1").arg(kVersion);
    if (inhambu_) // its version and board once the board's banner has been read
    {
      t += " + Inhambu";
      if (!inhambu_->version().isEmpty())
        t += " " + inhambu_->version();
      if (!inhambu_->board().isEmpty())
        t += " (" + inhambu_->board() + ")";
    }
    if (!station.isEmpty())
      t += " " + station;
  }
  return t;
}

// The CQ button (checkable) and F2. On: a run of ConfigDialog::cqCount() CQs,
// the first now (through the channel gate), each next one kCqGapMs after the
// previous one ended (onTxFinished, nextCq). Off: the run stops; a CQ already
// on the air is finished, one waiting for a clear channel is dropped.
void MainWindow::setCq(bool on)
{
  if (!on)
  {
    stopCq(QStringLiteral("CQ pressed again"));
    return;
  }
  if (cq_.on)
    return;
  QString why;
  if (!txReady())
    why = QStringLiteral("no audio output");
  else if (myCall_.isEmpty() || myGrid_.isEmpty())
    why = QStringLiteral("no callsign or locator set (Config)");
  else if (txBusy_)
    why = QStringLiteral("transmitting");
  else if (out_.active)
    why = QString("sending to %1").arg(out_.to);
  else if (await_.seq >= 0)
    why = QString("waiting for the ACK from %1").arg(await_.peer);
  else if (held_.valid)
    why = QStringLiteral("another send is waiting to go out");
  if (!why.isEmpty())
  {
    warn(QString("CQ not sent: %1").arg(why));
    cqBtn_->setChecked(false);
    return;
  }
  cq_       = CqRun();
  cq_.on    = true;
  cq_.total = ConfigDialog::cqCount();
  if (debug_)
    qInfo().noquote() << QString("[%1] CQ run: %2 CQs").arg(utcNow()).arg(cq_.total);
  tabs_->setCurrentIndex(0); // the echo lands in the Monitor: show it
  nextCq();
}

// The next CQ of the run, through the channel gate. Something of ours still
// under way (our ACK, say): try again shortly.
void MainWindow::nextCq()
{
  if (!cq_.on)
    return;
  if (txBusy_ || await_.seq >= 0 || out_.active || ackTimer_->isActive() || held_.valid)
  {
    cqTimer_->start(500);
    return;
  }
  ++cq_.n;
  if (!transmit(QStringLiteral("CQ"), cqText()))
    stopCq(QStringLiteral("the CQ could not be sent"));
  updateClock();
}

// The run is over (`why`, for --debug): the button pops up, and a CQ of the
// run still waiting for a clear channel is dropped.
void MainWindow::stopCq(const QString &why)
{
  if (!cq_.on)
    return;
  const CqRun run = cq_;
  cq_             = CqRun(); // first: setChecked(false) below comes back to setCq
  cqTimer_->stop();
  if (held_.valid && !held_.ping && !held_.qry && !held_.req && !held_.resend &&
      held_.to.trimmed().toUpper() == QLatin1String("CQ"))
  {
    held_ = Held();
    gateTimer_->stop();
    showWait(QString());
    refreshSendEnabled();
  }
  cqBtn_->setChecked(false);
  if (debug_)
    qInfo().noquote() << QString("[%1] CQ run over after %2 of %3: %4").arg(utcNow()).arg(run.n).arg(run.total).arg(why);
  updateClock();
}

// The beacon fields from Config's power and antenna, "PWR:43dBm ANT:DIPOLE"
// (ep4v2 docs/beacon-format.md); callsign and grid travel in the header. Empty
// when neither is set. Config checked the values; one that is not valid (an
// edited settings file) is left out.
QString MainWindow::beaconText() const
{
  QSettings    s;
  beacon::Info bi;
  const int    p = s.value("beacon/powerDbm", 0).toInt();
  bi.has_pwr     = beacon::valid_power(p);
  bi.pwr_dbm     = p;
  bi.ant         = s.value("beacon/antenna").toString().trimmed().toStdString();
  bi.has_ant     = beacon::valid_antenna(bi.ant);
  return bi.has_pwr || bi.has_ant ? QString::fromStdString(beacon::compose(bi)) : QString();
}

// F3: send a BEACON from Config's power and antenna. No built-in default: a
// beacon describes the station, and only the operator knows its power and antenna.
void MainWindow::sendBeacon()
{
  if (!beaconBtn_->isChecked())
    return;
  // Not during our own transmission, an exchange under way or another send
  // waiting: try again shortly. The channel gate (transmit) waits for the rest.
  if (txBusy_ || await_.seq >= 0 || out_.active || ackTimer_->isActive() || held_.valid)
  {
    beaconRetry_->start(500);
    return;
  }
  const QString t = beaconText();
  if (t.isEmpty() || !txReady() || myCall_.isEmpty() || myGrid_.isEmpty())
  {
    warn(t.isEmpty() ? "set the beacon power or antenna in Config, Messages" : !txReady() ? "no audio output" : "set --call and --grid to transmit");
    beaconBtn_->setChecked(false);
    return;
  }
  transmit(QStringLiteral("BEACON"), t); // no tab switch: it may run unattended
}

// The BEACON button (checkable) and F3: on sends a beacon now and then one
// every beacon interval (Config, Messages tab; ConfigDialog::beaconInterval);
// off stops them.
void MainWindow::setBeacon(bool on)
{
  if (beaconBtn_->isChecked() != on)
  {
    beaconBtn_->setChecked(on); // F3 and Stop TX come here through the button
    return;
  }
  beaconRetry_->stop();
  const int min = ConfigDialog::beaconInterval();
  if (on && min > 0)
    stopCq(QStringLiteral("BEACON"));
  if (on && min == 0) // F3 toggles the disabled button too
  {
    beaconBtn_->setChecked(false);
    return;
  }
  if (!on)
  {
    beaconTimer_->stop();
    return;
  }
  beaconTimer_->start(min * 60000);
  sendBeacon();
}

// The beacon interval from Config: Off disables BEACON (and turns it off); a
// new interval applies from now to a beacon that is on.
void MainWindow::applyBeaconInterval()
{
  const int min = ConfigDialog::beaconInterval();
  beaconBtn_->setEnabled(min > 0);
  beaconBtn_->setToolTip(min > 0 ? QString("Beacon on/off: a beacon (power and antenna from Config) now, then every\n"
                                           "%1 minutes, each once the channel is clear (F3)")
                                       .arg(min)
                                 : QStringLiteral("Beacons are off: set the beacon interval in Config, Messages (F3)"));
  if (min == 0)
    beaconBtn_->setChecked(false);
  else if (beaconTimer_->isActive()) // the next beacon one new interval from now
    beaconTimer_->start(min * 60000);
}

// F4 / QST: a small window to write the bulletin, filled with the last one.
// Send keeps the text (messages/qst) and transmits it to QST, in as many frames
// as it needs.
void MainWindow::sendQst()
{
  QDialog dlg(this);
  dlg.setWindowTitle("QST");
  auto *edit = new TextEdit(QSettings().value("messages/qst").toString());
  edit->setPlaceholderText(QString("Bulletin to all stations: up to %1 frames of %2 bytes, %3 s apart")
                               .arg(frame::SEG_MAX)
                               .arg(frame::TEXT_MAX)
                               .arg(std::clamp(QSettings().value("messages/qstGapS", kQstGapDefaultS).toInt(),
                                               kQstGapMinS, kQstGapMaxS)));
  edit->setTabChangesFocus(true);
  auto *size    = new QLabel;
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
  auto *send    = buttons->addButton("Send", QDialogButtonBox::AcceptRole);
  auto  update  = [&] {
    const QString t = edit->toPlainText().trimmed();
    size->setText(msgSize(t.toUtf8().toStdString()));
    send->setEnabled(!t.isEmpty());
  };
  connect(edit, &QPlainTextEdit::textChanged, &dlg, update);
  connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
  update();
  auto *row = new QHBoxLayout;
  row->addWidget(size, 1);
  row->addWidget(buttons);
  auto *lay = new QVBoxLayout(&dlg);
  lay->addWidget(edit, 1);
  lay->addLayout(row);
  dlg.resize(480, 200);
  edit->setFocus();
  if (dlg.exec() != QDialog::Accepted)
    return;

  const QString text = edit->toPlainText().trimmed();
  QSettings().setValue("messages/qst", text);
  cannedSend(QStringLiteral("QST"), text);
}

// The transmit level: the sink scales the audio by it (at once, during a
// transmission too), and it is kept for the next run.
void MainWindow::applyLevel(int db)
{
  if (inhambu_)
    return; // fixed at 0 dBFS (applyTxOutput); the saved audio level is kept
  levelLbl_->setLevel(db);
  if (sink_)
    sink_->setGain((float)std::pow(10.0, levelLbl_->level() / 20.0));
  QSettings().setValue("tx/levelDb", levelLbl_->level());
}

// The labels beside the buttons (TX level, UTC date and time; RX/TX has its
// own colors, showTxState): a shade off the bar's background, and `color` for the text if given
// (otherwise the palette's, so the level grays out when it is fixed).
QString MainWindow::sideLabelStyle(const QString &color) const
{
  const QColor win = QApplication::palette().color(QPalette::Window);
  const QColor bg  = dark_ ? win.lighter(135) : win.darker(106);
  return QString("QLabel { background:%1; border-radius:2px;%2 }")
      .arg(bg.name(), color.isEmpty() ? QString() : QString(" color:%1;").arg(color));
}

void MainWindow::updateClock()
{
  const QDateTime now = QDateTime::currentDateTimeUtc();
  clockLbl_->setText(now.toString("HH:mm:ss"));
  dateLbl_->setText(now.toString("yyyy-MM-dd"));
  if (!beaconLbl_) // the frames are built after the control bar
    return;
  if (now.toMSecsSinceEpoch() < warnUntilMs_)
  {
    beaconLbl_->setText(QStringLiteral("<span style=\"color:%1\">⚠ %2</span>")
                            .arg(theme::color("#f57f17"), warnText_.toHtmlEscaped()));
    beaconLbl_->setToolTip(warnText_); // the whole text, if the frame cuts it
    return;
  }
  beaconLbl_->setToolTip(kBeaconTip);
  if (cq_.on) // a run of CQs: the one going out, or the next one and when
  {
    if (cqTimer_->isActive())
      beaconLbl_->setText(QString("CQ %1/%2 · next in 0:%3")
                              .arg(cq_.n + 1)
                              .arg(cq_.total)
                              .arg((cqTimer_->remainingTime() + 999) / 1000, 2, 10, QChar('0')));
    else
      beaconLbl_->setText(QString("CQ %1/%2").arg(cq_.n).arg(cq_.total));
  }
  else if (beaconBtn_ && beaconBtn_->isChecked() && beaconTimer_->isActive())
  {
    const int s = (beaconTimer_->remainingTime() + 999) / 1000;
    beaconLbl_->setText(QString("Beacon in %1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0')));
  }
  else
    beaconLbl_->clear();
}

void MainWindow::showTxState()
{
  rxtxLbl_->setText(txBusy_ ? QStringLiteral("TX") : QStringLiteral("RX"));
  // White on green (RX), black on amber (RX, DCD busy), white on dark red (TX).
  const char *bg = txBusy_ ? "#b71c1c" : dcdBusy_ ? "#f9a825" : "#2e7d32";
  const char *fg = !txBusy_ && dcdBusy_ ? "#000000" : "#ffffff";
  rxtxLbl_->setStyleSheet(QString("QLabel { background:%1; color:%2; border-radius:2px; }").arg(bg, fg));
}

void MainWindow::onTxFinished()
{
  txGuard_->stop();
  txBusy_  = false;
  txEndMs_ = QDateTime::currentMSecsSinceEpoch();
  txSpans_ << qMakePair(txStartMs_, txEndMs_);
  if (txSpans_.size() > 20)
    txSpans_.removeFirst();
  showTxState();
  if (keyed_)
  {
    keyed_ = false;
    QMetaObject::invokeMethod(rig_, [this] { rig_->setPtt(false); });
  }
  resumeRx();
  updateRoom();
  refreshSendEnabled();
  if (await_.seq >= 0 && !await_.txDone)
  {
    await_.txDone = true; // our frame, SOUND or QRY is out: the reply window starts now
    replyTimer_->start(kReplyWindowMs + (fullDuplex() ? (int)rxDelayMs_ : 0));
    if (await_.frame)
      if (QsoView *v = peers_.value(await_.peer))
        v->setSent(await_.seq, QsoView::Waiting, QStringLiteral("waiting"));
  }
  // A CQ of a run: the next one after the listening time, or the run is over.
  if (out_.active && out_.onAir && out_.to == QLatin1String("CQ") && cq_.on)
  {
    if (cq_.n < cq_.total)
      cqTimer_->start(kCqGapMs);
    else
      stopCq(QStringLiteral("all sent"));
  }
  // A segment without ACKs (QST): the next after the gap, or the message is done.
  if (out_.active && out_.onAir)
  {
    out_.onAir = false;
    if (!out_.directed && out_.next < (int)out_.frames.size())
      contTimer_->start(1000 * std::clamp(QSettings().value("messages/qstGapS", kQstGapDefaultS).toInt(),
                                          kQstGapMinS, kQstGapMaxS));
    else if (!out_.directed)
      endMessage(QStringLiteral("sent"));
  }
  maybeQuit();
}

// Stop TX: end the transmission now, and send nothing more on our own: a run
// of CQs ends, the periodic beacon goes off, the send waiting at the gate and
// the ACK we owe are dropped, and the ACK wait is closed.
void MainWindow::stopTx()
{
  stopCq(QStringLiteral("Stop TX"));
  beaconBtn_->setChecked(false); // and no more beacons
  ackTimer_->stop();
  held_ = Held(); // nothing waiting at the channel gate either
  gateTimer_->stop();
  showWait(QString());
  endMessage(QStringLiteral("stopped")); // before endAwait, which would go on to the next segment
  if (await_.seq >= 0)
  {
    // The row would stay "sending" or "waiting": amber, so QRY and Resend work on it.
    if ((await_.frame || await_.qry) && peers_.contains(await_.peer))
      peers_.value(await_.peer)
          ->setSent(await_.seq, await_.frame ? QsoView::NoAck : QsoView::NoAnswer, QStringLiteral("stopped"));
    endAwait(QStringLiteral("stopped"));
  }
  if (txBusy_)
  {
    if (inhambu_)
      inhambu_->stop();
    else if (sink_)
      sink_->stop();
    onTxFinished();
  }
}

// The sink never reported the end of playback (e.g. a device error mid-play):
// abandon it and run the normal end-of-transmit path, so RX resumes and Send is
// re-enabled.
void MainWindow::onTxTimeout()
{
  if (!txBusy_)
    return;
  if (inhambu_)
    inhambu_->stop();
  else if (sink_)
    sink_->stop();
  onTxFinished();
  warn(inhambu_ ? "TX timed out: Inhambu did not report the end" : "TX timed out: playback did not finish");
}

// A frame we sent, as a Monitor row tagged "TX" (Es/N0 column); the caller
// adds the QSO or QST row. Does not touch the unread counts.
GuiFrame MainWindow::echoOutgoing(const QString &to, const QString &text, int seq, bool toAlias)
{
  GuiFrame f;
  f.ts        = utcNow();
  f.from      = myCall_;
  f.to        = to.toUpper();
  f.grid      = myGrid_;
  f.text      = text;
  f.seq       = seq;
  f.len       = (int)text.toUtf8().size();
  f.grade     = "TX";
  f.crc       = true;
  f.hasHeader = true;
  f.dstAlias  = toAlias;
  f.outgoing  = true;

  raw_->addFrame(f, toAlias ? f.to : QStringLiteral("directed")); // Monitor
  return f;
}

// Send a SOUND burst to `call` (operator's request only; never repeated
// automatically) and wait for the ACK: the reply window opens when our
// transmission ends (onTxFinished).
void MainWindow::ping(const QString &call_)
{
  const QString call = call_.trimmed().toUpper();
  uint32_t      v;
  if (call.isEmpty() || call == myCall_ || !callsign::pack(call.toLatin1().constData(), &v))
  {
    warn(QString("ping: '%1' is not a standard callsign other than yours").arg(call));
    return;
  }
  // Refused: say why (a double-click that does nothing looks like a fault).
  const QString what = held_.ping            ? QString("a ping to %1").arg(held_.to)
                       : held_.qry           ? QString("a QRY to %1").arg(held_.to)
                       : held_.req           ? QString("a request to %1").arg(held_.to)
                       : held_.to == "BEACON" ? QStringLiteral("the beacon")
                                             : QString("a message to %1").arg(held_.to);
  const QString why  = !txReady()          ? QStringLiteral("no audio output")
                       : myCall_.isEmpty() ? QStringLiteral("no callsign set (Config)")
                       : myGrid_.isEmpty() ? QStringLiteral("no locator set (Config)")
                       : txBusy_           ? QStringLiteral("transmitting")
                       : out_.active       ? QString("sending to %1").arg(out_.to)
                       : await_.seq >= 0   ? QString("waiting for the ACK from %1").arg(await_.peer)
                       : held_.valid       ? QString("%1 is waiting to send").arg(what)
                                           : QString();
  if (!why.isEmpty())
  {
    warn(QString("Ping %1 not sent: %2; try again").arg(call, why));
    return;
  }
  Held h;
  h.ping = true;
  h.to   = call;
  if (deferUntilClear(h))
    return; // sent when the channel gate opens
  const TxEngine::Result r = txEngine_->renderBurst(burstfield::TYPE_SOUND, myCall_, call, myGrid_, pingSeq_, 0);
  if (!r.error.isEmpty())
  {
    warn(r.error);
    return;
  }
  if (!startTx(r))
    return;
  logTxStart(QString("PING to %1 seq=%2").arg(call).arg(pingSeq_), gateWaitS_);
  await_      = Await();
  await_.peer = call;
  await_.seq  = pingSeq_;
  pingSeq_    = (pingSeq_ + 1) & 0xff;

  GuiBurst e;
  e.ts   = utcNow();
  e.type = QStringLiteral("SOUND");
  e.from = myCall_;
  e.to   = call;
  e.grid = myGrid_;
  e.seq  = await_.seq;
  echoBurst(e);
  if (debug_)
    qInfo().noquote() << QString("[%1] PING sent %2->%3 seq=%4").arg(e.ts, myCall_, call).arg(e.seq);
  refreshSendEnabled();
}

// "Did you copy up to `seq`?" to `call` (QRY, ep4v2 docs/ack-design.md rules
// 10-12): the operator's request only, through the channel gate; the reply
// window opens when our transmission ends. An ACK naming `seq` means copied; a
// REQ from `call` means missing (onReq resends); nothing, no answer.
void MainWindow::qry(const QString &call_, int seq)
{
  const QString call = call_.trimmed().toUpper();
  uint32_t      v;
  if (seq < 0 || call.isEmpty() || call == myCall_ || !callsign::pack(call.toLatin1().constData(), &v))
  {
    warn(QString("QRY: '%1' is not a station we sent a message to").arg(call));
    return;
  }
  if (txBusy_ || await_.seq >= 0 || out_.active || held_.valid || !txReady() || myCall_.isEmpty() ||
      myGrid_.isEmpty())
  {
    warn(QString("QRY to %1: another send is in progress or waiting; try again").arg(call));
    return;
  }
  Held h;
  h.qry   = true;
  h.to    = call;
  h.first = seq;
  if (deferUntilClear(h))
    return; // sent when the channel gate opens
  const TxEngine::Result r = txEngine_->renderBurst(burstfield::TYPE_QRY, myCall_, call, myGrid_, seq, 0);
  if (!r.error.isEmpty())
  {
    warn(r.error);
    return;
  }
  if (!startTx(r))
    return;
  logTxStart(QString("QRY to %1 seq=%2").arg(call).arg(seq), gateWaitS_);
  await_      = Await();
  await_.peer = call;
  await_.seq  = seq & 0xff;
  await_.qry  = true;

  GuiBurst e;
  e.ts   = utcNow();
  e.type = QStringLiteral("QRY");
  e.from = myCall_;
  e.to   = call;
  e.grid = myGrid_;
  e.seq  = await_.seq;
  echoBurst(e);
  e.outgoing = true; // as echoBurst marks its copy: the pane shows it as sent
  e.crc      = true;
  if (QsoView *qv = peers_.value(call))
    qv->setSent(await_.seq, QsoView::Asking, QStringLiteral("asking"), &e);
  if (debug_)
    qInfo().noquote() << QString("[%1] QRY sent %2->%3 seq=%4").arg(e.ts, myCall_, call).arg(e.seq);
  refreshSendEnabled();
}

void MainWindow::onBurst(const GuiBurst &in)
{
  GuiBurst b = in;
  // In the reply window every burst, decoded or not, is checked against the ACK
  // we expect: its callsigns, type and sequence number are known; the report
  // and the peer's grid are not (the verified decode). It can succeed where the
  // blind decode failed the CRC.
  bool verified = false;
  if (await_.seq >= 0 && !b.llrs.isEmpty())
  {
    burstfield::Field want{burstfield::TYPE_ACK, 0, 0, (uint8_t)await_.seq, 0, 0};
    int8_t            known[burst::INFO_BITS];
    uint8_t           info[burst::INFO_BYTES];
    if (callsign::pack(await_.peer.toLatin1().constData(), &want.src) &&
        callsign::pack(myCall_.toLatin1().constData(), &want.dst))
    {
      burstfield::known_bits(want, false, known);
      verified = burst::decode(b.llrs.constData(), b.scale, info, nullptr, known);
      if (verified)
      {
        if (!b.crc) // the fields come from the verified decode
        {
          char grid[7];
          b.type = QStringLiteral("ACK");
          b.from = await_.peer;
          b.to   = myCall_;
          b.seq  = await_.seq;
          b.grid = locator::unpack(burstfield::unpack(info).grid, grid) ? QString(grid) : QStringLiteral("??????");
        }
        b.report  = burstfield::unpack(info).report;
        b.matched = QString("%1 seq %2").arg(await_.frame ? "frame" : await_.qry ? "QRY" : "PING").arg(await_.seq);
      }
    }
  }
  // Not the ACK we expected: a PING or QRY to us whose CRC failed can still be
  // decoded with our callsign known.
  const bool toUs = !b.crc && !verified && decodeToUs(b);
  if (debug_)
  {
    const QString meas = QString("sync %1 · Es/N0 %2 dB · Viterbi %3 · decoded %4 s after the end")
                             .arg(b.sync, 0, 'f', 2)
                             .arg(b.esn0, 0, 'f', 1)
                             .arg(b.vit, 0, 'f', 3)
                             .arg(b.latency, 0, 'f', 2);
    if (b.crc || verified || toUs)
      qInfo().noquote() << QString("[%1] burst %2 %3->%4 seq=%5 grid=%6%7%8   (%9)")
                               .arg(b.ts, b.type == "SOUND" ? QStringLiteral("PING") : b.type, b.from, b.to)
                               .arg(b.seq)
                               .arg(b.grid, b.report >= 0 ? " report=" + TraceView::reportText(b.report) : QString(),
                                    b.crc    ? QString()
                                    : toUs   ? QStringLiteral(" (known-bit decode)")
                                             : QStringLiteral(" (verified decode)"),
                                    meas);
    else
      qInfo().noquote() << QString("[%1] burst CRC fail   (%2)").arg(b.ts, meas);
  }
  if (verified)
  {
    // The QSO table: the frame's ACK, or the answer to a QRY (copied), shown
    // as its report (their Es/N0 of our frame), with ≤ or ≥ at the ends of
    // its range.
    if ((await_.frame || await_.qry) && peers_.contains(await_.peer))
    {
      const QString rep = QString::asprintf("%3.1f dB", burstfield::report_db((uint8_t)b.report));
      peers_.value(await_.peer)
          ->setSent(await_.seq, await_.qry ? QsoView::Copied : QsoView::Acked,
                    b.report <= 0                       ? "≤" + rep
                    : b.report >= burstfield::REPORT_MAX ? "≥" + rep
                                                         : rep,
                    &b);
    }
    endAwait(QString("%1ACK from %2 · report %3 (their Es/N0) · here %4 dB")
                 .arg(await_.qry ? "copied: " : "", await_.peer, TraceView::reportText(b.report))
                 .arg(b.esn0, 0, 'f', 1),
             true);
  }
  // A burst that failed the CRC (and was neither the ACK we expected nor a PING
  // or QRY to us) has no fields to show; as with frames, it is decoder detail
  // for --debug.
  if (!b.crc && !verified && !toUs)
    return;
  if (b.from.toUpper() != myCall_)
    b.collision = collisionWith(b.latency, kBurstS);
  else if (fullDuplex() && !myCall_.isEmpty())
    b.echo = echoOf(b.latency);
  if (!b.collision.isEmpty())
  {
    const QString line = QString("collision: %1 from %2 was on the air during our transmission %3")
                             .arg(b.type == "SOUND" ? QStringLiteral("PING") : b.type, b.from, b.collision);
    if (diag::on())
      diag::line(line);
    if (debug_)
      qInfo().noquote() << QString("[%1] %2").arg(b.ts, line);
  }

  const bool toMe = !myCall_.isEmpty() && b.to.toUpper() == myCall_;
  raw_->addBurst(b, QStringLiteral("directed"), toMe ? b.from : QString());
  // A PING or QRY between two other stations: hold my transmissions over its
  // answer.
  if ((b.type == "SOUND" || b.type == "QRY") && !toMe && b.from.toUpper() != myCall_)
    startHold(b.to.toUpper() + "'s answer", b.latency, kHoldMs);
  // A run of CQs ends on a burst to us (a ping, say) or between two other
  // stations (the frequency is in use).
  if (b.from.toUpper() != myCall_)
    stopCq(QString("%1 from %2 to %3")
               .arg(b.type == "SOUND" ? QStringLiteral("PING") : b.type, b.from.toUpper(), b.to.toUpper()));
  if (trace_)
    trace_->addBurst(b);
  bumpUnread(0);

  if (toMe && b.type == "REQ")
  {
    // The answer to our QRY: missing; onReq resends what it asks for.
    if (await_.qry && b.from.toUpper() == await_.peer)
    {
      if (QsoView *v = peers_.value(await_.peer))
        v->setSent(await_.seq, QsoView::Missing, QStringLiteral("missing, resending"), &b);
      endAwait(QString("missing: REQ base=%1 mask=%2").arg(b.base).arg(b.mask, 8, 16, QChar('0')));
    }
    onReq(b);
    return;
  }
  if (toMe && b.type == "QRY")
  {
    answerQry(b);
    return;
  }
  if (toMe && b.type == "SOUND")
  {
    if (!QSettings().value("link/answerPings", true).toBool()) // Config, Messages
    {
      if (debug_)
        qInfo().noquote() << QString("[%1] PING from %2 not answered: Answer pings is off").arg(b.ts, b.from);
      return;
    }
    // The ACK starts kAckDelayMs after the SOUND ended; the decode has already
    // taken `latency` of that.
    ackOut_.to     = b.from;
    ackOut_.seq    = b.seq;
    ackOut_.report = burstfield::report_code(b.esn0);
    ackOut_.frame  = false;
    ackTimer_->start(std::max(0, kAckDelayMs - (int)std::lround(b.latency * 1000.0)));
  }
}

// A burst whose CRC failed, tried as a PING (SOUND) or QRY to us with the
// known-bit decode: our callsign, the type, the report (0) and the spare bits
// are known, and the source when it is a station we have a QSO tab for. The
// stations we are talking to are tried first, then any sender. The sequence
// number and the grid come from the decode. Each try passes noise with the
// CRC's 1 in 65,536, as a blind decode does. On success the burst's fields are
// filled in and knownToUs is set.
bool MainWindow::decodeToUs(GuiBurst &b)
{
  uint32_t me = 0;
  if (b.llrs.size() != burst::CODED_BITS || myCall_.isEmpty() ||
      !callsign::pack(myCall_.toLatin1().constData(), &me))
    return false;
  QStringList peers = peers_.keys();
  peers.sort();
  int8_t  known[burst::INFO_BITS];
  uint8_t info[burst::INFO_BYTES];
  auto    attempt = [&](uint8_t type, bool srcKnown, uint32_t src) {
    burstfield::known_bits_to(type, me, srcKnown, src, known);
    return burst::decode(b.llrs.constData(), b.scale, info, nullptr, known);
  };
  bool ok = false;
  for (const QString &p : peers)
  {
    uint32_t src = 0;
    if (!callsign::pack(p.toLatin1().constData(), &src))
      continue;
    if ((ok = attempt(burstfield::TYPE_QRY, true, src) || attempt(burstfield::TYPE_SOUND, true, src)))
      break;
  }
  if (!ok)
    ok = attempt(burstfield::TYPE_QRY, false, 0) || attempt(burstfield::TYPE_SOUND, false, 0);
  if (!ok)
    return false;
  const burstfield::Field f = burstfield::unpack(info);
  char                    src[addr::STR_MAX], dst[addr::STR_MAX], grid[7];
  callsign::unpack(f.src, src);
  callsign::unpack(f.dst, dst);
  b.type      = f.type == burstfield::TYPE_QRY ? QStringLiteral("QRY") : QStringLiteral("SOUND");
  b.from      = src;
  b.to        = dst;
  b.seq       = f.seq;
  b.grid      = locator::unpack(f.grid, grid) ? QString(grid) : QStringLiteral("??????");
  b.knownToUs = true;
  return true;
}

// The answer to a frame or SOUND burst addressed to us (scheduled by onFrame or
// onBurst): an ACK with its sequence number and the Es/N0 we received it at.
void MainWindow::sendAck()
{
  const QString ts   = utcNow();
  const QString what = ackOut_.frame ? QStringLiteral("ACK to %1 not sent") : QStringLiteral("PING from %1 not answered");
  if (txBusy_ || !txReady() || myGrid_.isEmpty())
  {
    warn(what.arg(ackOut_.to) + (txBusy_      ? QStringLiteral(": already transmitting")
                                 : !txReady() ? QStringLiteral(": no audio output")
                                              : QStringLiteral(": no locator set")));
    maybeQuit();
    return;
  }
  if (ackOut_.mask) // a QRY answered "missing": a REQ for the frames
  {
    Held h;
    h.to    = ackOut_.to;
    h.first = ackOut_.first;
    h.mask  = ackOut_.mask;
    sendReq(h);
    ackOut_.mask = 0;
    return;
  }
  const TxEngine::Result r =
      txEngine_->renderBurst(burstfield::TYPE_ACK, myCall_, ackOut_.to, myGrid_, ackOut_.seq, ackOut_.report);
  if (!r.error.isEmpty())
  {
    warn(r.error);
    maybeQuit();
    return;
  }
  if (!startTx(r))
  {
    maybeQuit();
    return;
  }
  logTxStart(QString("ACK to %1 seq=%2").arg(ackOut_.to).arg(ackOut_.seq), 0);
  GuiBurst e;
  e.ts     = ts;
  e.type   = QStringLiteral("ACK");
  e.from   = myCall_;
  e.to     = ackOut_.to;
  e.grid   = myGrid_;
  e.seq    = ackOut_.seq;
  e.report = ackOut_.report;
  echoBurst(e);
  if (debug_)
    qInfo().noquote() << QString("[%1] ACK sent %2->%3 seq=%4 report=%5")
                             .arg(ts, myCall_, e.to)
                             .arg(e.seq)
                             .arg(TraceView::reportText(e.report));
}

// A QRY to us, "did you copy up to N?" (ep4v2 docs/ack-design.md rule 11):
// at kAckDelayMs after it, an ACK naming N when we have N and every number
// below it that we know was sent; otherwise a REQ for the missing ones. Not
// answered when "Answer pings" is off, as a PING is not.
void MainWindow::answerQry(const GuiBurst &b)
{
  const QString from = b.from.toUpper();
  if (!QSettings().value("link/answerPings", true).toBool())
  {
    if (debug_)
      qInfo().noquote() << QString("[%1] QRY from %2 not answered: Answer pings is off").arg(b.ts, from);
    return;
  }
  QsoView  *v  = peers_.value(from);
  RxStream *st = v ? v->stream(from) : nullptr;
  qint64    first;
  uint32_t  mask;
  if (st)
    mask = st->qryMissing(b.seq, &first);
  else // nothing heard from it: N itself is missing
  {
    first = b.seq;
    mask  = 1u << 31;
  }
  ackOut_.to     = from;
  ackOut_.seq    = b.seq;
  ackOut_.report = burstfield::report_code(b.esn0);
  ackOut_.frame  = false;
  ackOut_.first  = first;
  ackOut_.mask   = mask;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (st && mask)
    st->markRequested(first, mask, now);
  if (v && st && mask)
    v->addMissing(from, first, mask, now);
  if (debug_)
    qInfo().noquote() << (mask ? QString("[%1] QRY from %2 seq=%3: missing base=%4 mask=%5")
                                     .arg(b.ts, from)
                                     .arg(b.seq)
                                     .arg(RxStream::wire(first))
                                     .arg(mask, 8, 16, QChar('0'))
                               : QString("[%1] QRY from %2 seq=%3: copied").arg(b.ts, from).arg(b.seq));
  ackTimer_->start(std::max(0, kAckDelayMs - (int)std::lround(b.latency * 1000.0)));
}

// Close the reply window of the frame or ping waiting for its ACK. A frame of
// our message (out_) goes on to the next segment.
void MainWindow::endAwait(const QString &debug, bool acked)
{
  if (await_.seq < 0)
    return;
  replyTimer_->stop();
  if (debug_)
    qInfo().noquote() << QString("[%1] %2 %3->%4 seq=%5: %6")
                             .arg(utcNow(), await_.frame ? "FRAME" : await_.qry ? "QRY" : "PING", myCall_, await_.peer)
                             .arg(await_.seq)
                             .arg(debug);
  const bool frame = await_.frame;
  const bool ping  = !await_.frame && !await_.qry;
  await_           = Await();
  refreshSendEnabled();
  // A ping is started from the Monitor (a double-click on a BEACON row, or
  // the row's menu), which selected that row and stopped the following: with
  // its ACK or its timeout the Monitor follows new rows again.
  if (ping)
    raw_->follow();
  if (frame)
    segmentEnded(acked);
  maybeQuit();
}

// The reply window closed without the ACK: a ping ends there; a frame's row
// turns "no ACK" and a QRY's "no answer" (not sent again by itself); endAwait
// goes on to the next segment.
void MainWindow::onReplyTimeout()
{
  if (await_.seq < 0)
    return;
  // Full duplex: our echo has not come back yet, so neither could the reply;
  // wait for it, up to kEchoMaxMs after our transmission (echoOf moves the end).
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (fullDuplex() && echoTxEndMs_ != txEndMs_ && now < txEndMs_ + kEchoMaxMs)
  {
    replyTimer_->start((int)(txEndMs_ + kEchoMaxMs - now));
    return;
  }
  if ((await_.frame || await_.qry) && peers_.contains(await_.peer))
    peers_.value(await_.peer)
        ->setSent(await_.seq, await_.frame ? QsoView::NoAck : QsoView::NoAnswer,
                  await_.frame ? QStringLiteral("no ACK") : QStringLiteral("no answer"));
  endAwait(await_.frame ? QStringLiteral("no ACK") : QStringLiteral("no answer"));
}

// A burst we sent, as a Monitor row (no receive measurements).
void MainWindow::echoBurst(const GuiBurst &in)
{
  GuiBurst b = in;
  b.outgoing = true;
  b.crc      = true;
  raw_->addBurst(b, QStringLiteral("directed"));
}
