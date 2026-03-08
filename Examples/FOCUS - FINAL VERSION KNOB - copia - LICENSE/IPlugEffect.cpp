#include "IPlugEffect.h"
#include "config.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include <cmath>
#include <algorithm>
#include <atomic>
#include <vector>
#include <string>
#include <sstream>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <fstream>
#include <ctime>

#ifdef OS_WIN
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#include <shlobj.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "shell32.lib")
#else
#include <cstdlib>
#endif

using namespace iplug;
using namespace igraphics;

/*=============================  Open URL helper  =============================*/
namespace
{
static void FO_OpenURL(const char* url)
{
#ifdef OS_WIN
  // Abre el navegador por defecto en Windows
  ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL);
#elif defined OS_MAC
  // macOS
  std::string cmd = "open \"";
  cmd += url;
  cmd += "\"";
  std::system(cmd.c_str());
#else
  // Linux / otros (xdg-open)
  std::string cmd = "xdg-open \"";
  cmd += url;
  cmd += "\"";
  std::system(cmd.c_str());
#endif
}

#ifdef OS_WIN
static void FO_OpenUrlInBrowser(const std::string& url)
{
  if (url.empty())
    return;

  int wlen = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
  if (wlen <= 0)
    return;

  std::wstring wurl;
  wurl.resize((size_t) wlen);
  MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, &wurl[0], wlen);

  ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
#endif
} // namespace

/*=============================  License helpers  =============================*/
#ifdef OS_WIN
static std::string GetClipboardText()
{
  if (!OpenClipboard(nullptr))
    return "";

  HANDLE hData = GetClipboardData(CF_TEXT);
  if (!hData)
  {
    CloseClipboard();
    return "";
  }

  char* pszText = static_cast<char*>(GlobalLock(hData));
  if (!pszText)
  {
    CloseClipboard();
    return "";
  }

  std::string text(pszText);
  GlobalUnlock(hData);
  CloseClipboard();
  return text;
}
#else
static std::string GetClipboardText() { return ""; }
#endif

/*=============================  License HTTP helpers  =============================*/
namespace
{
#ifdef OS_WIN
struct WinHttpScopedHandle
{
  HINTERNET handle = nullptr;
  explicit WinHttpScopedHandle(HINTERNET h = nullptr) : handle(h) {}
  ~WinHttpScopedHandle()
  {
    if (handle)
      WinHttpCloseHandle(handle);
  }
  WinHttpScopedHandle(const WinHttpScopedHandle&) = delete;
  WinHttpScopedHandle& operator=(const WinHttpScopedHandle&) = delete;
};

static bool FO_HttpPostJson_WinHttp(const wchar_t* host,
                                    const wchar_t* path,
                                    const std::string& jsonBody,
                                    std::string& outResponse,
                                    DWORD& outStatusCode)
{
  outResponse.clear();
  outStatusCode = 0;

  WinHttpScopedHandle session(WinHttpOpen(L"FutureOne Focus/1.0",
                                          WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                          WINHTTP_NO_PROXY_NAME,
                                          WINHTTP_NO_PROXY_BYPASS,
                                          0));
  if (!session.handle)
    return false;

  WinHttpSetTimeouts(session.handle, 3000, 3000, 10000, 10000);

  WinHttpScopedHandle connect(WinHttpConnect(session.handle,
                                             host,
                                             INTERNET_DEFAULT_HTTPS_PORT,
                                             0));
  if (!connect.handle)
    return false;

  WinHttpScopedHandle request(WinHttpOpenRequest(connect.handle,
                                                 L"POST",
                                                 path,
                                                 nullptr,
                                                 WINHTTP_NO_REFERER,
                                                 WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                 WINHTTP_FLAG_SECURE));
  if (!request.handle)
    return false;

  const DWORD bodySize = static_cast<DWORD>(jsonBody.size());
  BOOL ok = WinHttpSendRequest(request.handle,
                               L"Content-Type: application/json\r\n",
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
    outStatusCode = statusCode;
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
    if (!WinHttpReadData(request.handle, chunk.data(), available, &bytesRead))
      return false;

    chunk.resize(bytesRead);
    outResponse.append(chunk);
  }

  return true;
}
#endif // OS_WIN

static inline std::string FO_Trim(const std::string& text)
{
  const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
  size_t start = 0;
  size_t end = text.size();
  while (start < end && isSpace(text[start]))
    ++start;
  while (end > start && isSpace(text[end - 1]))
    --end;
  return text.substr(start, end - start);
}

static bool FO_FindJsonToken(const std::string& json,
                             const char* key,
                             std::string& outToken,
                             bool& isStringValue)
{
  const std::string needle = std::string("\"") + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos)
    return false;

  pos = json.find(':', pos);
  if (pos == std::string::npos)
    return false;

  ++pos;
  while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])))
    ++pos;

  if (pos >= json.size())
    return false;

  if (json[pos] == '"')
  {
    isStringValue = true;
    std::string value;
    ++pos;
    bool escape = false;
    for (; pos < json.size(); ++pos)
    {
      const char ch = json[pos];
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

  isStringValue = false;
  size_t end = pos;
  while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != ']')
    ++end;

  outToken = FO_Trim(json.substr(pos, end - pos));
  return true;
}

static bool FO_ParseJsonString(const std::string& json, const char* key, std::string& outValue)
{
  std::string token;
  bool isString = false;
  if (!FO_FindJsonToken(json, key, token, isString))
    return false;

  if (!isString)
  {
    outValue = token;
    return true;
  }

  outValue = token;
  return true;
}

static bool FO_ParseJsonBool(const std::string& json, const char* key, bool& outValue)
{
  std::string token;
  bool isString = false;
  if (!FO_FindJsonToken(json, key, token, isString))
    return false;

  std::string lowered = token;
  std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

  if (lowered == "true" || lowered == "1")
  {
    outValue = true;
    return true;
  }
  if (lowered == "false" || lowered == "0")
  {
    outValue = false;
    return true;
  }

  if (isString)
  {
    if (lowered == "yes")
    {
      outValue = true;
      return true;
    }
    if (lowered == "no")
    {
      outValue = false;
      return true;
    }
  }

  return false;
}

struct FocusLicenseResponse
{
  bool requestSucceeded = false;
  bool ok = false;
  bool activated = false;
  std::string status;
  std::string serial;
  std::string email;
  std::string product = "FOCUS";
  DWORD httpStatus = 0;
  std::string rawResponse;
  std::string error;

  bool loginRequired = false;
  std::string loginUrl;
};

static void FO_DebugLog(const std::string& text);

#ifdef OS_WIN
static std::string FO_GetMachineName()
{
  char name[256] = {0};
  DWORD sz = (DWORD) sizeof(name);
  if (GetComputerNameA(name, &sz))
    return std::string(name);
  return "windows";
}

static std::string FO_FNV1a64Hex(const std::string& s)
{
  uint64_t h = 1469598103934665603ULL;
  for (unsigned char c : s)
  {
    h ^= (uint64_t) c;
    h *= 1099511628211ULL;
  }
  std::ostringstream oss;
  oss << std::hex << std::nouppercase;
  oss.width(16);
  oss.fill('0');
  oss << h;
  return oss.str();
}

static std::string FO_GetMachineId()
{
  std::string comp = FO_GetMachineName();
  char user[256] = {0};
  DWORD usz = (DWORD) sizeof(user);
  if (!GetUserNameA(user, &usz))
    user[0] = 0;
  return FO_FNV1a64Hex(comp + "|" + std::string(user));
}
#endif

