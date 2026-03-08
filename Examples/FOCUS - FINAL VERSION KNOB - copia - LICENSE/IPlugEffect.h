#pragma once

// ¡ESTO DEBE IR PRIMERO!
#include "config.h"

#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"
#include "LicenseManager.h"

#include <string>

enum EParams
{
  kParamMix = 0,
  kParamFocus,
  kParamBypass,
  kParamProfile,
  kNumParams
};

enum ECtrlTags
{
  kTagPlot = 1000,
  kTagLicenseEntry = 2000,
  kTagLicensePaste = 2001,
  kTagLicenseStatus = 2002,
  kTagLicenseDialog = 2003
};

// Usa el macro para que cuadre con config.h
class PLUG_CLASS_NAME final : public iplug::Plugin
{
public:
  PLUG_CLASS_NAME(const iplug::InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) override;
#endif

#if IPLUG_EDITOR
  void OnIdle() override;
  void OnUIOpen() override;
#endif

  // License management
  LicenseManager& GetLicenseManager() { return mLicenseManager; }
#if IPLUG_EDITOR
  void DoActivateLicense(const std::string& email, const std::string& serial, bool notifyUI);
  void OnLicenseEntered(const std::string& email, const std::string& serial);
  void ShowLicenseDialog();
#endif

private:
  LicenseManager mLicenseManager;
  bool        mLicenseOK = false;
  std::string mLicenseStatus;
  std::string mLicenseEmail;
  std::string mLicenseSerial;
};
