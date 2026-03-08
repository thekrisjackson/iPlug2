#include "LicenseManager.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")
#else
#include <pwd.h>
#include <unistd.h>
#include <sys/stat.h>
#endif

LicenseManager::LicenseManager()
  : mStatus(LicenseStatus::Demo)
  , mDemoTimer(DEMO_PLAY_DURATION)
  , mIsMuted(false)
{
  LoadLicense();
}

bool LicenseManager::ValidateSerial(const std::string& serial)
{
  if (serial.empty())
  {
    mStatus = LicenseStatus::Demo;
    return false;
  }
  
  // Normalize serial (remove spaces, convert to uppercase)
  std::string normalized = serial;
  // Remove all whitespace characters
  normalized.erase(std::remove_if(normalized.begin(), normalized.end(), 
                                  [](char c) { return std::isspace(static_cast<unsigned char>(c)); }), 
                   normalized.end());
  // Convert to uppercase
  std::transform(normalized.begin(), normalized.end(), normalized.begin(), 
                 [](unsigned char c) { return std::toupper(c); });
  
  // Check format
  if (!IsValidSerialFormat(normalized))
  {
    mStatus = LicenseStatus::Invalid;
    return false;
  }
  
  // Check against valid serials - compare directly without extra normalization since they're already in correct format
  for (int i = 0; i < NUM_VALID_SERIALS; ++i)
  {
    // Get valid serial - it's already in uppercase and correct format
    std::string validSerial(VALID_SERIALS[i]);
    
    // Direct comparison (both should be normalized the same way)
    if (normalized == validSerial)
    {
      mStatus = LicenseStatus::Licensed;
      mSerial = normalized;
      SaveLicense(normalized);
      mDemoTimer = DEMO_PLAY_DURATION;
      mIsMuted = false;
      return true;
    }
  }
  
  // Additional hash-based check for extended serials
  if (CheckSerialHash(normalized))
  {
    mStatus = LicenseStatus::Licensed;
    mSerial = normalized;
    SaveLicense(normalized);
    mDemoTimer = DEMO_PLAY_DURATION;
    mIsMuted = false;
    return true;
  }
  
  mStatus = LicenseStatus::Invalid;
  return false;
}

bool LicenseManager::IsMuted() const
{
  // If licensed, never muted
  if (mStatus.load() == LicenseStatus::Licensed)
    return false;
  
  // For Demo and Invalid states, use demo mute timer
  return mIsMuted.load();
}

void LicenseManager::UpdateDemoTimer(double sampleRate, int nFrames)
{
  // Only update timer for Demo and Invalid states
  if (mStatus.load() == LicenseStatus::Licensed)
    return;
  
  // If status is Invalid, reset to Demo to enable demo mode
  if (mStatus.load() == LicenseStatus::Invalid)
  {
    mStatus = LicenseStatus::Demo;
    mDemoTimer = DEMO_PLAY_DURATION;
    mIsMuted = false;
  }
  
  const double dt = (double)nFrames / sampleRate;
  double timer = mDemoTimer.load();
  
  if (mIsMuted.load())
  {
    // In mute period
    timer -= dt;
    if (timer <= 0.0)
    {
      // Switch to play period
      timer = DEMO_PLAY_DURATION;
      mIsMuted = false;
    }
  }
  else
  {
    // In play period
    timer -= dt;
    if (timer <= 0.0)
    {
      // Switch to mute period
      timer = DEMO_MUTE_DURATION;
      mIsMuted = true;
    }
  }
  
  mDemoTimer = timer;
}

void LicenseManager::LoadLicense()
{
  std::string filePath = GetLicenseFilePath();
  std::ifstream file(filePath);
  
  if (!file.is_open())
  {
    mStatus = LicenseStatus::Demo;
    mDemoTimer = DEMO_PLAY_DURATION;
    mIsMuted = false;
    return;
  }
  
  std::string serial;
  std::getline(file, serial);
  file.close();
  
  if (!serial.empty())
  {
    ValidateSerial(serial);
  }
  else
  {
    mStatus = LicenseStatus::Demo;
    mDemoTimer = DEMO_PLAY_DURATION;
    mIsMuted = false;
  }
}

void LicenseManager::SaveLicense(const std::string& serial)
{
  std::string filePath = GetLicenseFilePath();
  
  // Create directory if it doesn't exist
#ifdef _WIN32
  std::string dir = filePath.substr(0, filePath.find_last_of("\\/"));
  CreateDirectoryA(dir.c_str(), nullptr);
#else
  std::string dir = filePath.substr(0, filePath.find_last_of("/"));
  struct stat info;
  if (stat(dir.c_str(), &info) != 0)
  {
    mkdir(dir.c_str(), 0755);
  }
#endif
  
  std::ofstream file(filePath);
  if (file.is_open())
  {
    file << serial;
    file.close();
  }
}

double LicenseManager::GetDemoTimeRemaining() const
{
  if (mStatus.load() == LicenseStatus::Licensed)
    return -1.0;  // Licensed, no timer
  
  return mDemoTimer.load();
}

void LicenseManager::SetActivationEmail(const std::string& email)
{
  mActivationEmail = email;
}

std::string LicenseManager::GetLicenseFilePath() const
{
#ifdef _WIN32
  char appDataPath[MAX_PATH];
  if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath)))
  {
    return std::string(appDataPath) + "\\FutureOne\\AutoReverb\\license.txt";
  }
  return "license.txt";
#else
  const char* home = getenv("HOME");
  if (home)
  {
    return std::string(home) + "/.config/FutureOne/AutoReverb/license.txt";
  }
  return "license.txt";
#endif
}

bool LicenseManager::IsValidSerialFormat(const std::string& serial) const
{
  // Format: AUTORVB-YYYY-XXXX-####-XXX (26 chars total)
  if (serial.length() != 26)
    return false;
  
  // Check pattern: AUTORVB-####-####-####-###
  if (serial.length() < 7 || serial.substr(0, 7) != "AUTORVB")
    return false;
  
  // Check that hyphens are in correct positions (indices 7, 12, 17, 22)
  if (serial.length() < 23)
    return false;
    
  if (serial[7] != '-' || serial[12] != '-' || serial[17] != '-' || serial[22] != '-')
    return false;
  
  return true;
}

bool LicenseManager::CheckSerialHash(const std::string& serial) const
{
  // Simple hash check (in production, use proper cryptographic validation)
  // This is a basic checksum validation
  if (serial.length() != 26)
    return false;
  
  unsigned int hash = 0;
  for (size_t i = 0; i < serial.length(); ++i)
  {
    hash = hash * 31 + (unsigned char)serial[i];
  }
  
  // Accept serials with hash in valid range (this is just an example)
  // In production, use proper RSA/ECDSA signature validation
  // Different hash range for AUTO REVERB to make it unique
  return (hash % 1000) < 50;  // Accept ~5% of valid format serials
}

