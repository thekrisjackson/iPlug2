#include "IPlug_include_in_plug_src.h"
#include "IControls.h"
#include "resource.h"
#include "Focus.h"

#include <cmath>

static inline double dBToAmp(double dB) { return std::pow(10.0, dB/20.0); }

// Factory
IPlug* MakePlug(const InstanceInfo& info) { return new Focus(info); }

Focus::Focus(const InstanceInfo& info)
: IPlug(info, MakeConfig(kNumParams, 1))
{
  // ===== Parameters =====
  GetParam(kParamGain)->InitDouble("Gain", 0.0, -24.0, 24.0, 0.1, "dB");
  GetParam(kParamAuto)->InitBool("Auto", false);

  // ===== Graphics (bitmaps w/ fallback not needed because we ship PNGs) =====
  const int w = PLUG_WIDTH;
  const int h = PLUG_HEIGHT;
  MakeGraphics(*this, w, h, PLUG_FPS, GetSharedResourcesSubPath());

  AttachFunc = [&](IGraphics* g)
  {
    // Background
    if (IBitmap bg = g->LoadBitmap(PNG_BG); bg.GetAPIBitmap())
      g->AttachBackground(bg);
    else
      g->AttachPanelBackground(IColor(255, 25, 25, 25)); // safety

    // Title
    IText txt(24, IColor(255, 235, 235, 235));
    g->AttachControl(new ITextControl(IRECT(0, 8, w, 40), "FOCUS", txt));

    // Knob (bitmap strip 64 frames; fallback to vector if not found)
    IRECT krect(w/2 - 40, 100, w/2 + 40, 180);
    if (IBitmap kstrip = g->LoadBitmap(PNG_KNOB_64, 64); kstrip.GetAPIBitmap())
      g->AttachControl(new IKnobControlAnimated(krect, kParamGain, kstrip));
    else
      g->AttachControl(new IVKnobControl(krect, kParamGain, "Gain"));

    // AUTO button (vectorial, no bitmap required)
    IRECT brect(w/2 - 50, 205, w/2 + 50, 240);
    g->AttachControl(new IVToggleControl(brect, kParamAuto, "AUTO"));
  };
}

void Focus::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int nOut = NOutChansConnected();
  const int nIn  = NInChansConnected();

  const double gain = dBToAmp(GetParam(kParamGain)->Value());
  const bool autoOn = GetParam(kParamAuto)->Bool();

  const double alpha = 0.001;
  const double target = 0.1;

  for (int s = 0; s < nFrames; ++s)
  {
    // Passthrough first
    for (int c = 0; c < nOut; ++c)
    {
      const double x = (c < nIn ? inputs[c][s] : 0.0);
      outputs[c][s] = (sample) x;
    }

    // Mono power estimate for auto-gain
    double mono = 0.0;
    for (int c = 0; c < nIn; ++c) mono += inputs[c][s];
    if (nIn > 0) mono /= (double) nIn;

    mRMS = (1.0 - alpha) * mRMS + alpha * (mono * mono);

    if (autoOn && mRMS > 1e-10)
    {
      const double desired = target / std::sqrt(mRMS);
      mAG = 0.999 * mAG + 0.001 * desired;
    }
    else
    {
      mAG = 0.999 * mAG + 0.001 * 1.0;
    }

    const double g = gain * mAG;
    for (int c = 0; c < nOut; ++c)
      outputs[c][s] = (sample) (outputs[c][s] * g);
  }
}
