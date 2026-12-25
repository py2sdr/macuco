// Author: Edson Pereira (PY2SDR).
#include "spectrumengine.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "spectrum.h" // libep4 FFT wrapper

// Display FFT for the waterfall (independent of the modem's per-symbol FFT).
static constexpr int kNfft = 1024; // 7.8 Hz/bin at 8 kHz
static constexpr int kAvg  = 1;    // power-average this many non-overlapping FFTs/line (1 = none)
static constexpr int kN3   = 384;  // bin nearest 3 kHz (bins 0..kN3 => 0..3000 Hz)
// The waterfall shows one pixel per bin, so its width must equal kN3+1.
static_assert(kN3 + 1 == 385, "WaterfallWidget::kWidth must equal the display bin count");
// Audio level: reported every kLevelLines lines (2 x 1024 samples = 256 ms), as
// the mean square of all the input in dB above one count of a 16-bit converter
// (samples x 32768), so it is never negative for real audio. A full-scale sine
// reads 87.3 dB. The scale is a convention: the real converter may have more
// bits, and --stdin has none.
static constexpr int    kLevelLines = 2;
static constexpr double kCount2     = 32768.0 * 32768.0; // one 16-bit count, squared

struct SpectrumEngine::Impl
{
  spectrum::RealFFT        *fft   = nullptr;
  double                    fsRef = 1.0; // full-scale bin magnitude, for dBFS
  std::vector<float>        acc, window, tmp;
  std::vector<kiss_fft_cpx> freq;
  std::vector<double>       powacc; // accumulated bin power over the average
  int                       avgCount = 0;
  double                    sumSq = 0; // over the current level period
  long                      nSamp = 0;
  int                       nLines = 0;
};

SpectrumEngine::SpectrumEngine(QObject *parent) : QObject(parent), d_(new Impl) {}

SpectrumEngine::~SpectrumEngine()
{
  delete d_->fft;
  delete d_;
}

void SpectrumEngine::init()
{
  d_->fft = new spectrum::RealFFT(kNfft);
  d_->window.resize(kNfft);
  double wsum = 0.0;
  for (int i = 0; i < kNfft; ++i)
  {
    // 4-term Blackman-Harris (~-92 dB sidelobes): cleaner background and far less
    // spectral leakage than Hann, at the cost of a slightly wider main lobe.
    const double x = 2.0 * M_PI * i / (kNfft - 1);
    d_->window[i]  = (float)(0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2.0 * x) -
                            0.01168 * std::cos(3.0 * x));
    wsum += d_->window[i];
  }
  // A full-scale tone on a bin reads ~0 dBFS: its magnitude is amplitude*sum(w)/2.
  d_->fsRef = 0.5 * wsum;
  d_->tmp.resize(kNfft);
  d_->freq.resize(d_->fft->bins());
  d_->powacc.assign(kN3 + 1, 0.0);
  d_->avgCount = 0;
}

void SpectrumEngine::feed(const QVector<float> &s)
{
  if (!d_->fft || s.isEmpty())
    return;
  d_->acc.insert(d_->acc.end(), s.begin(), s.end());
  const double ref2 = d_->fsRef * d_->fsRef;
  while ((int)d_->acc.size() >= kNfft)
  {
    // The level sums the samples of each line, so a reading covers exactly its
    // kLevelLines lines however the input is chunked (--stdin: 4096 at a time).
    for (int i = 0; i < kNfft; ++i)
    {
      d_->sumSq += (double)d_->acc[i] * d_->acc[i];
      d_->tmp[i] = d_->acc[i] * d_->window[i];
    }
    d_->nSamp += kNfft;
    d_->fft->forward(d_->tmp.data(), kNfft, d_->freq.data());
    for (int b = 0; b <= kN3; ++b)
      d_->powacc[b] += spectrum::mag2(d_->freq[b]); // accumulate power
    d_->acc.erase(d_->acc.begin(), d_->acc.begin() + kNfft); // no overlap
    if (++d_->avgCount >= kAvg)
    {
      QVector<float> db(kN3 + 1);
      for (int b = 0; b <= kN3; ++b)
        db[b] = 10.0f * std::log10(d_->powacc[b] / kAvg / ref2 + 1e-20); // dBFS
      emit spectrumLine(db);
      d_->powacc.assign(kN3 + 1, 0.0);
      d_->avgCount = 0;
      if (++d_->nLines >= kLevelLines)
      {
        const double rms2 = d_->sumSq / std::max(1L, d_->nSamp);
        emit audioLevel(std::max(0.0, 10.0 * std::log10(rms2 * kCount2 + 1e-20)));
        d_->sumSq  = 0;
        d_->nSamp  = 0;
        d_->nLines = 0;
      }
    }
  }
}
