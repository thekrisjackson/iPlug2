#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include <array>
#include <vector>
#include <atomic>

// Adelanta el tipo correcto del control de IGraphics
namespace iplug { namespace igraphics { class IControl; } }

// ---------------- Parameters ----------------
enum EParams
{
  kParamMix = 0,     // %
  kParamFocus,       // Time (ms) -> usado como RT60 (ms) en el reverb
  kParamBypass,      // On/Off
  kParamProfile,     // VOCAL/DRUM/INSTRUMENT/BASS
  kParamAuto,        // Auto On/Off (predelay sync)
  kParamRoom,        // selector de sala
  kNumParams
};

// ---------------- UI Control Tags ----------------
enum ECtrlTags
{
  kTagAutoBtn = 100,
  kTagBypass,
  kTagSpectrum = 900
};

using namespace iplug;

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

  void OnReset() override;
  void OnParamChange(int paramIdx) override;
  void OnIdle() override;
  void OnParamChangeUI(int paramIdx, EParamSource source) override; // NEW

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

private:
  void ApplyAutoTargetsUI(); // NEW

  // ---------- Spectrum (DSP -> UI) ----------
  static constexpr int kSpecBands   = 24;
  static constexpr int kSpecFFTSize = 1024;

  double mSampleRate = 44100.0;

  std::array<float, kSpecFFTSize> mSpecBuf{};     // IN
  std::array<float, kSpecFFTSize> mSpecBufOut{};  // OUT
  int mSpecWritePos = 0;

  // ventana / tablas
  std::array<float, kSpecFFTSize> mHann{};
  std::array<float, kSpecBands>   mBandFreq{};
  // PrecÃ¡lculo trigonomÃ©trico para Goertzel
  std::array<float, kSpecBands>   mGoertCos{};  // cos(w) por banda
  std::array<float, kSpecBands>   mGoertSin{};  // sin(w) por banda

  // magnitudes suavizadas (UI)
  std::array<float, kSpecBands>   mSpecInSmooth{};   // IN (gris)
  std::array<float, kSpecBands>   mSpecSmooth{};     // OUT (Ã¡mbar)

  // seÃ±al para UI
  std::atomic<bool> mSpecDirty{false};
  iplug::igraphics::IControl* mSpecUI = nullptr;

  // ---------- Delay (legacy, no usado por el nuevo DSP) ----------
  static constexpr int kMaxDelayMs = 3000; // 3 s mÃ¡x.
  int   mDLSize   = 0;
  int   mWIdx     = 0;
  float mDelaySamps = 0.f;
  float mFeedback   = 0.35f;
  float mEnv        = 0.f;
  std::vector<float> mDL[2];

  // recordar BPM para re-aplicar AUTO al cambiar el tempo
  double mLastAutoBPM = -1.0;
};