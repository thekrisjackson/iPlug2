#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"
#include "LicenseManager.h"

enum EParams
{
  kParamMix = 0,           // 0..100 %
  kParamGain,              // 0..100 % (macro GAIN/FOCUS)
  kParamOutput,            // -12..+12 dB
  kParamBypass,            // On/Off

  kParamProfile,           // bitmask 4 bits (AUTO/WARM/NOISE/AIR)
  kParamAuto,              // bool
  kParamWarm,              // bool
  kParamNoise,             // bool
  kParamAir,               // bool

  kParamHPFFreq,           // 20..200 Hz

  kParamPreampDrive,       // 0..+12 dB

  kParamDeesserAmount,     // 0..100 %
  kParamDeesserFreq,       // 5k..9k Hz
  kParamDeesserThreshold,  // -40..0 dB
  kParamDeesserRatio,      // 2..10 :1

  kParamCompThreshold,     // -40..0 dB
  kParamCompRatio,         // 1..10 :1
  kParamCompAttack,        // ms
  kParamCompRelease,       // ms

  kParamCompMix,           // 0..100 % (paralela)
  kParamCompParaThreshold, // -40..0 dB
  kParamCompParaRatio,     // 2..8 :1
  kParamCompParaHPF,       // 60..180 Hz

  kParamWarmAmount,        // -3..+3 dB
  kParamAirAmount,         // 0..+6 dB

  kParamLimiterThreshold,  // -6..0 dB
  kParamLimiterOn,         // bool
  kParamAutoGainTarget,    // -24..-12 dBFS
  kParamAutoGainOn,        // bool

  kParamOS,                // 1..4 (interno)

  kNumParams
};

enum ECtrlTags
{
  kCtrlTagMeter = 0,
  kTagPlot = 1000,
  kTagLicenseEntry = 2000,
  kTagLicensePaste = 2001,
  kTagLicenseStatus = 2002,
  kTagLicenseDialog = 2003
};

using namespace iplug;
using namespace igraphics;

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const iplug::InstanceInfo& info);

#if IPLUG_EDITOR
  void OnIdle() override;
  void OnUIOpen() override;
#endif

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnReset() override;
#endif

  // License management
  LicenseManager& GetLicenseManager() { return mLicenseManager; }
  void OnLicenseEntered(const std::string& serial);
  void ShowLicenseDialog();

private:
  LicenseManager mLicenseManager;
};
