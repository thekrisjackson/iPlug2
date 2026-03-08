#include "LicenseManager.h"
#include "config.h"

#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <thread>
#include <vector>
#include <cstdio>
#include <chrono>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <winhttp.h>
#include <bcrypt.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#else
#include <pwd.h>
#include <unistd.h>
#include <sys/stat.h>
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <CommonCrypto/CommonDigest.h>
#include <IOKit/IOKitLib.h>
#endif

namespace
{
static inline std::string Trim(const std::string& text)
{
  size_t start = 0;
  size_t end = text.size();
  while (start < end && std::isspace(static_cast<unsigned char>(text[start])))
    ++start;
  while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])))
    --end;
  return text.substr(start, end - start);
}

static bool ExtractJsonToken(const std::string& json,
                             const std::string& key,
                             std::string& outToken,
                             bool& outIsString)
{
  const std::string needle = "\"" + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos)
    return false;

  pos = json.find(':', pos + needle.size());
  if (pos == std::string::npos)
    return false;

  ++pos;
  while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])))
    ++pos;

  if (pos >= json.size())
    return false;

  if (json[pos] == '"')
  {
    ++pos;
    outIsString = true;
    std::string value;
    bool escape = false;
    for (; pos < json.size(); ++pos)
    {
      char ch = json[pos];
      if (escape)
      {
        value.push_back(ch);
        escape = false;
        continue;
      }
      if (ch == '\\')
      {
        escape = true;
        continue;
      }
      if (ch == '"')
      {
        outToken = value;
        return true;
      }
      value.push_back(ch);
    }
    return false;
  }

  outIsString = false;
  size_t end = pos;
  while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != ']')
    ++end;

  outToken = Trim(json.substr(pos, end - pos));
  return true;
}

static bool ExtractJsonString(const std::string& json, const std::string& key, std::string& outValue)
{
  std::string token;
  bool isString = false;
  if (!ExtractJsonToken(json, key, token, isString) || !isString)
    return false;
  outValue = token;
  return true;
}

static bool ExtractJsonInt64(const std::string& json, const std::string& key, int64_t& outValue)
{
  std::string token;
  bool isString = false;
  if (!ExtractJsonToken(json, key, token, isString))
    return false;

  try
  {
    outValue = std::stoll(token);
    return true;
  }
  catch (...)
  {
    return false;
  }
}

static bool ExtractJsonBool(const std::string& json, const std::string& key, bool& outValue)
{
  std::string token;
  bool isString = false;
  if (!ExtractJsonToken(json, key, token, isString))
    return false;

  std::string value = token;
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return (char) std::tolower(c); });
  if (value == "true")
  {
    outValue = true;
    return true;
  }
  if (value == "false")
  {
    outValue = false;
    return true;
  }
  return false;
}

static int64_t NowUnix()
{
  return std::chrono::duration_cast<std::chrono::seconds>(
           std::chrono::system_clock::now().time_since_epoch())
    .count();
}

static std::string Sha256Hex(const std::string& input)
{
#ifdef _WIN32
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  DWORD hashLen = 0, cb = 0;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
    return std::string();
  if (BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hashLen, sizeof(hashLen), &cb, 0) != 0)
  {
    BCryptCloseAlgorithmProvider(alg, 0);
    return std::string();
  }
  std::vector<unsigned char> hashBytes(hashLen);
  if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) != 0)
  {
    BCryptCloseAlgorithmProvider(alg, 0);
    return std::string();
  }
  BCryptHashData(hash, (PUCHAR) input.data(), (ULONG) input.size(), 0);
  BCryptFinishHash(hash, hashBytes.data(), (ULONG) hashBytes.size(), 0);
  BCryptDestroyHash(hash);
  BCryptCloseAlgorithmProvider(alg, 0);

  std::ostringstream oss;
  for (unsigned char b : hashBytes)
    oss << std::hex << std::uppercase << (int) ((b >> 4) & 0xF) << (int) (b & 0xF);
  return oss.str();
#else
  unsigned char hash[CC_SHA256_DIGEST_LENGTH];
  CC_SHA256(input.data(), (CC_LONG) input.size(), hash);
  std::ostringstream oss;
  for (unsigned char b : hash)
    oss << std::hex << std::uppercase << (int) ((b >> 4) & 0xF) << (int) (b & 0xF);
  return oss.str();
#endif
}

// MakeAbsoluteUrl removed - no longer needed with Firebase (LICENSE_SERVER_HOST/PATH)
// This function was used for WordPress/WooCommerce URLs which are no longer used

