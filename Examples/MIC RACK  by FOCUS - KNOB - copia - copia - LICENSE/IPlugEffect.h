#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "ISender.h"
#include "LicenseManager.h"
#include <atomic>
#include <string>
#if IPLUG_DSP
#include <cstring>
#endif

using namespace iplug;
using namespace igraphics;

enum EParams
{
  // Parámetros principales (UI visible)
  kParamMix = 0,
  kParamGain,           // FOCUS (macro que controla múltiples parámetros)
  kParamOutput,         // OUTPUT (con AutoGain)
  kParamBypass,
  kParamProfile,        // bitmask: [AIR NOISE WARM AUTO] -> 0..15
  kParamAuto,           // Botón pill AUTO
  kParamWarm,           // Botón pill WARM
  kParamNoise,          // Botón pill NOISE
  kParamAir,            // Botón pill AIR
  
  // HPF de entrada
  kParamHPFFreq,        // 20-200 Hz
  
  // Preamp/Voicing
  kParamPreampDrive,    // 0-12 dB (armónicos sutiles)
  
  // De-esser
  kParamDeesserAmount,  // 0-100 %
  kParamDeesserFreq,    // 5-9 kHz
  kParamDeesserThreshold, // interno (calculado)
  kParamDeesserRatio,   // interno (calculado)
  
  // Compresor principal (VCA, program-dependent)
  kParamCompThreshold,  // -40..0 dB
  kParamCompRatio,      // 1:1..10:1
  kParamCompAttack,     // 0.1..100 ms
  kParamCompRelease,    // 10..500 ms
  
  // Compresión paralela (bus independiente)
  kParamCompMix,        // 0-100 % (mezcla de compresión paralela)
  kParamCompParaThreshold, // -40..0 dB
  kParamCompParaRatio,  // 2:1..8:1
  kParamCompParaHPF,    // 60-180 Hz (HPF sidechain)
  
  // EQ de tono
  kParamWarmAmount,     // -3..+3 dB tilt (pivote ~650 Hz)
  kParamAirAmount,      // 0-6 dB @ 10-16 kHz
  
  // Binaural/Panner tipo Orbit
  kParamBinauralWidth,  // 0-150 %
  kParamAzimuth,        // -60..+60 grados
  kParamCrossfeed,      // 0-30 %
  
  // Limiter/AutoGain
  kParamLimiterThreshold, // -6..0 dB
  kParamLimiterOn,      // on/off
  kParamAutoGainTarget, // -24..-12 dBFS
  kParamAutoGainOn,     // on/off
  
  // Oversampling
  kParamOS,             // 1x/2x/4x (interno, no UI)
  
  kNumParams
};

enum ECtrlTags
{
  kCtrlSpectrum = 0,
  kCtrlMixValue,
  kCtrlLicenseHeader,
  kCtrlGainValue,
  kCtrlAutoIndicator,
  kCtrlWarmIndicator,
  kCtrlNoiseIndicator,
  kCtrlAirIndicator,
  kCtrlTagMeter,
  kCtrlTagPostMeter,
  kCtrlTagLicenseDialog,
  kCtrlTagLicenseDemoBtn,
  kCtrlTagLicenseActivateBtn,
  kTagLicenseDialog = 2003
};

constexpr int kTagPlot = (int)kCtrlSpectrum;  // alias para compatibilidad

const int kNumPresets = 1;

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnReset() override;
  void OnParamChange(int paramIdx) override;
#endif

#if IPLUG_EDITOR
  void OnIdle() override;
  void OnUIOpen() override;
  void RefreshLicenseUI();
  void OnKnobDrag(int paramIdx, bool dragging);
#endif

  // License management
  LicenseManager& GetLicenseManager() { return mLicenseManager; }
  void OnLicenseEntered(const std::string& serial);
  void ShowLicenseDialog();

private:
  LicenseManager mLicenseManager;
  IPeakAvgSender<2> mInputMeterSender;
  IPeakAvgSender<1> mPostMeterSender;
  std::atomic<float> mAudioLevel = 0.0f;
#if IPLUG_EDITOR
  double mManualFocusNorm = 0.0;
  double mManualMixNorm = 0.0;
  bool   mAutoActive = false;
  bool   mAutoTabActive = false;
  bool   mUserDraggingFocus = false;
  bool   mUserDraggingMix = false;
#endif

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
  double mDemoCycleSamples = 0.0;
  double mDemoMuteSamples = 0.0;
  double mDemoSampleCounter = 0.0;
  bool   mDemoMuteLatched = false;
  bool   mDemoMutedLastBlock = false;
#endif

#if IPLUG_EDITOR
  double GetParamValue(int paramIdx) const { return GetParam(paramIdx)->Value(); }
  float GetMeterLevel() const { return mAudioLevel.load(); }
#endif
};