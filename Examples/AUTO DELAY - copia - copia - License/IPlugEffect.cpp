// ===================== IPlugEffect.cpp (AUTO DELAY + Spectrum fino –60 dB)
// Cambios claves:
// - SpectrumControl con líneas finas y halo, franja de etiquetas X.
// - Normalización Goertzel a –60 dB (igual que el medidor).
// - Colocación: la clase SpectrumControl va DESPUÉS de los includes.
// - UI pack (píldoras ámbar, knob vectorial, medidor) como en iteraciones previas.

#include "IPlugEffect.h"
#include "config.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include <cmath>
#include <algorithm>
#include <string>
#include <vector>
#include <initializer_list>
#include <array>
#include <cstring>
#include <cstdio>
#include <atomic>
#include <sstream>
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

static inline float DegToRad(float d){ return d * 3.14159265358979f / 180.f; }
static inline float Clip01(float x){ return std::max(0.f, std::min(1.f, x)); }
static inline float DenormKill(float x){ return (std::fabs(x) < 1e-18f) ? 0.f : x; }

// ======================== Subdivisiones =========================
struct QDiv { const char* name; float mult; };
static constexpr QDiv kQDIVS[] = {
  {"1/32T", 1.f/6.f}, {"1/32", 1.f/8.f}, {"1/16T", 1.f/3.f}, {"1/16", 1.f/4.f},
  {"1/8T",  2.f/3.f}, {"1/8",  1.f/2.f}, {"1/8.",  3.f/4.f}, {"1/4",   1.0f},
  {"1/4.",  1.5f},    {"1/2T", 4.f/3.f}, {"1/2",   2.0f},    {"1/1",   4.0f}
};
static inline int QDivIndexFromNorm(double norm)
{
  const int N = (int)(sizeof(kQDIVS)/sizeof(kQDIVS[0]));
  int idx = (int) std::round(norm * (N-1));
  return std::max(0, std::min(N-1, idx));
}

// ====================== UI pack (Future One) ====================
namespace UIW {
  // Tokens
  static const IColor AmberL (255, 0xFF,0xC5,0x3D);
  static const IColor AmberD (255, 0xE6,0xA8,0x00);
  static const IColor Graphite   (255, 0x2B,0x2F,0x36);
  static const IColor VisorBG    (255, 0x1F,0x23,0x2A);
  static const IColor GridDark   (255, 0x2E,0x34,0x40);
  static const IColor GridDarker (255, 0x2A,0x2F,0x3A);
  static const IColor GreyLight  (255, 0xEB,0xEE,0xF3);
  static const IColor TextBlack  (255, 0x11,0x11,0x11);
  static const IColor TextDark   (255, 0x22,0x22,0x22);
  static const IColor TextLight  (255, 0xE6,0xE6,0xE6);
  static const IColor HaloWhite12( 30, 255,255,255);

  static constexpr float R_PANEL = 18.f;
  static constexpr float R_PILL  = 16.f;
  static constexpr float R_METER = 12.f;
  static constexpr float R_BAR   = 6.f;

  inline void EnsureRoboto(IGraphics* g){
  #ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
  #else
    g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
  #endif
  }

  // Knob vectorial con aguja
  struct FlatKnobStyle {
    IColor rim=IColor(255,10,12,14),
           faceTop=IColor(255,64,68,72),
           faceBot=IColor(255,32,34,38),
           mark=AmberL;
    float faceFrac=0.94f, markThk=4.0f, innerFrac=0.24f, outerFrac=0.965f;
  };

  class FlatPointerKnob final : public IKnobControlBase {
  public:
    FlatPointerKnob(const IRECT& b, int paramIdx, float startDeg=-225.f, float endDeg=45.f, const FlatKnobStyle& st={})
    : IKnobControlBase(b, paramIdx), mStart(startDeg), mEnd(endDeg), mSt(st) { SetGearing(4.0); mDisablePrompt=true; }

    void Draw(IGraphics& g) override
    {
      const float r=std::min(mRECT.W(),mRECT.H())*0.5f, cx=mRECT.MW(), cy=mRECT.MH();
      g.FillCircle(mSt.rim,cx,cy,r);

      IPattern face=IPattern::CreateLinearGradient(cx,cy-r*mSt.faceFrac,cx,cy+r*mSt.faceFrac);
      face.AddStop(mSt.faceTop,0.0f); face.AddStop(mSt.faceBot,1.0f);
      g.PathClear(); g.PathCircle(cx,cy,r*mSt.faceFrac); g.PathFill(face);

      const float ang = (mStart * 3.14159265f/180.f) + (float)GetValue()*((mEnd-mStart) * 3.14159265f/180.f);
      const float r1=r*mSt.innerFrac, r2=r*mSt.outerFrac;

      IStrokeOptions so; so.mCapOption=ELineCap::Round;
      // halo + aguja
      g.PathClear(); g.PathMoveTo(cx+r1*std::cos(ang), cy+r1*std::sin(ang));
      g.PathLineTo(cx+r2*std::cos(ang), cy+r2*std::sin(ang));
      g.PathStroke(HaloWhite12, mSt.markThk+1.0f, so, nullptr);
      g.PathClear(); g.PathMoveTo(cx+r1*std::cos(ang), cy+r1*std::sin(ang));
      g.PathLineTo(cx+r2*std::cos(ang), cy+r2*std::sin(ang));
      g.PathStroke(mSt.mark, mSt.markThk, so, nullptr);
      g.FillCircle(IColor(255,255,255,255), cx + r2*std::cos(ang), cy + r2*std::sin(ang), 2.0f);

      g.PathClear(); g.PathCircle(cx,cy,r*mSt.faceFrac);
      g.PathStroke(IColor(50,0,0,0), r*0.02f);
    }
  private:
    float mStart, mEnd; FlatKnobStyle mSt;
  };

  // Toggle (ON ámbar, texto negro)
  class PillToggleParam final : public IControl {
  public:
    PillToggleParam(const IRECT& r, int paramIdx, const char* label, float fontPx=18.f, bool offDark=false)
    : IControl(r, paramIdx), mLabel(label), mFont(fontPx), mOffDark(offDark) {}

    void Draw(IGraphics& g) override
    {
      const bool on = GetDelegate()->GetParam(GetParamIdx())->Bool();
      const IColor bg = on ? AmberL : (mOffDark ? Graphite : GreyLight);
      const IColor tx = on ? TextBlack : (mOffDark ? TextLight : TextDark);

      g.FillRoundRect(bg, mRECT, R_PILL);
      if(!on && !mOffDark){ g.PathClear(); g.PathRoundRect(mRECT, R_PILL); g.PathStroke(AmberL, 2.0f); }
      else                { g.PathClear(); g.PathRoundRect(mRECT, R_PILL); g.PathStroke(IColor(80,0,0,0), 1.0f); }

      g.DrawText(IText((int)mFont, tx, nullptr, EAlign::Center, EVAlign::Middle), mLabel.c_str(), mRECT);
    }