#ifdef LICENSE_DEBUG
static void LicenseDebugLog(const std::string& msg)
{
#ifdef _WIN32
  std::string line = msg + "\n";
  OutputDebugStringA(line.c_str());
#else
  fprintf(stderr, "%s\n", msg.c_str());
#endif
}
#else
static void LicenseDebugLog(const std::string&) {}
#endif

#ifdef _WIN32
struct ScopedWinHttpHandle
{
  HINTERNET handle = nullptr;
  explicit ScopedWinHttpHandle(HINTERNET h = nullptr) : handle(h) {}
  ~ScopedWinHttpHandle()
  {
    if (handle)
      WinHttpCloseHandle(handle);
  }
};

static bool HttpPostJson(const std::string& url,
                         const std::string& jsonBody,
                         std::string& outResponse,
                         DWORD& outStatus)
{
  outResponse.clear();
  outStatus = 0;

  URL_COMPONENTS components = {};
  components.dwStructSize = sizeof(components);
  components.dwSchemeLength = (DWORD)-1;
  components.dwHostNameLength = (DWORD)-1;
  components.dwUrlPathLength = (DWORD)-1;
  components.dwExtraInfoLength = (DWORD)-1;

  std::wstring wurl(url.begin(), url.end());
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &components))
    return false;

  std::wstring host(components.lpszHostName, components.dwHostNameLength);
  std::wstring path(components.lpszUrlPath, components.dwUrlPathLength);
  if (components.dwExtraInfoLength > 0)
    path.append(components.lpszExtraInfo, components.dwExtraInfoLength);

  ScopedWinHttpHandle session(WinHttpOpen(L"FutureOne AutoReverb/1.0",
                                          WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                          WINHTTP_NO_PROXY_NAME,
                                          WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session.handle)
    return false;

  WinHttpSetTimeouts(session.handle, 3000, 3000, 8000, 8000);

  ScopedWinHttpHandle connect(WinHttpConnect(session.handle, host.c_str(), components.nPort, 0));
  if (!connect.handle)
    return false;

  DWORD flags = (components.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  ScopedWinHttpHandle request(WinHttpOpenRequest(connect.handle, L"POST", path.c_str(),
                                                 nullptr, WINHTTP_NO_REFERER,
                                                 WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
  if (!request.handle)
    return false;

  const std::string headers = "Content-Type: application/json\r\n";
  const DWORD bodySize = static_cast<DWORD>(jsonBody.size());
  BOOL ok = WinHttpSendRequest(request.handle,
                               std::wstring(headers.begin(), headers.end()).c_str(),
                               0,
                               (LPVOID) jsonBody.data(),
                               bodySize,
                               bodySize,
                               0);
  if (!ok)
    return false;

  ok = WinHttpReceiveResponse(request.handle, nullptr);
  if (!ok)
    return false;

  DWORD statusCode = 0;
  DWORD statusSize = sizeof(statusCode);
  if (WinHttpQueryHeaders(request.handle,
                          WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX,
                          &statusCode,
                          &statusSize,
                          WINHTTP_NO_HEADER_INDEX))
  {
    outStatus = statusCode;
  }

  for (;;)
  {
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.handle, &available))
      return false;

    if (available == 0)
      break;

    std::string chunk;
    chunk.resize(available);

    DWORD bytesRead = 0;
    if (!WinHttpReadData(request.handle, &chunk[0], available, &bytesRead))
      return false;

    chunk.resize(bytesRead);
    outResponse.append(chunk);
  }

  return true;
}
#endif

} // namespace

LicenseManager::LicenseManager()
  : mStatus(LicenseStatus::Demo)
  , mDemoTimer(DEMO_PLAY_DURATION)
  , mIsMuted(false)
  , mActivationInProgress(false)
  , mRenewInProgress(false)
{
  LoadLicense();
}

bool LicenseManager::IsMuted() const
{
  if (mStatus.load() == LicenseStatus::Licensed)
    return false;
  return mIsMuted.load();
}

void LicenseManager::UpdateDemoTimer(double sampleRate, int nFrames)
{
  if (mStatus.load() == LicenseStatus::Licensed)
    return;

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
    timer -= dt;
    if (timer <= 0.0)
    {
      timer = DEMO_PLAY_DURATION;
      mIsMuted = false;
    }
  }
  else
  {
    timer -= dt;
    if (timer <= 0.0)
    {
      timer = DEMO_MUTE_DURATION;
      mIsMuted = true;
    }
  }

  mDemoTimer = timer;
}

double LicenseManager::GetDemoTimeRemaining() const
{
  if (mStatus.load() == LicenseStatus::Licensed)
    return -1.0;
  return mDemoTimer.load();
}

