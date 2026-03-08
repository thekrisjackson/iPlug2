#pragma once
#include <vector>
#include <complex>
#include <cmath>
#include <algorithm>

struct FFTAnalyzer
{
  static void HannWindow(std::vector<float>& buf)
  {
    const int N = (int) buf.size();
    for (int n = 0; n < N; ++n)
      buf[n] *= 0.5f * (1.0f - std::cos((2.0 * M_PI * n) / (N - 1)));
  }

  // In-place iterative radix-2 FFT (compleja)
  static void FFT(std::vector<std::complex<float>>& a, bool inverse = false)
  {
    const int N = (int) a.size();
    // bit-reversal
    for (int i = 1, j = 0; i < N; ++i) {
      int bit = N >> 1;
      for (; (j & bit); bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) std::swap(a[i], a[j]);
    }
    // stages
    for (int len = 2; len <= N; len <<= 1) {
      const float ang = (inverse ? 2.f : -2.f) * float(M_PI) / len;
      const std::complex<float> wlen(std::cos(ang), std::sin(ang));
      for (int i = 0; i < N; i += len) {
        std::complex<float> w(1.f, 0.f);
        for (int j = 0; j < len/2; ++j) {
          auto u = a[i + j];
          auto v = a[i + j + len/2] * w;
          a[i + j] = u + v;
          a[i + j + len/2] = u - v;
          w *= wlen;
        }
      }
    }
    if (inverse) for (auto& x : a) x /= (float) N;
  }

  // Señal → |FFT| (N/2+1), con ventana Hann
  static void Magnitude(const float* time, int N, std::vector<float>& magOut)
  {
    std::vector<std::complex<float>> c(N);
    std::vector<float> tmp(time, time + N);
    HannWindow(tmp);
    for (int i = 0; i < N; ++i) c[i] = { tmp[i], 0.f };
    FFT(c, false);
    magOut.resize(N/2 + 1);
    for (int k = 0; k <= N/2; ++k) {
      const float re = c[k].real(), im = c[k].imag();
      magOut[k] = std::sqrt(re*re + im*im) / (float) N;
    }
  }

  // Binning logarítmico a NBINS en [fmin,fmax], salida 0..1 (−90..0 dB)
  static void LogBins(const std::vector<float>& fftMag, double sr, int N,
                      float* out, int bins, double fmin = 30.0, double fmax = 16000.0)
  {
    auto idxForFreq = [&](double f) {
      const double k = f * (double) N / sr;
      return (int) std::clamp(std::lround(k), 0l, (long) (N/2));
    };
    for (int b = 0; b < bins; ++b) {
      const double t0 = (double) b / (double) bins;
      const double t1 = (double) (b+1) / (double) bins;
      const double f0 = fmin * std::pow(fmax / fmin, t0);
      const double f1 = fmin * std::pow(fmax / fmin, t1);
      const int k0 = idxForFreq(f0);
      const int k1 = std::max(k0+1, idxForFreq(f1));
      double acc = 0.0; int cnt = 0;
      for (int k = k0; k <= k1; ++k) { acc += fftMag[k]; ++cnt; }
      const float m = (cnt > 0) ? (float)(acc / cnt) : 0.f;
      const float db = 20.f * std::log10(std::max(m, 1e-9f));
      out[b] = std::clamp((db + 90.f) / 90.f, 0.f, 1.f);
    }
  }
};
