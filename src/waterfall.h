// Author: Edson Pereira (PY2SDR).
// WaterfallWidget -- a scrolling spectrogram (0..3 kHz), rendered flicker-free
// following gqrx's plotter (widget-sized QImage, circular row offset, 1:1
// two-part blit in an opaque paintEvent). Palettes: the gqrx gradient and ten
// from the PY2SDR WebSDR (see colormaps.h); the dB->color mapping is set by two
// dBFS pins (min/max).
#ifndef MACUCO_WATERFALL_H
#define MACUCO_WATERFALL_H

#include <QWidget>
#include <QImage>
#include <QVector>

class WaterfallWidget : public QWidget
{
  Q_OBJECT
public:
  explicit WaterfallWidget(QWidget *parent = nullptr);

public slots:
  void addLine(const QVector<float> &db); // magnitudes in dBFS
  void setColormap(int index);            // index into cmap::names()
  void setMinDb(int dbfs);
  void setMaxDb(int dbfs);

public:
  static constexpr int spectrogramWidth() { return kWidth; } // fixed image width (px)

protected:
  void paintEvent(QPaintEvent *) override;
  void resizeEvent(QResizeEvent *) override;

private:
  void ensureImage();

  static constexpr double kSpanHz = 3000.0; // displayed band 0..3 kHz
  // One pixel per FFT bin (no decimation/interpolation): must equal the engine's
  // display-bin count (kN3+1 = 385 for a 1024-pt FFT over 0..3 kHz).
  static constexpr int kWidth  = 385;
  static constexpr int kScaleH = 21; // top frequency-scale strip (px)

  QImage wf_;
  int    offset_ = -1;
  QRgb   lut_[256];
  double minDb_ = -100.0;
  double maxDb_ = 0.0;
};

#endif // MACUCO_WATERFALL_H
