// Author: Edson Pereira (PY2SDR).
// MainWindow -- the macuco operator window. Left: the frequency display, the
// audio level, the waterfall controls and the waterfall. Right: the control
// bar, the traffic tabs (Monitor, QSO, QST, TLM, Trace) with unread counts,
// and the compose area in the QSO tab (a control row over a multi-line editor,
// under a splitter). Received frames are routed to the tabs by destination.
// The rig is keyed by VOX, or by CAT, RTS or DTR through Rig; Inhambu keys
// itself. Supervisory bursts (ep4v2 docs/ack-design.md): a frame to a
// callsign waits for its ACK and is not sent again without one (the operator
// asks with a QRY or resends); a frame addressed to us is always answered
// with an ACK. A ping (a double-click on a BEACON row, or a row's menu) sends
// a SOUND burst and waits for the ACK; a SOUND addressed to us is answered
// unless "Answer pings" is off. The frames under the tabs show a warning, a
// run of CQs or the beacon time, and the name (or an SOS alert).
#ifndef MACUCO_MAINWINDOW_H
#define MACUCO_MAINWINDOW_H

#include <QElapsedTimer>
#include <QHash>
#include <QMainWindow>
#include <QVector>
#include <functional>
#include <vector>
#include "decoderengine.h"
#include "rig.h"
#include "txengine.h"

QT_BEGIN_NAMESPACE
class QThread;
class QTabWidget;
class QProgressBar;
class QLineEdit;
class QPlainTextEdit;
class QLabel;
class QTimer;
class QWidget;
class QPushButton;
class QCheckBox;
class QCloseEvent;
QT_END_NAMESPACE
class AudioSource;
class AudioSink;
class SpectrumEngine;
class WaterfallWidget;
class FrameView;
class FreqDisplay;
class InhambuTx;
class LevelDisplay;
class PskReporter;
class QsoView;
class QstView;
class TlmView;
class TraceView;

class MainWindow : public QMainWindow
{
  Q_OBJECT
public:
  MainWindow(AudioSource *src, AudioSink *sink, const QString &call, const QString &grid,
             bool quitOnEof, bool trace, bool debug, QWidget *parent = nullptr);
  ~MainWindow() override;

