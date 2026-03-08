#pragma once
#include <string>
#include <atomic>

/*
  Future One - LicenseManager (Mic Rack)
  ------------------------------------------------------------
  Lightweight local state + demo-mute helper.

  Online activation is handled by IPlugEffect::DoActivateLicense()
  via MIC_RACK_CheckLicense() calling futureoneaudio.com/api/activate.
  After successful activation, the plugin calls:
    SetActivationEmail(email);
    ValidateSerial(serial);
  to persist the serial locally and switch to Licensed.
*/

class LicenseManager
{
public:
  enum class LicenseState
  {
    kUnlicensedDemo,
    kLicensed,
    kInvalid
  };

  LicenseManager();
  ~LicenseManager() = default;

  void SetActivationEmail(const std::string& email);

  bool ValidateSerial(const std::string& serial);
  bool ValidateSerial(const std::string& serial, const std::string& email)
  {
    SetActivationEmail(email);
    return ValidateSerial(serial);
  }

  LicenseState GetStatus() const { return mStatus.load(); }
  bool IsMuted() const;

  void UpdateDemoTimer(double sampleRate, int nFrames);
  void UpdateDemoTimer(double deltaSeconds);

  void LoadLicense();
  void SaveLicense(const std::string& serial);

  double GetDemoTimeRemaining() const;
  double GetDemoMuteDuration() const { return kDemoMuteSeconds; }
  double GetDemoPlayDuration() const { return kDemoPlaySeconds; }

private:
  static constexpr double kDemoPlaySeconds = 30.0;
  static constexpr double kDemoMuteSeconds = 5.0;

  std::atomic<LicenseState> mStatus{LicenseState::kUnlicensedDemo};
  std::atomic<double> mDemoTimer{kDemoPlaySeconds};
  std::atomic<bool> mMuted{false};
  std::string mActivationEmail;
  std::string mSerial;

  std::string GetLicenseFilePath() const;
  static std::string NormalizeSerial(std::string s);
  static bool LooksLikeSerial(const std::string& s);
};
