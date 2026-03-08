// IPlugEffect.h  — DSP mejorado (YIN + smoothing + hard-robotic limpio)
#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include <atomic>
#include <array>
#include <vector>
#include <algorithm>

// Nº de presets para MakeConfig
const int kNumPresets = 1;

enum EParams
{
  kGain = 0,   // “TUNE amount” 0..100 (%)
  kNumParams
};

// Tags para localizar controles del UI
enum ECtrlTags
{
  kTagKeyText = 1000,
  kTagConfLabel,
  kTagConfValue,
  kTagConfBar,
  kTagTuneKnob,
  kTagAutoBtn,
  kTagBypassBtn,
  kTagAutoStateTxt,
  kTagBypStateTxt,
  kTagKnobCenterNote
};

using namespace iplug;
using namespace igraphics;

class IPlugEffect final : public Plugin
{
public:
  IPlugEffect(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

  void OnIdle() override;

private:
  // ======== DETECCIÓN Y CUANTIZACIÓN MUSICAL ========
  // YIN: devuelve F0 (Hz) y pone pOut en [0..1] como "periodicidad" (1=voz clara)
  double YinF0(const float* x, int N, int sr, float& pOut);
  void   UpdatePitchClass(float f0, float energy);
  void   GuessKeyScale(int& tonicPC, bool& isMinor, float& conf);
  int    NearestMidiInScale(double midi, int tonicPC, bool isMinor);

  // ======== SHIFT por resampling fraccional (cúbica + slew) ========
  struct ShiftState
  {
    std::vector<float> tail;
    double readIdx = 0.0;
    double incSm   = 1.0;   // incremento suavizado (1/ratio)

    // Low-pass anti alias (estado)
    float  lp_z1   = 0.f;

    // Note-hold para estabilizar target
    int    lastMidiTgt = 0;
    int    holdLeft    = 0;
  };
  std::vector<ShiftState> mSh; // por canal

  // ======== ESTADO AUTO/BYPASS ========
  std::atomic<bool>  mAutoOn{false};
  std::atomic<bool>  mBypass{false};

  // ======== ANÁLISIS y COMUNICACIÓN UI ========
  std::array<float, 12> mHist{};
  std::atomic<int>   mPitchClass{-1};  // 0..11 (C..B)
  std::atomic<int>   mIsMinor{0};      // 0 mayor, 1 menor
  std::atomic<float> mConfidence{0.f};

  std::atomic<int>   mCurNotePC{-1};
  std::atomic<bool>  mHasNote{false};

  std::atomic<float> mAutoAmount{0.f};

  // ======== LÓGICA DE “FIJAR” TONO/ESCALA ========
  std::atomic<bool>  mKeyLocked{false};
  int   mLockHoldSamples = 0;
  int   mSilenceSamples  = 0;
  int   mSR = 44100;

  // ======== Suavizado del objetivo (median-of-5 en semitonos) ========
  double mTargetBuf[5] = {0,0,0,0,0};
  int    mTargetCount  = 0;
  int    mTargetWrite  = 0;

  inline double AddTargetAndMedian(double midi)
  {
    mTargetBuf[mTargetWrite] = midi;
    mTargetWrite = (mTargetWrite + 1) % 5;
    if (mTargetCount < 5) mTargetCount++;

    // copia y ordena
    double tmp[5]; for(int i=0;i<mTargetCount;++i) tmp[i]=mTargetBuf[i];
    std::sort(tmp, tmp + mTargetCount);
    int mid = mTargetCount/2;
    return tmp[mid]; // mediana
  }
};