  void startReceive();             // start the audio source (after any startup ping)
  void ping(const QString &call);  // send a SOUND burst to `call` and wait for its ACK
  void sendTo(const QString &call, const QString &text); // a message, as Send does (tests: --send)
  // Tests (--control): one operator command per line -- "send CALL TEXT",
  // "qst TEXT", "ping CALL", "request CALL [qst]" (as a click on a missing-
  // frames marker), "resend CALL", "qry CALL", "cq" (as the CQ button) and
  // "quit".
  void control(const QString &line);
  // Run `f` now, or with Inhambu once the rig has given the dial frequency (or
  // has failed to open): the startup --send and --ping, which Inhambu cannot
  // transmit before.
  void whenRigReady(std::function<void()> f);
  // The audio given on the command line (--stdin, --tx-file) is kept when the
  // Config window changes the audio choice; the new choice applies next start.
  // --tx-file also keeps transmissions in the file when Inhambu is chosen. Sets
  // up the transmitter (applyTxOutput), so main() calls it before any send.
  void setAudioFixed(bool input, bool output);
  // --no-tx-wait (tests): a send waits for the carrier detect and the TX hold
  // only, without the 2 s clear time and the random wait.
  void setTxWait(bool on) { txWait_ = on; }

protected:
  void closeEvent(QCloseEvent *e) override;

private slots:
  void onFrame(const GuiFrame &in);
  void onBurst(const GuiBurst &b);
  void onEnded();
  void onTabChanged(int idx);
  void onReplyRequested(const QString &call); // double-click an answerable row
  void onSend();
  void setCq(bool on); // the CQ button (checkable) and F2: start or cancel a run of CQs
  void nextCq();       // cqTimer_: the next CQ of the run
  void sendBeacon(); // the beacon's timer: a BEACON (Config) once the channel is clear
  void sendQst();    // F4: transmit a QST bulletin (the last one kept; no default)
  void onTxFinished();
  void onTxTimeout(); // watchdog: playback never reported finishing

private:
  struct Held;   // a send waiting at the channel gate (below)
  struct OutMsg; // the message being sent (below)
  QWidget   *buildLeftPanel();
  QWidget   *buildTraffic();
  QWidget   *buildCompose();
  QWidget   *buildMonitorFilter();
  QWidget   *buildFreqBar();               // frequency display, over the spectrogram
  QWidget   *buildControlBar();            // CQ, QST, BEACON, Config, over the tabs
  void       bumpUnread(int tabIndex);
  QsoView   *qsoPeer(const QString &call);
  void       triggerSos(const GuiFrame &f);
  void       clearSos();
  // A frame we sent, as a Monitor row; returned for the caller's QSO or QST row.
  GuiFrame   echoOutgoing(const QString &to, const QString &text, int seq, bool toAlias);
  bool       transmit(const QString &to, const QString &text);      // shared send core
  bool       startTx(const TxEngine::Result &r);                     // to Inhambu or playAudio
  bool       playAudio(const std::vector<float> &audio);            // pause RX, play, mark busy
  void       applyTxOutput();             // Inhambu or the audio output, from the settings
  bool       txReady() const              // something to transmit with
  {
    return inhambu_ || sink_;
  }
  void       sendAck();                   // the scheduled answer to a frame, SOUND or QRY burst (ackOut_)
  void       qry(const QString &call, int seq); // "did you copy up to seq?" (QRY), the operator's request
  void       answerQry(const GuiBurst &b);  // a QRY to us: schedule the ACK or REQ that answers it
  bool       decodeToUs(GuiBurst &b);       // a PING or QRY to us whose CRC failed: known-bit decode
  void       onReplyTimeout();            // the reply window closed: no ACK, or no answer to a PING or QRY
  // Close the reply window (`debug` for --debug); a segment of our message goes
  // on to the next (segmentEnded).
  void       endAwait(const QString &debug, bool acked = false);
  void       echoBurst(const GuiBurst &b); // a burst we sent: Monitor row
  // Sequence numbers (ep4v2 docs/segments-design.md): one 8-bit counter per
  // destination (a callsign, or QST, CQ, ...), saved and never reset; takes n
  // consecutive numbers and returns the first.
  int        takeSeq(const QString &dest, int n);
  // The message being sent, segment by segment (out_).
  bool       sendSegment();               // the next segment, now; false: not sent (message ended)
  void       continueMessage();           // the next segment once the channel allows (contTimer_)
  void       segmentEnded(bool acked);    // a directed segment's ACK came or did not
  void       endMessage(const QString &result); // out_ is over: a --debug line, out_ cleared
  void       checkEnds();                 // QSTs whose last segment never came (endTimer_)
  // Ask `from` for missing frames from the unwrapped number `first` (a marker's;
  // RxStream::kNone: the first missing), of its frames to us or (qst) its QSTs.
  void       request(const QString &from, bool qst, qint64 first);
  void       sendReq(const Held &h);   // the REQ, once the gate opens
  void       onReq(const GuiBurst &b); // a REQ to us: resend what it asks for
  void       resendQst();                 // qstMergeTimer_: the QST frames asked for
  void       startResend(const OutMsg &m); // through the gate, then as a message
  void       maybeQuit();                 // --quit-on-eof: quit once nothing is pending
  void       startDiag();                 // --diag: the GUI thread's delay and the CPU, in the log
  void       cannedSend(const QString &to, const QString &text);    // F4's QST: a gated send to a to-all alias
  QString    beaconText() const;                                    // Config's power/antenna -> PWR:/ANT: fields
  void       refreshSendEnabled();
  void       updateRoom();                // bytes left in the message, in the control row
  QString    composeTo() const;           // To as a standard callsign other than ours, or SOS; else empty
  void       printDebug(const GuiFrame &f); // --debug terminal line
  void       warn(const QString &msg);    // a problem to report: on the terminal, and 10 s in the left frame
  void       zoomFont(int step);          // Ctrl+ / Ctrl-: the text views' and compose font size
  void       resetFontZoom();             // Ctrl+0
  void       applyZoomDelta(int deltaPts);
  void       applyTheme(bool dark);       // dark or light palette and frame colors, saved
  void       showAbout();                 // the About window (help pages)
  void       stopTx();                    // end the transmission; no ACK, ACK wait, beacon or CQ run after it
  void       openConfig(int tab = 0);     // the Config window (ConfigDialog::Tab), then apply what changed
  void       setBeacon(bool on);          // F3 / BEACON: a beacon now and every beacon/intervalMin minutes
  void       setStation(const QString &call, const QString &grid);
  void       resendTo(const QString &to, const QList<int> &seqs); // our frames not confirmed, again
  void       connectSource();             // src_ to the decoder and the waterfall
  void       replaceSource(AudioSource *s); // stop and delete the old input, start `s`
  void       replaceSink(AudioSink *s);     // the same for the output
  void       openRig();                   // (re)open the rig from the settings, on its thread
  void       onRigOpened(bool ok, const QString &message);
  void       onTuneStep(double deltaHz);  // the wheel over the frequency display
  void       tuneTo(double hz);           // set the dial (the rig, or the Dummy's kept frequency)
  void       freqMenu(const QPoint &pos); // a click on the frequency display
  void       applyLevel(int db);          // the transmit level to the sink, saved
  void       showTxState();               // RX (green; amber while the DCD is busy) or TX (dark red)
  void       updateClock();               // the UTC date and time, and the left frame (warning, CQ run, next beacon)
  QString    sideLabelStyle(const QString &color = QString()) const; // those labels' background
  bool       pttNeeded() const;           // a rig keys by CAT, RTS or DTR (not with --tx-file)
  // TX hold (ack-design rule 9): after a frame or PING between two other
  // stations, my transmissions wait until its ACK window has closed.
  // why: what is waited for ("W1ABC's ACK"); ms: the hold after the frame ended.
  void       startHold(const QString &why, double latency, int ms);
  int        holdLeftMs() const;
  // The channel gate (ep4v2 docs/segments-design.md, "Carrier detect"): a
  // message, CQ, QST, beacon or PING waits in held_ until the DCD, the TX hold
  // and our own transmissions have been clear for kClearMs, then a random wait,
  // and goes out if all is still clear. ACKs and the next segments do not come here.
  bool       deferUntilClear(const Held &h); // true: queued (h.valid is set here)
  void       gateTick();                  // held_: check the channel, send when the gate opens
  QString    txBlocker() const;           // why nothing may be sent now; empty: clear
  qint64     clearSinceMs() const;        // epoch ms since the channel has been clear
  void       showWait(const QString &state); // why a held send waits (Send's tooltip)
  void       onDcd(bool busy, bool burst);
  // A transmission starts: --diag and --debug lines with the DCD state and the
  // time it waited; a span kept for marking collisions.
  void       logTxStart(const QString &what, double waitedS);
  QString    collisionWith(double latencyS, double lengthS) const; // our TX it overlapped, or empty
  // Receive while transmitting (Config, General; docs/full-duplex-design.md).
  bool       fullDuplex() const;
  void       setTitle();                  // the window title: callsign and profile
  // Our own frame or burst heard back, decoded `latencyS` after its end: the
  // transmission it came from and how much later ("our transmission
  // 14:32:10–14:32:24, heard 3.4 s later"), and the delay kept in rxDelayMs_;
  // empty if none of our recent transmissions matches.
  QString    echoOf(double latencyS);
  void       pauseRx();                   // stop the receive audio for a transmission, unless full duplex
  void       resumeRx();                  // start it again if pauseRx stopped it
  void       applyReporting();            // start, update or stop PSK Reporter from the settings
  void       applyBeaconInterval();       // BEACON enabled unless the interval is Off; restart its timer
  void       reportSpot(const GuiFrame &f); // a decoded CQ to PSK Reporter
  bool       eventFilter(QObject *obj, QEvent *ev) override; // name click: About; SOS click: clear; Enter: send