static FocusLicenseResponse FOCUS_CheckLicense(const std::string& serial, const std::string& email)
{
  FocusLicenseResponse result;
  result.serial = serial;
  result.email = email;

#if defined(OS_WIN) && defined(LICENSE_SERVER_HOST) && defined(LICENSE_SERVER_PATH)
  static const wchar_t* kHost = LICENSE_SERVER_HOST;
  static const wchar_t* kPath = LICENSE_SERVER_PATH;

  const std::string machineName = FO_GetMachineName();
  const std::string machineId   = FO_GetMachineId();

  std::ostringstream bodyStream;
  bodyStream << "{\"serial\":\""  << serial  << "\","
             << "\"product\":\"" << result.product << "\"";

  if (!email.empty())
    bodyStream << ",\"email\":\"" << email << "\"";

  bodyStream << ",\"machineId\":\""   << machineId   << "\""
             << ",\"machineName\":\"" << machineName << "\""
             << "}";

  std::string response;
  DWORD statusCode = 0;
  if (!FO_HttpPostJson_WinHttp(kHost, kPath, bodyStream.str(), response, statusCode))
  {
    result.error = "WinHTTP request failed";
    result.httpStatus = statusCode;
    FO_DebugLog("License: HTTP request FAILED (no response from server), statusCode=" + std::to_string(statusCode));
    return result;
  }

  FO_DebugLog("License: HTTP request sent, server responded, http=" + std::to_string(statusCode) +
              (response.empty() ? " (empty body)" : " body_len=" + std::to_string(response.size())));

  result.requestSucceeded = true;
  result.httpStatus = statusCode;
  result.rawResponse = response;

  bool okValue = false;
  if (FO_ParseJsonBool(response, "ok", okValue))
    result.ok = okValue;

  bool activatedValue = false;
  if (FO_ParseJsonBool(response, "activated", activatedValue))
    result.activated = activatedValue;

  std::string parsedStatus;
  if (FO_ParseJsonString(response, "status", parsedStatus))
    result.status = parsedStatus;

  std::string parsedError;
  if (FO_ParseJsonString(response, "error", parsedError) && !parsedError.empty())
    result.error = parsedError;

  std::string parsedSerial;
  if (FO_ParseJsonString(response, "serial", parsedSerial) && !parsedSerial.empty())
    result.serial = parsedSerial;

  std::string parsedEmail;
  if (FO_ParseJsonString(response, "email", parsedEmail) && !parsedEmail.empty())
    result.email = parsedEmail;

  bool lr = false;
  if (FO_ParseJsonBool(response, "loginRequired", lr) ||
      FO_ParseJsonBool(response, "login_required", lr))
    result.loginRequired = lr;

  std::string loginUrl;
  if (FO_ParseJsonString(response, "loginUrl", loginUrl) ||
      FO_ParseJsonString(response, "login_url", loginUrl))
    result.loginUrl = loginUrl;

  if (result.ok && !result.activated && !result.status.empty())
  {
    if (result.status == "licensed" || result.status == "demo_accept")
      result.activated = true;
  }

  if (result.ok && (result.activated || result.status == "licensed" || result.status == "demo_accept"))
    FO_DebugLog("License: valid (online activation), status=" + result.status);

  if (!result.ok && result.error.empty())
    result.error = "License API responded with ok:false";
#elif defined(OS_WIN)
  (void) serial;
  (void) email;
  result.error = "Server not configured";
#else
  (void) serial;
  (void) email;
  result.error = "Online activation is only available on Windows builds right now";
#endif

  return result;
}

static void FO_DebugLog(const std::string& text)
{
  std::string line = "[FOCUS] " + text + "\n";
#ifdef OS_WIN
  OutputDebugStringA(line.c_str());
#endif
  std::fputs(line.c_str(), stdout);
}

static std::string FO_GetActivationLogPath()
{
#ifdef _WIN32
  char appDataPath[MAX_PATH]{};
  if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath)))
  {
    std::string dir = std::string(appDataPath) + "\\FutureOne\\Focus";
    CreateDirectoryA((std::string(appDataPath) + "\\FutureOne").c_str(), nullptr);
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir + "\\activation_log.txt";
  }
  return "activation_log.txt";
#else
  const char* home = getenv("HOME");
  if (home)
    return std::string(home) + "/.config/FutureOne/Focus/activation_log.txt";
  return "activation_log.txt";
#endif
}

static void FO_WriteActivationLog(const FocusLicenseResponse& response, bool offline)
{
  std::string path = FO_GetActivationLogPath();
  std::ofstream out(path, std::ios::app);
  if (!out.is_open())
    return;
  std::time_t now = std::time(nullptr);
  struct tm* tmPtr = nullptr;
#ifdef _WIN32
  struct tm tb;
  if (localtime_s(&tb, &now) == 0)
    tmPtr = &tb;
#else
  struct tm tbuf;
  tmPtr = localtime_r(&now, &tbuf) ? &tbuf : nullptr;
#endif
  char timeStr[64] = "?";
  if (tmPtr)
    std::strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S", tmPtr);
  out << timeStr << " | source=" << (offline ? "offline" : "online")
      << " | ok=" << (response.ok ? "true" : "false")
      << " | http=" << response.httpStatus
      << " | status=" << (response.status.empty() ? "n/a" : response.status);
  if (!response.error.empty())
    out << " | error=" << response.error;
  if (!response.rawResponse.empty() && response.rawResponse.size() <= 200)
    out << " | raw=" << response.rawResponse;
  else if (!response.rawResponse.empty())
    out << " | raw_len=" << response.rawResponse.size();
  out << "\n";
}
} // namespace

/*=============================  Colores + helpers  =============================*/
static const IColor CLR_TEXT = IColor(255, 30,30,30);
static const IColor TXT_DIM  = IColor(200,215,215,215);

static inline IRECT DRect(const IRECT& c, float x, float y, float w, float h){ return {c.L+x, c.T+y, c.L+x+w, c.T+y+h}; }
static inline IRECT CenterTop(const IRECT& c, float w, float h, float top){ const float xx=c.MW()-w*0.5f; return {xx,top,xx+w,top+h}; }
static inline float DegToRad(float d){ return d * 3.14159265358979f / 180.f; }

/*=============================  Fondo satinado cacheado (full editor)  =============================*/
class PanelMetalLayerControl final : public IControl
{
public:
  PanelMetalLayerControl(const IRECT& bounds) : IControl(bounds) {}

  bool IsHit(float, float) const override { return false; }

  void Draw(IGraphics& g) override
  {
    if(!mLayer || mLayer->Bounds()!=mRECT)
    {
      g.StartLayer(this, mRECT);
      DrawMetal(g, mRECT);
      mLayer = g.EndLayer();
    }
    if (mLayer) g.DrawLayer(mLayer);
    else        DrawMetal(g, mRECT);
  }

  void OnResize() override { mLayer=nullptr; }
  void OnRescale() override { mLayer=nullptr; }

private:
  ILayerPtr mLayer;

  void DrawMetal(IGraphics& gg, const IRECT& rin)
  {
    IRECT r = { std::floor(rin.L+0.5f), std::floor(rin.T+0.5f),
                std::floor(rin.R+0.5f), std::floor(rin.B+0.5f) };

    gg.FillRect(IColor(26, 0, 0, 0), r);

    IPattern satin = IPattern::CreateLinearGradient(r.MW(), r.T, r.MW(), r.B);
    satin.AddStop(IColor(255,255,255,255), 0.00f);
    satin.AddStop(IColor(255,248,250,253), 0.45f);
    satin.AddStop(IColor(255,242,245,248), 1.00f);
    gg.PathClear(); gg.PathRect(r); gg.PathFill(satin);

    IRECT rsheen(r.L+6.f, r.T+6.f, r.R-6.f,
                 r.T+6.f+std::min(32.f, r.H()*0.18f));
    IPattern sheen = IPattern::CreateLinearGradient(rsheen.MW(), rsheen.T,
                                                    rsheen.MW(), rsheen.B);
    sheen.AddStop(IColor(80,255,255,255), 0.0f);
    sheen.AddStop(IColor(0,255,255,255), 1.0f);
    gg.PathClear(); gg.PathRect(rsheen); gg.PathFill(sheen);

    IRECT frame = r.GetPadded(-4.f);
    gg.PathClear(); gg.PathRect(frame);
    gg.PathStroke(IColor(80,220,224,230), 1.0f, IStrokeOptions(), nullptr);
  }
};

/*=============================  Ring-buffers PRE/POST  =============================*/
static constexpr uint32_t RB_CAP = 1u<<15;
alignas(64) static float gRBPre [RB_CAP];
alignas(64) static float gRBPost[RB_CAP];
alignas(64) static float gRBPostL[RB_CAP];
alignas(64) static float gRBPostR[RB_CAP];

static std::atomic<uint32_t> gRBWritePre{0};
static std::atomic<uint32_t> gRBWritePost{0};
static std::atomic<float>    gSR{48000.f};

static inline void RBPushPre(float s)
{
  uint32_t w = gRBWritePre.load(std::memory_order_relaxed);
  gRBPre[w & (RB_CAP-1)] = s;
  gRBWritePre.store(w + 1, std::memory_order_release);
}

static inline void RBPushPostStereo(float l, float r)
{
  uint32_t w = gRBWritePost.load(std::memory_order_relaxed);
  const uint32_t idx = w & (RB_CAP-1);
  gRBPost [idx] = 0.5f*(l+r);
  gRBPostL[idx] = l;
  gRBPostR[idx] = r;
  gRBWritePost.store(w + 1, std::memory_order_release);
}

/*=============================  FFT radix-2 =============================*/
struct Cx { float r,i; };
static inline int ilog2i(int n){ int r=0; while((1<<r)<n) ++r; return r; }

