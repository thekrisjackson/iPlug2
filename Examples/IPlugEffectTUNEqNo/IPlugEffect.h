#pragma once

// Asegura que las macros de config están visibles ANTES de IPlug_include_in_plug_hdr.h
#include "config.h"

// Fallbacks por si el target no las define a tiempo
#ifndef PLUG_HOST_RESIZE
  #define PLUG_HOST_RESIZE 0
#endif

#ifndef VST3_SUBCATEGORY
  #define VST3_SUBCATEGORY "Fx"
#endif

#include "IPlug_include_in_plug_hdr.h"

using namespace iplug;

enum EParams
{
  kParamMain = 0,   // Amount (0..1)
  kParamMix,        // 0..100 %
  kParamScale,      // Enum: Major, Minor, etc.
  kParamBypass,     // true/false
  kNumParams
};

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

  void OnReset() override;
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;

private:
  double mSR = 44100.0;
};