  // Right: traffic.
  QTabWidget                   *tabs_;
  FrameView                    *raw_;   // the Monitor
  TraceView                    *trace_ = nullptr; // the decoder Trace
  QTabWidget                   *qsoTabs_;
  QHash<QString, QsoView *>     peers_;
  QstView                      *qstView_ = nullptr; // the QST tab
  TlmView                      *tlmView_ = nullptr; // the TLM tab
  QVector<int>                  unread_;
  QStringList                   tabBase_;

  // Left: spectrogram.
  WaterfallWidget *waterfall_;
  FreqDisplay     *freqLbl_ = nullptr; // dial frequency; the wheel tunes the rig
  LevelDisplay    *levelLbl_ = nullptr; // transmit level; the wheel sets it
  QLabel          *rxtxLbl_   = nullptr; // RX (green; amber: DCD busy) or TX (dark red), over levelLbl_
  QLabel          *dateLbl_   = nullptr; // UTC date, over clockLbl_
  QLabel          *clockLbl_  = nullptr; // UTC time
  QLabel          *beaconLbl_ = nullptr; // under the tabs: a warning for 10 s (warn), else a run of CQs, else the time to the next beacon while BEACON is on, else blank
  QString          warnText_;            // the last warning, shown in beaconLbl_ until warnUntilMs_
  qint64           warnUntilMs_ = 0;     // epoch ms

