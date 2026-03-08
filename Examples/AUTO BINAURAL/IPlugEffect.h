// IPlugEffect.h  — FUTURE ONE – AUTO BINAURAL (binaural placement + simple 3D field)
#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include <atomic>
#include <array>
#include <vector>
#include <algorithm>
#include <cmath>

// Nº de presets para MakeConfig
const int kNumPresets = 1;

enum EParams {
  kParamFocus = 0,
  kParamMix,
  kParamPan,
  kParamMode,
  kParamAutoState,
  kParamOutputTrim,
  kParamBypass,      // 0=Off, 1=On
  kNumParams
};

using namespace iplug;
using namespace igraphics;

// DSP core F1AutoBinaural (declaración completa, debe coincidir con IPlugEffect.cpp)
struct F1AutoBinaural
{
  enum EMode
  {
    kModeVocal = 0,
    kModeDrum,
    kModeInstrument,
    kModeBass
  };

  enum EAutoState
  {
    kAutoOff = 0,
    kAutoOn,
    kAutoLocked
  };

  enum EReferenceSource
  {
    kRefOff = 0,
    kRefSidechain,
    kRefFutureLink
  };

  void Reset(double sampleRate);

  void SetMode(int mode);
  void SetAutoState(int autoState);
  void SetReferenceSource(int refSrc);
  void SetFocus(float focusNorm);
  void SetMix(float mixNorm);
  void SetBasePan(float pan);
  void SetOutputTrimDb(float db);

  float GetPan()   const;
  float GetWidth() const;
  float GetDepth() const;

  void ProcessBlock(const sample* inL,
                    const sample* inR,
                    const sample* refL,
                    const sample* refR,
                    sample* outL,
                    sample* outR,
                    int nFrames);

private:
  // Helpers (definidos en IPlugEffect.cpp)
  void AnalyzeEnergy(const sample* inL,
                     const sample* inR,
                     const sample* refL,
                     const sample* refR,
                     int nFrames);
  void UpdateAutoTargets();
  void SmoothTargets(float s);
  void ApplyBinaural(const sample* inL,
                     const sample* inR,
                     sample* outL,
                     sample* outR,
                     int nFrames);

  // Estado interno (coincide con la implementación en .cpp)
  double mSampleRate = 44100.0;

  float mFocus   = 0.5f;   // 0..1
  float mMix     = 1.0f;   // 0..1
  float mBasePan = 0.0f;   // -1..1
  float mOutputTrimAmp = 1.0f;

  int  mMode       = kModeVocal;
  EAutoState      mAutoState  = kAutoOff;
  EReferenceSource mRefSource = kRefOff;

  float mEnvIn  = 0.0f;
  float mEnvRef = 0.0f;

  float mPan   = 0.0f;
  float mWidth = 1.0f;
  float mDepth = 0.2f;

  float mPanTarget   = 0.0f;
  float mWidthTarget = 1.0f;
  float mDepthTarget = 0.2f;

  float mLowL_z1 = 0.0f;
  float mLowR_z1 = 0.0f;
  float mDepthLPAlpha = 0.1f;

  // DC blocker (uno por canal)
  float mDC_x1L = 0.0f, mDC_y1L = 0.0f;
  float mDC_x1R = 0.0f, mDC_y1R = 0.0f;
  float mDC_R   = 0.0f; // coeficiente del polo
};

class IPlugEffect : public Plugin {
public:
  IPlugEffect(const InstanceInfo& info);
  void OnReset() override;
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnIdle() override;
private:
  F1AutoBinaural mBinaural;
};
