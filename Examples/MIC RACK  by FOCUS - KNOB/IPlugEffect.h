#pragma once
#include "IPlug_include_in_plug_hdr.h"

// -------------------------------
// Parámetros del plugin
// -------------------------------
enum EParams
{
  kParamMix = 0,      // 0..100 %
  kParamFocus,        // -24..+24 dB
  kParamBypass,       // on/off
  kParamProfile,      // bitmask de modos 0..15 (AUTO/WARM/NOISE/AIR)

  // NUEVOS toggles (pills)
  kParamVocal,
  kParamDrum,
  kParamGuitar,
  kParamBass,

  kNumParams
};

// -------------------------------
// Tags de controles (UI)
// -------------------------------
enum ECtrlTags
{
  kTagPlot = 0 // espectro
};

// -------------------------------
// Clase principal del plugin
// -------------------------------
class IPlugEffect final : public iplug::Plugin
{
public:
  IPlugEffect(const iplug::InstanceInfo& info);

  void OnReset() override {}      // inline para no duplicar definición
  void OnIdle() override;         // fuerza repintado del espectro

#if IPLUG_DSP
  void ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) override;
#endif
};
