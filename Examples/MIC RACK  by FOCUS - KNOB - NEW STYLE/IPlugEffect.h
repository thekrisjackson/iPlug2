#pragma once
#include "IPlug_include_in_plug_hdr.h"

#include "F1License.h"

#include <string>

// -------------------------------
// Parámetros del plugin
// -------------------------------
enum EParams
{
  kParamMix = 0,      // 0..100 %
  kParamFocus,        // -24..+24 dB
  kParamBypass,       // on/off
  kParamProfile,      // bitmask de modos 0..15 (AUTO/WARM/NOISE/AIR)

  // Filtros individuales (para AUTO)
  kParamHPFFreq,      // 20..200 Hz
  kParamPeakFreq,     // 500..8000 Hz
  kParamPeakGain,     // -12..+12 dB
  kParamHighShelfFreq,// 2000..20000 Hz
  kParamHighShelfGain,// -12..+12 dB

  // NUEVOS toggles (pills)
  kParamVocal,
  kParamDrum,
  kParamGuitar,
  kParamBass,

  kNumParams
};

// -------------------------------
// Tags de controles (UI)
// -------------------------------
enum ECtrlTags
{
  kTagPlot = 0 // espectro
};

// -------------------------------
// Clase principal del plugin
// -------------------------------
class IPlugEffect final : public iplug::Plugin
{
public:
  IPlugEffect(const iplug::InstanceInfo& info);

  void OnReset() override {}      // inline para no duplicar definición
  void OnIdle() override;         // fuerza repintado del espectro
  void OnParamChange(int paramIdx) override;

#if IPLUG_DSP
  void ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) override;
#endif

  bool SerializeState(iplug::IByteChunk& chunk) const override;
  int  UnserializeState(const iplug::IByteChunk& chunk, int startPos) override;

  bool IsFullyLicensed() const { return mLicense.IsLicensed(); }
  const std::string& LicenseStatusText() const { return mLicense.LastMessage(); }
  const std::string& PendingSerial() const { return mLicense.PendingSerial(); }

  bool ApplySerialFromUI(const std::string& serial, std::string& outMessage);

private:
  void UpdateLicenseForSampleRate(double sr);
  void ApplyAutoPreset();
  void AnalyzeAudioAndAdjustAuto(double rmsDB, double peakDB, double spectralCentroid);
  void UpdateAutoParameters();

  F1::Licensing::Module mLicense { PLUG_NAME, PLUG_MFR }; // inicializar con nombre/mfr del plug
  bool mAutoPresetApplied = false;
  
  // Análisis de audio para AUTO
  double mAudioRMS = -60.0;        // RMS en dB
  double mAudioPeak = -60.0;       // Peak en dB
  double mSpectralCentroid = 2000.0; // Centroide espectral en Hz
  int mAnalysisFrames = 0;        // Contador de frames analizados
  float mHighPassZ1 = 0.f;        // Estado del filtro de paso alto para análisis
  static constexpr int kAnalysisWindow = 48000; // ~1 segundo a 48kHz
};
