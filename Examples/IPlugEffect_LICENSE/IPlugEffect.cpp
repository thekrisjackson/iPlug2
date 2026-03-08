#include "IPlugEffect.h"

// Includes base de iPlug2 (ruta relativa)
#include "../../IPlug/IPlug_include_in_plug_src.h"
// Controles de IGraphics (IVLabelControl, IVKnobControl, etc.)
#include "../../IGraphics/Controls/IControls.h"

IPlugEffect::IPlugEffect(const InstanceInfo& info)
: IPlugVST3(info, MakeConfig(kNumParams, 1)) // kNumParams, kNumPresets
{
  // Parámetro de ganancia en dB
  GetParam(kParamGain)->InitDouble("Gain", 0.0, -60.0, 12.0, 0.1, "dB");

#if IPLUG_EDITOR
  // Lambdas correctas en iPlug2 actual
  const int W = 400;
  const int H = 300;
  const int FPS = 60;

  mMakeGraphicsFunc = [&]()
  {
    return MakeGraphics(*this, W, H, FPS);
  };

  mLayoutFunc = [&](IGraphics* pG)
  {
    pG->AttachPanelBackground(COLOR_BLACK);
    pG->LoadFont("Roboto-Regular", ROBOTO_FN);

    pG->AttachControl(new IVLabelControl(IRECT(10, 10, W - 10, 30), "IPlugEffect"));
    pG->AttachControl(new IVKnobControl(IRECT(150, 90, 250, 190), kParamGain));
  };
#endif
}

#if IPLUG_DSP
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();
  const int nCh  = (nIn < nOut ? nIn : nOut);

  const double g = DBToAmp(GetParam(kParamGain)->Value());

  for (int s = 0; s < nFrames; ++s)
  {
    for (int c = 0; c < nCh; ++c)
      outputs[c][s] = static_cast<sample>(inputs[c][s] * g);

    for (int c = nCh; c < nOut; ++c)
      outputs[c][s] = 0.0f;
  }
}
#endif