static inline void FFTRadix2(Cx* a, int n)
{
  int j=0;
  for(int i=1;i<n;i++){
    int bit=n>>1;
    for(; j&bit; bit>>=1) j&=~bit;
    j|=bit;
    if(i<j) std::swap(a[i],a[j]);
  }
  const int L=ilog2i(n);
  static int   sCachedN=0;
  static float sWcos[32], sWsin[32];
  if(sCachedN!=n){
    for(int s=1;s<=L;++s){
      const int len=1<<s;
      const float ang=-2.f*3.14159265358979f/(float)len;
      sWcos[s]=std::cos(ang);
      sWsin[s]=std::sin(ang);
    }
    sCachedN=n;
  }
  for(int s=1;s<=L;++s){
    const int len=1<<s;
    const float wlenr=sWcos[s], wleni=sWsin[s];
    for(int i=0;i<n;i+=len){
      float wr=1.f, wi=0.f;
      const int half=len>>1;
      for(int k=0;k<half;k++){
        const Cx u=a[i+k], v=a[i+k+half];
        const float tr=wr*v.r - wi*v.i;
        const float ti=wr*v.i + wi*v.r;
        a[i+k].r      = u.r + tr;
        a[i+k].i      = u.i + ti;
        a[i+k+half].r = u.r - tr;
        a[i+k+half].i = u.i - ti;
        const float nwr = wr*wlenr - wi*wleni;
        wi = wr*wleni + wi*wlenr;
        wr = nwr;
      }
    }
  }
}

/*=============================  Espectro + medidor (PRE+POST)  =============================*/
class F6SpectrumControl final : public IControl
{
public:
  static constexpr int   N      = 1024;
  static constexpr float OCT_BW = 1.f/6.f;

  F6SpectrumControl(const IRECT& bounds) : IControl(bounds)
  {
    mWindow.resize(N);
    double sumW = 0.0;
    for (int n = 0; n < N; ++n)
    {
      const float w = 0.5f * (1.f - std::cos(2.f * 3.1415926535f * n / (N - 1)));
      mWindow[n] = w; sumW += w;
    }
    mCoherentGain = (float)(sumW / (double)N);

    mTmp.resize(N);

    auto init = [&](std::vector<float>& v){ v.assign(N/2, -90.f); };
    init(mSpecPreDB);  init(mSpecPostDB);
    init(mTimePre);    init(mTimePost);
    init(mOctPre);     init(mOctPost);

    mBinX.assign(N/2, 0.f);
    mBinF.assign(N/2, 0.f);

    mDBMin = -90.f; mDBMax = +6.f;

    mDispPeak = mDispRMS = mPeakHold = -90.f;
    mPeakHoldTimer = 0.f;

    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    Step();

    IColor preFillCol, postLineCol;
    {
      int mode = 0;
      if (GetDelegate())
        mode = GetDelegate()->GetParam((int)kParamProfile)->Int();
      switch (mode)
      {
        case 0: preFillCol=IColor(100,246,128,186); postLineCol=IColor(255,250,220,250); break;
        case 1: preFillCol=IColor(100,246,196, 92); postLineCol=IColor(255,240,240,240); break;
        case 2: preFillCol=IColor(100, 72,200,200); postLineCol=IColor(255,220,245,245); break;
        case 3: default:   preFillCol=IColor(100, 92,160,246); postLineCol=IColor(255,220,230,255); break;
      }
    }

    const float RND = 18.f;
    g.FillRoundRect(IColor(255,13,15,18), mRECT, RND);
    g.PathRoundRect(mRECT, RND);
    g.PathStroke(IColor(160,40,45,55), 1.2f, IStrokeOptions(), nullptr);

    const float leftGutter = 18.f;
    const float meterW     = 32.f;
    const float meterGap   = 16.f;

    IRECT inner = mRECT.GetPadded(-16.f);

    IRECT pr = inner;
    pr.L += leftGutter;
    pr.R -= (meterW + meterGap);
    mPlotRect = pr;

    mMeterRect = IRECT(pr.R + meterGap, pr.T + 8.f,
                       pr.R + meterGap + meterW, pr.B - 8.f);

    if(!mAxesLayer || mAxesLayer->Bounds()!=pr){
      g.StartLayer(this, pr.GetPadded(0));
      DrawAxes(g, pr);
      mAxesLayer = g.EndLayer();
    }
    if (mAxesLayer) g.DrawLayer(mAxesLayer);
    else            DrawAxes(g, pr);

    const float L=pr.L, T=pr.T, B=pr.B, W=pr.W();
    const int   pixels = std::max(1, (int)W);
    const int   stride = std::max(1, (int)mOctPost.size() / pixels);

    g.PathClear();
    bool first = true;
    for (int i = 1; i < (int)mOctPre.size(); i += stride)
    {
      const float x = L + W * mBinX[i];
      const float y = DBToY(mOctPre[i], T, B);
      if (first) { g.PathMoveTo(x, y); first = false; }
      else       { g.PathLineTo(x, y); }
    }
    g.PathLineTo(L+W, B); g.PathLineTo(L, B); g.PathClose();
    g.PathFill(preFillCol);

    g.PathClear(); first = true;
    for (int i = 1; i < (int)mOctPost.size(); i += stride)
    {
      const float x = L + W * mBinX[i];
      const float y = DBToY(mOctPost[i], T, B);
      if (first) { g.PathMoveTo(x, y); first = false; }
      else       { g.PathLineTo(x, y); }
    }
    g.PathStroke(postLineCol, 1.8f, IStrokeOptions(), nullptr);

    g.DrawText(IText(10, IColor(180,220,220,220), "Roboto-Regular", EAlign::Near, EVAlign::Top),
               "RTA", IRECT(pr.L+4.f, pr.T+4.f, pr.L+80.f, pr.T+24.f));

    DrawPostMeter(g);
  }

  void OnResize() override { mCachedSR = -1.f; mAxesLayer=nullptr; }
  void OnRescale() override { mCachedSR = -1.f; mAxesLayer=nullptr; }

private:
  inline float DBToY(float dB, float T, float B) const
  {
    const float t = (dB - mDBMin) / (mDBMax - mDBMin);
    return B - (B-T) * t;
  }
  inline float DBClamp(float dB) const
  {
    return std::max(mDBMin, std::min(mDBMax, dB));
  }

  void EnsureAxisCache()
  {
    const float fs = gSR.load(std::memory_order_relaxed);
    if (fs != mCachedSR)
    {
      for (int i = 1; i < N/2; ++i)
      {
        const float f  = (fs * i) / (float)N;
        const float fc = std::max(20.f, std::min(f, 20000.f));
        mBinF[i] = f;
        mBinX[i] = (std::log10(fc)-std::log10(20.f)) / (std::log10(20000.f)-std::log10(20.f));
      }
      mCachedSR = fs;
    }
  }

  void DrawAxes(IGraphics& g, const IRECT& pr)
  {
    const int nHLines = 8;
    for(int i=1;i<=nHLines;i++){
      const float t = (float)i/(float)(nHLines+1);
      const float y = pr.T + t*(pr.B-pr.T);
      g.DrawLine(IColor(30,255,255,255), pr.L, y, pr.R, y, nullptr, 1.f);
    }

    auto FreqToX = [&](float f)->float
    {
      f = std::max(20.f, std::min(f, 20000.f));
      return pr.L + pr.W() * ((std::log10(f)-std::log10(20.f)) / (std::log10(20000.f)-std::log10(20.f)));
    };
    const float fMarks[] = {50.f,100.f,200.f,500.f,1000.f,2000.f,5000.f,10000.f,20000.f};
    for (float f : fMarks)
    {
      const float x = FreqToX(f);
      g.DrawLine(IColor(30,255,255,255), x, pr.T, x, pr.B, nullptr, 1.f);

      char buf[16];
      if (f >= 1000.f) std::snprintf(buf, sizeof(buf), "%.1fk", f/1000.f);
      else std::snprintf(buf, sizeof(buf), "%.0f", f);
      g.DrawText(IText(11, TXT_DIM, "Roboto-Regular", EAlign::Center, EVAlign::Middle),
                 buf, IRECT(x-18.f, pr.B+2.f, x+18.f, pr.B+16.f));
    }

    g.PathRect(pr);
    g.PathStroke(IColor(120,255,255,255), 1.2f, IStrokeOptions(), nullptr);
  }

  float mMeterMin = -42.f;
  float mMeterMax = +12.f;
  inline float DBToYMeter(float dB) const
  {
    const float t = (dB - mMeterMin) / (mMeterMax - mMeterMin);
    return mMeterRect.B - (mMeterRect.B - mMeterRect.T) * t;
  }
  inline float MeterClamp(float dB) const
  {
    return std::max(mMeterMin, std::min(mMeterMax, dB));
  }

