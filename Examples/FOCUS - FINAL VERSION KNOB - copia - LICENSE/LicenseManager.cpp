#include "LicenseManager.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#else
#include <pwd.h>
#include <unistd.h>
#include <sys/stat.h>
#endif

LicenseManager::LicenseManager()
  : mStatus(LicenseStatus::Demo)
  , mDemoTimer(0.0)
  , mDemoMuted(false)
{
  LoadLicense();
}

void LicenseManager::SetActivationEmail(const std::string& email)
{
  mActivationEmail = email;
}

std::string LicenseManager::NormalizeSerial(std::string s)
{
  s.erase(std::remove_if(s.begin(), s.end(),
                         [](unsigned char c) { return std::isspace(c) != 0; }),
          s.end());
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return s;
}

bool LicenseManager::LooksLikeSerial(const std::string& s)
{
  if (s.size() < 15)
    return false;
  if (s.find("FOCUS-") != 0)
    return false;
  int dashes = 0;
  for (char c : s)
    if (c == '-') dashes++;
  return dashes >= 3;
}

bool LicenseManager::ValidateSerial(const std::string& serial)
{
  const std::string normalized = NormalizeSerial(serial);

  if (!LooksLikeSerial(normalized))
  {
    SetInvalid();
    return false;
  }

  mSerial = normalized;
  SaveLicense(mActivationEmail, normalized);
  mStatus = LicenseStatus::Licensed;
  mDemoTimer = 0.0;
  mDemoMuted = false;
  return true;
}

bool LicenseManager::ValidateSerialFormat(const std::string& serial) const
{
  // FOCUS-YYYY-XXXX-XXXX-XXXX (e.g. FOCUS-2026-MUK9-CB83-WCKI), uppercase alphanumeric
  static const std::regex kPattern("^FOCUS-20[0-9]{2}-[A-Z0-9]{4}-[A-Z0-9]{4}-[A-Z0-9]{4}$");
  return std::regex_match(serial, kPattern);
}

void LicenseManager::SetDemo()
{
  mStatus = LicenseStatus::Demo;
  mDemoTimer = 0.0;
  mDemoMuted = false;
}

void LicenseManager::SetInvalid()
{
  mStatus = LicenseStatus::Invalid;
  mDemoTimer = 0.0;
  mDemoMuted = true;
}

bool LicenseManager::IsMuted() const
{
  const LicenseStatus status = mStatus.load();
  if (status == LicenseStatus::Invalid)
    return true;
  if (status == LicenseStatus::Demo)
    return mDemoMuted.load();
  return false;
}

void LicenseManager::UpdateDemoTimer(double deltaSeconds)
{
  if (mStatus.load() != LicenseStatus::Demo)
    return;

  double timer = mDemoTimer.load();
  timer += deltaSeconds;
  const double cycle = DEMO_PLAY_DURATION + DEMO_MUTE_DURATION;
  if (timer >= cycle)
    timer = std::fmod(timer, cycle);

  mDemoMuted = (timer >= DEMO_PLAY_DURATION);
  mDemoTimer = timer;
}

void LicenseManager::LoadLicense()
{
  const std::string filePath = GetLicenseFilePath();
  std::ifstream file(filePath);
  if (!file.is_open())
  {
    SetDemo();
    return;
  }

  std::string email;
  std::string serial;
  std::getline(file, email);
  std::getline(file, serial);
  file.close();

  auto trim = [](std::string& s)
  {
    s.erase(s.begin(), std::find_if(s.begin(), s.end(),
                                    [](unsigned char c) { return !std::isspace(c); }));
    s.erase(std::find_if(s.rbegin(), s.rend(),
                         [](unsigned char c) { return !std::isspace(c); }).base(),
            s.end());
  };
  trim(email);
  trim(serial);

  if (serial.empty())
  {
    SetDemo();
    return;
  }

  std::string normalized = NormalizeSerial(serial);

  if (!LooksLikeSerial(normalized))
  {
    SetInvalid();
    return;
  }

  mSerial = normalized;
  mActivationEmail = email.empty() ? mActivationEmail : email;
  mStatus = LicenseStatus::Licensed;
  mDemoTimer = 0.0;
  mDemoMuted = false;
}

void LicenseManager::SaveLicense(const std::string& email, const std::string& serial)
{
  std::string filePath = GetLicenseFilePath();

#ifdef _WIN32
  std::string dir = filePath.substr(0, filePath.find_last_of("\\/"));
  CreateDirectoryA((std::string(dir).substr(0, dir.find_last_of("\\/"))).c_str(), nullptr);
  CreateDirectoryA(dir.c_str(), nullptr);
#else
  std::string dir = filePath.substr(0, filePath.find_last_of("/"));
  struct stat info;
  if (stat(dir.c_str(), &info) != 0)
    mkdir(dir.c_str(), 0755);
#endif

  std::ofstream file(filePath);
  if (file.is_open())
  {
    file << email << "\n" << serial;
    file.close();
  }
}

void LicenseManager::MarkLicensed(const std::string& email, const std::string& serial)
{
  mActivationEmail = email;
  mSerial = serial;
  SaveLicense(email, serial);
  mStatus = LicenseStatus::Licensed;
  mDemoTimer = 0.0;
  mDemoMuted = false;
}

double LicenseManager::GetDemoTimeRemaining() const
{
  if (mStatus.load() != LicenseStatus::Demo)
    return 0.0;
  const double timer = mDemoTimer.load();
  if (timer >= DEMO_PLAY_DURATION)
    return std::max(0.0, (DEMO_PLAY_DURATION + DEMO_MUTE_DURATION) - timer);
  return std::max(0.0, DEMO_PLAY_DURATION - timer);
}

std::string LicenseManager::GetLicenseFilePath() const
{
#ifdef _WIN32
  char appDataPath[MAX_PATH] {};
  if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath)))
  {
    return std::string(appDataPath) + "\\FutureOne\\Focus\\license.txt";
  }
  return "license.txt";
#else
  const char* home = getenv("HOME");
  if (home)
  {
    return std::string(home) + "/.config/FutureOne/Focus/license.txt";
  }
  return "license.txt";
#endif
}
