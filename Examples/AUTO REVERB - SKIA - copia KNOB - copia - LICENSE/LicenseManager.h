#pragma once

#include <string>
#include <atomic>
#include <mutex>
#include <cstdint>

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

  LicenseStatus GetStatus() const { return mStatus.load(); }

  bool IsMuted() const;
  void UpdateDemoTimer(double deltaSeconds);
  double GetDemoTimeRemaining() const;
  double GetDemoMuteDuration() const { return DEMO_MUTE_DURATION; }
  double GetDemoPlayDuration() const { return DEMO_PLAY_DURATION; }

  void LoadLicense();
  void StartActivation(const std::string& serial, const std::string& email);
  void StartDeactivation();
  bool ConsumeActivationMessage(std::string& message, bool& ok, bool& loginRequired, std::string& loginUrl);
  void TickAutoRenew();

  std::string GetStoredSerial() const;
#ifdef LICENSE_DEBUG
  bool RunLicenseSelfTest(const std::string& testSerial,
                          const std::string& email = std::string());
#endif

private:
  static constexpr double DEMO_PLAY_DURATION = 30.0;
  static constexpr double DEMO_MUTE_DURATION = 5.0;
  static constexpr int64_t kGracePeriodSec = 7 * 24 * 60 * 60;

  struct TokenPayload
  {
    std::string serial;
    std::string serialHash;
    std::string productId;
    std::string machineId;
    std::string licenseToken;
    int64_t lastCheck = 0;
    int64_t licensedUntil = 0;
  };

  std::atomic<LicenseStatus> mStatus;
  std::atomic<double> mDemoTimer;
  std::atomic<bool> mIsMuted;

  std::string mStoredSerial;
  TokenPayload mToken;
  std::string mMachineId;

  std::atomic<bool> mActivationInProgress;
  std::atomic<bool> mRenewInProgress;

  std::mutex mMessageMutex;
  bool mHasMessage = false;
  bool mMessageOk = false;
  bool mLoginRequired = false;
  std::string mLoginUrl;
  std::string mMessage;

  std::string GetLicenseFilePath() const;
  std::string GetMachineId();
  std::string GetMachineName();
  void SaveTokenFile(const TokenPayload& payload, const std::string& email);
  bool LoadTokenFile(TokenPayload& payload, std::string& email);
  void ClearTokenFile();

  bool CheckLicense(const std::string& serial, const std::string& email,
                    bool& outLoginRequired, std::string& outLoginUrl,
                    std::string& outStatusText, std::string& outMessage, uint32_t& outStatus);
  bool ActivateLicense(const std::string& serial, const std::string& email,
                       const std::string& machineId, const std::string& machineName,
                       std::string& outMessage, uint32_t& outStatus,
                       std::string& outLicenseToken, int64_t& outExpiresAt);
  bool RefreshLicense(const std::string& licenseToken,
                      const std::string& machineId,
                      std::string& outMessage, std::string& outReason,
                      uint32_t& outStatus,
                      std::string& outLicenseToken, int64_t& outExpiresAt);
  bool DeactivateLicense(const std::string& serial, const std::string& machineId,
                         std::string& outMessage, uint32_t& outStatus);

  bool VerifyLicenseToken(const std::string& token,
                          const std::string& machineId,
                          const std::string& productId,
                          std::string& outSerial,
                          int64_t& outExp);

  void SetMessage(const std::string& msg, bool ok, bool loginRequired, const std::string& loginUrl);
  bool IsValidSerialFormat(const std::string& serial) const;
  void SetDemo();
  void SetInvalid();
};
