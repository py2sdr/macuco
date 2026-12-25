// Author: Edson Pereira (PY2SDR).
// SpectrumEngine -- the display FFT for the waterfall, on its own thread so the
// waterfall keeps scrolling while the decoder is busy (a frame decode or a sync
// search takes ~120 ms). Takes the same mono float32 8 kHz chunks as the decoder
// and emits one line of dBFS magnitudes (0..3 kHz) per 1024 samples, and the
// audio level every 2048 samples (256 ms).
#ifndef MACUCO_SPECTRUMENGINE_H
#define MACUCO_SPECTRUMENGINE_H

#include <QObject>
#include <QVector>

class SpectrumEngine : public QObject
{
  Q_OBJECT
public:
  explicit SpectrumEngine(QObject *parent = nullptr);
  ~SpectrumEngine() override;

public slots:
  void init();
  void feed(const QVector<float> &s);

signals:
  void spectrumLine(const QVector<float> &db); // display-FFT frame, 0..3 kHz, dBFS
  // Every 8 lines (1.02 s): the audio level, the mean square of all the input
  // in dB above one 16-bit count (0 dB = RMS of 1/32768; a full-scale sine
  // reads 87.3 dB). A stream made with channelsim --level -20 (RMS 0.1) reads
  // 70 dB.
  void audioLevel(double audioDb);

private:
  struct Impl;
  Impl *d_;
};

#endif // MACUCO_SPECTRUMENGINE_H
