#pragma once

#include "IPlug_include_in_plug_hdr.h"

const int kNumPresets = 1;

enum EParams
{
  kFocus = 0,
  kMix,
  kOutputGain,
  kAutoState,
  kInputType,
  kBypass,
  kABSlot,
  kCopyAToB,
  kCopyBToA,
  kPresetSelect,
  kResetAll,
  kMeterN,
  kMeterNoise,
  kMeterBox,
  kMeterHiss,
  kMeterHarsh,
  kOutputMeter,
  kNumParams
};

enum EAutoState { kAutoOff = 0, kAutoOn = 1, kAutoLocked = 2 };
enum EInputType { kInputUSB = 0, kInputCheapCondenser = 1, kInputHeadsetPodcast = 2, kInputStreamMic = 3 };

// --- Analysis: short-term + long-term smoothed features for adaptive processing ---
struct CheapMicAnalysis
{
  float rms = 0.f;
  float peak = 0.f;
  float noiseFloor = 0.f;
  float voiceActivity = 0.f;   // 0..1 confidence
  float spectralTilt = 0.f;     // low vs high balance
  float rumble = 0.f;           // 20–80 Hz
  float mud = 0.f;              // 120–250 Hz
  float boxiness = 0.f;         // 250–600 Hz
  float nasal = 0.f;            // 700 Hz–1.5 kHz
  float presence = 0.f;         // 2–5 kHz
  float harshness = 0.f;        // 5–8 kHz
  float hiss = 0.f;             // 8–12 kHz
};

// --- Smoothed targets derived from analysis + input type profile (no zipper) ---
struct AdaptiveTargets
{
  float hpfFc = 80.f;
  float denoiseThreshDb = -40.f;
  float denoiseRatio = 2.f;
  float mudCut = 0.f;
  float boxyCut = 0.f;
  float nasalCut = 0.f;
  float presenceDb = 0.f;
  float harshCut = 0.f;
  float hissCut = 0.f;
  float warmthAmount = 0.5f;
  float compThreshDb = -12.f;
  float compRatio = 2.f;
  float compAmount = 0.5f;
};

// --- Per–input-type profile weights (applied on top of FOCUS scaling) ---
struct InputTypeProfile
{
  float hpfBaseMin = 60.f, hpfBaseMax = 100.f;
  float denoiseStrength = 0.5f;
  float mudCutBias = 0.f, boxyCutBias = 0.f, nasalCutBias = 0.f;
  float presenceBias = 0.f, harshCutBias = 0.f, hissCutBias = 0.f;
  float warmthBias = 0.5f;
  float compStrength = 0.5f;
};

using namespace iplug;
using namespace igraphics;

class CheapMicEnhancer final : public Plugin
{
public:
  CheapMicEnhancer(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

private:
  void OnReset() override;
  void OnParamChange(int paramIdx) override;

  double mSampleRate = 44100.0;
  double mSnapshotA[6] = {};
  double mSnapshotB[6] = {};
  double mCurrentPresetValues[6] = {};
  float mOutputPeakHold = 0.f;

  // Analysis: one-pole filter states for band energy (per channel)
  float mLpf80[2] = {0.f}, mLpf250[2] = {0.f}, mLpf600[2] = {0.f}, mLpf1500[2] = {0.f};
  float mLpf4k[2] = {0.f}, mLpf8k[2] = {0.f}, mLpf12k[2] = {0.f};
  float mRmsFast[2] = {0.f}, mRmsSlow[2] = {0.f};
  float mNoiseFloor[2] = {0.f};
  float mPeakEnv[2] = {0.f};

  // Processing: filter state (stable HPF use x1/y1)
  float mDcBlocker_x1[2] = {0.f}, mDcBlocker_y1[2] = {0.f};
  float mHPF_x1[2] = {0.f}, mHPF_y1[2] = {0.f};
  float mExpanderEnv[2] = {0.f};
  float mExpanderGainSmoothed[2] = {1.f};
  float mMudLp[2] = {0.f}, mBoxyLp[2] = {0.f}, mNasalLp[2] = {0.f};
  float mPresLp[2] = {0.f}, mHarshLp[2] = {0.f}, mHissLp[2] = {0.f};
  float mWarmLp[2] = {0.f};
  float mCompEnv[2] = {0.f};
  float mCompGainSmoothed[2] = {1.f};
  float mEnableRamp = 0.f;  // smooth enable/disable crossfade (0 = dry, 1 = processed)
  float mOutputTrimSmoothed = 1.f;

  // Smoothed targets (applied each block)
  AdaptiveTargets mTargetsSmoothed;

  // Analysis output (for UI meters and target computation)
  CheapMicAnalysis mAnalysis;

  // AUTO Noise Learning: first 0.5s learn noise floor for better denoise
  float mNoiseLearn = 0.f;
  float m