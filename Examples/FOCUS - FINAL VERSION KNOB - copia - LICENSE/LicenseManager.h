#pragma once

#include <string>
#include <atomic>
#include <chrono>

/*
  Future One - LicenseManager (FOCUS)
  -----------------------------------
  Local license state and demo-mute only.
  Online activation is handled by IPlugEffect::DoActivateLicense()
  via FOCUS_CheckLicense() calling futureoneaudio.com/api/activate.
  After success, the plugin calls MarkLicensed(email, serial) to persist.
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

  // Format-only check (used before calling API from IPlugEffect)
  bool ValidateSerialFormat(const std::string& serial) const;

  // Like MIC RACK: validate format, persist, set Licensed. Used for offline activation.
  bool ValidateSerial(const std::string& serial);
  bool ValidateSerial(const std::string& serial, const std::string& email)
  {
    SetActivationEmail(email);
    return ValidateSerial(serial);
  }

  void SetDemo();
  void SetInvalid();

  LicenseStatus GetStatus() const { return mStatus.load(); }

  bool IsMuted() const;

  void UpdateDemoTimer(double deltaSeconds);

  void LoadLicense();

  void SaveLicense(const std::string& email, const std::string& serial);

  void MarkLicensed(const std::string& email, const std::string& serial);

  double GetDemoTimeRemaining() const;

  double GetDemoMuteDuration() const { return DEMO_MUTE_DURATION; }
  double GetDemoPlayDuration() const { return DEMO_PLAY_DURATION; }

private:
  static constexpr double DEMO_PLAY_DURATION = 30.0;
  static constexpr double DEMO_MUTE_DURATION = 5.0;

  std::atomic<LicenseStatus> mStatus;
  std::atomic<double> mDemoTimer;
  std::atomic<bool> mDemoMuted;

  std::string mSerial;
  std::string mActivationEmail;

  std::string GetLicenseFilePath() const;
  static std::string NormalizeSerial(std::string s);
  static bool LooksLikeSerial(const std::string& s);
};
