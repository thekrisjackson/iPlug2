#pragma once

// Ruta correcta desde Examples/IPlugEffect_LICENSE/
#include "../../IPlug/IPlug_include_in_plug_hdr.h"

using namespace iplug;
using namespace igraphics;

enum EParams {
  kParamGain = 0,
  kNumParams
};

class IPlugEffect final : public IPlugVST3
{
public:
  IPlugEffect(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif
};
