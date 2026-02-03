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
#include <regex>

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
#include <CFNetwork/CFNetwork.h>
#endif

namespace
{
static inline std::string LM_Trim(const std::string& text)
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

  outToken = LM_Trim(json.substr(pos, end - pos));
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

static std::string MakeAbsoluteUrl(const std::string& url)
{
  if (url.empty())
    return url;
  if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0)
    return url;

  std::string base = LICENSE_BASE_URL;
  size_t pos = base.find("/wp-json");
  if (pos != std::string::npos)
    base = base.substr(0, pos);
  pos = base.find("/api");
  if (pos != std::string::npos)
    base = base.substr(0, pos);
  if (!base.empty() && base.back() == '/' && !url.empty() && url.front() == '/')
    return base + url.substr(1);
  if (!base.empty() && base.back() != '/' && !url.empty() && url.front() != '/')
    return base + "/" + url;
  return base + url;
}

#ifdef LICENSE_DEBUG
static std::string MaskSerial(const std::string& serial)
{
  if (serial.size() <= 4)
    return "****";
  return "****" + serial.substr(serial.size() - 4);
}

static std::string MaskEmail(const std::string& email)
{
  if (email.empty())
    return std::string();
  size_t atPos = email.find('@');
  if (atPos == std::string::npos || atPos == 0)
    return "***";
  std::string masked = email.substr(0, 1) + "***";
  masked += email.substr(atPos);
  return masked;
}

static std::string BuildValidateLogBody(const std::string& serial, const std::string& email)
{
  std::ostringstream oss;
  oss << "{\"serial\":\"" << MaskSerial(serial) << "\",\"product\":\"" << LICENSE_PRODUCT_ID << "\"";
  if (!email.empty())
    oss << ",\"email\":\"" << MaskEmail(email) << "\"";
  oss << "}";
  return oss.str();
}

static std::string BuildActivateLogBody(const std::string& serial,
                                        const std::string& email,
                                        const std::string& machineId,
                                        const std::string& machineName)
{
  (void) machineId;
  std::ostringstream oss;
  oss << "{\"serial\":\"" << MaskSerial(serial) << "\",\"machineId\":\"****\"";
  if (!machineName.empty())
    oss << ",\"machineName\":\"" << machineName << "\"";
  if (!email.empty())
    oss << ",\"email\":\"" << MaskEmail(email) << "\"";
  oss << ",\"product\":\"" << LICENSE_PRODUCT_ID << "\"}";
  return oss.str();
}