    void OnMouseDown(float, float, const IMouseMod&) override
    {
      if (auto* p = GetDelegate()->GetParam(GetParamIdx())){
        const bool cur = p->Bool();
        GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized(cur ? 0.0 : 1.0));
        SetDirty(false);
      }
    }
  private:
    std::string mLabel; float mFont=18.f; bool mOffDark=false;
  };

  // Enum pills (seleccionado ámbar)
  class PillEnumParam final : public IControl {
  public:
    PillEnumParam(const IRECT& r, int paramIdx, std::initializer_list<const char*> labels, float fontPx=16.f, float gap=16.f)
    : IControl(r,paramIdx), mLabels(labels), mFont(fontPx), mGap(gap) {}

    void Draw(IGraphics& g) override
    {
      const int n = (int)mLabels.size();
      const int sel = GetDelegate()->GetParam(GetParamIdx())->Int();
      const float w = (mRECT.W() - mGap*(n-1)) / (float)n;
      float x = mRECT.L;
      for(int i=0;i<n;i++){
        IRECT b(x, mRECT.T, x+w, mRECT.B);
        if(i==sel){
          IPattern base = IPattern::CreateLinearGradient(b.MW(), b.T, b.MW(), b.B);
          base.AddStop(AmberL, 0.0f); base.AddStop(AmberD, 1.0f);
          g.PathClear(); g.PathRoundRect(b, R_PILL); g.PathFill(base);
          g.PathClear(); g.PathRoundRect(b, R_PILL); g.PathStroke(IColor(80,0,0,0), 1.0f);
          g.DrawText(IText((int)mFont, TextBlack, nullptr, EAlign::Center, EVAlign::Middle), mLabels.begin()[i], b);
        }else{
          g.FillRoundRect(Graphite, b, R_PILL);
          g.PathClear(); g.PathRoundRect(b, R_PILL); g.PathStroke(IColor(70,255,255,255), 1.0f);
          g.DrawText(IText((int)mFont, TextLight, nullptr, EAlign::Center, EVAlign::Middle), mLabels.begin()[i], b);
        }
        x += w + mGap;
      }
    }

    void OnMouseDown(float x, float y, const IMouseMod&) override { Hit(x,y); }
    void OnMouseDrag (float x, float y, float, float, const IMouseMod&) override { Hit(x,y); }
  private:
    void Hit(float x, float y)
    {
      const int n = (int)mLabels.size();
      const float w = (mRECT.W() - mGap*(n-1)) / (float)n;
      float xx = mRECT.L;
      for(int i=0;i<n;i++){
        IRECT b(xx, mRECT.T, xx+w, mRECT.B);
        if(b.Contains(x,y)){
          if (auto* p = GetDelegate()->GetParam(GetParamIdx()))
            GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized((double)i));
          SetDirty(false); return;
        }
        xx += w + mGap;
      }
    }

    std::vector<const char*> mLabels; float mFont=16.f; float mGap=16.f;
  };

  // Medidor 0…−60 dB
  class PostMeterControl final: public IControl {
  public:
    struct Style {
      float dBMin=-60.f, dBMax=0.f;
      IColor body=IColor(255,31,35,42), scale=IColor(160,200,200,200);
      IColor barFill=AmberL, rmsLine=IColor(190,220,220,230);
      IColor badgeBG=IColor(220,30,30,30), badgeOK=AmberL, badgeOV=IColor(255,230,64,64);
    } st;

    PostMeterControl(const IRECT& r, float scaleGutter=34.f) : IControl(r), mGutter(scaleGutter){ Layout(); SetDirty(false); }
    void SetPeakRMS(float pkDB, float rmsDB, bool clip=false){ mDispPeak = clampDB(pkDB); mDispRMS = clampDB(rmsDB); if(clip) mClipTimer=1.f; SetDirty(false); }
    void DecayClip(float dt){ mClipTimer = std::max(0.f, mClipTimer-dt); }

    void Draw(IGraphics& g) override
    {
      g.FillRoundRect(IColor(255,23,25,28), mRECT, R_METER);
      g.PathRoundRect(mRECT, R_METER); g.PathStroke(IColor(160,0,0,0), 1.2f);
      g.FillRoundRect(st.body, mBody, R_METER-2.f);

      for(float dB : mTicks){
        const float y=DBToY(dB);
        const bool heavy = (std::fmod(std::fabs(dB), 24.f) < 1e-3f);
        g.DrawLine(IColor(heavy?160:110,210,210,210), mScale.L+6.f, y, mScale.R-6.f, y, nullptr, heavy?1.2f:0.9f);
        char buf[8]; std::snprintf(buf,sizeof(buf),  "%.0f", (double)dB);
        g.DrawText(IText(9, IColor(200,205,205,205), "Roboto-Regular", EAlign::Far, EVAlign::Middle),
                   buf, IRECT(mScale.R-26.f, y-6.f, mScale.R-4.f, y+6.f));
      }

      g.DrawText(IText(9, IColor(220,220,220,220), "Roboto-Regular", EAlign::Near, EVAlign::Top),
                 "PK", IRECT(mBody.L+4.f, mBody.T-1.f, mBody.L+24.f, mBody.T+13.f));

      const float yPk = DBToY(mDispPeak);
      g.FillRoundRect(IColor(40, st.barFill.R, st.barFill.G, st.barFill.B), mBar, R_BAR);
      g.FillRoundRect(st.barFill, IRECT(mBar.L, yPk, mBar.R, mBar.B), R_BAR);
      g.PathRoundRect(mBar.GetPadded(-0.8f), R_BAR-1.f);
      g.PathStroke(IColor(110, 90, 95, 105), 0.9f);

      const float yRMS=DBToY(mDispRMS);
      g.DrawLine(st.rmsLine, mBar.L+2.f, yRMS, mBar.R-2.f, yRMS, nullptr, 1.0f);

      // Burbuja con texto eliminada

      if(mClipTimer>0.f) g.FillCircle(IColor(230,255,90,90), mBody.MW(), mBody.T-18.f, 4.0f);
    }

    void OnResize() override  { Layout(); }
    void OnRescale() override { Layout(); }

  private:
    float mGutter=34.f;
    IRECT mBody, mScale, mBar;
    std::array<float,6> mTicks{ {0,-12,-24,-36,-48,-60} };
    float mDispPeak=-60.f, mDispRMS=-60.f, mClipTimer=0.f;

    inline float clampDB(float dB) const { return std::max(st.dBMin, std::min(st.dBMax, dB)); }
    inline float DBToY(float dB) const {
      dB = clampDB(dB);
      const float t=(dB - st.dBMin)/(st.dBMax - st.dBMin);
      return mBody.B - (mBody.B - mBody.T)*t;
    }
    void Layout(){
      mBody = mRECT.GetPadded(-8.f);
      mScale = IRECT(std::min(mBody.R + mGutter, mRECT.R - 6.f), mBody.T, mRECT.R-6.f, mBody.B);
      const float barW = 20.f;
      mBar = IRECT(mBody.L + 10.f, mBody.T + 8.f, mBody.L + 10.f + barW, mBody.B - 8.f);
    }
  };

  // Readout bajo knob
  class ValueReadoutControl final : public IControl {
  public:
    ValueReadoutControl(const IRECT& r, int paramIdx): IControl(r, paramIdx) { mIgnoreMouse = true; }
    void Draw(IGraphics& g) override
    {
      const bool autoOn = GetDelegate()->GetParam((int)kParamAuto)->Bool();
      const IColor vcol = TextBlack;

      char buf[48]{};
      const int p = GetParamIdx();
      if(p == (int)kParamFocus && autoOn){
        const double norm = GetDelegate()->GetParam((int)kParamFocus)->GetNormalized();
        const int idx = QDivIndexFromNorm(norm);
        std::snprintf(buf, sizeof(buf), "%s  SYNC", kQDIVS[idx].name);
      }else{
        const double v = GetDelegate()->GetParam(p)->Value();
        if(p == (int)kParamMix) std::snprintf(buf, sizeof(buf), "%.1f %%", v);
        else                    std::snprintf(buf, sizeof(buf), "%.1f ms", v);
      }
      g.DrawText(IText(13, vcol, nullptr, EAlign::Center), buf, mRECT);
    }
  };
} // namespace UIW

