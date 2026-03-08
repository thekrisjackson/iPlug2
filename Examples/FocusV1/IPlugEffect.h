#pragma once
#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"     // IV* + ILEDControl + ITextControl + IVPanelControl
#include "ISender.h"       // RT -> UI

// ==== Declaración adelantada del display (definido más abajo) ====
class SpectrumControl;

using namespace iplug;
using namespace igraphics;

static const int kNumPresets = 1;

// --- Parámetros (solo estos dos) ---
enum EParams {
  kParamAmount = 0,    // 0..100
  kParamMode,          // 0..3 -> Vocal/Drum/Instrument/Bass
  kNumParams
};

// --- Control Tags ---
enum ECtrlTags {
  kTagKnob = 0,
  kTagLED,
  kTagMode,
  kTagSpectrum,
  kTagCaption,         // caption “Mode: X — Amount: Y”
  kNumCtrlTags
};

// --- Espectro ---
static constexpr int kSpecBins = 96;
static constexpr int kFFTSize  = 2048;

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

#if IPLUG_EDITOR
  void OnParamChangeUI(int paramIdx, EParamSource source) override; // LED + caption
#endif

#if IPLUG_DSP
  void OnReset() override;
  void OnIdle() override;                            // TransmitData() aquí
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

private:
#if IPLUG_DSP
  // --- Sender RT→UI ---
  ISender<kSpecBins> mSpectrumSender;
  ISenderData<kSpecBins> mSpecPacket{ kTagSpectrum, 1, 0x53504543 /*'SPEC'*/ };

  float  mFifo[kFFTSize] = {0.f};
  int    mFifoWrite = 0;
  double mSR = 44100.0;
  float  mSmooth[kSpecBins] = {0.f};

  static inline float SmoothStep(float prev, float next)
  {
    const float rise = 0.40f, fall = 0.08f;
    return (next > prev) ? (prev * (1.f - rise) + next * rise)
                         : (prev * (1.f - fall) + next * fall);
  }
#endif

#if IPLUG_EDITOR
  void UpdateCaption();
#endif
};