static std::string BuildDeactivateLogBody(const std::string& serial, const std::string& machineId)
{
  (void) machineId;
  std::ostringstream oss;
  oss << "{\"serial\":\"" << MaskSerial(serial) << "\",\"machineId\":\"****\","
      << "\"product\":\"" << LICENSE_PRODUCT_ID << "\"}";
  return oss.str();
}
#endif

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
                         uint32_t& outStatus)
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
    outStatus = static_cast<uint32_t>(statusCode);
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
#else
static bool HttpPostJson(const std::string& url,
                         const std::string& jsonBody,
                         std::string& outResponse,
                         uint32_t& outStatus)
{
  outResponse.clear();
  outStatus = 0;

  CFURLRef cfUrl = CFURLCreateWithBytes(nullptr,
                                        reinterpret_cast<const UInt8*>(url.c_str()),
                                        static_cast<CFIndex>(url.size()),
                                        kCFStringEncodingUTF8,
                                        nullptr);
  if (!cfUrl)
    return false;

  CFHTTPMessageRef request = CFHTTPMessageCreateRequest(nullptr, CFSTR("POST"), cfUrl, kCFHTTPVersion1_1);
  if (!request)
  {
    CFRelease(cfUrl);
    return false;
  }

  CFHTTPMessageSetHeaderFieldValue(request, CFSTR("Content-Type"), CFSTR("application/json"));

  CFDataRef body = CFDataCreate(nullptr,
                                reinterpret_cast<const UInt8*>(jsonBody.data()),
                                static_cast<CFIndex>(jsonBody.size()));
  if (body)
  {
    CFHTTPMessageSetBody(request, body);
    CFRelease(body);
  }

  CFReadStreamRef stream = CFReadStreamCreateForHTTPRequest(nullptr, request);
  CFRelease(request);
  CFRelease(cfUrl);

  if (!stream)
    return false;

  CFReadStreamSetProperty(stream, kCFStreamPropertyHTTPShouldAutoredirect, kCFBooleanTrue);

  if (!CFReadStreamOpen(stream))
  {
    CFRelease(stream);
    return false;
  }

  UInt8 buffer[4096];
  while (true)
  {
    CFIndex bytesRead = CFReadStreamRead(stream, buffer, sizeof(buffer));
    if (bytesRead > 0)
    {
      outResponse.append(reinterpret_cast<const char*>(buffer), static_cast<size_t>(bytesRead));
      continue;
    }
    if (bytesRead == 0)
      break;
    CFReadStreamClose(stream);
    CFRelease(stream);
    return false;
  }

  CFHTTPMessageRef response = static_cast<CFHTTPMessageRef>(
    CFReadStreamCopyProperty(stream, kCFStreamPropertyHTTPResponseHeader));
  if (response)
  {
    outStatus = static_cast<uint32_t>(CFHTTPMessageGetResponseStatusCode(response));
    CFRelease(response);
  }

  CFReadStreamClose(stream);
  CFRelease(stream);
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
#ifdef LICENSE_DEBUG
  static bool sLoggedConfig = false;
  if (!sLoggedConfig)
  {
    LicenseDebugLog(std::string("[LICENSE] BASE_URL = ") + LICENSE_BASE_URL);
    LicenseDebugLog(std::string("[LICENSE] VALIDATE_PATH = ") + LICENSE_VALIDATE_PATH);
    LicenseDebugLog(std::string("[LICENSE] ACTIVATE_PATH = ") + LICENSE_ACTIVATE_PATH);
    LicenseDebugLog(std::string("[LICENSE] DEACTIVATE_PATH = ") + LICENSE_DEACTIVATE_PATH);
    LicenseDebugLog(std::string("[LICENSE] PRODUCT = ") + LICENSE_PRODUCT_ID);
    sLoggedConfig = true;
  }
#endif
  LoadLicense();
}

bool LicenseManager::IsMuted() const
{
  const LicenseStatus status = mStatus.load();
  if (status == LicenseStatus::Invalid)
    return true;
  if (status == LicenseStatus::Demo)
    return mIsMuted.load();
  return false;
}