  // The bars over the two sides, made the same height so the spectrogram
  // controls and the tabs start on one line.
  QWidget *freqBar_ = nullptr;
  QWidget *ctlBar_  = nullptr;
  QPushButton *themeBtn_ = nullptr; // toggles the dark and light themes
  bool         dark_     = false;
  QPushButton *mineBtn_  = nullptr; // the Monitor view named after my callsign
  QPushButton *beaconBtn_    = nullptr; // checkable: the periodic beacon is on
  // Auto CQ: CQ (F2) sends ConfigDialog::cqCount() CQs, each kCqGapMs after the
  // previous one ended (through the channel gate). A frame or burst to us,
  // Stop TX, any other send of ours, BEACON, traffic between two other
  // stations, or CQ again stops the run (stopCq).
  struct CqRun
  {
    bool on    = false;
    int  n     = 0; // the CQ being sent (1-based); the next one while cqTimer_ runs
    int  total = 0;
  } cq_;
  QPushButton *cqBtn_   = nullptr; // checkable: a run of CQs is under way
  QTimer      *cqTimer_ = nullptr; // single-shot: the next CQ of the run
  void         stopCq(const QString &why);
  QString      cqText() const; // Config's CQ text, else the built-in one
  QTimer      *beaconTimer_  = nullptr; // repeating, the beacon interval
  QTimer      *beaconRetry_  = nullptr; // single-shot: try again while the channel is busy

  PskReporter *psk_ = nullptr; // set when reporting is on (Config) and allowed

  // TX hold. holdUntilMs_: epoch ms when the ACK window of the last frame or
  // PING between two other stations closes; holdWhy_: what is waited for
  // ("W1ABC's ACK"). The channel gate (held_, below) waits for it.
  qint64  holdUntilMs_ = 0;
  QString holdWhy_;
  // The send waiting at the channel gate (one at a time), and the gate.
  struct Held
  {
    bool     valid   = false;
    bool     ping    = false;
    bool     qry     = false; // a QRY to `to` for our frame number `first`
    bool     req     = false; // a REQ to `to`: `first` (unwrapped), `mask`, `qst`
    bool     resend  = false; // pendingResend_ to `to`
    QString  to, text;
    qint64   first   = 0;
    uint32_t mask    = 0;
    bool     qst     = false;
    qint64   sinceMs = 0; // epoch ms it was asked for
  } held_;
  QTimer *gateTimer_  = nullptr; // repeating while held_ is valid
  qint64  keyAtMs_    = 0;       // epoch ms the random wait ends; 0: not drawn yet
  bool    gatePassed_ = false;   // the gate opened: transmit()/ping() send instead of queueing
  bool    txWait_     = true;    // false (--no-tx-wait): no clear time, no random wait
  QString gateState_;            // why held_ waits, for the Send button's tooltip
  double  gateWaitS_  = 0;       // how long the send that just passed the gate waited
  bool         inputFixed_  = false;

  // Rig control (Hamlib), on its own thread.
  QThread      *rigThread_ = nullptr;
  Rig          *rig_       = nullptr;
  RigSettings   rigSet_;
  bool          rigOpen_   = false;
  std::function<void()> rigReady_;  // waiting for the first frequency (whenRigReady)
  bool          keyed_     = false;   // PTT is on
  QTimer       *tuneTimer_ = nullptr; // single-shot: sends the newest wheel frequency
  QElapsedTimer lastTune_;            // rig readings are ignored just after a wheel step
  bool         outputFixed_ = false;