/*=============================  Open URL helper  =============================*/
namespace
{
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
#else
static void FO_OpenUrlInBrowser(const std::string& url)
{
  if (url.empty())
    return;
  std::string cmd = "open \"";
  cmd += url;
  cmd += "\"";
  std::system(cmd.c_str());
}
#endif
} // namespace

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

  WinHttpScopedHandle session(WinHttpOpen(L"FutureOne AutoDelay/1.0",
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

struct AutoDelayLicenseResponse
{
  bool requestSucceeded = false;
  bool ok = false;
  bool activated = false;
  std::string status;
  std::string serial;
  std::string email;
  std::string product = "AUTODLY";
  DWORD httpStatus = 0;
  std::string rawResponse;
  std::string error;

  bool loginRequired = false;
  std::string loginUrl;
};

static void FO_DebugLog(const std::string& text);

static AutoDelayLicenseResponse AUTO_DELAY_CheckLicense(const std::string& serial, const std::string& email)
{
  AutoDelayLicenseResponse result;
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

  std::string parsedSerial;
  if (FO_ParseJsonString(response, "serial", parsedSerial) && !parsedSerial.empty())
    result.serial = parsedSerial;

  std::string parsedEmail;
  if (FO_ParseJsonString(response, "email", parsedEmail) && !parsedEmail.empty())
    result.email = parsedEmail;

  std::string err;
  if (FO_ParseJsonString(response, "error", err) && !err.empty())
    result.error = err;

  bool lr = false;
  if (FO_ParseJsonBool(response, "loginRequired", lr) ||
      FO_ParseJsonBool(response, "login_required", lr))
    result.loginRequired = lr;

  std::string loginUrl;
  if (FO_ParseJsonString(response, "loginUrl", loginUrl) ||
      FO_ParseJsonString(response, "login_url", loginUrl))
    result.loginUrl = loginUrl;

  if (result.ok && (result.activated || result.status == "licensed" || result.status == "demo_accept"))
    FO_DebugLog("License: valid (online activation), status=" + result.status);
  else if (!result.ok && result.error.empty())
  {
    result.error = "License server rejected the request";
    if (result.httpStatus != 0)
      result.error += " (HTTP " + std::to_string(result.httpStatus) + ")";
  }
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
  std::string line = "[AUTO_DELAY] " + text + "\n";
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
    std::string dir = std::string(appDataPath) + "\\FutureOne\\AutoDelay";
    CreateDirectoryA((std::string(appDataPath) + "\\FutureOne").c_str(), nullptr);
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir + "\\activation_log.txt";
  }
  return "activation_log.txt";
#else
  const char* home = getenv("HOME");
  if (home)
    return std::string(home) + "/.config/FutureOne/AutoDelay/activation_log.txt";
  return "activation_log.txt";
#endif
}

static void FO_WriteActivationLog(const AutoDelayLicenseResponse& response, bool offline)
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

/*=============================  License Dialog Overlay (non-interactive)  =============================*/
class LicenseDialogOverlay final : public IControl
{
public:
  LicenseDialogOverlay(const IRECT& bounds) : IControl(bounds)
  {
    SetIgnoreMouse(true);  // Overlay doesn't capture mouse events
  }
  
  bool IsHit(float, float) const override { return false; }  // Never hit
  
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
  LicenseDialogControl(const IRECT& bounds, int tag) : IControl(bounds, kNoParameter)
  {
    // Permitir hasta 64 caracteres en la caja de texto del serial (por defecto iPlug2 limita a 7)
    SetTextEntryLength(64);
    
    mEmailInput.clear();
    mSerialInput.clear();  // Start with empty string, not null-filled
    mSerialInput.reserve(64);  // Reserve space but don't fill with nulls
    mMessage[0] = '\0';
    mVisible = false;  // Internal visibility flag
    mActivateClicked = false;  // Flag to prevent text entry when clicking Activate
    mTextEditing = false;  // Flag to track if we're in text editing mode
    SetIgnoreMouse(false);  // Make sure dialog receives mouse events
  }
  
  // Only capture mouse events when visible
  bool IsHit(float x, float y) const override
  {
    return mVisible && mRECT.Contains(x, y);
  }

  void Draw(IGraphics& g) override
  {
    // Only draw if visible flag is set
    if (!mVisible)
      return;
    
    const float R = 12.f;
    const IColor bgCol(240, 20, 22, 26);
    const IColor borderCol(200, 100, 105, 110);
    
    // Dialog background
    g.FillRoundRect(bgCol, mRECT, R);
    g.PathRoundRect(mRECT, R);
    g.PathStroke(borderCol, 2.f, IStrokeOptions(), nullptr);
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    // Title
    g.DrawText(IText(24, IColor(255, 245, 194, 26), "Roboto-Regular", EAlign::Center, EVAlign::Top),
               "License Activation", IRECT(content.L, content.T, content.R, content.T + 40.f));
    
    float y = content.T + 50.f;
    
    // Status message
    if (mMessage[0] != '\0')
    {
      IColor msgCol = (mIsValid ? IColor(255, 100, 200, 100) : IColor(255, 240, 100, 100));
      g.DrawText(IText(14, msgCol, "Roboto-Regular", EAlign::Center, EVAlign::Top),
                 mMessage, IRECT(content.L, y, content.R, y + 30.f));
      y += 35.f;
    }
    
    // Demo info
    auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
    if (plug)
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
            std::snprintf(demoMsg, sizeof(demoMsg), "DEMO MODE - Muted for %.1f seconds", timeLeft);
          else
            std::snprintf(demoMsg, sizeof(demoMsg), "DEMO MODE - %.1f seconds remaining", timeLeft);
          
          g.DrawText(IText(12, IColor(200, 240, 200, 100), "Roboto-Regular", EAlign::Center, EVAlign::Top),
                     demoMsg, IRECT(content.L, y, content.R, y + 25.f));
          y += 30.f;
        }
      }
    }
    
    // Email input label
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular",
                     EAlign::Near, EVAlign::Top),
               "Enter Account Email:",
               IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;
    
    // Email input box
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
    
    // Serial input label
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular", EAlign::Near, EVAlign::Top),
               "Enter Serial Number:", IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;
    
    // Serial input box
    IRECT inputRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(IColor(255, 40, 42, 46), inputRect, 6.f);
    g.PathRoundRect(inputRect, 6.f);
    g.PathStroke(IColor(180, 120, 125, 130), 1.5f, IStrokeOptions(), nullptr);
    
    std::string displayText = mSerialInput;
    if (displayText.empty())
      displayText = "AUTODLY-2025-XXXX-XXXX-XXX";
    
    // Truncate display text if too long to fit in box (but keep full text in mSerialInput)
    std::string displayTextTruncated = displayText;
    if (displayTextTruncated.length() > 30)
    {
      displayTextTruncated = displayTextTruncated.substr(0, 27) + "...";
    }
    
    IColor textCol = (displayText == "AUTODLY-2025-XXXX-XXXX-XXX" ? 
                      IColor(150, 150, 150, 150) : IColor(255, 255, 255, 255));
    g.DrawText(IText(13, textCol, "Roboto-Regular", EAlign::Near, EVAlign::Middle),
               displayTextTruncated.c_str(), inputRect.GetPadded(-8.f, -8.f, -8.f, -8.f));
    
    y += 50.f;
    
    // Buttons
    const float btnH = 36.f;
    
    // Activate button (full width, no Paste button)
    IRECT activateRect(content.L, y, content.R, y + btnH);
    DrawButton(g, activateRect, "Activate", mActivateHover);
    
    y += btnH + 20.f;
    
    // Close button
    IRECT closeRect(content.L + content.W() * 0.25f, y, content.R - content.W() * 0.25f, y + 32.f);
    DrawButton(g, closeRect, "Close", mCloseHover);
  }
  
  void DrawButton(IGraphics& g, const IRECT& r, const char* label, bool hover)
  {
    const float R = 6.f;
    IColor bgCol = hover ? IColor(255, 60, 64, 70) : IColor(255, 50, 52, 56);
    IColor borderCol = hover ? IColor(255, 150, 155, 160) : IColor(200, 100, 105, 110);
    
    g.FillRoundRect(bgCol, r, R);
    g.PathRoundRect(r, R);
    g.PathStroke(borderCol, 1.5f, IStrokeOptions(), nullptr);
    
    g.DrawText(IText(14, IColor(255, 255, 255, 255), "Roboto-Regular", EAlign::Center, EVAlign::Middle),
               label, r);
  }
  
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    // Only process mouse events if visible
    if (!mVisible)
      return;
    
    // If click is outside dialog bounds, close it
    if (!mRECT.Contains(x, y))
    {
      HideDialog();
      return;
    }
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    // Calculate positions the same way as Draw() to ensure they match
    float yPos = content.T + 50.f;
    
    // Account for status message
    if (mMessage[0] != '\0')
    {
      yPos += 35.f;
    }
    
    // Account for demo info
    auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
    if (plug)
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        double timeLeft = lm.GetDemoTimeRemaining();
        if (timeLeft > 0.0)
        {
          yPos += 30.f;
        }
      }
    }
    
    // Email label + box
    yPos += 25.f;
    IRECT emailRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;
    
    // Serial label + box
    yPos += 25.f;
    IRECT inputRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;
    
    // Buttons
    const float btnH = 36.f;
    IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 20.f;
    IRECT closeRect(content.L + content.W() * 0.25f, yPos, content.R - content.W() * 0.25f, yPos + 32.f);
    
    // Check buttons first (they're on top visually)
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

        if (serial.empty() || serial == "AUTODLY-2025-XXXX-XXXX-XXX")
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
    
    // Close button
    if (closeRect.Contains(x, y))
    {
      HideDialog();
      return;
    }
    
    // Email input box click
    if (emailRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, IText(13), emailRect,
                                 mEmailInput.c_str(), 0);
      SetDirty(true);
      return;
    }
    
    // Serial input box click - check after buttons
    if (inputRect.Contains(x, y))
    {
      if (GetUI())
      {
        char textBuffer[64] = {0};
        if (!mSerialInput.empty())
        {
          std::strncpy(textBuffer, mSerialInput.c_str(), sizeof(textBuffer) - 1);
          textBuffer[sizeof(textBuffer) - 1] = '\0';
        }
        GetUI()->CreateTextEntry(*this, IText(13), inputRect, textBuffer, 1);
      }
      SetDirty(true);
      return;
    }
  }
  
  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    // Reset the flag when mouse is released
    mActivateClicked = false;
    IControl::OnMouseUp(x, y, mod);
  }
  
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    // Only process hover if visible
    if (!mVisible)
      return;
    
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    
    // Calculate positions the same way as Draw() to ensure they match
    float yPos = content.T + 50.f;
    
    // Account for status message
    if (mMessage[0] != '\0')
    {
      yPos += 35.f;
    }
    
    // Account for demo info
    auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
    if (plug)
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        double timeLeft = lm.GetDemoTimeRemaining();
        if (timeLeft > 0.0)
        {
          yPos += 30.f;
        }
      }
    }
    
    // Email + Serial sections
    yPos += 25.f;
    yPos += 50.f;
    yPos += 25.f;
    yPos += 50.f;
    
    // Buttons
    const float btnH = 36.f;
    IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 20.f;
    IRECT closeRect(content.L + content.W() * 0.25f, yPos, content.R - content.W() * 0.25f, yPos + 32.f);
    
    bool newActivateHover = activateRect.Contains(x, y);
    bool newCloseHover = closeRect.Contains(x, y);
    
    // Only set dirty if hover state changed
    if (newActivateHover != mActivateHover || newCloseHover != mCloseHover)
    {
      mActivateHover = newActivateHover;
      mCloseHover = newCloseHover;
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
    SetDirty(true);  // Changed to true to force redraw
  }
  
  void ClearMessage()
  {
    mMessage[0] = '\0';
    SetDirty(false);
  }
  
  void Show()
  {
    // Set visibility flag - this controls whether Draw() is called
    mVisible = true;
    // Mark as dirty to force redraw
    SetDirty(true);
    
    // Show overlay
    if (GetUI())
    {
      // Use tag value directly (2003 + 1 = 2004)
      if (auto* overlay = GetUI()->GetControlWithTag(2004))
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
    
    // Hide overlay
    if (GetUI())
    {
      // Use tag value directly (2003 + 1 = 2004)
      if (auto* overlay = GetUI()->GetControlWithTag(2004))
      {
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(false);
      }
      
      // Ensure demo mode is active if no valid license
      // When dialog is closed without entering a valid serial, reset to demo mode
      if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
      {
        auto& lm = plug->GetLicenseManager();
        // If not licensed, ensure demo mode is active
        if (lm.GetStatus() != LicenseManager::LicenseStatus::Licensed)
        {
          // Clear any invalid serial input
          mEmailInput.clear();
          mSerialInput.clear();
          // The UpdateDemoTimer will automatically convert Invalid to Demo state
          // This ensures demo mode works even if user tried invalid serials before
        }
      }
      
      GetUI()->SetAllControlsDirty();
    }
  }

private:
  void SetSerialInput(const char* text)
  {
    if (!text)
    {
      mSerialInput.clear();
      SetDirty(true);
      return;
    }
    mSerialInput = text;
    
    // Remove ALL control characters, null terminators, and whitespace (keep only printable chars and hyphens)
    mSerialInput.erase(std::remove_if(mSerialInput.begin(), mSerialInput.end(),
                                      [](char c) {
                                        unsigned char uc = static_cast<unsigned char>(c);
                                        return (uc < 32 && c != '-') || // Control chars except hyphen
                                               std::isspace(uc); // All whitespace
                                      }),
                       mSerialInput.end());
    
    // Trim any remaining non-printable characters from start/end
    while (!mSerialInput.empty() && static_cast<unsigned char>(mSerialInput.front()) < 32)
      mSerialInput.erase(0, 1);
    while (!mSerialInput.empty() && static_cast<unsigned char>(mSerialInput.back()) < 32)
      mSerialInput.pop_back();

    if (mSerialInput.length() > 64)
      mSerialInput.resize(64);
    
    SetDirty(true);
  }

  std::string mEmailInput;
  std::string mSerialInput;
  char mMessage[256];
  bool mIsValid = false;
  bool mActivateHover = false;
  bool mCloseHover = false;
  bool mVisible = false;  // Internal visibility flag - controls when dialog is shown
  bool mActivateClicked = false;  // Flag to prevent text entry when clicking Activate
  bool mTextEditing = false;  // Flag to track if we're in text editing mode
  
  // Helper to check if dialog should be drawn
  bool ShouldDraw() const { return mVisible && !IsHidden(); }
};

