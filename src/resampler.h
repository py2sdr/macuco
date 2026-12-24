// Author: Edson Pereira (PY2SDR).
// Resampler -- any input rate to the modem's 8 kHz, for the audio sources. A
// low-pass FIR (Blackman-windowed sinc, flat to 3 kHz, at least 70 dB down from
// 4 kHz) runs at the input rate, so nothing above 4 kHz folds into the band;
// the output is taken between filtered samples by linear interpolation. At an
// integer ratio (48 kHz: 6) every output falls on an input sample and only one
// filter sum is computed per output. An 8 kHz input passes through unchanged.
#ifndef MACUCO_RESAMPLER_H
#define MACUCO_RESAMPLER_H

#include <QVector>
#include <vector>

class Resampler
{
public:
  explicit Resampler(double inRate = 8000.0);
  // Append the 8 kHz output for `n` input samples to `out`.
  void process(const float *in, int n, QVector<float> &out);

private:
  float filtered(int i) const; // the filter output at buf_[i]

  double             step_;   // input samples per output sample
  bool               bypass_; // 8 kHz in
  std::vector<float> h_;      // filter taps
  std::vector<float> buf_;    // input, with len(h_) - 1 samples of history
  double             pos_;    // next output position in buf_
};

#endif // MACUCO_RESAMPLER_H
