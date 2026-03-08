#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"
#include <array>
#include <vector>
#include <atomic>

// Licencia HMAC (header-only)
#include "IPlug2LicenseHMAC.h"

using namespace iplug;
using namespace iplug::igraphics;

// ===================== Config general =====================
static constexpr int   kNumPresets  = 1;
static constexpr int   kMaxDelayMs  = 2000;
static constexpr int   kSpecFFTSize = 1024;
static constexpr int   kSpecBands   = 24;

// ===================== Parámetros =====================
enum EParams
{
  kParamMix = 0,      // %
  kParamFocus,        // ms (con subdivs cuando AUTO)
  kParamBypass,       // on/off
  kParamProfile,      // VOCAL/DRUM/INSTRUMENT/BASS
  kParamAuto,         // AUTO on/off
  kNumParams
};

// ===================== Tags de controles (UI) =====================
enum ECtrlTags
{
  kTagAutoBtn = 100,
  kTagBypass,
  kTagSpectrum = 900,
  kTagMeter    = 2001
};

// ===================== Clase principal =====================
class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

  void OnReset() override;
  void OnParamChange(int paramIdx) override;
  void OnParamChangeUI(int paramIdx, EParamSource source) override;
  void OnIdle() override;

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

  // Estado (incluye licencia)
  bool SerializeState(IByteChunk& chunk) const override;
  int  UnserializeState(const IByteChunk& chunk, int startPos) override;

  // === AUTO (ajuste de targets desde UI) ===
  void ApplyAutoTargetsUI(bool force = false);

private:
  // ======= Licencia =======
  iplug::lic_hmac::Config  mLicCfg { "AutoDelay", 20.0, 1.0 /* mute DEMO */ };
  iplug::lic_hmac::Module  mLic    { mLicCfg };
  iplug::lic_hmac::Tags    mLicTags{};

  // ======= Delay =======
  int   mSampleRate   = 48000;
  int   mDLSize       = 0;
  int   mWIdx         = 0;
  float mFeedback     = 0.35f;
  float mDelaySamps   = 0.f;
  std::array<std::vector<float>,2> mDL { std::vector<float>{}, std::vector<float>{} };

  // ======= Spectrum / análisis =======
  int mSpecWritePos = 0;
  std::array<float, kSpecFFTSize> mHann{};
  std::array<float, kSpecFFTSize> mSpecBuf{};     // entrada (mono)
  std::array<float, kSpecFFTSize> mSpecBufOut{};  // salida (mono)
  std::array<float, kSpecBands>   mSpecSmooth{};
  std::array<float, kSpecBands>   mSpecInSmooth{};
  std::array<float, kSpecBands>   mBandFreq{};

  // ======= AUTO UI memory =======
  bool   mAutoPrimePending = false;
  double mLastAutoPushedMs  = -1.0;
  double mLastAutoPushedMix = -1.0;
  int    mAutoCooldown      = 0;
};