// ======================== Spectrum fino (–60 dB) ======================
class SpectrumControl final : public IControl
{
public:
  static constexpr int kBands = 24;
  SpectrumControl(const IRECT& r) : IControl(r)
  {
    mOut.fill(0.f);
  }

  void Draw(IGraphics& g) override
  {
    const float R = 18.f;
    IRECT panel = mRECT;
    IRECT inner = panel.GetPadded(-14.f);

    // Marco y fondo “visor”
    IPattern bg = IPattern::CreateLinearGradient(panel.MW(), panel.T, panel.MW(), panel.B);
    bg.AddStop(IColor(255, 31,35,42), 0.0f);
    bg.AddStop(IColor(255, 23,27,33), 1.0f);

    g.PathClear(); g.PathRoundRect(panel, R); g.PathFill(bg);
    g.PathClear(); g.PathRoundRect(panel, R); g.PathStroke(IColor(255, 45,51,60), 1.2f);
    g.PathClear(); g.PathRoundRect(panel.GetPadded(-2.f), R-2.f); g.PathStroke(IColor(255, 18,20,24), 1.0f);

    // Zona gráfica + etiquetas
    const float kLabelW  = 52.f;
    const float kXLabelH = 16.f;
    IRECT bars = inner.GetReducedFromLeft(kLabelW).GetReducedFromBottom(kXLabelH);
    IRECT xlab = inner.GetFromBottom(kXLabelH);

    // Grid horizontal (0…−60 dB)
    static const float kDb[] = {0,-12,-24,-36,-48,-60};
    for (int i=0; i<6; ++i)
    {
      const float t = Clip01((kDb[i]+60.f)/60.f);
      const float y = bars.B - t * bars.H();
      const IColor col = (i==0) ? IColor(140,120,126,134) : IColor(90,120,126,134);
      g.DrawLine(col, bars.L, y, bars.R, y, nullptr, (i==0)?1.2f:0.9f);

      char txt[16]; std::snprintf(txt, sizeof(txt), "%-2.0f", kDb[i]);
      g.DrawText(IText(11, IColor(200,190,196,202), nullptr, EAlign::Near, EVAlign::Middle),
                 txt, IRECT(inner.L, y-8.f, inner.L+kLabelW-6.f, y+8.f));
    }

    // Grid vertical (freq), sutil
    static const float kFx[] = {20,50,100,200,500,1000,2000,5000,10000};
    auto XForF = [&](float f)->float {
      const float fLo=20.f, fHi=16000.f;
      float t=(std::log(f)-std::log(fLo))/(std::log(fHi)-std::log(fLo));
      return bars.L + t * bars.W();
    };
    for (float f : kFx)
      g.DrawLine(IColor(60,120,126,134), XForF(f), bars.T, XForF(f), bars.B);

    // Barras finas (línea + halo)
    const float step = (bars.W() - 2.f) / (float)(kBands-1);
    for (int i=0;i<kBands;i++)
    {
      const float x = bars.L + i * step;
      const float h = mOut[i] * bars.H();
      g.DrawLine(IColor(28,255,255,255), x, bars.B, x, bars.B - h, nullptr, 5.0f);   // halo
      g.DrawLine(IColor(255,255,212, 88), x, bars.B, x, bars.B - h, nullptr, 3.0f);  // trazo ámbar
    }

    // Etiquetas de frecuencia
    for (float f : kFx)
    {
      const float x = XForF(f);
      char buf[16]; if (f>=1000.f) std::snprintf(buf,sizeof(buf),"%.0fk", f/1000.f);
      else                         std::snprintf(buf,sizeof(buf),"%.0f",  f);
      g.DrawText(IText(11, IColor(210,190,196,202), nullptr, EAlign::Center, EVAlign::Middle),
                 buf, IRECT(x-18.f, xlab.T, x+18.f, xlab.B));
    }
  }