std::string LicenseManager::GetStoredSerial() const
{
  return mStoredSerial;
}

void LicenseManager::LoadLicense()
{
  TokenPayload payload;
  std::string email;
  if (!LoadTokenFile(payload, email))
  {
    mStatus = LicenseStatus::Demo;
    mDemoTimer = DEMO_PLAY_DURATION;
    mIsMuted = false;
    return;
  }

  const int64_t now = NowUnix();
  if (payload.serialHash.empty() && !payload.serial.empty())
    payload.serialHash = Sha256Hex(payload.serial);
  if (!payload.serial.empty() && !payload.serialHash.empty())
  {
    if (payload.serialHash != Sha256Hex(payload.serial))
    {
      mStatus = LicenseStatus::Invalid;
      mDemoTimer = DEMO_PLAY_DURATION;
      mIsMuted = false;
      return;
    }
  }
  if (!payload.machineId.empty() && payload.machineId != GetMachineId())
  {
    mStatus = LicenseStatus::Invalid;
    mDemoTimer = DEMO_PLAY_DURATION;
    mIsMuted = false;
    return;
  }

  if (payload.licensedUntil <= 0 && payload.lastCheck > 0)
    payload.licensedUntil = payload.lastCheck;

  const int64_t graceLimit = payload.licensedUntil + kGracePeriodSec;
  if (payload.licensedUntil <= 0 || graceLimit <= now)
  {
    mStatus = LicenseStatus::Invalid;
    mDemoTimer = DEMO_PLAY_DURATION;
    mIsMuted = false;
    return;
  }

  mToken = payload;
  mStoredSerial = payload.serial;
  mStatus = LicenseStatus::Licensed;
  mDemoTimer = DEMO_PLAY_DURATION;
  mIsMuted = false;
}

void LicenseManager::StartActivation(const std::string& serial, const std::string& email)
{
  if (mActivationInProgress.exchange(true))
    return;

  std::string serialTrim = serial;
  serialTrim.erase(std::remove_if(serialTrim.begin(), serialTrim.end(),
                                  [](unsigned char c) { return std::isspace(c); }),
                   serialTrim.end());
  std::transform(serialTrim.begin(), serialTrim.end(), serialTrim.begin(),
                 [](unsigned char c) { return (char) std::toupper(c); });
  // Trim email - inline implementation to avoid ambiguity
  std::string emailTrim = email;
  size_t start = 0;
  size_t end = emailTrim.size();
  while (start < end && std::isspace(static_cast<unsigned char>(emailTrim[start])))
    ++start;
  while (end > start && std::isspace(static_cast<unsigned char>(emailTrim[end - 1])))
    --end;
  emailTrim = emailTrim.substr(start, end - start);

  std::string machineId = GetMachineId();

  const bool renewFlow = mRenewInProgress.load();

  std::thread([this, serialTrim, emailTrim, machineId, renewFlow]() {
    bool ok = false;
    std::string msg = "Activation failed";
    bool loginRequired = false;
    std::string loginUrl;
    std::string statusText;

#ifdef _WIN32
    uint32_t statusCode = 0;
    bool licensed = CheckLicense(serialTrim, emailTrim, loginRequired, loginUrl, statusText, msg, statusCode);
    if (licensed)
    {
      TokenPayload payload;
      payload.serial = serialTrim;
      payload.serialHash = Sha256Hex(serialTrim);
      payload.productId = "AUTO_REVERB"; // Firebase product ID
      payload.machineId = machineId;
      payload.lastCheck = NowUnix();
      payload.licensedUntil = payload.lastCheck;

      SaveTokenFile(payload, emailTrim);
      mToken = payload;
      mStoredSerial = serialTrim;
      mStatus = LicenseStatus::Licensed;
      mDemoTimer = DEMO_PLAY_DURATION;
      mIsMuted = false;
      msg = "License OK";
      ok = true;
      loginRequired = false;
      loginUrl.clear();
    }
#else
    msg = "Online activation not supported on this build";
#endif

    SetMessage(msg, ok, loginRequired, loginUrl);
    mActivationInProgress = false;
    if (renewFlow)
      mRenewInProgress = false;
  }).detach();
}

bool LicenseManager::ConsumeActivationMessage(std::string& message, bool& ok, bool& loginRequired, std::string& loginUrl)
{
  std::lock_guard<std::mutex> lock(mMessageMutex);
  if (!mHasMessage)
    return false;
  message = mMessage;
  ok = mMessageOk;
  loginRequired = mLoginRequired;
  loginUrl = mLoginUrl;
  mHasMessage = false;
  return true;
}

