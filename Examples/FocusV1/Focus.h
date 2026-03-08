#pragma once
#include "IPlug_include_in_plug_hdr.h"

enum EParams
{
  kParamGain = 0,
  kParamAuto,
  kNumParams
};

class Focus final : public IPlug
{
public:
  Focus(const InstanceInfo& info);

  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnReset() override {}

private:
  // Simple RMS follower state for auto-gain
  double mRMS = 0.0;
  double mAG  = 1.0; // auto-gain factor
};
