#pragma once

#include <string>
#include <atomic>

/*
  Future One - LicenseManager (Auto Delay)
  ------------------------------------------------------------
  Lightweight local state + demo-mute helper.

  Online activation is handled by IPlugEffect::DoActivateLicense()
  via AUTO_DELAY_CheckLicense() calling futureoneaudio.com/api/activate.
  After successful activation, the plugin calls:
    SetActivationEmail(email);
    ValidateSerial(serial);
  to persist the serial locally and switch to Licensed.
*/

class LicenseManager
{
public:
  enum class LicenseStatus
  {
    Demo,
    Licensed,
    Invalid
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

  LicenseStatus GetStatus() const { return mStatus.load(); }
  bool IsMuted() const;

  void UpdateDemoTimer(double sampleRate, int nFrames);
  void UpdateDemoTimer(double deltaSeconds);

  void LoadLicense();
  void SaveLicense(const std::string& serial);

  double GetDemoTimeRemaining() const;
  double GetDemoMuteDuration() const { return DEMO_MUTE_DURATION; }
  double GetDemoPlayDuration() const { return DEMO_PLAY_DURATION; }

private:
  static constexpr double DEMO_PLAY_DURATION = 30.0;
  static constexpr double DEMO_MUTE_DURATION = 5.0;

  std::atomic<LicenseStatus> mStatus { LicenseStatus::Demo };
  std::atomic<double> mDemoTimer { DEMO_PLAY_DURATION };
  std::atomic<bool> mIsMuted { false };

  std::string mSerial;
  std::string mActivationEmail;

  std::string GetLicenseFilePath() const;
  static std::string NormalizeSerial(std::string s);
  static bool LooksLikeSerial(const std::string& s);
};