  void DrawPostMeter(IGraphics& g)
  {
    g.FillRoundRect(IColor(45, 20,20,22), mMeterRect, 6.f);
    g.PathRoundRect(mMeterRect, 6.f);
    g.PathStroke(IColor(120, 60,60,60), 1.f, IStrokeOptions(), nullptr);

    const float yVAL = DBToYMeter(mDispPeak);
    IRECT barRect(mMeterRect.L+4.f, yVAL, mMeterRect.R-4.f, mMeterRect.B-4.f);
    g.FillRect(IColor(200, 246,196,92), barRect);
    g.FillRoundRect(IColor(255, 246,196,92), IRECT(mMeterRect.L+6.f, yVAL-2.f, mMeterRect.R-6.f, yVAL+2.f), 2.f);

    const float yRMS = DBToYMeter(mDispRMS);
    g.DrawLine(IColor(170,200,200,210), mMeterRect.L+6.f, yRMS, mMeterRect.R-6.f, yRMS, nullptr, 1.2f);

    const float tickVals[] = {+12.f,+6.f,0.f,-6.f,-12.f,-18.f,-24.f,-30.f,-36.f,-42.f};
    for(float dB : tickVals){
      const float y = DBToYMeter(dB);
      char buf[12]; std::snprintf(buf, sizeof(buf), "%.0f", dB);
      g.DrawLine(IColor(60,255,255,255), mMeterRect.L+1.f, y, mMeterRect.R-1.f, y, nullptr, 1.f);
      g.DrawText(IText(10, TXT_DIM, "Roboto-Regular", EAlign::Near, EVAlign::Middle),
                 buf, IRECT(mMeterRect.R + 6.f, y - 7.f, mMeterRect.R + 40.f, y + 7.f));
    }

    IColor numCol = (mDispPeak > 0.f ? IColor(255,230,64,64) : IColor(255,246,196,92));
    char nbuf[16]; std::snprintf(nbuf, sizeof(nbuf), "%.1f dB", mDispPeak);

    IRECT numRect(mMeterRect.L - 64.f, mMeterRect.T - 18.f,
                  mMeterRect.L - 6.f,  mMeterRect.T - 2.f);
    g.FillRoundRect(IColor(150, 20,20,22), numRect, 3.f);
    g.DrawText(IText(11, numCol, "Roboto-Regular", EAlign::Far, EVAlign::Middle),
               nbuf, numRect);

    g.DrawText(IText(9, IColor(200,240,240,240), "Roboto-Regular", EAlign::Center, EVAlign::Top),
               "PK",
               IRECT(mMeterRect.L, mMeterRect.T - 14.f, mMeterRect.R, mMeterRect.T - 2.f));

    if(mClipTimer > 0.f){
      const float r = 5.f;
      const float cx = mMeterRect.MW();
      const float cy = mMeterRect.T - 26.f;
      g.FillCircle(IColor(230, 240,64,64), cx, cy, r);
    }
  }

  void OctaveSmooth(const std::vector<float>& srcDB, std::vector<float>& dstDB)
  {
    static std::vector<float> srcPwr, outPwr;
    const int M = (int)srcDB.size();
    srcPwr.resize(M); outPwr.resize(M);

    for (int i=0;i<M;++i) srcPwr[i] = std::pow(10.f, srcDB[i] / 10.f);

    const float halfBW = (OCT_BW * 0.5f) * 0.90f;
    auto log2f = [](float x){ return std::log(x)/std::log(2.f); };

    for (int i=1; i<M; ++i)
    {
      const float fc = std::max(1.f, mBinF[i]);
      const float fLo = fc / std::pow(2.f, halfBW);
      const float fHi = fc * std::pow(2.f, halfBW);

      int l=i, r=i;
      while (l>1   && mBinF[l-1] >= fLo) --l;
      while (r<M-1 && mBinF[r+1] <= fHi) ++r;

      float num=0.f, den=0.f;
      for (int k=l; k<=r; ++k)
      {
        const float w = 1.f - (std::fabs(log2f(mBinF[k]/fc)) / halfBW);
        const float ww = std::max(0.f, w);
        num += ww * srcPwr[k];
        den += ww;
      }
      outPwr[i] = (den>0.f ? num/den : srcPwr[i]);
    }
    outPwr[0] = outPwr[1];

    for (int i=0;i<M;++i)
      dstDB[i] = DBClamp(10.f * std::log10(std::max(outPwr[i], 1e-20f)));
  }

  void TimeSmooth(const std::vector<float>& src, std::vector<float>& dst)
  {
    const float fs  = gSR.load(std::memory_order_relaxed);
    const float hop = 256.f;
    const float dt  = hop / std::max(1.f, fs);
    const float atk = std::exp(-dt * 78.f);
    const float rel = std::exp(-dt *  6.f);

    for (size_t i = 0; i < src.size(); ++i)
    {
      const float x = src[i];
      dst[i] = (x > dst[i]) ? (atk*dst[i] + (1.f-atk)*x)
                            : (rel*dst[i] + (1.f-rel)*x);
    }
  }

  void ComputeSpectrum(const float* x, std::vector<float>& outDB)
  {
    for (int i = 0; i < N; ++i) { mTmp[i].r = x[i] * mWindow[i]; mTmp[i].i = 0.f; }
    FFTRadix2(mTmp.data(), N);

    const float base = 1.f / ((float)N * mCoherentGain);
    for (int i = 0; i < N/2; ++i)
    {
      const float re = mTmp[i].r;
      const float im = mTmp[i].i;
      float mag = std::sqrt(re*re + im*im) * base;
      if (i > 0) mag *= 2.f;
      outDB[i] = DBClamp(20.f * std::log10(std::max(mag, 1e-20f)));
    }
  }

  void ComputePostMeter()
  {
    const uint32_t wPost = gRBWritePost.load(std::memory_order_acquire);
    if (wPost < (uint32_t)N) return;

    const float fs = gSR.load(std::memory_order_relaxed);
    const int   H  = std::max(1, (int) std::floor(0.010f * fs));
    const int   M  = N;

    float peakAbs = 0.f;
    for (int i = 0; i < H; ++i)
    {
      const uint32_t idx = (wPost - 1 - i) & (RB_CAP - 1);
      const float l = gRBPostL[idx];
      const float r = gRBPostR[idx];
      peakAbs = std::max(peakAbs, std::max(std::fabs(l), std::fabs(r)));
    }

    float sumsq = 0.f;
    for (int i = 0; i < M; ++i)
    {
      const uint32_t idx = (wPost - 1 - i) & (RB_CAP - 1);
      const float l = gRBPostL[idx];
      const float r = gRBPostR[idx];
      sumsq += 0.5f * (l*l + r*r);
    }
    const float blkRMS = std::sqrt(sumsq / (float)M);

    const float pkdB  = MeterClamp(20.f * std::log10(std::max(peakAbs, 1e-20f)));
    const float rmsdB = MeterClamp(20.f * std::log10(std::max(blkRMS, 1e-20f)));

    mDispPeak = pkdB;
    const float hop = 256.f;
    const float dt  = hop / std::max(1.f, fs);
    const float tauR = 0.3f;
    const float aR   = std::exp(-dt / tauR);
    mDispRMS = aR * mDispRMS + (1.f - aR) * rmsdB;

    if (pkdB > 0.f) mClipTimer = 1.0f;
    else            mClipTimer = std::max(0.f, mClipTimer - dt);
  }

  void Step()
  {
    const uint32_t wPre  = gRBWritePre.load(std::memory_order_acquire);
    const uint32_t wPost = gRBWritePost.load(std::memory_order_acquire);
    if (wPre < (uint32_t)N || wPost < (uint32_t)N) return;

    EnsureAxisCache();

    static float inPre[N];
    for (int i = 0; i < N; ++i) inPre[i] = gRBPre[(wPre - N + i) & (RB_CAP - 1)];
    ComputeSpectrum(inPre, mSpecPreDB);
    TimeSmooth(mSpecPreDB, mTimePre);
    OctaveSmooth(mTimePre, mOctPre);

    static float inPost[N];
    for (int i = 0; i < N; ++i) inPost[i] = gRBPost[(wPost - N + i) & (RB_CAP - 1)];
    ComputeSpectrum(inPost, mSpecPostDB);
    TimeSmooth(mSpecPostDB, mTimePost);
    OctaveSmooth(mTimePost, mOctPost);

    ComputePostMeter();
  }

private:
  float  mDBMin = -90.f, mDBMax = +6.f;

  std::vector<float> mWindow;
  std::vector<Cx>    mTmp;
  std::vector<float> mSpecPreDB,  mSpecPostDB;
  std::vector<float> mTimePre,    mTimePost;
  std::vector<float> mOctPre,     mOctPost;
  std::vector<float> mBinX, mBinF;
  float mCoherentGain = 0.5f;
  float mCachedSR = -1.f;

  float mDispPeak = -90.f, mDispRMS = -90.f;
  float mPeakHold = -90.f;
  float mPeakHoldTimer = 0.f;
  float mClipTimer = 0.f;

  ILayerPtr mAxesLayer;
  IRECT mPlotRect;
  IRECT mMeterRect;
};

