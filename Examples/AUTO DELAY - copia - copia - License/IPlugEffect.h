#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include <array>
#include <vector>
#include "LicenseManager.h"

// ---------------- Parameters ----------------
enum EParams
{
  kParamMix = 0,     // %
  kParamFocus,       // Time (ms)
  kParamBypass,      // On/Off
  kParamProfile,     // VOCAL/DRUM/INSTRUMENT/BASS
  kParamAuto,        // Auto On/Off
  kNumParams
};

// ---------------- UI Control Tags ----------------
enum ECtrlTags
{
  kTagAutoBtn = 100,
  kTagBypass,
  kTagSpectrum = 900,
  kTagPlot = 1000,
  kTagLicenseEntry = 2000,
  kTagLicensePaste = 2001,
  kTagLicenseStatus = 2002,
  kTagLicenseDialog = 2003
};

using namespace iplug;

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

  void OnReset() override;
  void OnParamChange(int paramIdx) override;

  // Reaccionar en UI (cuando cambian parámetros desde UI/host)
  void OnParamChangeUI(int paramIdx, EParamSource source) override;

  // “tick” de UI
  void OnIdle() override;
  void OnUIOpen() override;

  // Empuje de AUTO (opción de forzar primer push)
  void ApplyAutoTargetsUI(bool force = false);

  // License management
  LicenseManager& GetLicenseManager() { return mLicenseManager; }
#if IPLUG_EDITOR
  void DoActivateLicense(const std::string& email, const std::string& serial, bool notifyUI);
  void OnLicenseEntered(const std::string& email, const std::string& serial);
  void ShowLicenseDialog();
#endif

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

private:
  // ---------- Spectrum (DSP -> UI) ----------
  static constexpr int kSpecBands   = 24;
  static constexpr int kSpecFFTSize = 1024;

  double mSampleRate = 44100.0;

  // Buffers de entrada y salida para análisis
  std::array<float, kSpecFFTSize> mSpecBuf{};     // IN
  std::array<float, kSpecFFTSize> mSpecBufOut{};  // OUT
  int mSpecWritePos = 0;

  // Ventana y tablas
  std::array<float, kSpecFFTSize> mHann{};
  std::array<float, kSpecBands>   mBandFreq{};

  // Magnitudes suavizadas (UI)
  std::array<float, kSpecBands>   mSpecInSmooth{};   // IN
  std::array<float, kSpecBands>   mSpecSmooth{};     // OUT

  // ---------- Delay (DSP) ----------
  static constexpr int kMaxDelayMs = 3000; // 3 s máx.
  int   mDLSize   = 0;                     // tamaño del buffer circular
  int   mWIdx     = 0;                     // índice de escritura
  float mDelaySamps = 0.f;                 // tiempo en muestras (suavizado)
  float mFeedback   = 0.35f;               // realimentación
  float mEnv        = 0.f;                 // follower para AUTO TIME

  std::vector<float> mDL[2];               // buffers por canal

  // ---------- Estado de AUTO (UI) ----------
  bool   mAutoPrimePending = false; // forzar primer push al activar AUTO
  double mLastAutoPushedMs  = -1.0;
  double mLastAutoPushedMix = -1.0;
  int    mAutoCooldown      = 0;
  
  // Valores visuales normalizados para overlays (no afectan parámetros reales)
  double mAutoVisualMixNorm   = 0.5;
  double mAutoVisualFocusNorm  = 0.25;

  // License management
  LicenseManager mLicenseManager;
  bool        mLicenseOK = false;
  std::string mLicenseStatus;
  std::string mLicenseEmail;
  std::string mLicenseSerial;
};
