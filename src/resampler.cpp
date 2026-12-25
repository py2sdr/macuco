// Author: Edson Pereira (PY2SDR).
#include "resampler.h"

#include <cmath>

namespace
{
constexpr double kOutRate   = 8000.0;
constexpr double kPassHz    = 3000.0; // flat up to here
constexpr double kStopHz    = 4000.0; // the output's Nyquist frequency
constexpr double kBlackmanK = 5.5;    // taps = k * rate / transition width
} // namespace

Resampler::Resampler(double inRate)
    : step_(inRate / kOutRate), bypass_(std::fabs(inRate - kOutRate) < 1.0)
{
  if (bypass_)
    return;
  int n = (int)std::ceil(kBlackmanK * inRate / (kStopHz - kPassHz));
  n |= 1; // odd: a center tap
  const double fc = 0.5 * (kPassHz + kStopHz) / inRate; // cutoff, cycles per sample
  const int    m  = n / 2;
  h_.resize(n);
  double sum = 0.0;
  for (int k = 0; k < n; ++k)
  {
    const double x    = k - m;
    const double sinc = x == 0 ? 2.0 * fc : std::sin(2.0 * M_PI * fc * x) / (M_PI * x);
    const double w    = 0.42 - 0.5 * std::cos(2.0 * M_PI * k / (n - 1)) +
                     0.08 * std::cos(4.0 * M_PI * k / (n - 1));
    h_[k] = (float)(sinc * w);
    sum += h_[k];
  }
  for (float &v : h_)
    v = (float)(v / sum); // unity gain at 0 Hz
  buf_.assign(n - 1, 0.0f);
  pos_ = n - 1;
}

float Resampler::filtered(int i) const
{
  const int n   = (int)h_.size();
  double    acc = 0.0;
  for (int k = 0; k < n; ++k)
    acc += h_[k] * buf_[i - k];
  return (float)acc;
}

void Resampler::process(const float *in, int n, QVector<float> &out)
{
  if (bypass_)
  {
    for (int i = 0; i < n; ++i)
      out.push_back(in[i]);
    return;
  }
  buf_.insert(buf_.end(), in, in + n);
  while (pos_ + 1.0 < (double)buf_.size())
  {
    const int    i = (int)pos_;
    const double f = pos_ - i;
    const float  a = filtered(i);
    out.push_back(f < 1e-9 ? a : (float)(a * (1.0 - f) + filtered(i + 1) * f));
    pos_ += step_;
  }
  // Keep the history the next filter sums need.
  const int drop = (int)pos_ - ((int)h_.size() - 1);
  if (drop > 0)
  {
    buf_.erase(buf_.begin(), buf_.begin() + drop);
    pos_ -= drop;
  }
}