  // Recibe 2*kBands floats (in/out); graficamos 'out'
  void OnMsgFromDelegate(int tag, int sz, const void* pData) override
  {
    if(tag!=1) return;
    if(sz < 2*(int)sizeof(float)*kBands) return;
    const float* f = (const float*) pData;
    std::memcpy(mOut.data(), f + kBands, sizeof(float)*kBands);
    SetDirty(false);
  }

private:
  std::array<float,kBands> mOut{};
};

// ===================== Tags + atomics medidor ===================
static constexpr int kTagMeter = 2001;
static std::atomic<float> gVisPeakLin { 0.0f };
static std::atomic<float> gVisRmsLin  { 0.0f };
static std::atomic<bool>  gVisClip    { false };

// ======================== Plugin ================================
IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  GetParam(kParamMix)->InitDouble("Mix", 50., 0., 100., 0.1, "%");
  GetParam(kParamFocus)->InitDouble("Time", 375., 1., 2000., 0.1, "ms");
  GetParam(kParamBypass)->InitBool("Bypass", false);
  GetParam(kParamProfile)->InitEnum("Profile", 0, 4, "", IParam::kFlagsNone, "",
                                    "VOCAL","DRUM","INSTRUMENT","BASS");
  GetParam(kParamAuto)->InitBool("Auto", true);

  mLicenseManager.LoadLicense();

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* g)
  {
    // Fondo
    g->AttachPanelBackground(IColor(255,255,255,255));
    g->AttachCornerResizer(EUIResizerMode::Scale, false);
    g->EnableMouseOver(true);
    g->EnableTooltips(true);
    UIW::EnsureRoboto(g);

    IRECT card = g->GetBounds().GetPadded(-16.f);

    // Header
    IRECT brandR = card.GetFromTop(28);
    g->AttachControl(new ITextControl(brandR,
      "FUTURE ONE  PLUGINS",
      IText(18, UIW::TextBlack, nullptr, EAlign::Center, EVAlign::Middle)));

    IRECT titleR = card.GetReducedFromTop(28).GetFromTop(48);
    g->AttachControl(new ITextControl(titleR,
      "AUTO DELAY",
      IText(36, UIW::TextBlack, nullptr, EAlign::Center, EVAlign::Middle)));
    
    // License status button (small button below "FUTURE ONE PLUGINS" on the left) - clickable
    const float licenseBtnW = 70.f;
    const float licenseBtnH = 28.f;
    const float licenseBtnTop = brandR.B + 4.f;  // Below "FUTURE ONE PLUGINS" text
    IRECT licenseBtnRect(card.L + 16.f,
                         licenseBtnTop,
                         card.L + 16.f + licenseBtnW,
                         licenseBtnTop + licenseBtnH);
    class LicenseButtonControl final : public IControl
    {
    public:
      LicenseButtonControl(const IRECT& r) : IControl(r) 
      {
        SetIgnoreMouse(false);  // Make sure button receives mouse events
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
            // Force immediate UI update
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

    // === Espectro + Medidor (subidos +15 px) ===
    const float specH  = 220.f;
    const float gapOut = 24.f;
    const float meterW = 56.f;
    const float meterGap = 18.f;

    IRECT visorArea = card.GetReducedFromTop(28+48+12).GetFromTop(specH).GetPadded(-gapOut);
    IRECT specR  = visorArea.GetReducedFromRight(meterW + meterGap);
    IRECT meterR = IRECT(specR.R + meterGap, specR.T, specR.R + meterGap + meterW, specR.B);
    specR  = specR.GetTranslated(0.f, -15.f);
    // <<< AQUÍ EL CAMBIO: antes 25.f, ahora 10.f (15 px más a la izquierda) >>>
    meterR = meterR.GetTranslated(10.f, -15.f);

    g->AttachControl(new SpectrumControl(specR), kTagSpectrum);
    g->AttachControl(new UIW::PostMeterControl(meterR), kTagMeter);

    // === AUTO (subido 25 px) ===
    IRECT autoRow  = card.GetReducedFromTop(28+48+12+specH+16).GetFromTop(60);
    IRECT autoBtnR = autoRow.GetCentredInside(180.f, 46.f).GetTranslated(0.f, -25.f);
    g->AttachControl(new UIW::PillToggleParam(autoBtnR, (int)kParamAuto, "AUTO", 28.f, /*offDark*/false), kTagAutoBtn);

    // === Knobs (subidos +15 px) ===
    const float kKnob = 104.f;
    const float rowTop = autoRow.B + 24.f;
    IRECT rMix (card.L + 70.f, rowTop, card.L + 70.f + kKnob, rowTop + kKnob);
    IRECT rTime(autoRow.MW() - kKnob*0.5f, rowTop, autoRow.MW() + kKnob*0.5f, rowTop + kKnob);
    rMix  = rMix.GetTranslated(0.f, -15.f);
    rTime = rTime.GetTranslated(0.f, -15.f);

    g->AttachControl(new UIW::FlatPointerKnob(rMix,  (int)kParamMix,   -240.f, 30.f));
    g->AttachControl(new UIW::FlatPointerKnob(rTime, (int)kParamFocus, -225.f, 45.f));

    auto label = [&](const IRECT& knobR, const char* txt){
      IRECT lab(knobR.L, knobR.T - 22.f, knobR.R, knobR.T - 2.f);
      g->AttachControl(new ITextControl(lab, txt, IText(18, UIW::TextBlack, nullptr, EAlign::Center)));
    };
    label(rMix,  "MIX");
    label(rTime, "DELAY TIME");

    g->AttachControl(new UIW::ValueReadoutControl(IRECT(rMix.L,  rMix.B  + 8.f, rMix.R,  rMix.B  + 30.f), (int)kParamMix));
    g->AttachControl(new UIW::ValueReadoutControl(IRECT(rTime.L, rTime.B + 8.f, rTime.R, rTime.B + 30.f), (int)kParamFocus));

    // === BYPASS (corto y subido +15 px) ===
    const float bypW=132.f, bypH=32.f, rightPad=30.f;
    const float bypX = card.R - bypW - rightPad;
    float bypY = rTime.MH() - bypH*0.5f + 8.f;
    bypY -= 15.f;
    g->AttachControl(new UIW::PillToggleParam(IRECT(bypX, bypY, bypX+bypW, bypY+bypH),
                                              (int)kParamBypass, "BYPASS", 16.f, /*offDark*/true), kTagBypass);

    // === Tabs de perfil (VOCAL / DRUM / INSTRUMENT / BASS) ===
    {
      const float bypWTabs = 112.f;   // 20 px más cortos que antes
      const float bypHTabs = 32.f;
      const float gapTabs  = 16.f;
      const int   nPills   = 4;
      const float totalW   = nPills * bypWTabs + (nPills - 1) * gapTabs; // 4*112 + 3*16 = 512

      IRECT pillsBase = card.GetFromBottom(92).GetCentredInside(totalW, bypHTabs);
      IRECT pills = pillsBase.GetTranslated(0.f, +35.f);

      g->AttachControl(new UIW::PillEnumParam(pills, (int)kParamProfile,
                         {"VOCAL","DRUM","INSTRUMENT","BASS"}, 16.f, gapTabs));
    }
    
    // License dialog overlay (non-interactive background) - attach first so it's behind
    auto* overlay = new LicenseDialogOverlay(g->GetBounds());
    overlay->SetVisible(false);
    overlay->SetIgnoreMouse(true);  // Overlay never captures mouse
    g->AttachControl(overlay, 2004);  // Use next tag for overlay (2003 + 1)
    
    // License dialog (initially hidden via mVisible flag) - attach LAST so it's on top of everything
    const float dialogW = 480.f;
    const float dialogH = 350.f;
    IRECT dialogRect(card.MW() - dialogW * 0.5f, card.MH() - dialogH * 0.5f,
                    card.MW() + dialogW * 0.5f, card.MH() + dialogH * 0.5f);
    auto* licenseDialog = new LicenseDialogControl(dialogRect, kTagLicenseDialog);
    licenseDialog->SetIgnoreMouse(false);  // Make sure it can receive mouse events
    // Attach at the very end so dialog appears on top of all other controls
    // This ensures dialog captures all mouse events within its bounds
    g->AttachControl(licenseDialog, kTagLicenseDialog);
  };
#endif
}

// ============================ RESET =============================
void IPlugEffect::OnReset()
{
  mSampleRate = GetSampleRate();

  for (int n = 0; n < kSpecFFTSize; ++n)
    mHann[n] = 0.5f * (1.f - std::cos(2.f * 3.14159265358979f * (float)n / (float)(kSpecFFTSize-1)));

  const float fLo = 50.f, fHi = 16000.f;
  for (int i = 0; i < kSpecBands; ++i)
  {
    const float t = (float)i / (float)(kSpecBands-1);
    mBandFreq[i] = fLo * std::pow(fHi/fLo, t);
  }

  mDLSize = (int) (mSampleRate * (kMaxDelayMs/1000.0)) + 2;
  for(int ch=0; ch<2; ++ch) { mDL[ch].assign(mDLSize, 0.f); }
  mWIdx = 0;
  mDelaySamps = (float)(0.375 * mSampleRate);

  mSpecWritePos = 0;
  mSpecSmooth.fill(0.f);
  mSpecInSmooth.fill(0.f);
}

void IPlugEffect::OnParamChange(int paramIdx)
{
#if IPLUG_EDITOR
  if(!GetUI()) return;
  if(paramIdx == kParamAuto || paramIdx == kParamBypass)
  {
    if(auto* c = GetUI()->GetControlWithTag(paramIdx == kParamAuto ? kTagAutoBtn : kTagBypass))
      c->SetDirty(false);
  }
#endif
}

void IPlugEffect::OnParamChangeUI(int paramIdx, EParamSource source)
{
#if IPLUG_EDITOR
  if (!GetUI()) return;

  switch (paramIdx)
  {
    case kParamAuto:
    {
      const bool on = GetParam(kParamAuto)->Bool();
      if (on)
      {
        mAutoPrimePending = true;
        mLastAutoPushedMs  = -1.0;
        mLastAutoPushedMix = -1.0;
        mAutoCooldown      = 0;
        ApplyAutoTargetsUI(/*force=*/true);
      }
      // Si tienes un botón con tag, evita que quede "dirty"
      if (auto* c = GetUI()->GetControlWithTag(kTagAutoBtn))
        c->SetDirty(false);
      break;
    }
    case kParamProfile:
      // Recoloca visualmente si cambia el perfil estando AUTO
      if (GetParam(kParamAuto)->Bool())
        ApplyAutoTargetsUI(true);
      break;
  }
#endif
}

void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  if(GetParam(kParamAuto)->Bool())
    ApplyAutoTargetsUI(/*force=*/mAutoPrimePending);

  // Update license dialog if visible
  if (GetUI())
  {
    if (auto* dlg = GetUI()->GetControlWithTag(kTagLicenseDialog))
    {
      if (auto* licenseDlg = dynamic_cast<LicenseDialogControl*>(dlg))
      {
        if (!licenseDlg->IsHidden())
          dlg->SetDirty(false);
      }
      else
      {
        dlg->SetDirty(false);
      }
    }
  }

  // Actualiza medidor desde atomics
  if (auto* ui = GetUI())
  {
    if (auto* c = ui->GetControlWithTag(kTagMeter))
    {
      if (auto* pm = dynamic_cast<UIW::PostMeterControl*>(c))
      {
        const float linPk  = std::min(1.0f, std::max(1e-5f, gVisPeakLin.load(std::memory_order_relaxed)));
        const float linRms = std::min(1.0f, std::max(1e-5f, gVisRmsLin .load(std::memory_order_relaxed)));
        const float pkDB   = 20.f * std::log10(linPk);
        const float rmsDB  = 20.f * std::log10(linRms);
        const bool  clip   = gVisClip.exchange(false, std::memory_order_relaxed);

        pm->DecayClip(0.05f);
        pm->SetPeakRMS(pkDB, rmsDB, clip);
      }
    }
  }
#endif
}

