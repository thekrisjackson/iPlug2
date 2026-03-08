#include "LicenseManager.h"

#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>

#ifdef _WIN32
  #include <windows.h>
  #include <shlobj.h>
#else
  #include <sys/stat.h>
  #include <unistd.h>
#endif

namespace
{
#ifdef _DEBUG
static void FO_DebugLogLM(const std::string& msg)
{
#ifdef _WIN32
  OutputDebugStringA((std::string("[LICENSE] ") + msg + "\n").c_str());
#else
  (void) msg;
#endif
}
#else
static void FO_DebugLogLM(const std::string&) {}
#endif
} // namespace

LicenseManager::LicenseManager()
{
  LoadLicense();
}

std::string LicenseManager::NormalizeSerial(std::string s)
{
  s.erase(std::remove_if(s.begin(), s.end(),
                         [](unsigned char c) { return std::isspace(c) != 0; }),
          s.end());
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return (char) std::toupper(c); });
  return s;
}

bool LicenseManager::LooksLikeSerial(const std::string& s)
{
  int dashes = 0;
  for (char c : s) if (c == '-') dashes++;
  return (dashes >= 3 && s.size() >= 15);
}

void LicenseManager::SetActivationEmail(const std::string& email)
{
  mActivationEmail = email;
}

bool LicenseManager::ValidateSerial(const std::string& serial)
{
  const std::string normalized = NormalizeSerial(serial);

  if (!LooksLikeSerial(normalized))
  {
    mStatus   = LicenseStatus::Invalid;
    mIsMuted  = false;
    mDemoTimer = DEMO_PLAY_DURATION;
    FO_DebugLogLM("ValidateSerial: invalid format");
    return false;
  }

  mSerial = normalized;
  SaveLicense(normalized);

  mStatus    = LicenseStatus::Licensed;
  mIsMuted   = false;
  mDemoTimer = DEMO_PLAY_DURATION;

  FO_DebugLogLM("ValidateSerial: licensed (persisted)");
  return true;
}

bool LicenseManager::IsMuted() const
{
  return mIsMuted.load();
}

void LicenseManager::UpdateDemoTimer(double sampleRate, int nFrames)
{
  if (mStatus.load() == LicenseStatus::Licensed)
  {
    mIsMuted.store(false);
    return;
  }

  if (sampleRate <= 1.0)
    return;

  const double deltaSeconds = (double) nFrames / sampleRate;
  UpdateDemoTimer(deltaSeconds);
}

void LicenseManager::UpdateDemoTimer(double deltaSeconds)
{
  if (mStatus.load() == LicenseStatus::Licensed)
  {
    mIsMuted.store(false);
    return;
  }

  if (deltaSeconds <= 0.0)
    return;

  double t = mDemoTimer.load();
  t -= deltaSeconds;

  if (t <= 0.0)
  {
    const bool muted = mIsMuted.load();
    if (!muted)
    {
      mIsMuted.store(true);
      t = DEMO_MUTE_DURATION;
    }
    else
    {
      mIsMuted.store(false);
      t = DEMO_PLAY_DURATION;
    }
  }

  mDemoTimer.store(t);
}

void LicenseManager::LoadLicense()
{
  const std::string filePath = GetLicenseFilePath();
  std::ifstream f(filePath);
  if (!f.is_open())
  {
    mStatus    = LicenseStatus::Demo;
    mIsMuted   = false;
    mDemoTimer = DEMO_PLAY_DURATION;
    return;
  }

  std::string serial;
  std::getline(f, serial);
  serial = NormalizeSerial(serial);

  if (!serial.empty() && LooksLikeSerial(serial))
  {
    mSerial    = serial;
    mStatus    = LicenseStatus::Licensed;
    mIsMuted   = false;
    mDemoTimer = DEMO_PLAY_DURATION;
    FO_DebugLogLM("LoadLicense: licensed from disk");
  }
  else
  {
    mStatus    = LicenseStatus::Demo;
    mIsMuted   = false;
    mDemoTimer = DEMO_PLAY_DURATION;
  }
}

void LicenseManager::SaveLicense(const std::string& serial)
{
  const std::string filePath = GetLicenseFilePath();

#ifdef _WIN32
  char appDataPath[MAX_PATH] {};
  if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath)))
  {
    std::string dir = std::string(appDataPath) + "\\FutureOne\\AutoDelay";
    CreateDirectoryA((std::string(appDataPath) + "\\FutureOne").c_str(), nullptr);
    CreateDirectoryA(dir.c_str(), nullptr);
  }
#else
  const char* home = getenv("HOME");
  if (home)
  {
    std::string base = std::string(home) + "/.config/FutureOne";
    mkdir(base.c_str(), 0755);
    mkdir((base + "/AutoDelay").c_str(), 0755);
  }
#endif

  std::ofstream f(filePath, std::ios::trunc);
  if (f.is_open())
    f << NormalizeSerial(serial);
}

double LicenseManager::GetDemoTimeRemaining() const
{
  if (mStatus.load() == LicenseStatus::Licensed)
    return -1.0;
  return mDemoTimer.load();
}

std::string LicenseManager::GetLicenseFilePath() const
{
#ifdef _WIN32
  char appDataPath[MAX_PATH] {};
  if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath)))
  {
    return std::string(appDataPath) + "\\FutureOne\\AutoDelay\\license.txt";
  }
  return "license.txt";
#else
  const char* home = getenv("HOME");
  if (home)
    return std::string(home) + "/.config/FutureOne/AutoDelay/license.txt";
  return "license.txt";
#endif
}
