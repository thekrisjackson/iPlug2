#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include <array>
#include <atomic>
#include <vector>
#include "LicenseManager.h"

class IPlugEffect : public iplug::Plugin
{
public:
  enum EParams {
    kParamMix = 0,
    kParamFocus,
    kParamBypass,
    kParamProfile,
    kParamAuto,
    kParamRoom,
    kNumParams
  };

  enum ECtrlTags {
    kTagSpectrum = 100,
    kTagAutoBtn,
    kTagBypass,
    kTagPlot = 1000,
    kTagLicenseEntry = 2000,
    kTagLicensePaste = 2001,
    kTagLicenseStatus = 2002,
    kTagLicenseDialog = 2003
  };

  // Espectro / análisis
  static constexpr int kSpecFFTSize = 1024;    // tamaño de “ventana” de análisis
  static constexpr int kSpecBands   = 24;      // coincide con SpectrumControl

  // Delay/PreDelay límites
  static constexpr double kMaxDelayMs = 120.0;

public:
  IPlugEffect(const iplug::InstanceInfo& info);
  ~IPlugEffect() override;

  // Audio/DSP
  void OnReset() override;
#ifdef IPLUG_DSP
  void ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) override;
#endif

  // UI / Params
  void OnParamChange(int paramIdx) override;
  void OnParamChangeUI(int paramIdx, iplug::EParamSource source) override;
  void OnIdle() override;
  void OnUIOpen() override;

  // Decide y aplica valores "AUTO" (se llama en hilo de UI)
  void ApplyAutoTargetsUI();

  // License management
  LicenseManager& GetLicenseManager() { return mLicenseManager; }
  void OnLicenseEntered(const std::string& serial, const std::string& email);
  void ShowLicenseDialog();

private:
  // --- estado DSP sencillo (delay line para pre-delay si quieres ampliarlo)
  double                mSampleRate = 44100.0;
  int                   mDLSize = 0;
  std::vector<float>    mDL[2];
  int                   mWIdx = 0;
  float                 mDelaySamps = 0.f;

  // --- análisis espectral (Goertzel simplificado)
  std::array<float, kSpecFFTSize> mHann{};
  std::array<float, kSpecFFTSize> mSpecBuf{};
  std::array<float, kSpecFFTSize> mSpecBufOut{};
  std::array<float, kSpecBands>   mBandFreq{};
  std::array<float, kSpecBands>   mGoertCos{};
  std::array<float, kSpecBands>   mGoertSin{};
  std::array<float, kSpecBands>   mSpecInSmooth{};
  std::array<float, kSpecBands>   mSpecSmooth{};

  int                               mSpecWritePos = 0;
  std::atomic<bool>                 mSpecDirty{false};

  // --- UI references/flags
#if IPLUG_EDITOR
  iplug::igraphics::IControl*       mSpecUI = nullptr;
#endif
  double                            mLastAutoBPM = 120.0;
  bool                              mUIReadyOnce = false; // <- para disparar AUTO una vez cuando la UI ya existe

  // License management
  LicenseManager mLicenseManager;

  // Per-instance AUTO / meter state (no static in ProcessBlock)
  std::atomic<float> mAutoRMS{0.f};
  int mAutoIdleTick = 0;
  int mAutoCooldownTicks = 0;
  int mStableProfile = -1, mStableProfileCount = 0;
  int mStableRoom = -1, mStableRoomCount = 0;
  std::atomic<float> mVisPeakLin{0.f};
  std::atomic<float> mVisRmsLin{0.f};
  std::atomic<bool> mVisClip{false};
};
