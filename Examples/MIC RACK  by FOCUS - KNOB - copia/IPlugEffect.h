#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "ISender.h"
#include <atomic>
#if IPLUG_DSP
#include <cstring>
#endif

using namespace iplug;
using namespace igraphics;

enum EParams
{
  // Parámetros principales (UI)
  kParamMix = 0,
  kParamGain,
  kParamBypass,
  kParamAuto,
  kParamWarm,
  kParamNoise,
  kParamAir,
  
  // HPF de entrada
  kParamHPFFreq,
  
  // Preamp/Voicing
  kParamPreampDrive,
  
  // De-esser
  kParamDeesserThreshold,
  kParamDeesserRatio,
  
  // Compresor principal
  kParamCompThreshold,
  kParamCompRatio,
  kParamCompAttack,
  kParamCompRelease,
  
  // Compresión paralela
  kParamCompMix,
  kParamCompParaThreshold,
  kParamCompParaRatio,
  kParamCompParaHPF,
  
  // Limiter/AutoGain
  kParamLimiterThreshold,
  kParamAutoGainTarget,
  
  kNumParams
};

enum ECtrlTags
{
  kCtrlSpectrum = 0,
  kCtrlMixValue,
  kCtrlGainValue,
  kCtrlAutoIndicator,
  kCtrlWarmIndicator,
  kCtrlNoiseIndicator,
  kCtrlAirIndicator,
  kCtrlTagMeter,
  kCtrlTagPostMeter
};

const int kNumPresets = 1;

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnReset() override;
#endif

#if IPLUG_EDITOR
  void OnIdle() override;
#endif

private:
  IPeakAvgSender<2> mInputMeterSender;
  IPeakAvgSender<1> mPostMeterSender;
  std::atomic<float> mAudioLevel = 0.0f;

#if IPLUG_DSP
  struct DSPState
  {
    double hpfX1[2] = {0.0, 0.0};
    double hpfX2[2] = {0.0, 0.0};
    double hpfY1[2] = {0.0, 0.0};
    double hpfY2[2] = {0.0, 0.0};
    
    double preampState[2] = {0.0, 0.0};
    
    double deesserEnv[2] = {0.0, 0.0};
    double deesserX1[2] = {0.0, 0.0};
    double deesserX2[2] = {0.0, 0.0};
    double deesserY1[2] = {0.0, 0.0};
    double deesserY2[2] = {0.0, 0.0};
    
    double compEnv[2] = {0.0, 0.0};
    double compGain[2] = {1.0, 1.0};
    
    double compParaEnv[2] = {0.0, 0.0};
    double compParaGain[2] = {1.0, 1.0};
    double compParaHPFX1[2] = {0.0, 0.0};
    double compParaHPFX2[2] = {0.0, 0.0};
    double compParaHPFY1[2] = {0.0, 0.0};
    double compParaHPFY2[2] = {0.0, 0.0};
    
    double warmX1[2] = {0.0, 0.0};
    double warmY1[2] = {0.0, 0.0};
    
    double airX1[2] = {0.0, 0.0};
    double airY1[2] = {0.0, 0.0};
    
    double limiterEnv[2] = {0.0, 0.0};
    double limiterGain[2] = {1.0, 1.0};
    double autoGainLevel[2] = {0.0, 0.0};
    double autoGainTarget = 0.0;
    
    void Reset()
    {
      std::memset(this, 0, sizeof(DSPState));
      compGain[0] = compGain[1] = 1.0;
      compParaGain[0] = compParaGain[1] = 1.0;
      limiterGain[0] = limiterGain[1] = 1.0;
    }
  };
  
  DSPState mDSPState;
  double mSampleRate = 44100.0;
#endif

#if IPLUG_EDITOR
  double GetParamValue(int paramIdx) const { return GetParam(paramIdx)->Value(); }
  float GetMeterLevel() const { return mAudioLevel.load(); }
#endif
};