/*=============================  Tabs (VOCAL/DRUM/INSTRUMENT/BASS)  =============================*/
class ModeTabsControl final : public IControl
{
public:
  ModeTabsControl(const IRECT& r, int paramIdx) : IControl(r,paramIdx){}
  void Draw(IGraphics& g) override
  {
    float w, gap, startX; ComputeLayout(w, gap, startX);
    static const char* L[4] = {"VOCAL","DRUM","INSTRUMENT","BASS"};
    const int sel = GetDelegate()->GetParam(GetParamIdx())->Int();
    const float h = mRECT.H();
    float x = startX;

    for (int i=0;i<4;i++){
      IRECT b(x, mRECT.T, x+w, mRECT.T+h);
      const float R = 8.f;

      if(i==sel){
        IRECT glow = b.GetPadded(6.f);
        const float rad = std::max(glow.W(), glow.H());
        IPattern glowPat = IPattern::CreateRadialGradient(glow.MW(), glow.MH(), rad);
        glowPat.AddStop(IColor(40, 245,194,26), 0.0f);
        glowPat.AddStop(IColor(0,  245,194,26), 1.0f);
        g.PathClear(); g.PathRoundRect(glow, R+6.f); g.PathFill(glowPat);
      }

      IPattern p = IPattern::CreateLinearGradient(b.L,b.T,b.L,b.B);
      if(i==sel){ p.AddStop(IColor(255,245,194,26),0.f); p.AddStop(IColor(255,245,194,26),1.f); }
      else      { p.AddStop(IColor(255, 64,64,64),0.f); p.AddStop(IColor(255, 44,44,44),1.f); }

      g.PathClear(); g.PathRoundRect(b,R); g.PathFill(p);
      g.PathClear(); g.PathRoundRect(b,R); g.PathStroke(IColor(140,255,255,255),1.f, IStrokeOptions(), nullptr);
      g.PathClear(); g.PathRoundRect(b.GetPadded(-1.f),R-1.f); g.PathStroke(IColor(45,0,0,0),1.f, IStrokeOptions(), nullptr);

      g.DrawText(IText(18, IColor(255,255,255,255), "Roboto-Regular", EAlign::Center, EVAlign::Middle), L[i], b);
      x += w + gap;
    }
  }
  void OnMouseDown(float x, float y, const IMouseMod&) override { Hit(x,y); }
  void OnMouseDrag(float x, float y, float, float, const IMouseMod&) override { Hit(x,y); }
private:
  void ComputeLayout(float& w, float& gap, float& startX) const
  {
    w   = 120.f; gap = 24.f;
    const float total = 4.f*w + 3.f*gap;
    startX = mRECT.MW() - total * 0.5f;
    if (total > mRECT.W()){
      const float k = mRECT.W()/total;
      w*=k; gap*=k; startX = mRECT.L;
    }
  }
  void Hit(float x, float y)
  {
    float w, gap, startX; ComputeLayout(w, gap, startX);
    const float h = mRECT.H(); float xx = startX;
    for(int i=0;i<4;i++){
      IRECT b(xx, mRECT.T, xx+w, mRECT.T+h);
      if(b.Contains(x,y)){
        IParam* p = GetDelegate()->GetParam(GetParamIdx());
        GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized((double)i));
        SetDirty(false);
        return;
      }
      xx += w + gap;
    }
  }
};

#if IPLUG_EDITOR
/*=============================  Knob vectorial (FOCUS/MIX)  =============================*/
struct FlatKnobStyle
{
  IColor rim      = IColor(255, 10, 12, 14);
  IColor faceTop  = IColor(255, 64, 68, 72);
  IColor faceBot  = IColor(255, 32, 34, 38);
  IColor mark     = IColor(255, 230,178, 74);
  float  faceFrac = 0.94f;
  float  markThk  = 7.2f;
  float  innerFrac= 0.24f;
  float  outerFrac= 0.965f;
};

class FlatPointerKnob final : public IKnobControlBase
{
public:
  FlatPointerKnob(const IRECT& bounds, int paramIdx,
                  float startDeg = -225.f, float endDeg = 45.f,
                  const FlatKnobStyle& st = {})
  : IKnobControlBase(bounds, paramIdx), mStart(startDeg), mEnd(endDeg), mSt(st)
  {
    mDblAsSingleClick = true;
  }

  void Draw(IGraphics& g) override
  {
    const float r  = std::min(mRECT.W(), mRECT.H()) * 0.5f;
    const float cx = mRECT.MW(), cy = mRECT.MH();

    // Rim
    g.FillCircle(mSt.rim, cx, cy, r);

    // Face (gradient) debajo de todo
    IPattern face = IPattern::CreateLinearGradient(cx, cy - r*mSt.faceFrac,
                                                   cx, cy + r*mSt.faceFrac);
    face.AddStop(mSt.faceTop, 0.0f);
    face.AddStop(mSt.faceBot, 1.0f);
    g.PathClear();
    g.PathCircle(cx, cy, r*mSt.faceFrac);
    g.PathFill(face);

    // Aro exterior primero, así la aguja va por encima
    g.PathClear();
    g.PathCircle(cx, cy, r*mSt.faceFrac);
    g.PathStroke(IColor(50, 0,0,0), r * 0.02f, IStrokeOptions(), nullptr);

    // Aguja / pointer al final (encima del círculo)
    const float ang = DegToRad(mStart) + (float)GetValue() * DegToRad(mEnd - mStart);
    const float r1  = r * mSt.innerFrac;
    const float r2  = r * mSt.outerFrac;
    const float x1  = cx + r1 * std::cos(ang);
    const float y1  = cy + r1 * std::sin(ang);
    const float x2  = cx + r2 * std::cos(ang);
    const float y2  = cy + r2 * std::sin(ang);

    IStrokeOptions so;
    so.mCapOption = ELineCap::Round;
    g.PathClear();
    g.PathMoveTo(x1,y1);
    g.PathLineTo(x2,y2);
    g.PathStroke(mSt.mark, mSt.markThk, so, nullptr);
  }

private:
  float mStart, mEnd;
  FlatKnobStyle mSt;
};
#endif // IPLUG_EDITOR

/*=============================  BYPASS pill  =============================*/
class PillToggleControl final : public IControl
{
public:
  PillToggleControl(const IRECT& r, int paramIdx, const char* label)
  : IControl(r,paramIdx), mLabel(label) {}
  void Draw(IGraphics& g) override
  {
    const bool on = GetDelegate()->GetParam(GetParamIdx())->Bool();
    const float R = 8.f;
    IPattern p = IPattern::CreateLinearGradient(mRECT.L, mRECT.T, mRECT.L, mRECT.B);
    if(on){
      p.AddStop(IColor(255,245,194,26), 0.f);
      p.AddStop(IColor(255,245,194,26), 1.f);
    }
    else{
      p.AddStop(IColor(255, 64,64,64), 0.f);
      p.AddStop(IColor(255, 44,44,44), 1.f);
    }
    g.PathClear(); g.PathRoundRect(mRECT,R); g.PathFill(p);
    g.PathClear(); g.PathRoundRect(mRECT,R); g.PathStroke(IColor(140,255,255,255),1.f, IStrokeOptions(), nullptr);
    g.PathClear(); g.PathRoundRect(mRECT.GetPadded(-1.f),R-1.f); g.PathStroke(IColor(45,0,0,0),1.f, IStrokeOptions(), nullptr);
    g.DrawText(IText(18, IColor(255,255,255,255), "Roboto-Regular", EAlign::Center, EVAlign::Middle), mLabel.c_str(), mRECT);
  }
  void OnMouseDown(float, float, const IMouseMod&) override
  {
    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    const bool v = !p->Bool();
    GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized(v ? 1.0 : 0.0));
    SetDirty(false);
  }
private:
  std::string mLabel;
};

/*=============================  License Dialog Overlay (non-interactive)  =============================*/
class LicenseDialogOverlay final : public IControl
{
public:
  LicenseDialogOverlay(const IRECT& bounds) : IControl(bounds)
  {
    SetIgnoreMouse(true);
  }
  
  bool IsHit(float, float) const override { return false; }
  
  void Draw(IGraphics& g) override
  {
    if (mVisible)
    {
      g.FillRect(IColor(180, 0, 0, 0), mRECT);
    }
  }
  
  void SetVisible(bool visible) { mVisible = visible; SetDirty(true); }
  
private:
  bool mVisible = false;
};

/*=============================  License Dialog Control  =============================*/
class LicenseDialogControl final : public IControl
{
public:
  LicenseDialogControl(const IRECT& bounds, int tag)
  : IControl(bounds, kNoParameter)
  {
    mEmailInput.clear();
    mSerialInput.clear();
    mMessage[0] = '\0';
    mVisible = false;
    mActivateClicked = false;
    SetIgnoreMouse(false);
  }
  
  bool IsHit(float x, float y) const override
  {
    return mVisible && mRECT.Contains(x, y);
  }