void LicenseManager::UpdateDemoTimer(double deltaSeconds)
{
  if (mStatus.load() != LicenseStatus::Demo)
    return;

  double timer = mDemoTimer.load();

  if (mIsMuted.load())
  {
    timer -= deltaSeconds;
    if (timer <= 0.0)
    {
      timer = DEMO_PLAY_DURATION;
      mIsMuted = false;
    }
  }
  else
  {
    timer -= deltaSeconds;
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
  if (mStatus.load() != LicenseStatus::Demo)
    return 0.0;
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
    SetDemo();
    return;
  }

  std::string serial = payload.serial;
  serial.erase(std::remove_if(serial.begin(), serial.end(),
                              [](unsigned char c) { return std::isspace(c); }),
               serial.end());
  std::transform(serial.begin(), serial.end(), serial.begin(),
                 [](unsigned char c) { return (char) std::toupper(c); });

  if (serial.empty())
  {
    SetDemo();
    return;
  }

  if (!IsValidSerialFormat(serial))
  {
    SetInvalid();
    return;
  }

  bool saveUpdated = false;
  if (payload.machineId.empty())
  {
    payload.machineId = GetMachineId();
    saveUpdated = true;
  }
  if (payload.lastCheck <= 0)
  {
    payload.lastCheck = NowUnix();
    saveUpdated = true;
  }
  if (saveUpdated)
    SaveTokenFile(payload, email);

  mToken = payload;
  mStoredSerial = serial;
  mMachineId = payload.machineId;
  mStatus = LicenseStatus::Licensed;
  mDemoTimer = DEMO_PLAY_DURATION;
  mIsMuted = false;
#ifdef LICENSE_DEBUG
  LicenseDebugLog("[LICENSE] PLUGIN STATE = LICENSED (loaded from disk)");
#endif

  const int64_t now = NowUnix();
  if ((now - payload.lastCheck) > kGracePeriodSec)
  {
    mRenewInProgress = true;
    StartActivation(serial, email);
  }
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
  std::string emailTrim = LM_Trim(email);

  if (!IsValidSerialFormat(serialTrim))
  {
    SetMessage("Invalid serial format", false, false, std::string());
    SetInvalid();
    mActivationInProgress = false;
    return;
  }

  std::string machineId = GetMachineId();
  std::string machineName = GetMachineName();

  const bool renewFlow = mRenewInProgress.load();

  std::thread([this, serialTrim, emailTrim, machineId, machineName, renewFlow]() {
    bool ok = false;
    std::string msg = "Activation failed";
    bool loginRequired = false;
    std::string loginUrl;
    std::string statusText;

    uint32_t statusCode = 0;
    bool licensed = CheckLicense(serialTrim, emailTrim, loginRequired, loginUrl, statusText, msg, statusCode);
    if (licensed)
    {
      uint32_t activateStatus = 0;
      std::string activateMsg;
      bool activated = ActivateLicense(serialTrim, emailTrim, machineId, machineName, activateMsg, activateStatus);
      if (activated)
      {
        TokenPayload payload;
        payload.serial = serialTrim;
        payload.serialHash = Sha256Hex(serialTrim);
        payload.productId = LICENSE_PRODUCT_ID;
        payload.machineId = machineId;
        payload.lastCheck = NowUnix();
        payload.licensedUntil = payload.lastCheck;

        SaveTokenFile(payload, emailTrim);
        mToken = payload;
        mStoredSerial = serialTrim;
        mStatus = LicenseStatus::Licensed;
        mDemoTimer = DEMO_PLAY_DURATION;
        mIsMuted = false;
        msg = "License activated";
        ok = true;
        loginRequired = false;
        loginUrl.clear();
#ifdef LICENSE_DEBUG
        LicenseDebugLog("[LICENSE] PLUGIN STATE = LICENSED");
#endif
      }
      else
      {
        msg = activateMsg.empty() ? "Activation failed" : activateMsg;
        if (!renewFlow)
          SetDemo();
      }
    }
    else
    {
      if (!renewFlow)
        SetDemo();
    }

    if (!renewFlow)
      SetMessage(msg, ok, loginRequired, loginUrl);
    mActivationInProgress = false;
    if (renewFlow)
      mRenewInProgress = false;
  }).detach();
}

