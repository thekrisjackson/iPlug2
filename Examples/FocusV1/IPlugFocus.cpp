#include "IPlug_include_in_plug_src.h"
#include "IPlugFocus.h"

#include <vector>
#include <cstdio> // snprintf

using namespace iplug;
using namespace igraphics;

static const char* kModeLabels[4] = {"Vocal","Drum","Instrument","Bass"};

IPlugFocus::IPlugFocus(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  // --- Parámetros ---
  GetParam(kParamAmount)->InitDouble("Amount", 50., 0., 100., 0.01, "%");
  GetParam(kParamMode)->InitEnum("Mode", 0, 4, "",
    IParam::kFlagsNone, "",
    "Vocal", "Drum", "Instrument", "Bass");

#if IPLUG_EDITOR
  // --- UI ---
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* g) {
    g->AttachCornerResizer(EUIResizerMode::Scale, true);
    g->AttachPanelBackground(COLOR_BLACK);

    // (Opcional) si empaquetas "RobotoCondensed-Regular.ttf", la cargas; si no, fallback.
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

    // 4) Caption centrado (Mode/Amount) — estilo “tracking-tight”
    IRECT capRect = rightTop.GetTranslated(0, rightTop.H() + 6.f).GetCentredInside(360.f, 22.f);
    const IText capTxt{16.f, IColor(255,230,230,230), "RobotoCondensed-Regular", EAlign::Center, EVAlign::Middle};
    auto* pCap = new ITextControl(capRect, "", capTxt);
    g->AttachControl(pCap, kTagCaption);

    UpdateCaption(); // inicializa
  };
#endif
}

#if IPLUG_EDITOR
void IPlugFocus::UpdateCaption()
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

void IPlugFocus::OnParamChangeUI(int paramIdx, EParamSource)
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
void IPlugFocus::OnReset()
{
  mSR = GetSampleRate();
  mFifoWrite = 0;
  std::fill(std::begin(mFifo),   std::end(mFifo),   0.f);
  std::fill(std::begin(mSmooth), std::end(mSmooth), 0.f);
}

void IPlugFocus::OnIdle()
{
  // Transmisión UI-thread (patrón oficial ISender)
  mSpectrumSender.TransmitData(*this);
}

void IPlugFocus::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  // DSP de ejemplo: passthrough con ganancia = Amount/100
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
      FFTAnalyzer::Magnitude(mFifo, kFFTSize, mag);

      // 2) Log-binning -> 96 barras (0..1)
      float bins[kSpecBins];
      FFTAnalyzer::LogBins(mag, mSR, kFFTSize, bins, kSpecBins, 30.0, 16000.0);

      // 3) Suavizado + empaquetado
      for (int i = 0; i < kSpecBins; ++i) {
        mSmooth[i] = SmoothStep(mSmooth[i], bins[i]);
        mSpecPacket.vals[i] = mSmooth[i];
      }

      // 4) Empuja datos al sender (RT-safe)
      mSpectrumSender.PushData(mSpecPacket);
    }

    // Audio out
    for (int c = 0; c < nCh; ++c)
      outputs[c][s] = (inputs[c] ? inputs[c][s] : 0.) * gain;
  }
}
#endif
