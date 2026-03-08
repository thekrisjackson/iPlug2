#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include <vector>
#include <cstdio> // snprintf
#include <complex>
#include <cmath>

// ====== Display del espectro ======
// Versión compatible: NO usa SetWantsLayer(), ni IRECT::MakeLTRB()
class SpectrumControl : public iplug::igraphics::IControl
{
public:
  SpectrumControl(const IRECT& bounds, int nBins = 96)
  : IControl(bounds)
  , mBins(nBins, 0.f)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    // Fondo
    g.FillRect(IColor(255, 10,10,10), mRECT);

    // Grid (12 x 6)
    g.PathClear();
    const int cols = 12, rows = 6;
    for (int i = 0; i <= cols; ++i) {
      const float x = mRECT.L + (mRECT.W() * (float)i / (float)cols);
      g.PathMoveTo(x, mRECT.T); g.PathLineTo(x, mRECT.B);
    }
    for (int j = 0; j <= rows; ++j) {
      const float y = mRECT.T + (mRECT.H() * (float)j / (float)rows);
      g.PathMoveTo(mRECT.L, y); g.PathLineTo(mRECT.R, y);
    }
    g.PathStroke(IColor(28, 255,255,255), 1.0f);

    // Barras
    const int N = (int) mBins.size();
    if (!N) return;
    const float gap = 2.f;
    const float bw = std::max(2.f, (mRECT.W() / (float)N) - gap);

    for (int i = 0; i < N; ++i)
    {
      const float v = Clip(mBins[i], 0.f, 1.f);
      const float h = v * (mRECT.H() * 0.85f);
      const float x = mRECT.L + i * (mRECT.W() / (float)N) + gap * 0.5f;
      const IRECT bar(x, mRECT.B - h, x + bw, mRECT.B); // << sin MakeLTRB

      g.FillRect(IColor(72, 255,255,255), bar.GetPadded(0, -6, 0, 6));
      g.FillRect(IColor(180,255,255,255), bar);
    }
  }

  void OnMsgFromDelegate(int msgTag, int dataSize, const void* pData) override
  {
    if (msgTag == kMsgTag && pData && dataSize >= (int)mBins.size() * (int)sizeof(float))
    {
      const float* f = (const float*) pData;
      std::copy(f, f + mBins.size(), mBins.begin());
      SetDirty(false);
    }
  }

  static constexpr int kMsgTag = 0x53504543; // 'SPEC'

private:
  std::vector<float> mBins;
};

// ====== FFT helper mínimo (sin dependencias externas) ======
static void HannWindow(std::vector<float>& buf)
{
  const int N = (int) buf.size();
  for (int n = 0; n < N; ++n)
    buf[n] *= 0.5f * (1.0f - std::cos((2.0 * M_PI * n) / (N - 1)));
}

static void FFT(std::vector<std::complex<float>>& a)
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
    const float ang = -2.f * float(M_PI) / len;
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
}

static void FFTMagnitude(const float* time, int N, std::vector<float>& magOut)
{
  std::vector<std::complex<float>> c(N);
  std::vector<float> tmp(time, time + N);
  HannWindow(tmp);
  for (int i = 0; i < N; ++i) c[i] = { tmp[i], 0.f };
  FFT(c);
  magOut.resize(N/2 + 1);
  for (int k = 0; k <= N/2; ++k) {
    const float re = c[k].real(), im = c[k].imag();
    magOut[k] = std::sqrt(re*re + im*im) / (float) N;
  }
}