void LicenseManager::StartDeactivation()
{
  if (mActivationInProgress.exchange(true))
    return;

  std::string serial = mStoredSerial;
  if (serial.empty())
  {
    SetMessage("No license to deactivate", false, false, std::string());
    mActivationInProgress = false;
    return;
  }

  std::string machineId = GetMachineId();

  std::thread([this, serial, machineId]() {
    uint32_t statusCode = 0;
    std::string msg = "Deactivation failed";
    bool ok = DeactivateLicense(serial, machineId, msg, statusCode);
    if (ok)
    {
      ClearTokenFile();
      mToken = TokenPayload{};
      mStoredSerial.clear();
      SetDemo();
      msg = "License deactivated";
#ifdef LICENSE_DEBUG
      LicenseDebugLog("[LICENSE] PLUGIN STATE = DEMO");
#endif
    }

    SetMessage(msg, ok, false, std::string());
    mActivationInProgress = false;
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
  if (mStatus.load() != LicenseStatus::Licensed)
    return;
  if (mRenewInProgress.load() || mActivationInProgress.load())
    return;

  const int64_t now = NowUnix();
  if (mToken.lastCheck > 0 && (now - mToken.lastCheck) < kGracePeriodSec)
    return;

  mRenewInProgress = true;
  StartActivation(mStoredSerial, std::string());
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

void LicenseManager::ClearTokenFile()
{
  std::string path = GetLicenseFilePath();
#ifdef _WIN32
  DeleteFileA(path.c_str());
#else
  std::remove(path.c_str());
#endif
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

  std::ostringstream body;
  body << "{\"serial\":\"" << serial << "\"";
  if (!email.empty())
    body << ",\"email\":\"" << email << "\"";
  body << ",\"product\":\"" << LICENSE_PRODUCT_ID << "\"}";

  std::string response;
  uint32_t status = 0;
  const std::string url = std::string(LICENSE_BASE_URL) + LICENSE_VALIDATE_PATH;

#ifdef LICENSE_DEBUG
  LicenseDebugLog(std::string("[LICENSE] POST ") + url);
  LicenseDebugLog(std::string("[LICENSE] Body: ") + BuildValidateLogBody(serial, email));
#endif
  if (!HttpPostJson(url, body.str(), response, status))
  {
    outMessage = "License check failed";
    LicenseDebugLog("[LICENSE] RESULT: LICENSE INVALID (request error)");
    return false;
  }

  ExtractJsonString(response, "status", outStatusText);
  LicenseDebugLog(std::string("[LICENSE] HTTP ") + std::to_string(status));
  LicenseDebugLog(std::string("[LICENSE] Response: ") + response);
  outStatus = status;

  bool okFlag = false;
  bool validFlag = false;
  ExtractJsonBool(response, "ok", okFlag);
  ExtractJsonBool(response, "valid", validFlag);
  ExtractJsonBool(response, "loginRequired", outLoginRequired);
  ExtractJsonString(response, "loginUrl", outLoginUrl);
  outLoginUrl = MakeAbsoluteUrl(outLoginUrl);

  if (okFlag || validFlag)
  {
    outMessage = "License OK";
#ifdef LICENSE_DEBUG
    LicenseDebugLog("[LICENSE] RESULT: LICENSE VALID");
#endif
    return true;
  }

  std::string serverError;
  if (ExtractJsonString(response, "error", serverError))
    outMessage = serverError;
  else if (outLoginRequired)
    outMessage = "Not linked, please login";
  else if (!outStatusText.empty())
    outMessage = outStatusText;
  else
    outMessage = "License check rejected";
#ifdef LICENSE_DEBUG
  LicenseDebugLog("[LICENSE] RESULT: LICENSE INVALID");
#endif
  return false;
}

bool LicenseManager::ActivateLicense(const std::string& serial, const std::string& email,
                                     const std::string& machineId, const std::string& machineName,
                                     std::string& outMessage, uint32_t& outStatus)
{
  outStatus = 0;
  outMessage = "Activation failed";

  std::ostringstream body;
  body << "{\"serial\":\"" << serial << "\","
       << "\"machineId\":\"" << machineId << "\"";
  if (!machineName.empty())
    body << ",\"machineName\":\"" << machineName << "\"";
  if (!email.empty())
    body << ",\"email\":\"" << email << "\"";
  body << ",\"product\":\"" << LICENSE_PRODUCT_ID << "\"}";

  std::string response;
  const std::string url = std::string(LICENSE_BASE_URL) + LICENSE_ACTIVATE_PATH;
#ifdef LICENSE_DEBUG
  LicenseDebugLog(std::string("[LICENSE] POST ") + url);
  LicenseDebugLog(std::string("[LICENSE] Body: ") + BuildActivateLogBody(serial, email, machineId, machineName));
#endif
  if (!HttpPostJson(url, body.str(), response, outStatus))
  {
    outMessage = "Activation request failed";
    LicenseDebugLog("[LICENSE] RESULT: ACTIVATE FAILED (request error)");
    return false;
  }

  LicenseDebugLog(std::string("[LICENSE] HTTP ") + std::to_string(outStatus));
  LicenseDebugLog(std::string("[LICENSE] Response: ") + response);

  bool okFlag = false;
  bool successFlag = false;
  ExtractJsonBool(response, "ok", okFlag);
  ExtractJsonBool(response, "success", successFlag);
  if (okFlag || successFlag)
  {
    outMessage = "Activation OK";
#ifdef LICENSE_DEBUG
    LicenseDebugLog("[LICENSE] RESULT: ACTIVATE OK");
#endif
    return true;
  }

  std::string serverError;
  if (ExtractJsonString(response, "error", serverError))
    outMessage = serverError;
  else if (ExtractJsonString(response, "message", serverError))
    outMessage = serverError;
  LicenseDebugLog("[LICENSE] RESULT: ACTIVATE FAILED");
  return false;
}

bool LicenseManager::DeactivateLicense(const std::string& serial, const std::string& machineId,
                                       std::string& outMessage, uint32_t& outStatus)
{
  outStatus = 0;
  outMessage = "Deactivation failed";

  std::ostringstream body;
  body << "{\"serial\":\"" << serial << "\","
       << "\"machineId\":\"" << machineId << "\","
       << "\"product\":\"" << LICENSE_PRODUCT_ID << "\"}";

  std::string response;
  const std::string url = std::string(LICENSE_BASE_URL) + LICENSE_DEACTIVATE_PATH;
#ifdef LICENSE_DEBUG
  LicenseDebugLog(std::string("[LICENSE] POST ") + url);
  LicenseDebugLog(std::string("[LICENSE] Body: ") + BuildDeactivateLogBody(serial, machineId));
#endif
  if (!HttpPostJson(url, body.str(), response, outStatus))
  {
    outMessage = "Deactivation request failed";
    LicenseDebugLog("[LICENSE] RESULT: DEACTIVATE FAILED (request error)");
    return false;
  }

  LicenseDebugLog(std::string("[LICENSE] HTTP ") + std::to_string(outStatus));
  LicenseDebugLog(std::string("[LICENSE] Response: ") + response);

  bool okFlag = false;
  bool successFlag = false;
  ExtractJsonBool(response, "ok", okFlag);
  ExtractJsonBool(response, "success", successFlag);
  if (okFlag || successFlag)
  {
    outMessage = "Deactivation OK";
#ifdef LICENSE_DEBUG
    LicenseDebugLog("[LICENSE] RESULT: DEACTIVATE OK");
#endif
    return true;
  }

  std::string serverError;
  if (ExtractJsonString(response, "error", serverError))
    outMessage = serverError;
  else if (ExtractJsonString(response, "message", serverError))
    outMessage = serverError;
  LicenseDebugLog("[LICENSE] RESULT: DEACTIVATE FAILED");
  return false;
}

#ifdef LICENSE_DEBUG
bool LicenseManager::RunLicenseSelfTest(const std::string& testSerial, const std::string& email)
{
  if (testSerial.empty())
  {
    LicenseDebugLog("[LICENSE] SELFTEST: missing serial");
    return false;
  }

  LicenseDebugLog("[LICENSE] SELFTEST START");
  bool loginRequired = false;
  std::string loginUrl;
  std::string statusText;
  std::string message;
  uint32_t statusCode = 0;

  bool valid = CheckLicense(testSerial, email, loginRequired, loginUrl, statusText, message, statusCode);
  if (!valid)
  {
    LicenseDebugLog("[LICENSE] SELFTEST RESULT: VALIDATE FAILED");
    return false;
  }

  uint32_t activateStatus = 0;
  std::string activateMsg;
  const std::string machineId = GetMachineId();
  const std::string machineName = GetMachineName();
  bool activated = ActivateLicense(testSerial, email, machineId, machineName, activateMsg, activateStatus);
  if (activated)
  {
    LicenseDebugLog("[LICENSE] SELFTEST RESULT: ACTIVATE OK");
    return true;
  }

  LicenseDebugLog("[LICENSE] SELFTEST RESULT: ACTIVATE FAILED");
  return false;
}
#endif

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

std::string LicenseManager::GetMachineName()
{
#ifdef _WIN32
  char buffer[MAX_COMPUTERNAME_LENGTH + 1] = {};
  DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
  if (GetComputerNameA(buffer, &size))
    return std::string(buffer);
  return "unknown";
#else
  char buffer[256] = {};
  if (gethostname(buffer, sizeof(buffer)) == 0)
    return std::string(buffer);
  return "unknown";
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

bool LicenseManager::IsValidSerialFormat(const std::string& serial) const
{
  static const std::regex kPattern("^AUTORVB-2025-[A-Z]{4}-[0-9]{4}-[A-Z]{3}$");
  return std::regex_match(serial, kPattern);
}

void LicenseManager::SetDemo()
{
  mStatus = LicenseStatus::Demo;
  mDemoTimer = DEMO_PLAY_DURATION;
  mIsMuted = false;
}

void LicenseManager::SetInvalid()
{
  mStatus = LicenseStatus::Invalid;
  mDemoTimer = 0.0;
  mIsMuted = true;
}