void LicenseManager::TickAutoRenew()
{
  return;
}

void LicenseManager::SaveTokenFile(const TokenPayload& payload, const std::string& email)
{
  std::string filePath = GetLicenseFilePath();
  std::string dir;
#ifdef _WIN32
  dir = filePath.substr(0, filePath.find_last_of("\\/"));
  CreateDirectoryA(dir.c_str(), nullptr);
#else
  dir = filePath.substr(0, filePath.find_last_of("/"));
  struct stat info;
  if (stat(dir.c_str(), &info) != 0)
    mkdir(dir.c_str(), 0755);
#endif

  std::ofstream file(filePath, std::ios::out | std::ios::trunc);
  if (!file.is_open())
    return;

  file << "{"
       << "\"serial\":\"" << payload.serial << "\","
       << "\"serialHash\":\"" << payload.serialHash << "\","
       << "\"product_id\":\"" << payload.productId << "\","
       << "\"machine_id\":\"" << payload.machineId << "\","
       << "\"lastCheck\":" << payload.lastCheck << ","
       << "\"licensedUntil\":" << payload.licensedUntil;
  if (!email.empty())
    file << ",\"email\":\"" << email << "\"";
  file << "}";
}

bool LicenseManager::LoadTokenFile(TokenPayload& payload, std::string& email)
{
  std::ifstream file(GetLicenseFilePath());
  if (!file.is_open())
    return false;

  std::stringstream buffer;
  buffer << file.rdbuf();
  const std::string json = buffer.str();

  ExtractJsonString(json, "serial", payload.serial);
  ExtractJsonString(json, "serialHash", payload.serialHash);
  ExtractJsonString(json, "product_id", payload.productId);
  ExtractJsonString(json, "machine_id", payload.machineId);
  ExtractJsonInt64(json, "lastCheck", payload.lastCheck);
  ExtractJsonInt64(json, "licensedUntil", payload.licensedUntil);
  ExtractJsonString(json, "email", email);
  return !payload.serial.empty();
}

bool LicenseManager::CheckLicense(const std::string& serial, const std::string& email,
                                  bool& outLoginRequired, std::string& outLoginUrl,
                                  std::string& outStatusText, std::string& outMessage, uint32_t& outStatus)
{
  outStatus = 0;
  outMessage = "License check failed";
  outLoginRequired = false;
  outLoginUrl.clear();
  outStatusText.clear();

#ifdef _WIN32
#if defined(LICENSE_SERVER_HOST) && defined(LICENSE_SERVER_PATH)
  // Firebase activation endpoint
  std::string machineId = GetMachineId();
  std::string machineName = "Device"; // Default machine name
  
  std::ostringstream body;
  body << "{\"serial\":\"" << serial << "\","
       << "\"product\":\"AUTO_REVERB\","
       << "\"machineId\":\"" << machineId << "\","
       << "\"machineName\":\"" << machineName << "\"";
  if (!email.empty())
    body << ",\"email\":\"" << email << "\"";
  body << "}";

  std::string response;
  DWORD status = 0;
  
  // Convert wide string host/path to UTF-8 string for URL construction
  std::wstring wHost(LICENSE_SERVER_HOST);
  std::wstring wPath(LICENSE_SERVER_PATH);
  std::string host(wHost.begin(), wHost.end());
  std::string path(wPath.begin(), wPath.end());
  const std::string url = "https://" + host + path;

  LicenseDebugLog("Firebase activation endpoint: " + url);
  LicenseDebugLog("Request body: " + body.str());

  if (!HttpPostJson(url, body.str(), response, status))
  {
    outMessage = "License check failed";
    LicenseDebugLog("License check failed: request error");
    return false;
  }

  LicenseDebugLog("Response status: " + std::to_string(status));
  LicenseDebugLog("Response body: " + response);

  outStatus = static_cast<uint32_t>(status);

  bool okFlag = false;
  bool activated = false;
  ExtractJsonBool(response, "ok", okFlag);
  ExtractJsonBool(response, "activated", activated);
  ExtractJsonString(response, "status", outStatusText);

  if (status >= 200 && status < 300 && okFlag && activated)
  {
    // Extract licenseToken if present (for future JWT verification)
    std::string licenseToken;
    ExtractJsonString(response, "licenseToken", licenseToken);
    if (!licenseToken.empty())
    {
      LicenseDebugLog("Received license token (length: " + std::to_string(licenseToken.length()) + ")");
    }
    
    // Extract confirmed email from server response
    std::string confirmedEmail;
    ExtractJsonString(response, "email", confirmedEmail);
    if (!confirmedEmail.empty())
    {
      LicenseDebugLog("Email confirmed by server: " + confirmedEmail);
      outMessage = "License activated successfully\nEmail: " + confirmedEmail;
    }
    else
    {
      outMessage = "License activated successfully";
    }
    return true;
  }

  std::string serverError;
  if (ExtractJsonString(response, "error", serverError))
    outMessage = serverError;
  else if (!outStatusText.empty())
    outMessage = outStatusText;
  else
    outMessage = "License activation rejected";
  return false;
#else
  // Server not configured - offline activation fallback
  outMessage = "Server not configured";
  LicenseDebugLog("Server not configured: LICENSE_SERVER_HOST or LICENSE_SERVER_PATH not defined");
  return false;
#endif
#else
  outMessage = "Online activation not supported on this build";
  return false;
#endif
}

