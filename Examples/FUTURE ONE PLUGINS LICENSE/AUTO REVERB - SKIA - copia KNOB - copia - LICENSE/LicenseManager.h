#pragma once

#include <string>
#include <atomic>
#include <chrono>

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

  // Validate serial number
  bool ValidateSerial(const std::string& serial);
  
  // Get current license status
  LicenseStatus GetStatus() const { return mStatus.load(); }
  
  // Check if currently in demo mute period
  bool IsMuted() const;
  
  // Update demo mute timer (call from ProcessBlock)
  void UpdateDemoTimer(double sampleRate, int nFrames);
  
  // Load license from file
  void LoadLicense();
  
  // Save license to file
  void SaveLicense(const std::string& serial);
  
  // Get demo time remaining (in seconds)
  double GetDemoTimeRemaining() const;
  
  // Get demo mute duration (in seconds)
  double GetDemoMuteDuration() const { return DEMO_MUTE_DURATION; }
  
  // Get demo play duration (in seconds)
  double GetDemoPlayDuration() const { return DEMO_PLAY_DURATION; }

  // Set activation email (from API response)
  void SetActivationEmail(const std::string& email);

private:
  static constexpr double DEMO_PLAY_DURATION = 30.0;  // 30 seconds of play
  static constexpr double DEMO_MUTE_DURATION = 5.0;  // 5 seconds of mute
  
  // Valid serial numbers (in production, these would be generated server-side)
  static constexpr const char* VALID_SERIALS[] = {
    "AUTORVB-2025-ABCD-1234-EFG",
    "AUTORVB-2025-WXYZ-5678-IJK",
    "AUTORVB-2025-MNOP-9012-QRS",
    "AUTORVB-2025-UVWX-3456-YZA",
    "AUTORVB-2025-CDEF-7890-GHI"
  };
  static constexpr int NUM_VALID_SERIALS = 5;
  
  std::atomic<LicenseStatus> mStatus;
  std::atomic<double> mDemoTimer;  // Current timer value
  std::atomic<bool> mIsMuted;      // Currently muted?
  
  std::string mSerial;
  std::string mActivationEmail;
  std::string GetLicenseFilePath() const;
  
  // Simple hash-based validation (in production, use proper crypto)
  bool IsValidSerialFormat(const std::string& serial) const;
  bool CheckSerialHash(const std::string& serial) const;
};