  // Compose / transmit.
  QLabel         *txLbl_     = nullptr;
  QLineEdit      *toEdit_    = nullptr;
  QPlainTextEdit *msgEdit_   = nullptr; // Enter sends, Shift+Enter starts a new line
  QLabel         *roomLbl_   = nullptr; // bytes left (QST: bytes and frames)
  QPushButton    *sendBtn_   = nullptr;
  AudioSink      *sink_      = nullptr;
  InhambuTx      *inhambu_   = nullptr; // the serial transmitter, when chosen (then sink_ is unused)
  TxEngine       *txEngine_  = nullptr;
  bool            txBusy_    = false;
  QTimer         *txGuard_   = nullptr; // single-shot: audio length + margin
  int             pingSeq_   = 0;       // the PING (SOUND) counter, 8 bits, not saved
  // The message being sent, segment by segment, one at a time: a directed
  // segment waits for its ACK (await_); QST segments go with the gap between.
  struct OutFrame
  {
    int         seq = 0;
    uint8_t     seg = 0; // frame::seg_byte
    std::string payload;
  };
  struct OutMsg
  {
    bool                  active   = false;
    QString               to;               // upper case
    bool                  directed = false; // to a standard callsign: ACKed
    bool                  resend   = false; // frames asked for by a REQ
    std::vector<OutFrame> frames;           // in the order sent
    int                   next     = 0;     // the frame to send next
    int                      noAckRun = 0;     // segments in a row without an ACK
    QVector<int>             noAck;            // segments sent without an ACK
    bool                     onAir    = false; // a segment is being transmitted
  } out_;
  QTimer *contTimer_ = nullptr; // single-shot: the next segment (after the ACK, or the QST gap)
  // Requests (ep4v2 docs/segments-design.md, "Requests"). The last kKeepFrames
  // frames sent to each station, for resends; a resend waiting at the gate; the
  // QST numbers asked for, resent together when qstMergeTimer_ fires.
  QHash<QString, std::vector<OutFrame>> sentKeep_;
  OutMsg                                pendingResend_;
  QSet<int>                             qstAsked_; // wire numbers
  QTimer                               *qstMergeTimer_ = nullptr;
  QTimer *endTimer_  = nullptr; // repeating: checkEnds

  // The transmission waiting for its ACK (stop-and-wait): a SOUND burst or a
  // frame to a callsign, sent to `peer` with `seq`. The reply window opens when
  // our transmission ends and lasts kReplyWindowMs. A frame without an ACK is
  // not confirmed; it is not sent again by itself.
  struct Await
  {
    QString peer, text;
    int     seq        = -1; // -1: nothing waiting
    uint8_t seg        = 0;  // a frame's segment byte
    bool    frame      = false;
    bool    qry        = false; // a QRY: seq is the frame asked about
    bool    txDone     = false;
  } await_;
  QTimer *replyTimer_  = nullptr;
  // Carrier detect (ep4v2 rx::Dcd): an EP4 frame or burst is being received.
  bool    dcdBusy_     = false;
  qint64  dcdClearMs_  = 0;  // epoch ms the DCD last went clear
  qint64  startMs_     = 0;  // epoch ms the window was made: the channel is unknown before
  qint64  txEndMs_     = 0;  // epoch ms our last transmission ended
  qint64  txStartMs_   = 0;  // epoch ms the current or last transmission started
  QList<QPair<qint64, qint64>> txSpans_; // our recent transmissions (start, end), for collisions and echoes
  bool    rxPaused_   = false; // the receive audio is stopped for our transmission
  qint64  rxDelayMs_  = 0;     // the receive path's delay, from our last echo (full duplex)
  qint64  echoTxEndMs_ = 0;    // the end of the transmission our last echo came from
  // The ACK we owe: to `to`, for its frame or burst `seq`, with report code `report`.
  struct AckOut
  {
    QString to;
    int      seq = 0, report = 0;
    bool     frame = false;
    qint64   first = 0; // a QRY answered "missing": the REQ's first number (unwrapped)
    uint32_t mask  = 0; //   and its mask; 0: the answer is an ACK
  } ackOut_;
  QTimer *ackTimer_ = nullptr;
  bool eof_      = false; // the --stdin stream has ended
  int  fontZoom_ = 0;     // points added to the text views' and compose fonts (Ctrl +/-/0)

  // Engine / plumbing.
  AudioSource    *src_;
  DecoderEngine  *engine_;
  QThread        *engineThread_;
  SpectrumEngine *spectrum_;       // waterfall FFT, on its own thread so decoding
  QThread        *spectrumThread_; // never holds up the display
  QString         myCall_;
  QString         myGrid_;
  bool            quitOnEof_;
  bool            traceEnabled_ = false;
  bool            debug_        = false;   // --debug: decoder detail on the terminal
  QLabel         *nameLbl_      = nullptr; // name under the tabs (a click: About), or an SOS until clicked
  bool            sosShown_     = false;
  QLabel         *audioLbl_     = nullptr; // the audio level, over the waterfall controls
};

#endif // MACUCO_MAINWINDOW_H
