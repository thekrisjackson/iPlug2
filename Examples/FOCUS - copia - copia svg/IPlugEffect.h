#pragma once
#include "config.h"
#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"
#include <cmath>

using namespace iplug;
using namespace igraphics;

enum EParams {
  kParamMix = 0,
  kParamTune,
  kParamBypass,
  kNumParams
};

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);
  void OnUIOpen() override;
  void OnUIClose() override {}
  void OnParentWindowResize(int, int) override {}
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;

private:
  class PngKnob;
};