#if IPLUG_EDITOR
void IPlugEffect::OnUIOpen()
{
  Plugin::OnUIOpen();
  
  // Don't auto-show license dialog, let user click license button
}

#if IPLUG_EDITOR
void IPlugEffect::DoActivateLicense(const std::string& email, const std::string& serial, bool notifyUI)
{
  AutoDelayLicenseResponse response = AUTO_DELAY_CheckLicense(serial, email);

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

  DoActivateLicense(email, serial, true);

  if (mLicenseOK)
  {
    const std::string storedEmail  = mLicenseEmail.empty()  ? email  : mLicenseEmail;
    const std::string storedSerial = mLicenseSerial.empty() ? serial : mLicenseSerial;

    mLicenseManager.SetActivationEmail(storedEmail);
    bool isValid = mLicenseManager.ValidateSerial(storedSerial);

    if (isValid && mLicenseManager.GetStatus() == LicenseManager::LicenseStatus::Licensed)
    {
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
  }
}
#endif

void IPlugEffect::ShowLicenseDialog()
{
#if IPLUG_EDITOR
  if (!GetUI())
    return;
    
  // Find the dialog control by tag - the tag is set in the constructor
  IControl* dlg = GetUI()->GetControlWithTag(kTagLicenseDialog);
  if (!dlg)
  {
    // Dialog not found - this means it wasn't created or tag is wrong
    return;
  }
  
  // Cast to LicenseDialogControl and show it
  LicenseDialogControl* licenseDlg = dynamic_cast<LicenseDialogControl*>(dlg);
  if (licenseDlg)
  {
    licenseDlg->ClearMessage();
    licenseDlg->Show();  // This sets mVisible=true, Hide(false), and forces redraw
  }
  else
  {
    // Fallback if cast fails - try to show it anyway
    dlg->Hide(false);
    dlg->SetDirty(true);
    GetUI()->SetAllControlsDirty();
  }
#endif
}
#endif

// ==================== AUTO (profile/time/mix) ===================
void IPlugEffect::ApplyAutoTargetsUI(bool force)
{
#if IPLUG_EDITOR
  if(!GetUI()) return;
  if(!GetParam(kParamAuto)->Bool()) return;

  auto sumRange = [&](float fmin, float fmax)->float {
    float s=0.f;
    for (int i=0;i<kSpecBands;i++)
      if (mBandFreq[i] >= fmin && mBandFreq[i] <= fmax) s += mSpecInSmooth[i];
    return s;
  };
  const float low   = sumRange(  50.f, 180.f);
  const float lowM  = sumRange( 180.f, 400.f);
  const float mid   = sumRange( 400.f, 2000.f);
  const float pres  = sumRange(2000.f, 5000.f);
  const float high  = sumRange(5000.f,16000.f);

  int decidedProfile = 2; // INSTRUMENT
  if (low > (mid+pres+high)*0.8f)                                   decidedProfile = 3; // BASS
  else if ((pres + high) > (mid*0.9f) && (low + lowM) > (mid*0.4f)) decidedProfile = 1; // DRUM
  else if ((pres + mid*0.6f) > (low + high))                        decidedProfile = 0; // VOCAL

  const double bpm  = std::max(1.0, (double) GetTempo());
  const double qnMs = 60000.0 / bpm;
  const int    idx  = QDivIndexFromNorm(GetParam(kParamFocus)->GetNormalized());
  const double targetMs = std::clamp(kQDIVS[idx].mult * qnMs, 1.0, (double)kMaxDelayMs);

  float hi=0.f, tot=1e-6f;
  for (int i=0;i<kSpecBands;i++){ tot += mSpecInSmooth[i]; if (mBandFreq[i] > 3000.f) hi += mSpecInSmooth[i]; }
  const float bright = Clip01(hi/tot);

  double mix = 28.0;
  if (decidedProfile==1) mix = 22.0;
  if (decidedProfile==2) mix = 26.0;
  if (decidedProfile==3) mix = 30.0;
  mix += (bright - 0.4) * 8.0;
  mix = std::clamp(mix, 5.0, 60.0);

  if (mAutoCooldown > 0 && !force) { mAutoCooldown--; return; }

  const bool profChanged = (GetParam(kParamProfile)->Int() != decidedProfile);
  const bool timeChanged = (mLastAutoPushedMs  < 0.) || (std::fabs(mLastAutoPushedMs  - targetMs) > 4.0);
  const bool mixChanged  = (mLastAutoPushedMix < 0.) || (std::fabs(mLastAutoPushedMix - mix     ) > 0.6);

  if (!(force || profChanged || timeChanged || mixChanged))
    return;

  auto pushPlain = [&](int p, double plain){
    if (IParam* prm = GetParam(p))
    {
      const double norm = prm->ToNormalized(plain);
      const double nEps = std::clamp(norm, 0.0, 1.0) + 1e-6;
      SendParameterValueFromUI(p, nEps);
    }
  };

  if (profChanged) pushPlain(kParamProfile, (double) decidedProfile);
  if (timeChanged) pushPlain(kParamFocus,   targetMs);
  if (mixChanged ) pushPlain(kParamMix,     mix);

  mLastAutoPushedMs  = targetMs;
  mLastAutoPushedMix = mix;
  mAutoCooldown = 6;
  mAutoPrimePending = false;
#endif
}

#if defined(IPLUG_DSP)
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const double fs = GetSampleRate();
  mSampleRate = fs;  // Update mSampleRate for AUTO analysis
  
  // Update license demo timer
  const double blockSeconds = (fs > 0.0 ? (double) nFrames / fs : 0.0);
  mLicenseManager.UpdateDemoTimer(blockSeconds);
  
  // Check if muted (demo mode)
  const bool isMuted = mLicenseManager.IsMuted();

  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();

  const bool bypass = GetParam(kParamBypass)->Bool();
  const bool autoOn = GetParam(kParamAuto)->Bool();

  const float mix = (float)(GetParam(kParamMix)->Value() * 0.01f);

  static float sBPM = 120.f;
  static float sEnvLP = 0.f, sEnvPrev = 0.f;
  static float sFluxThresh = 0.0005f;
  static int   sCooldown = 0;
  static int   sSamplesSinceBeat = 0;

  struct XFadeState { bool active=false; int pos=0; int len=0; float from=0.f; float to=0.f; };
  static XFadeState sXF;

  const int   kXFadeLen   = std::max(1, (int) (0.010f * mSampleRate));
  const float kSmallJump  = 256.f;
  const float kTauSmall   = 0.010f;
  const float aSmall      = std::exp(-1.f / (kTauSmall * (float)mSampleRate));
  const float bSmall      = 1.f - aSmall;

  const float kBPMmin = 60.f, kBPMmax = 180.f;

  auto readDelay = [&](int ch, float dS)->float
  {
    dS = std::max(0.f, std::min(dS, (float)(mDLSize-2)));
    const int   dI   = (int) dS;
    const float frac = dS - dI;
    int rIdx  = mWIdx - dI; if(rIdx  < 0) rIdx  += mDLSize;
    int rIdx2 = rIdx + 1;   if(rIdx2 >= mDLSize) rIdx2 -= mDLSize;
    return DenormKill(mDL[ch][rIdx] * (1.f-frac) + mDL[ch][rIdx2] * frac);
  };

  auto timeMsFromAuto = [&]()->float {
    // Always analyze input even if muted, so AUTO can adapt
    const int total = nFrames;
    for(int s=0; s<total; ++s)
    {
      const float inL = (nIn > 0 ? (float)inputs[0][s] : 0.f);
      const float inR = (nIn > 1 ? (float)inputs[1][s] : inL);
      const float monoIn  = 0.5f * (inL + inR);

      const float x = std::fabs(monoIn);
      sEnvLP = 0.995f * sEnvLP + 0.005f * x;

      const float flux = std::max(0.f, sEnvLP - sEnvPrev);
      sEnvPrev = sEnvLP;

      sFluxThresh = 0.9995f * sFluxThresh + 0.0005f * flux;
      if(flux > sFluxThresh * 3.0f && sCooldown <= 0 && sSamplesSinceBeat > (int)(0.25f*mSampleRate))
      {
        sCooldown = (int)(0.07f * mSampleRate);
        if(sSamplesSinceBeat < (int)(1.5f*mSampleRate))
        {
          const float periodSec = (float)sSamplesSinceBeat / (float)mSampleRate;
          const float bpmMeas   = 60.f / std::max(0.001f, periodSec);
          if(bpmMeas >= kBPMmin && kBPMmax >= bpmMeas)
            sBPM = 0.9f * sBPM + 0.1f * bpmMeas;
        }
        sSamplesSinceBeat = 0;
      }
      if(sCooldown > 0) sCooldown--;
      sSamplesSinceBeat++;
    }

    const float beatMs = 60000.f / std::max(1.f, sBPM);
    const double norm  = GetParam(kParamFocus)->GetNormalized();
    const int idx     = QDivIndexFromNorm(norm);
    return beatMs * kQDIVS[idx].mult;
  };

  const float timeMsManual = (float) GetParam(kParamFocus)->Value();
  const float timeMsTarget = autoOn ? timeMsFromAuto() : timeMsManual;

  const float targetSamps = std::min(timeMsTarget, (float)kMaxDelayMs) * 0.001f * (float)mSampleRate;

  if(std::fabs(targetSamps - mDelaySamps) > kSmallJump && !bypass)
  {
    sXF.active = true;
    sXF.pos = 0;
    sXF.len = kXFadeLen;
    sXF.from = mDelaySamps;
    sXF.to   = std::clamp(targetSamps, 0.f, (float)(mDLSize-2));
  }

  float framePeak = 0.f;
  double accOut = 0.0;
  int cnt = 0;

  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn > 0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn > 1 ? (float)inputs[1][s] : inL);

    float dS = mDelaySamps;
    if(sXF.active)
    {
      const float w = (float)sXF.pos / (float)std::max(1, sXF.len);
      const float wc = 0.5f - 0.5f * std::cos(3.14159265f * w);
      const float d1 = sXF.from, d2 = sXF.to;
      dS = (1.f - wc)*d1 + wc*d2;
      sXF.pos++;
      if(sXF.pos >= sXF.len)
      {
        sXF.active = false;
        mDelaySamps = sXF.to;
      }
    }
    else
    {
      const float kTauSmall = 0.010f;
      const float aSmall    = std::exp(-1.f / (kTauSmall * (float)mSampleRate));
      const float bSmall    = 1.f - aSmall;
      mDelaySamps = aSmall * mDelaySamps + bSmall * targetSamps;
    }

    float outL = inL, outR = inR;

    if(!bypass)
    {
      const float dlyL = readDelay(0, mDelaySamps);
      const float dlyR = readDelay(1, mDelaySamps);

      mDL[0][mWIdx] = DenormKill(inL + mFeedback * dlyL);
      mDL[1][mWIdx] = DenormKill(inR + mFeedback * dlyR);

      outL = DenormKill((1.f - mix)*inL + mix*dlyL);
      outR = DenormKill((1.f - mix)*inR + mix*dlyR);
    }
    else
    {
      mDL[0][mWIdx] = inL;
      mDL[1][mWIdx] = inR;
    }

    // Demo/invalid mute applied here.
    if (isMuted)
    {
      outL = 0.f;
      outR = 0.f;
    }

    mWIdx++; if(mWIdx >= mDLSize) mWIdx = 0;

    const float monoOut = 0.5f * (outL + outR);
    framePeak = std::max(framePeak, std::fabs(monoOut));
    accOut += (double)monoOut * (double)monoOut; ++cnt;

    if(mSpecWritePos < kSpecFFTSize)
    {
      mSpecBuf   [mSpecWritePos] = 0.5f * (inL + inR);
      mSpecBufOut[mSpecWritePos] = monoOut;
      ++mSpecWritePos;
    }

    if(nOut > 0) outputs[0][s] = (sample) outL;
    if(nOut > 1) outputs[1][s] = (sample) outR;
  }

  // Medidor
  if (cnt > 0)
  {
    const float rmsOut = (float) std::sqrt(accOut / (double)cnt);
    gVisRmsLin.store(std::clamp(rmsOut, 1e-6f, 1.0f), std::memory_order_relaxed);
    gVisPeakLin.store(std::clamp(framePeak, 1e-6f, 1.0f), std::memory_order_relaxed);
    if (framePeak >= 0.999f) gVisClip.store(true, std::memory_order_relaxed);
  }

  // Espectro (Goertzel, envío a SpectrumControl) – mapeo a –60 dB
  if(mSpecWritePos >= kSpecFFTSize)
  {
    auto goertzelBand = [&](const float* buf, float f)->float
    {
      const float kbin  = std::round((float)kSpecFFTSize * f / (float)mSampleRate);
      const float w     = 2.f * 3.14159265358979f * (float)kbin / (float)kSpecFFTSize;
      const float coeff = 2.f * std::cos(w);
      float s1=0.f, s2=0.f;
      for (int n=0;n<kSpecFFTSize;n++)
      {
        const float x = buf[n] * mHann[n];
        const float s0 = x + coeff * s1 - s2; s2 = s1; s1 = s0;
      }
      const float real = s1 - s2 * std::cos(w);
      const float imag = s2 * std::sin(w);
      float mag = std::sqrt(std::max(0.f, real*real + imag*imag));
      float db = 20.f * std::log10(std::max(mag, 1e-10f));
      return Clip01((db + 60.f) / 60.f); // <-- escala –60…0 dB
    };

    for (int i=0;i<kSpecBands;i++)
    {
      const float f = mBandFreq[i];
      const float vin  = goertzelBand(mSpecBuf.data(),    f);
      const float vout = goertzelBand(mSpecBufOut.data(), f);
      mSpecInSmooth [i] = 0.78f * mSpecInSmooth [i] + 0.22f * vin;
      mSpecSmooth   [i] = 0.78f * mSpecSmooth   [i] + 0.22f * vout;
    }

    float payload[2*kSpecBands];
    std::memcpy(payload,               mSpecInSmooth.data(), sizeof(float)*kSpecBands);
    std::memcpy(payload + kSpecBands,  mSpecSmooth.data(),   sizeof(float)*kSpecBands);
    SendControlMsgFromDelegate(kTagSpectrum, 1, sizeof(payload), payload);

    mSpecWritePos = 0;
  }
}
#endif

#include "LicenseManager.cpp"