std::string LicenseManager::GetMachineId()
{
  if (!mMachineId.empty())
    return mMachineId;

#ifdef _WIN32
  HKEY key = nullptr;
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", 0,
                    KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
    return "unknown";

  char buffer[256] = {};
  DWORD bufSize = sizeof(buffer);
  if (RegQueryValueExA(key, "MachineGuid", nullptr, nullptr, (LPBYTE) buffer, &bufSize) != ERROR_SUCCESS)
  {
    RegCloseKey(key);
    return "unknown";
  }
  RegCloseKey(key);

  std::string guid(buffer);
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  DWORD hashLen = 0, cb = 0;
  std::vector<unsigned char> hashBytes;

  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
    return guid;
  if (BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hashLen, sizeof(hashLen), &cb, 0) != 0)
  {
    BCryptCloseAlgorithmProvider(alg, 0);
    return guid;
  }
  hashBytes.resize(hashLen);
  if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) != 0)
  {
    BCryptCloseAlgorithmProvider(alg, 0);
    return guid;
  }
  BCryptHashData(hash, (PUCHAR) guid.data(), (ULONG) guid.size(), 0);
  BCryptFinishHash(hash, hashBytes.data(), (ULONG) hashBytes.size(), 0);
  BCryptDestroyHash(hash);
  BCryptCloseAlgorithmProvider(alg, 0);

  std::ostringstream oss;
  for (unsigned char b : hashBytes)
    oss << std::hex << std::uppercase << (int) ((b >> 4) & 0xF) << (int) (b & 0xF);
  mMachineId = oss.str();
  return mMachineId;
#else
  io_service_t platform = IOServiceGetMatchingService(kIOMasterPortDefault, IOServiceMatching("IOPlatformExpertDevice"));
  if (!platform)
    return "unknown";
  CFTypeRef uuidRef = IORegistryEntryCreateCFProperty(platform, CFSTR("IOPlatformUUID"), kCFAllocatorDefault, 0);
  IOObjectRelease(platform);

  std::string uuid;
  if (uuidRef && CFGetTypeID(uuidRef) == CFStringGetTypeID())
  {
    char buf[256] = {};
    CFStringGetCString((CFStringRef) uuidRef, buf, sizeof(buf), kCFStringEncodingUTF8);
    uuid = buf;
  }
  if (uuidRef)
    CFRelease(uuidRef);

  if (uuid.empty())
    uuid = "unknown";

  unsigned char hash[CC_SHA256_DIGEST_LENGTH];
  CC_SHA256(uuid.data(), (CC_LONG) uuid.size(), hash);
  std::ostringstream oss;
  for (unsigned char b : hash)
    oss << std::hex << std::uppercase << (int) ((b >> 4) & 0xF) << (int) (b & 0xF);
  mMachineId = oss.str();
  return mMachineId;
#endif
}

std::string LicenseManager::GetLicenseFilePath() const
{
#ifdef _WIN32
  char appDataPath[MAX_PATH];
  if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath)))
  {
    return std::string(appDataPath) + "\\FutureOne\\AutoReverb\\license.json";
  }
  return "license.json";
#else
  const char* home = getenv("HOME");
  if (home)
    return std::string(home) + "/.config/FutureOne/AutoReverb/license.json";
  return "license.json";
#endif
}

void LicenseManager::SetMessage(const std::string& msg, bool ok, bool loginRequired, const std::string& loginUrl)
{
  std::lock_guard<std::mutex> lock(mMessageMutex);
  mMessage = msg;
  mMessageOk = ok;
  mLoginRequired = loginRequired;
  mLoginUrl = loginUrl;
  mHasMessage = true;
}