  void Draw(IGraphics& g) override
  {
    if (!mVisible)
      return;
    
    const float R = 12.f;
    const IColor bgCol(240, 20, 22, 26);
    const IColor borderCol(200, 100, 105, 110);
    
    g.FillRoundRect(bgCol, mRECT, R);
    g.PathRoundRect(mRECT, R);
    g.PathStroke(borderCol, 2.f, IStrokeOptions(), nullptr);
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    g.DrawText(IText(24, IColor(255, 245, 194, 26), "Roboto-Regular",
                     EAlign::Center, EVAlign::Top),
               "License Activation",
               IRECT(content.L, content.T, content.R, content.T + 40.f));
    
    float y = content.T + 50.f;
    
    if (mMessage[0] != '\0')
    {
      IColor msgCol = (mIsValid
                       ? IColor(255, 100, 200, 100)
                       : IColor(255, 240, 100, 100));
      g.DrawText(IText(14, msgCol, "Roboto-Regular", EAlign::Center, EVAlign::Top),
                 mMessage, IRECT(content.L, y, content.R, y + 30.f));
      y += 35.f;
    }
    
    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        double timeLeft = lm.GetDemoTimeRemaining();
        if (timeLeft > 0.0)
        {
          char demoMsg[128];
          bool isMuted = lm.IsMuted();
          if (isMuted)
            std::snprintf(demoMsg, sizeof(demoMsg),
                          "DEMO MODE - Muted for %.1f seconds", timeLeft);
          else
            std::snprintf(demoMsg, sizeof(demoMsg),
                          "DEMO MODE - %.1f seconds remaining", timeLeft);
          
          g.DrawText(IText(12, IColor(200, 240, 200, 100), "Roboto-Regular",
                           EAlign::Center, EVAlign::Top),
                     demoMsg, IRECT(content.L, y, content.R, y + 25.f));
          y += 30.f;
        }
      }
    }
    
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular",
                     EAlign::Near, EVAlign::Top),
               "Enter Account Email:",
               IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;
    
    IRECT emailRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(IColor(255, 30, 30, 30), emailRect, 8.f);
    g.PathRoundRect(emailRect, 8.f);
    g.PathStroke(IColor(255, 80, 80, 80), 1.0f, IStrokeOptions(), nullptr);
    
    std::string emailDisplay = mEmailInput.empty()
                                 ? std::string("your@email.com")
                                 : mEmailInput;
    g.DrawText(IText(14, IColor(255, 220, 220, 220), "Roboto-Regular",
                     EAlign::Near, EVAlign::Middle),
               emailDisplay.c_str(),
               emailRect.GetPadded(-8.f, -8.f, -8.f, -8.f));
    
    y += 50.f;
    
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular",
                     EAlign::Near, EVAlign::Top),
               "Enter Serial Number:",
               IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;
    
    IRECT inputRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(IColor(255, 40, 42, 46), inputRect, 6.f);
    g.PathRoundRect(inputRect, 6.f);
    g.PathStroke(IColor(180, 120, 125, 130), 1.5f, IStrokeOptions(), nullptr);
    
    std::string displayText = mSerialInput;
    if (displayText.empty())
      displayText = "FOCUS-2025-XXXX-XXXX-XXXX";
    
    IColor textCol = (displayText == "FOCUS-2025-XXXX-XXXX-XXXX"
                      ? IColor(150, 150, 150, 150)
                      : IColor(255, 255, 255, 255));
    g.DrawText(IText(13, textCol, "Roboto-Regular",
                     EAlign::Near, EVAlign::Middle),
               displayText.c_str(),
               inputRect.GetPadded(-8.f, -8.f, -8.f, -8.f));
    
    y += 50.f;
    
    const float btnH = 36.f;

    IRECT activateRect(content.L, y, content.R, y + btnH);
    DrawButton(g, activateRect, "Activate", mActivateHover);
    y += btnH + 20.f;
    
    IRECT closeRect(content.L + content.W() * 0.25f, y,
                    content.R - content.W() * 0.25f, y + 32.f);
    DrawButton(g, closeRect, "Close", mCloseHover);
  }
  
  void DrawButton(IGraphics& g, const IRECT& r, const char* label, bool hover)
  {
    const float R = 6.f;
    IColor bgCol = hover
                   ? IColor(255, 60, 64, 70)
                   : IColor(255, 50, 52, 56);
    IColor borderCol = hover
                       ? IColor(255, 150, 155, 160)
                       : IColor(200, 100, 105, 110);
    
    g.FillRoundRect(bgCol, r, R);
    g.PathRoundRect(r, R);
    g.PathStroke(borderCol, 1.5f, IStrokeOptions(), nullptr);
    
    g.DrawText(IText(14, IColor(255, 255, 255, 255), "Roboto-Regular",
                     EAlign::Center, EVAlign::Middle),
               label, r);
  }
  
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mVisible)
      return;
    
    if (!mRECT.Contains(x, y))
    {
      HideDialog();
      return;
    }
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    float yPos = content.T + 50.f;
    
    if (mMessage[0] != '\0')
      yPos += 35.f;
    
    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        if (lm.GetDemoTimeRemaining() > 0.0)
          yPos += 30.f;
      }
    }
    
    yPos += 25.f;
    IRECT emailRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;
    
    yPos += 25.f;
    IRECT inputRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;
    
    const float btnH = 36.f;

    IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 20.f;

    IRECT closeRect(content.L + content.W() * 0.25f, yPos,
                    content.R - content.W() * 0.25f, yPos + 32.f);
    
    if (activateRect.Contains(x, y))
    {
      mActivateClicked = true;
      
      auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
      if (plug)
      {
        std::string email = mEmailInput;
        std::string serial = mSerialInput;

        auto trim = [](std::string& s)
        {
          while (!s.empty() && std::isspace((unsigned char) s.front()))
            s.erase(s.begin());
          while (!s.empty() && std::isspace((unsigned char) s.back()))
            s.pop_back();
        };
        trim(email);

        if (email.empty())
        {
          SetMessage("Enter your Future One account email", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        if (serial.empty())
        {
          SetMessage("Enter serial first", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        std::string cleaned;
        for (char c : serial)
        {
          unsigned char uc = (unsigned char) c;
          if ((uc >= 'A' && uc <= 'Z') ||
              (uc >= 'a' && uc <= 'z') ||
              (uc >= '0' && uc <= '9') ||
              c == '-')
          {
            cleaned.push_back(c);
          }
        }
        serial = cleaned;
        std::transform(serial.begin(), serial.end(), serial.begin(),
                       [](unsigned char c) { return (char) std::toupper(c); });

        if (serial.empty())
        {
          SetMessage("Invalid serial format", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        plug->OnLicenseEntered(email, serial);
      }
      
      SetDirty(true);
      mActivateClicked = false;
      return;
    }

    if (closeRect.Contains(x, y))
    {
      HideDialog();
      return;
    }

    if (emailRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, IText(13), emailRect,
                                 mEmailInput.c_str(), 0);
      SetDirty(true);
      return;
    }
    
    if (inputRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, IText(13), inputRect,
                                 mSerialInput.c_str(), 1);
      SetDirty(true);
      return;
    }
  }
  
  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    mActivateClicked = false;
    IControl::OnMouseUp(x, y, mod);
  }
  
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    if (!mVisible)
      return;
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    float yPos = content.T + 50.f;
    
    if (mMessage[0] != '\0')
      yPos += 35.f;
    
    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        if (lm.GetDemoTimeRemaining() > 0.0)
          yPos += 30.f;
      }
    }
    
    yPos += 25.f;
    yPos += 50.f;
    yPos += 25.f;
    yPos += 50.f;
    
    const float btnH = 36.f;
    IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 20.f;
    IRECT closeRect(content.L + content.W() * 0.25f, yPos,
                    content.R - content.W() * 0.25f, yPos + 32.f);
    
    bool newActivateHover = activateRect.Contains(x, y);
    bool newCloseHover    = closeRect.Contains(x, y);
    
    if (newActivateHover != mActivateHover ||
        newCloseHover    != mCloseHover)
    {
      mActivateHover = newActivateHover;
      mCloseHover    = newCloseHover;
      SetDirty(true);
    }
  }

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    if (mActivateClicked)
      return;
    
    if (!str)
      return;
    
    std::string input = str;
    input.erase(std::remove_if(input.begin(), input.end(),
                               [](unsigned char c) {
                                 return c < 32 && c != '\t';
                               }),
                input.end());
    
    if (valIdx == 0)
    {
      auto trim = [](std::string& s)
      {
        while (!s.empty() && std::isspace((unsigned char) s.front()))
          s.erase(s.begin());
        while (!s.empty() && std::isspace((unsigned char) s.back()))
          s.pop_back();
      };
      trim(input);
      mEmailInput = input;
    }
    else
    {
      input.erase(std::remove_if(input.begin(), input.end(),
                                 [](unsigned char c) {
                                   return std::isspace((unsigned char)c);
                                 }),
                  input.end());
      std::string cleaned;
      cleaned.reserve(input.size());
      for (char c : input)
      {
        unsigned char uc = (unsigned char) c;
        if ((uc >= 'A' && uc <= 'Z') ||
            (uc >= 'a' && uc <= 'z') ||
            (uc >= '0' && uc <= '9') ||
            c == '-')
        {
          cleaned.push_back(c);
        }
      }
      mSerialInput = cleaned;
    }
    
    ClearMessage();
    SetDirty(true);
  }
  
  void SetMessage(const char* msg, bool isValid)
  {
    if (msg)
    {
      std::strncpy(mMessage, msg, sizeof(mMessage) - 1);
      mMessage[sizeof(mMessage) - 1] = '\0';
    }
    else
    {
      mMessage[0] = '\0';
    }
    mIsValid = isValid;
    SetDirty(true);
  }
  
  void ClearMessage()
  {
    mMessage[0] = '\0';
    SetDirty(false);
  }
  
  void Show()
  {
    mVisible = true;
    SetDirty(true);
    
    if (GetUI())
    {
      if (auto* overlay = GetUI()->GetControlWithTag(kTagLicenseDialog + 1))
      {
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(true);
      }
      GetUI()->SetAllControlsDirty();
    }
  }
  
  void HideDialog()
  {
    mVisible = false;
    SetDirty(true);
    
    if (GetUI())
    {
      if (auto* overlay = GetUI()->GetControlWithTag(kTagLicenseDialog + 1))
      {
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(false);
      }
      
      if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
      {
        auto& lm = plug->GetLicenseManager();
        if (lm.GetStatus() != LicenseManager::LicenseStatus::Licensed)
        {
          mEmailInput.clear();
          mSerialInput.clear();
        }
      }
      
      GetUI()->SetAllControlsDirty();
    }
  }