static void LogBins(const std::vector<float>& fftMag, double sr, int N,
                    float* out, int bins, double fmin = 30.0, double fmax = 16000.0)
{
  auto idxForFreq = [&](double f) {
    const double k = f * (double) N / sr;
    long ki = (long) std::llround(k);
    if (ki < 0) ki = 0;
    if (ki > N/2) ki = N/2;
    return (int) ki;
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

// ====== Código del plugin ======
using namespace iplug;
using namespace igraphics;

static const char* kModeLabels[4] = {"Vocal","Drum","Instrument","Bass"};

IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  // --- Parámetros (solo Amount y Mode) ---
  GetParam(kParamAmount)->InitDouble("Amount", 50., 0., 100., 0.01, "%");
  GetParam(kParamMode)->InitEnum("Mode", 0, 4, "",
    IParam::kFlagsNone, "",
    "Vocal", "Drum", "Instrument", "Bass");

#if IPLUG_EDITOR
  // --- UI moderno (sin AttachGraphics) ---
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* g) {
    g->AttachCornerResizer(EUIResizerMode::Scale, true);
    g->AttachPanelBackground(COLOR_BLACK);

    // (Opcional) si empaquetas "RobotoCondensed-Regular.ttf"
    g->LoadFont("RobotoCondensed-Regular", ROBOTO_CONDENSED_FN);

    const IRECT B = g->GetBounds().GetPadded(-20);

    // 1) Panel + Spectrum (parte baja ~240px)
    IRECT spect = B.GetFromBottom(240.f);
    g->AttachControl(new IVPanelControl(spect, ""));               // panel vectorial
    g->AttachControl(new SpectrumControl(spect.GetPadded(-10), kSpecBins), kTagSpectrum);

    // 2) Knob "Amount" + LED a la izquierda
    IRECT left = B.GetFromLeft(B.W() * 0.33f);
    IRECT knobR = left.GetCentredInside(120.f, 120.f);
    g->AttachControl(new IVKnobControl(knobR, kParamAmount, "Amount"), kTagKnob);
    g->AttachControl(new ILEDControl(knobR.GetCentredInside(22.f), 0.f), kTagLED);

    // 3) Tabs “Mode” a la derecha (IVTabSwitchControl)
    IRECT rightTop = B.GetFromRight(B.W() * 0.50f).GetFromTop(120.f).GetCentredInside(360.f, 84.f);
    g->AttachControl(new IVTabSwitchControl(
      rightTop,
      kParamMode,
      {"Vocal","Drum","Instrument","Bass"},
      "Mode"
    ), kTagMode);

    // 4) Caption centrado (Mode/Amount)
    IRECT capRect = rightTop.GetTranslated(0, rightTop.H() + 6.f).GetCentredInside(360.f, 22.f);
    const IText capTxt{16.f, IColor(255,230,230,230), "RobotoCondensed-Regular", EAlign::Center, EVAlign::Middle};
    auto* pCap = new ITextControl(capRect, "", capTxt);
    g->AttachControl(pCap, kTagCaption);

    UpdateCaption(); // inicializa
  };
#endif
}

#if IPLUG_EDITOR
void IPlugEffect::UpdateCaption()
{
  if(!GetUI()) return;
  const int   mode = (int) GetParam(kParamMode)->Int();
  const double amt = GetParam(kParamAmount)->Value();
  char buf[128];
  std::snprintf(buf, sizeof(buf), "Mode: %s — Amount: %.0f", kModeLabels[mode], amt);

  if (auto* c = GetUI()->GetControlWithTag(kTagCaption))
  {
    if (auto* txt = dynamic_cast<ITextControl*>(c))
    {
      txt->SetStr(buf);
      txt->SetDirty(false);
    }
  }
}

void IPlugEffect::OnParamChangeUI(int paramIdx, EParamSource)
{
  if (!GetUI()) return;

  if (paramIdx == kParamAmount)
  {
    const double v = GetParam(kParamAmount)->Value();
    if (auto* led = GetUI()->GetControlWithTag(kTagLED))
    {
      led->SetValue(v > 0. ? 1. : 0.);
      led->SetDirty(false);
    }
    UpdateCaption();
  }
  else if (paramIdx == kParamMode)
  {
    UpdateCaption();
  }
}
#endif

#if IPLUG_DSP
void IPlugEffect::OnReset()
{
  mSR = GetSampleRate();
  mFifoWrite = 0;
  std::fill(std::begin(mFifo),   std::end(mFifo),   0.f);
  std::fill(std::begin(mSmooth), std::end(mSmooth), 0.f);
}

void IPlugEffect::OnIdle()
{
  // Transmisión UI-thread (ISender)
  mSpectrumSender.TransmitData(*this);
}

// FFT mínima integrada (misma que antes)
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const double gain = GetParam(kParamAmount)->Value() / 100.0;
  const int nCh = std::min(NInChansConnected(), NOutChansConnected());

  for (int s = 0; s < nFrames; ++s)
  {
    const float x = inputs[0] ? (float) inputs[0][s] : 0.f;

    // FIFO mono para FFT; cuando se llena, analizamos y enviamos
    mFifo[mFifoWrite++] = x;
    if (mFifoWrite >= kFFTSize)
    {
      mFifoWrite = 0;

      // 1) FFT -> magnitud lineal
      std::vector<float> mag;
      FFTMagnitude(mFifo, kFFTSize, mag);

      // 2) Log-binning -> 96 barras (0..1)
      float bins[kSpecBins];
      LogBins(mag, mSR, kFFTSize, bins, kSpecBins, 30.0, 16000.0);

      // 3) Suavizado + empaquetado
      for (int i = 0; i < kSpecBins; ++i) {
        mSmooth[i] = SmoothStep(mSmooth[i], bins[i]);
        mSpecPacket.vals[i] = mSmooth[i];
      }

      // 4) Empuja datos al sender (RT-safe)
      mSpectrumSender.PushData(mSpecPacket);
    }

    // Audio out (passthrough con ganancia)
    for (int c = 0; c < nCh; ++c)
      outputs[c][s] = (inputs[c] ? inputs[c][s] : 0.) * gain;
  }
}
#endif
