#pragma once

#include "IPlug_include_in_plug_hdr.h"

//================ Parámetros ================
enum EParams
{
  kParamMix = 0,   // 0..100 %
  kParamFocus,     // dB (-24..+24)
  kParamBypass,    // bypass global

  // Botones independientes
  kParamAuto,      // AUTO (placeholder si lo usas en DSP)
  kParamNoise,     // NOISE (gate)
  kParamAir,       // AIR (high shelf)
  kParamWarm,      // WARM (low shelf)

  kNumParams
};

//============= Tags de control (UI) =============
enum ECtrlTags
{
  kCtrlTagMix = 1000,
  kCtrlTagFocus,
  kCtrlTagAuto,
  kCtrlTagNoise,
  kCtrlTagAir,
  kCtrlTagWarm,
  kCtrlTagAutoLED,
  kCtrlTagNoiseLED,
  kCtrlTagAirLED,
  kCtrlTagWarmLED
};

using namespace iplug;

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

  // UI thread
  void OnIdle() override;

#if IPLUG_DSP
  // Audio thread
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif
};