private:
  std::string mEmailInput;
  std::string mSerialInput;
  char mMessage[256]{};
  bool mIsValid = false;
  bool mActivateHover = false;
  bool mCloseHover = false;
  bool mVisible = false;
  bool mActivateClicked = false;
};

/*=============================  Plugin  =============================*/
IPlugEffect::IPlugEffect(const iplug::InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  GetParam((int)kParamMix)->InitDouble("Mix",   100.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamFocus)->InitDouble("Focus", 0.0, -24.0, 24.0, 0.1, "dB");
  GetParam((int)kParamBypass)->InitBool("Bypass", false);
  GetParam((int)kParamProfile)->InitEnum("Profile", 1, 4, "", IParam::kFlagsNone, "",
                                         "VOCAL","DRUM","INSTRUMENT","BASS");

  mLicenseManager.LoadLicense();

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    const float scale = 1.0f;
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, scale);
  };

  mLayoutFunc = [&](IGraphics* g)
  {
    g->AttachPanelBackground(IColor(255, 13,15,18));
    g->AttachCornerResizer(EUIResizerMode::Size, false);
    g->EnableMouseOver(true);
    g->EnableTooltips(true);
   #ifndef OS_IOS
    g->AttachPopupMenuControl(DEFAULT_LABEL_TEXT);
   #endif
    g->AttachTextEntryControl();

   #ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
   #else
    g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
   #endif

    const IRECT c  = g->GetBounds();
    const IRECT bg = c;
    g->AttachControl(new PanelMetalLayerControl(bg));

    const float headerTop = bg.T + 10.f;
    const float headerH   = 56.f;
    g->AttachControl(new ITextControl(
      IRECT(bg.L+20.f, headerTop, bg.L+20.f+420.f, headerTop+headerH),
      "FUTURE ONE PLUGINS",
      IText(30, CLR_TEXT, "Roboto-Regular", EAlign::Near, EVAlign::Top)
    ));
    g->AttachControl(new ITextControl(
      IRECT(bg.R-20.f-360.f, headerTop, bg.R-20.f, headerTop+headerH),
      "FOCUS",
      IText(35, CLR_TEXT, "Roboto-Regular", EAlign::Far, EVAlign::Top)
    ));

    const float kSpecTop = bg.T + 90.f;
    const IRECT rSpec(bg.L + 24.f, kSpecTop, bg.R - 24.f, kSpecTop + 222.f);
    g->AttachControl(new F6SpectrumControl(rSpec), kTagPlot);

    g->AttachControl(new ITextControl(
      IRECT(rSpec.L, rSpec.B+6.f, rSpec.R, rSpec.B+26.f),
      "FOCUS SHAPER",
      IText(12, IColor(255,160,160,160), "Roboto-Regular", EAlign::Near, EVAlign::Middle)
    ));

    const float tabsH = 38.f;
    const float bottom=24.f, gapAboveTabs=20.f;
    const float bigW=201.6f*0.80f, bigH=194.0f*0.80f;
    const float bigTop = bg.B - bottom - tabsH - gapAboveTabs - bigH;
    const IRECT rFocus = CenterTop(c, bigW, bigH, bigTop);

    FlatKnobStyle ks;

    const IRECT rFocusUp = rFocus.GetTranslated(0.f, -15.f);
    auto* pFocus = new FlatPointerKnob(rFocusUp, (int)kParamFocus, -225.f, 45.f, ks);
    g->AttachControl(pFocus, 101);

    g->AttachControl(new ITextControl(IRECT(rFocusUp.L, rFocusUp.T-27.f, rFocusUp.R, rFocusUp.T-9.f),
                                      "FOCUS", IText(26, CLR_TEXT, "Roboto-Regular", EAlign::Center)));

    g->AttachControl(new ICaptionControl(
      IRECT(rFocus.L, rFocus.B+6.f, rFocus.R, rFocus.B+26.f),
      (int) kParamFocus,
      IText(12, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle),
      IColor(0,0,0,0),
      true
    ));
    pFocus->SetTooltip("Focus macro: darker ↔ brighter");

    const float mixW=109.8f, mixH=104.4f;
    const float mixY=rFocus.MH()-mixH*0.5f;
    const IRECT rMix = {bg.L+58.f, mixY, bg.L+58.f+mixW, mixY+mixH};
    auto* pMix = new FlatPointerKnob(rMix, (int)kParamMix, -240.f, 30.f, ks);
    g->AttachControl(pMix, 100);
    g->AttachControl(new ITextControl(IRECT(rMix.L, rMix.T-22.f, rMix.R, rMix.T-4.f),
                                      "MIX", IText(16, CLR_TEXT, "Roboto-Regular", EAlign::Center)));
    g->AttachControl(new ICaptionControl(
      IRECT(rMix.L, rMix.B+4.f, rMix.R, rMix.B+22.f),
      (int) kParamMix,
      IText(12, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle),
      IColor(0,0,0,0),
      true
    ));
    pMix->SetTooltip("Processed signal amount (0–100%)");

    const float pillW=120.f, pillH=38.f;
    const float centerY = rFocus.MH();
    float pillLeft = std::min(rFocus.R + 34.f, bg.R - 24.f - pillW);
    float pillTop  = centerY - pillH*0.5f;
    g->AttachControl(new PillToggleControl(IRECT(pillLeft, pillTop, pillLeft+pillW, pillTop+pillH),
                                           (int)kParamBypass, "BYPASS"));

    const float tabsOffsetY = 10.f;
    const IRECT tabsRect(bg.L+24.f,
                         bg.B - 24.f - pillH + tabsOffsetY,
                         bg.R-24.f,
                         bg.B - 24.f + tabsOffsetY);
    g->AttachControl(new ModeTabsControl(tabsRect, (int)kParamProfile));
    
    const float licenseBtnW = 110.f;
    const float licenseBtnH = 28.f;
    const float licenseBtnTop = headerTop + headerH + 4.f - 15.f;
    IRECT licenseBtnRect(bg.R - 20.f - licenseBtnW,
                         licenseBtnTop,
                         bg.R - 20.f,
                         licenseBtnTop + licenseBtnH);
    class LicenseButtonControl final : public IControl
    {
    public:
      LicenseButtonControl(const IRECT& r) : IControl(r) 
      {
        SetIgnoreMouse(false);
      }
      void Draw(IGraphics& g) override
      {
        const float R = 6.f;
        IColor bgCol = mHover ? IColor(255, 60, 64, 70) : IColor(200, 50, 52, 56);
        IColor borderCol = IColor(200, 245, 194, 26);
        
        g.FillRoundRect(bgCol, mRECT, R);
        g.PathRoundRect(mRECT, R);
        g.PathStroke(borderCol, 1.5f, IStrokeOptions(), nullptr);
        
        auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
        const char* label = "License";
        if (plug)
        {
          LicenseManager& lm = plug->GetLicenseManager();
          if (lm.GetStatus() == LicenseManager::LicenseStatus::Licensed)
            label = "Licensed";
          else if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
            label = "Demo";
          else
            label = "Invalid";
        }
        
        g.DrawText(IText(12, IColor(255, 245, 194, 26), "Roboto-Regular", 
                          EAlign::Center, EVAlign::Middle), label, mRECT);
      }
      void OnMouseDown(float x, float y, const IMouseMod& mod) override
      {
        if (mRECT.Contains(x, y))
        {
          auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
          if (plug)
          {
            plug->ShowLicenseDialog();
            if (GetUI())
            {
              GetUI()->SetAllControlsDirty();
            }
          }
          SetDirty(true);
        }
      }
      void OnMouseOver(float, float, const IMouseMod&) override
      {
        mHover = true;
        SetDirty(false);
      }
      void OnMouseOut() override
      {
        mHover = false;
        SetDirty(false);
      }
    private:
      bool mHover = false;
    };
    g->AttachControl(new LicenseButtonControl(licenseBtnRect));
    
    auto* overlay = new LicenseDialogOverlay(bg);
    overlay->SetVisible(false);
    overlay->SetIgnoreMouse(true);
    g->AttachControl(overlay, kTagLicenseDialog + 1);
    
    const float dialogW = 480.f;
    const float dialogH = 350.f;
    IRECT dialogRect(bg.MW() - dialogW * 0.5f, bg.MH() - dialogH * 0.5f,
                     bg.MW() + dialogW * 0.5f, bg.MH() + dialogH * 0.5f);
    auto* licenseDialog = new LicenseDialogControl(dialogRect, kTagLicenseDialog);
    licenseDialog->SetIgnoreMouse(false);
    g->AttachControl(licenseDialog, kTagLicenseDialog);
  };
