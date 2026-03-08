#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "LicenseManager.h" // <- sistema de licencias

#include <string>

/** Índices de parámetros (deben coincidir con IPlugEffect.cpp) */
enum EParams : int
{
  // Controles principales
  kParamMix = 0,
  kParamGain,
  kParamOutput,
  kParamBypass,

  // Bitmask de modos y flags individuales (UI)
  kParamProfile,  // bitmask (AUTO/WARM/NOISE/AIR)
  kParamAuto,
  kParamWarm,
  kParamNoise,
  kParamAir,

  // Entrada / preamp
  kParamHPFFreq,
  kParamPreampDrive,

  // De-esser
  kParamDeesserAmount,
  kParamDeesserFreq,
  kParamDeesserThreshold,
  kParamDeesserRatio,

  // Compresor principal
  kParamCompThreshold,
  kParamCompRatio,
  kParamCompAttack,
  kParamCompRelease,

  // Compresión paralela
  kParamCompMix,
  kParamCompParaThreshold,
  kParamCompParaRatio,
  kParamCompParaHPF,

  // Tono
  kParamWarmAmount,
  kParamAirAmount,

  // Limiter / AutoGain
  kParamLimiterThreshold,
  kParamLimiterOn,
  kParamAutoGainTarget,
  kParamAutoGainOn,

  // Oversampling
  kParamOS,

  kNumParams // <-- SIEMPRE EL ÚLTIMO
};

/** Tags para controles UI que el código busca por tag */
enum ECtrlTags : int
{
  kTagPlot = 1000,
  kCtrlTagMeter,
  kTagFocusKnob,
  kTagMixKnob,
  kTagLicenseDialog
  // Nota: el overlay usa kTagLicenseDialog + 1
};

/** Plugin principal */
class IPlugEffect final : public iplug::Plugin
{
public:
  IPlugEffect(const iplug::InstanceInfo& info);

  /** DSP **/
  void ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) override;
  void OnReset() override;
  void OnIdle() override;

#if IPLUG_EDITOR
  /** UI **/
  void OnUIOpen() override;

  /** Llamado por el diálogo de licencia cuando el usuario pulsa "Activate" */
  void DoActivateLicense(const std::string& email, const std::string& serial, bool notifyUI);
  void OnLicenseEntered(const std::string& email, const std::string& serial);

  /** Mostrar el diálogo de licencia desde el botón de la cabecera */
  void ShowLicenseDialog();
#endif

  /** Acceso al gestor de licencias (lo usa la UI) */
  LicenseManager& GetLicenseManager() { return mLicenseManager; }
  const LicenseManager& GetLicenseManager() const { return mLicenseManager; }

private:
  LicenseManager mLicenseManager{};
  bool        mLicenseOK = false;
  std::string mLicenseStatus;
  std::string mLicenseEmail;
  std::string mLicenseSerial;
};