#endif
}

/*=============================  OnIdle =============================*/
void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  if (GetUI())
  {
    if (auto* c = GetUI()->GetControlWithTag(kTagPlot))
      c->SetDirty(false);
  }
#endif
}

#if IPLUG_EDITOR
void IPlugEffect::OnUIOpen()
{
  Plugin::OnUIOpen();
}

#if IPLUG_EDITOR
void IPlugEffect::DoActivateLicense(const std::string& email, const std::string& serial, bool notifyUI)
{
  FocusLicenseResponse response = FOCUS_CheckLicense(serial, email);

  const bool serverNotConfigured = (response.error == "Server not configured");
  bool activatedOffline = false;

  if (serverNotConfigured)
  {
    LicenseManager& lm = GetLicenseManager();
    if (lm.ValidateSerial(serial, email))
    {
      response.ok = true;
      response.status = "licensed";
      response.error.clear();
      activatedOffline = true;
      FO_DebugLog("DoActivateLicense: offline activation (server not configured)");
    }
  }

  FO_WriteActivationLog(response, activatedOffline);

  mLicenseEmail  = response.email.empty()  ? email  : response.email;
  mLicenseSerial = response.serial.empty() ? serial : response.serial;
  mLicenseStatus = response.status.empty() ? std::string() : response.status;
  mLicenseOK     = response.ok;

  bool openedBrowser = false;

#ifdef OS_WIN
  if (!response.loginUrl.empty() && (response.loginRequired || !response.ok))
  {
    FO_DebugLog("Opening browser for login/activation...");
    FO_OpenUrlInBrowser(response.loginUrl);
    openedBrowser = true;
  }
#endif

  std::ostringstream logMsg;
  logMsg << "DoActivateLicense ok=" << (response.ok ? "true" : "false")
         << " status=" << (mLicenseStatus.empty() ? "n/a" : mLicenseStatus)
         << " http=" << response.httpStatus;
  if (!response.rawResponse.empty())
    logMsg << " raw=" << response.rawResponse;
  if (!response.error.empty())
    logMsg << " error=" << response.error;
  if (response.loginRequired)
    logMsg << " loginRequired=true";
  if (openedBrowser)
    logMsg << " openedBrowser=true";
  FO_DebugLog(logMsg.str());

  if (notifyUI && GetUI())
  {
    if (auto* dlg = dynamic_cast<LicenseDialogControl*>(GetUI()->GetControlWithTag(kTagLicenseDialog)))
    {
      if (response.ok)
      {
        dlg->SetMessage("License activated successfully!", true);
      }
      else if (response.loginRequired || openedBrowser)
      {
        dlg->SetMessage("Please log in on the website that just opened,\nthen click ACTIVATE again.", false);
      }
      else
      {
        const std::string msg = response.error.empty()
                                  ? "License server rejected the request"
                                  : response.error;
        dlg->SetMessage(msg.c_str(), false);
      }

      dlg->SetDirty(true);
      GetUI()->SetAllControlsDirty();
    }
  }
}

void IPlugEffect::OnLicenseEntered(const std::string& emailIn,
                                   const std::string& serialIn)
{
  std::string email = emailIn;
  while (!email.empty() && std::isspace((unsigned char) email.front()))
    email.erase(email.begin());
  while (!email.empty() && std::isspace((unsigned char) email.back()))
    email.pop_back();

  std::string serial = serialIn;
  serial.erase(std::remove_if(serial.begin(), serial.end(),
                              [](unsigned char c)
                              {
                                return std::isspace((unsigned char) c);
                              }),
               serial.end());
  std::transform(serial.begin(), serial.end(), serial.begin(),
                 [](unsigned char c) { return (char) std::toupper(c); });

  if (!mLicenseManager.ValidateSerialFormat(serial))
  {
    mLicenseManager.SetInvalid();
    if (GetUI())
    {
      if (auto* dlg = dynamic_cast<LicenseDialogControl*>(GetUI()->GetControlWithTag(kTagLicenseDialog)))
      {
        dlg->SetMessage("Invalid serial format", false);
        dlg->SetDirty(true);
        GetUI()->SetAllControlsDirty();
      }
    }
    return;
  }

  DoActivateLicense(email, serial, true);

  if (mLicenseOK)
  {
    const std::string storedEmail  = mLicenseEmail.empty()  ? email  : mLicenseEmail;
    const std::string storedSerial = mLicenseSerial.empty() ? serial : mLicenseSerial;
    mLicenseManager.MarkLicensed(storedEmail, storedSerial);

    if (GetUI())
    {
      if (auto* dlgBase = GetUI()->GetControlWithTag(kTagLicenseDialog))
      {
        if (auto* dlg = dynamic_cast<LicenseDialogControl*>(dlgBase))
          dlg->HideDialog();
      }
      GetUI()->SetAllControlsDirty();
    }
  }
  else
  {
    mLicenseManager.SetDemo();
  }
}
#endif

void IPlugEffect::ShowLicenseDialog()
{
#if IPLUG_EDITOR
  if (!GetUI())
    return;
    
  IControl* dlg = GetUI()->GetControlWithTag(kTagLicenseDialog);
  if (!dlg)
    return;
  
  LicenseDialogControl* licenseDlg = dynamic_cast<LicenseDialogControl*>(dlg);
  if (licenseDlg)
  {
    licenseDlg->ClearMessage();
    licenseDlg->Show();
  }
  else
  {
    dlg->Hide(false);
    dlg->SetDirty(true);
    GetUI()->SetAllControlsDirty();
  }
#endif
}
#endif

/*=============================  DSP SENCILLO  =============================*/
#if IPLUG_DSP
void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  const float fs = (float) GetSampleRate();
  gSR.store(fs, std::memory_order_relaxed);

  const double blockSeconds = (fs > 0.f ? (double) nFrames / (double) fs : 0.0);
  mLicenseManager.UpdateDemoTimer(blockSeconds);
  
  const bool isMuted = mLicenseManager.IsMuted();

  const double mix01   = GetParam((int)kParamMix)->Value() / 100.0;
  const double focusDB = GetParam((int)kParamFocus)->Value();
  const double focusG  = DBToAmp(focusDB);
  const bool   bypass  = GetParam((int)kParamBypass)->Bool();

  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();

  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn>0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn>1 ? (float)inputs[1][s] : inL);

    const float monoIn = (nIn>1 ? 0.5f*(inL+inR) : inL);
    RBPushPre(monoIn);

    float wetL = inL;
    float wetR = inR;

    // Demo/invalid mute applied here.
    if (isMuted)
    {
      wetL = 0.f;
      wetR = 0.f;
    }
    else if (bypass)
    {
      wetL = inL;
      wetR = inR;
    }
    else
    {
      const float procL = (float)(inL * focusG);
      const float procR = (float)(inR * focusG);
      wetL = (float)(mix01 * procL + (1.0 - mix01) * inL);
      wetR = (float)(mix01 * procR + (1.0 - mix01) * inR);
    }

    RBPushPostStereo(wetL, wetR);

    if (nOut>0) outputs[0][s] = wetL;
    if (nOut>1) outputs[1][s] = wetR;
  }
}
#endif
