#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"
#include "LicenseManager.h"
#include "config.h"

#include <cmath>
#include <algorithm>
#include <atomic>
#include <vector>
#include <array>
#include <cstdio>
#include <string>
#include <cctype>
#include <stdexcept>

#ifdef OS_WIN
#include <windows.h>
#endif

using namespace iplug;
using namespace igraphics;

/*=============================  Tags / bridge UI (medidor)  =============================*/
// kCtrlTagMeter está definido en IPlugEffect.h como parte de ECtrlTags
std::atomic<float> gUIPeakDB{-90.f}, gUIRMSDB{-90.f};
std::atomic<bool>  gUIClip{false};

/*=============================  License Helpers  =============================*/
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

static std::string FormatSerial(const std::string& input)
{
  std::string result;
  for (char c : input)
  {
    if (std::isalnum(c))
      result += std::toupper(c);
  }
  
  // Formatear como XXXX-XXXX-XXXX-XXXX
  if (result.length() > 16)
    result = result.substr(0, 16);
  
  std::string formatted;
  for (size_t i = 0; i < result.length(); ++i)
  {
    if (i > 0 && (i % 4 == 0))
      formatted += '-';
    formatted += result[i];
  }
  
  if (formatted.length() > 19)
    formatted = formatted.substr(0, 19);
  
  return formatted;
}


/*=============================  AUTO-PILOT (solo GAIN/FOCUS y MIX)  =============================*/
// valores normalizados suavizados que empujaremos a los parámetros desde OnIdle
static double sAutoFocusNorm = -1.0; // <0 => inactivo
static double sAutoMixNorm   = -1.0; // <0 => inactivo


/*=============================  F1UI: Style + Background (BrushedPanel)  =============================*/
namespace F1UI {

inline void EnsureRoboto(IGraphics* g){
#ifdef ROBOTO_FN
  g->LoadFont("Roboto-Regular", ROBOTO_FN);
#else
  g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
#endif
}

static inline IVStyle MakeCardStyle()
{
  IVStyle s = DEFAULT_STYLE;
  s = s.WithRoundness(14.f)
       .WithFrameThickness(2.f)
       .WithDrawShadows(false)
       .WithColor(kBG, IColor(255,246,246,246))
       .WithColor(kFG, IColor(255, 30, 30, 30))
       .WithColor(kFR, IColor(140,  0,  0,  0))
       .WithLabelText(IText(14.f))
       .WithValueText(IText(12.f));
  return s;
}

// Panel satinado cacheado en layer (todo recto)
class BrushedPanel final : public IControl
{
public:
  BrushedPanel(const IRECT& b): IControl(b) {}
  void Draw(IGraphics& g) override
  {
    if(!mLayer || mLayer->Bounds()!=mRECT){
      g.StartLayer(this, mRECT);
      DrawPanel(g, mRECT);
      mLayer = g.EndLayer();
    }
    g.DrawLayer(mLayer);
  }
  void OnResize() override  { mLayer = nullptr; }
  void OnRescale() override { mLayer = nullptr; }
private:
  ILayerPtr mLayer;

  static inline float px(float v){ return std::floor(v+0.5f); }

  void DrawPanel(IGraphics& gg, const IRECT& rin)
  {
    IRECT r = {px(rin.L), px(rin.T), px(rin.R), px(rin.B)};

    // Marco exterior oscuro
    gg.FillRect(IColor(26,0,0,0), r.GetPadded(10.f));
    gg.FillRect(IColor(20,0,0,0), r.GetPadded(6.f));

    // Panel satinado central
    IPattern sat = IPattern::CreateLinearGradient(r.MW(), r.T, r.MW(), r.B);
    sat.AddStop(IColor(255,255,255,255), 0.0f);
    sat.AddStop(IColor(255,248,250,253), 0.45f);
    sat.AddStop(IColor(255,242,245,248), 1.0f);

    gg.PathClear(); gg.PathRect(r); gg.PathFill(sat);
    gg.PathClear(); gg.PathRect(r); gg.PathStroke(IColor(120,255,255,255),1.4f);
    gg.PathClear(); gg.PathRect(r.GetPadded(-0.8f)); gg.PathStroke(IColor(90,190,195,205),1.2f);

    // Brillo superior (header)
    IRECT rs(r.L+6, r.T+6, r.R-6, r.T+6+std::min(32.f, r.H()*0.18f));
    IPattern sh=IPattern::CreateLinearGradient(rs.MW(), rs.T, rs.MW(), rs.B);
    sh.AddStop(IColor(80,255,255,255),0.0f); sh.AddStop(IColor(0,255,255,255),1.0f);
    gg.PathClear(); gg.PathRect(rs); gg.PathFill(sh);

    // Bisel interior
    IRECT fr=r.GetPadded(-10.f);
    gg.PathClear(); gg.PathRect(fr); gg.PathStroke(IColor(80,220,224,230),1.0f);
  }
};

// Header bar "Nova Ultra" superior
class HeaderBarControl final : public IControl
{
public:
  HeaderBarControl(const IRECT& r) : IControl(r) {}

  void Draw(IGraphics& g) override
  {
    IRECT b = mRECT;
    const float R = 10.f;

    IPattern p = IPattern::CreateLinearGradient(b.L, b.T, b.L, b.B);
    p.AddStop(IColor(255,255,255,255), 0.0f);
    p.AddStop(IColor(255,244,247,250), 0.45f);
    p.AddStop(IColor(255,236,240,245), 1.0f);

    g.PathClear();
    g.PathRoundRect(b, R);
    g.PathFill(p);

    g.PathClear();
    g.PathRoundRect(b, R);
    g.PathStroke(IColor(120,190,195,205), 1.2f);

    // Línea inferior
    g.DrawLine(IColor(70,160,170,180), b.L+10.f, b.B-1.0f, b.R-10.f, b.B-1.0f, nullptr, 1.0f);
  }
};

/*=============================  F1UI: FlatPointerKnob (negro + aguja ámbar)  =============================*/
struct FlatKnobStyle {
  IColor rim     = IColor(255, 10,12,14);
  IColor faceTop = IColor(255, 64,68,72);
  IColor faceBot = IColor(255, 32,34,38);
  IColor mark    = IColor(255,240,188,36); // ámbar
  float faceFrac = 0.94f;
  float markThk  = 7.2f;
  float innerFrac= 0.24f;
  float outerFrac= 0.965f;
};

class FlatPointerKnob final : public IKnobControlBase
{
public:
  FlatPointerKnob(const IRECT& b, int paramIdx, float startDeg=-225.f, float endDeg=45.f, const FlatKnobStyle& st={})
  : IKnobControlBase(b, paramIdx), mStart(startDeg), mEnd(endDeg), mSt(st)
  { SetGearing(4.0); }

  void Draw(IGraphics& g) override
  {
    const float r  = std::min(mRECT.W(), mRECT.H()) * 0.5f;
    const float cx = mRECT.MW(), cy = mRECT.MH();

    g.FillCircle(mSt.rim, cx, cy, r);

    IPattern face = IPattern::CreateLinearGradient(cx, cy - r*mSt.faceFrac, cx, cy + r*mSt.faceFrac);
    face.AddStop(mSt.faceTop, 0.0f); face.AddStop(mSt.faceBot, 1.0f);
    g.PathClear(); g.PathCircle(cx, cy, r*mSt.faceFrac); g.PathFill(face);

    const float kPI = 3.14159265358979323846f;
    const float ang = float(mStart * kPI/180.0f) + float(GetValue()) * float((mEnd - mStart) * kPI/180.0f);
    const float r1  = r * mSt.innerFrac, r2 = r * mSt.outerFrac;
    IStrokeOptions so; so.mCapOption = ELineCap::Round;
    g.PathClear();
    g.PathMoveTo(cx + r1*std::cos(ang), cy + r1*std::sin(ang));
    g.PathLineTo(cx + r2*std::cos(ang), cy + r2*std::sin(ang));
    g.PathStroke(mSt.mark, mSt.markThk, so, nullptr);

    g.PathClear(); g.PathCircle(cx, cy, r*mSt.faceFrac); g.PathStroke(IColor(50,0,0,0), r*0.02f);
  }

private:
  float mStart, mEnd; FlatKnobStyle mSt;
};

/*=============================  F1UI: PillToggleControl (ámbar ON)  =============================*/
class PillToggleControl final : public IControl
{
public:
  PillToggleControl(const IRECT& r, int paramIdx, const char* label="")
  : IControl(r, paramIdx), mLabel(label) {}

  void Draw(IGraphics& g) override
  {
    const bool on = GetDelegate()->GetParam(GetParamIdx())->Bool();
    IPattern p = IPattern::CreateLinearGradient(mRECT.L, mRECT.T, mRECT.L, mRECT.B);
    if (on){ p.AddStop(IColor(255,245,194,26),0.f); p.AddStop(IColor(255,245,194,26),1.f); }
    else   { p.AddStop(IColor(255,64,64,64), 0.f); p.AddStop(IColor(255,44,44,44), 1.f); }

    g.PathClear(); g.PathRoundRect(mRECT, 8.f); g.PathFill(p);
    g.PathClear(); g.PathRoundRect(mRECT, 8.f); g.PathStroke(IColor(140,255,255,255),1.f);
    g.PathClear(); g.PathRoundRect(mRECT.GetPadded(-1.f), 7.f); g.PathStroke(IColor(45,0,0,0),1.f);

    if (mLabel && mLabel[0])
      g.DrawText(IText(18.f, IColor(255,255,255,255), "Roboto-Regular", EAlign::Center, EVAlign::Middle), mLabel, mRECT);
  }

  void OnMouseDown(float, float, const IMouseMod&) override
  {
    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    const bool v = !p->Bool();
    GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized(v?1.0:0.0));
    SetDirty(false);
  }

private:
  const char* mLabel;
};

/*=============================  F1UI: PostMeterControl (peak + RMS)  =============================*/
struct MeterStyle
{
  float dBMin=-42.f, dBMax=+12.f;
  IColor body=IColor(255,15,17,20), frame=IColor(200,18,20,23), scale=IColor(160,200,200,200);
  IColor barFill=IColor(230,246,196,92), barLine=IColor(255,246,196,92), rmsLine=IColor(190,220,220,230);
  IColor badgeBG=IColor(220,30,30,30), badgeOK=IColor(255,246,196,92), badgeOV=IColor(255,230,64,64);
};

class PostMeterControl final: public IControl
{
public:
  PostMeterControl(const IRECT& r, const MeterStyle& st={}, float scaleGutter=32.f)
  : IControl(r), mST(st), mGutter(scaleGutter) { Layout(); SetDirty(false); }

  void SetPeakRMS(float pkDB, float rmsDB, bool clip=false)
  { mDispPeak=ClampDB(pkDB); mDispRMS=ClampDB(rmsDB); if(clip) mClipTimer=1.f; SetDirty(false); }

  void DecayClip(float dt){ mClipTimer=std::max(0.f, mClipTimer-dt); }

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(IColor(255,23,25,28), mRECT, 10.f);
    g.PathRoundRect(mRECT, 10.f); g.PathStroke(IColor(160,0,0,0), 1.4f);

    g.FillRoundRect(mST.body, mBody, 6.f);

    for (float dB : mTicks)
    {
      const float y = DBToY(dB);
      g.DrawLine(IColor(140,210,210,210), mScale.L+10.f, y, mScale.R-8.f, y, nullptr, 1.0f);

      char buf[8];
      if (dB > 0.f) std::snprintf(buf, sizeof(buf), "+%.0f", (double)dB);
      else          std::snprintf(buf, sizeof(buf),  "%.0f", (double)dB);

      g.DrawText(IText(10.f, IColor(200,205,205,205), "Roboto-Regular", EAlign::Far, EVAlign::Middle),
                 buf, IRECT(mScale.R-30.f, y-7.f, mScale.R-6.f, y+7.f));
    }

    const float yPk = DBToY(mDispPeak);
    IRECT barFill(mBar.L, yPk, mBar.R, mBar.B);
    g.FillRoundRect(IColor(40, mST.barFill.R, mST.barFill.G, mST.barFill.B), mBar, 6.f);
    g.FillRoundRect(mST.barFill, barFill, 6.f);
    g.PathRoundRect(mBar.GetPadded(-1.0f), 5.f);
    g.PathStroke(IColor(110, 90, 95, 105), 1.0f);

    const float yRMS = DBToY(mDispRMS);
    g.DrawLine(mST.rmsLine, mBar.L+3.f, yRMS, mBar.R-3.f, yRMS, nullptr, 1.2f);

    // Badge numérico
    char nbuf[16];
    std::snprintf(nbuf, sizeof(nbuf), "%.1f dB", mDispPeak);
    IColor ncol = (mDispPeak>0.f) ? mST.badgeOV : mST.badgeOK;

    const float badgeH    = 18.f;
    const float badgePadX = 10.f;
    const float gapAbove  = 6.f;
    const float badgeBot  = mBody.T - gapAbove;
    const float badgeTop  = badgeBot - badgeH;
    const float badgeRight= mRECT.R - badgePadX;
    const float badgeLeft = badgeRight - 72.f;

    IRECT nb(badgeLeft, badgeTop, badgeRight, badgeBot);
    g.FillRoundRect(mST.badgeBG, nb, 4.f);
    g.DrawText(IText(11.f, ncol, "Roboto-Regular", EAlign::Center, EVAlign::Middle), nbuf, nb);

    if(mClipTimer>0.f) g.FillCircle(IColor(230,255,90,90), mBody.MW(), mBody.T-24.f, 4.5f);
  }

  void OnResize() override  { Layout(); }
  void OnRescale() override { Layout(); }

private:
  MeterStyle mST;
  float mGutter=32.f;
  IRECT mBody, mScale, mBar;
  std::array<float,10> mTicks{ {+12,+6,0,-6,-12,-18,-24,-30,-36,-42} };

  float mDispPeak=-90.f, mDispRMS=-90.f, mClipTimer=0.f;

  void Layout()
  {
    mBody = mRECT.GetPadded(-10.f);
    const float scaleL = mBody.R + 2.f;
    const float scaleR = std::min(mBody.R + mGutter, mRECT.R - 8.f);
    mScale = IRECT(scaleL, mBody.T, scaleR, mBody.B);
    const float barW = 28.f;
    mBar = IRECT(mBody.L + 10.f, mBody.T + 10.f, mBody.L + 10.f + barW, mBody.B - 10.f);
  }

  inline float ClampDB(float dB) const { return std::max(mST.dBMin, std::min(mST.dBMax, dB)); }
  inline float DBToY(float dB) const
  {
    dB = ClampDB(dB);
    const float t=(dB - mST.dBMin)/(mST.dBMax - mST.dBMin);
    return mBody.B - (mBody.B - mBody.T)*t;
  }
};

} // namespace F1UI

/*=============================  Colores + helpers básicos  =============================*/
static const IColor CLR_TEXT    = IColor(255, 30, 30, 30);
static const IColor TXT_LIGHT   = IColor(235,235,235,235);
static const IColor TXT_DIM     = IColor(200,215,215,215);
static const IColor CLR_ACCENT  = IColor(255,246,196,92);

static inline IRECT DRect(const IRECT& c, float x, float y, float w, float h){ return {c.L+x, c.T+y, c.L+x+w, c.T+y+h}; }
static inline IRECT CenterTop(const IRECT& c, float w, float h, float top){ const float xx=c.MW()-w*0.5f; return {xx,top,xx+w,top+h}; }

static inline IVStyle MakeUnifiedStyle()
{
  IVStyle s = DEFAULT_STYLE;
  s.roundness = 0.35f;
  s.frameThickness = 1.0f;
  s.drawFrame = true;
  s.drawShadows = false;
  s.labelText = IText(16.f, TXT_LIGHT, "Roboto-Regular", EAlign::Center, EVAlign::Middle);
  s.valueText = IText(14.f, TXT_DIM,   "Roboto-Regular", EAlign::Center, EVAlign::Top);

  s = s.WithColor(kBG, IColor(255, 22, 24, 27))
       .WithColor(kFG, IColor(255, 246, 196, 92))
       .WithColor(kFR, IColor(150, 255, 255, 255))
       .WithColor(kPR, IColor(255, 137, 207, 240))
       .WithColor(kHL, IColor(200, 255, 255, 255));
  return s;
}

/*=============================  Ring-buffer + SR (analizador FFT)  =============================*/
static constexpr uint32_t RB_CAP = 1u<<15;
alignas(64) static float gRB[RB_CAP];
static std::atomic<uint32_t> gRBWrite{0};
static std::atomic<float>    gSR{48000.f};

static inline void RBPush(float s)
{
  uint32_t w = gRBWrite.load(std::memory_order_relaxed);
  gRB[w & (RB_CAP-1)] = s;
  gRBWrite.store(w + 1, std::memory_order_release);
}

/*=============================  FFT radix-2 (N=1024)  =============================*/
struct Cx { float r,i; };
static inline int ilog2i(int n) { int r = 0; while ((1 << r) < n) ++r; return r; }

static inline void FFTRadix2(Cx* a, int n)
{
  int j=0;
  for (int i=1;i<n;i++) {
    int bit = n>>1;
    for (; j&bit; bit>>=1) j &= ~bit;
    j |= bit;
    if (i<j) std::swap(a[i], a[j]);
  }

  const int L = ilog2i(n);
  static int   sCachedN = 0;
  static float sWcos[32], sWsin[32];

  if (sCachedN != n) {
    for (int s=1; s<=L; ++s) {
      const int len = 1 << s;
      const float ang = -2.f * 3.14159265358979f / (float)len;
      sWcos[s] = std::cos(ang);
      sWsin[s] = std::sin(ang);
    }
    sCachedN = n;
  }

  for (int s=1; s<=L; ++s) {
    const int len = 1 << s;
    const float wlenr = sWcos[s], wleni = sWsin[s];
    for (int i=0;i<n;i+=len) {
      float wr=1.f, wi=0.f;
      const int half = len>>1;
      for (int k=0;k<half;k++) {
        const Cx u=a[i+k], v=a[i+k+half];
        const float tr = wr*v.r - wi*v.i;
        const float ti = wr*v.i + wi*v.r;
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

/*=============================  Espectro con Step() inline  =============================*/
class F6SpectrumControl final : public IControl
{
public:
  static constexpr int   N       = 1024;
  static constexpr float DB_MIN  = -72.f;
  static constexpr float DB_MAX  =   0.f;

  F6SpectrumControl(const IRECT& bounds) : IControl(bounds)
  {
    mWindow.resize(N);
    for (int n = 0; n < N; ++n)
      mWindow[n] = 0.5f * (1.f - std::cos(2.f * 3.1415926535f * n / (N - 1)));

    mTmp.resize(N);
    mSpec.resize(N/2);
    mSmooth.resize(N/2, DB_MIN);
    mBinX.resize(N/2, 0.f);

    // 4 modos: AUTO (m=0), WARM (m=1), NOISE (m=2), AIR (m=3)
    for (int m=0;m<4;++m){
      mModeSpec[m].resize(N/2);
      mModeSmooth[m].assign(N/2, DB_MIN);
    }

    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    Step(); // <- importante

    if (!mGrid || mGrid->Bounds() != mRECT) { g.StartLayer(this, mRECT); DrawGrid(g); mGrid = g.EndLayer(); }
    g.DrawLayer(mGrid);

    const IRECT plot = PlotRect();
    const float L=plot.L, T=plot.T, B=plot.B, W=plot.W();

    EnsureAxisCache((int)W);

    const int pixels = std::max(1, (int)W);
    const int stride = std::max(1, (int)mSpec.size() / pixels);

    // Relleno base (POST)
    g.PathClear();
    bool first = true;
    for (int i = 1; i < (int)mSpec.size(); i += stride)
    {
      const float x = L + W * mBinX[i];
      const float y = DBToY(mSpec[i], T, B);
      if (first) { g.PathMoveTo(x, y); first = false; }
      else       { g.PathLineTo(x, y); }
    }
    g.PathLineTo(L+W, B);
    g.PathLineTo(L,   B);
    g.PathClose();
    g.PathFill(IColor(70, 246,196,92));

    // Suavizado POST
    g.PathClear();
    first = true;
    for (int i = 1; i < (int)mSmooth.size(); i += stride)
    {
      const float x = L + W * mBinX[i];
      const float y = DBToY(mSmooth[i], T, B);
      if (first) { g.PathMoveTo(x, y); first = false; }
      else       { g.PathLineTo(x, y); }
    }
    g.PathStroke(IColor(255, 240,240,240), 1.8f);

    // Overlays por modo (AUTO/WARM/NOISE/AIR)
    const int mask = GetDelegate()->GetParam((int)kParamProfile)->Int();
    const IColor colors[4] = {
      IColor(255,246,196, 92), // AUTO
      IColor(255,255,140, 60), // WARM
      IColor(255,180,120,255), // NOISE
      IColor(255,120,210,255)  // AIR
    };

    for (int m=0; m<4; ++m)
    {
      if(!(mask & (1<<m))) continue;
      g.PathClear();
      bool firstM = true;
      for (int i = 1; i < (int)mModeSmooth[m].size(); i += stride)
      {
        const float x = L + W * mBinX[i];
        const float y = DBToY(mModeSmooth[m][i], T, B);
        if (firstM) { g.PathMoveTo(x, y); firstM = false; }
        else        { g.PathLineTo(x, y); }
      }
      g.PathStroke(colors[m], 1.9f);
    }
  }

  void OnResize() override { mGrid = nullptr; mCachedW = -1; }
  void OnRescale() override { mGrid = nullptr; mCachedW = -1; }

private:
  void Step()
  {
    const uint32_t w = gRBWrite.load(std::memory_order_acquire);
    if (w < (uint32_t)N) return;

    static float in[N];
    for (int i = 0; i < N; ++i)
      in[i] = gRB[(w - N + i) & (RB_CAP - 1)];

    // FFT sobre señal de salida
    for (int i = 0; i < N; ++i) { mTmp[i].r = in[i] * mWindow[i]; mTmp[i].i = 0.f; }
    FFTRadix2(mTmp.data(), N);

    const float k = 2.f / (float)N;
    for (int i = 0; i < N/2; ++i)
    {
      const float re = mTmp[i].r * k;
      const float im = mTmp[i].i * k;
      const float mag = std::sqrt(re*re + im*im) + 1e-12f;
      float db = 20.f * std::log10(mag);
      db = std::max(DB_MIN, std::min(DB_MAX, db));
      mSpec[i] = db;
    }

    // Suavizado base
    const float fs  = gSR.load(std::memory_order_relaxed);
    const float hop = 256.f;
    const float dt  = hop / std::max(1.f, fs);
    const float atk = std::exp(-dt * 60.f);
    const float rel = std::exp(-dt * 6.f);

    for (size_t i = 0; i < mSmooth.size(); ++i)
    {
      const float x = mSpec[i];
      const float s = (x > mSmooth[i])
        ? (atk*mSmooth[i] + (1.f-atk)*x)
        : (rel*mSmooth[i] + (1.f-rel)*x);
      mSmooth[i] = s;
    }

    // Overlays de modos
    const int mask = GetDelegate()->GetParam((int)kParamProfile)->Int();
    const double focus01 = std::clamp(GetDelegate()->GetParam((int)kParamGain)->Value()/100.0, 0.0, 1.0);

    for (int m=0; m<4; ++m)
    {
      if(!(mask & (1<<m))) continue;

      struct UIBiquad {
        double b0=1,b1=0,b2=0,a1=0,a2=0; double z1=0,z2=0;
        float process(float x){ const double y=b0*x+z1; z1=b1*x+z2-a1*y; z2=b2*x-a2*y; return (float)y; }
        void setHighPass(double fs,double fc,double Q){ const double P=3.141592653589793; const double w0=2.0*P*fc/fs,c=std::cos(w0),s=std::sin(w0); const double alpha=s/(2.0*Q),a0=1.0+alpha; b0=(1.0+c)/2.0/a0; b1=-(1.0+c)/a0; b2=(1.0+c)/2.0/a0; a1=-2.0*c/a0; a2=(1.0-alpha)/a0; }
        void setLowPass (double fs,double fc,double Q){ const double P=3.141592653589793; const double w0=2.0*P*fc/fs,c=std::cos(w0),s=std::sin(w0); const double alpha=s/(2.0*Q),a0=1.0+alpha; b0=(1.0-c)/2.0/a0; b1=(1.0-c)/a0; b2=(1.0-c)/2.0/a0; a1=-2.0*c/a0; a2=(1.0-alpha)/a0; }
        void setPeak    (double fs,double fc,double Q,double g){ const double A=std::pow(10.0,g/40.0); const double P=3.141592653589793; const double w0=2.0*P*fc/fs,c=std::cos(w0),s=std::sin(w0); const double alpha=s/(2.0*Q),a0=1.0+alpha/A; b0=(1.0+alpha*A)/a0; b1=(-2.0*c)/a0; b2=(1.0-alpha*A)/a0; a1=(-2.0*c)/a0; a2=(1.0-alpha/A)/a0; }
        void setLowShelf(double fs,double fc,double slope,double g){ const double A=std::pow(10.0,g/40.0); const double P=3.141592653589793; const double w0=2.0*P*fc/fs,c=std::cos(w0),s=std::sin(w0); const double alpha=s/2.0*std::sqrt((A+1.0/A)*(1.0/slope-1.0)+2.0); const double a0=(A+1)+(A-1)*c+2*std::sqrt(A)*alpha; b0=A*((A+1)-(A-1)*c+2*std::sqrt(A)*alpha)/a0; b1=2*A*((A-1)-(A+1)*c)/a0; b2=A*((A+1)-(A-1)*c-2*std::sqrt(A)*alpha)/a0; a1=-2*((A-1)+(A+1)*c)/a0; a2=((A+1)+(A-1)*c-2*std::sqrt(A)*alpha)/a0; }
        void setHighShelf(double fs,double fc,double slope,double g){ const double A=std::pow(10.0,g/40.0); const double P=3.141592653589793; const double w0=2.0*P*fc/fs,c=std::cos(w0),s=std::sin(w0); const double alpha=s/2.0*std::sqrt((A+1.0/A)*(1.0/slope-1.0)+2.0); const double a0=(A+1)-(A-1)*c+2*std::sqrt(A)*alpha; b0=A*((A+1)+(A-1)*c+2*std::sqrt(A)*alpha)/a0; b1=-2*A*((A-1)+(A+1)*c)/a0; b2=A*((A+1)+(A-1)*c-2*std::sqrt(A)*alpha)/a0; a1=2*((A-1)-(A+1)*c)/a0; a2=((A+1)-(A-1)*c-2*std::sqrt(A)*alpha)/a0; }
      };

      auto build = [&](int mode, double fs, std::vector<UIBiquad>& ch, double f){
        ch.clear(); UIBiquad q;
        if(mode==0){      // AUTO
          q.setHighPass(fs,80.0,0.707); ch.push_back(q);
          q.setPeak(fs,3000.0,1.0,+2.0 * f); ch.push_back(q);
          q.setHighShelf(fs,8000.0,1.0,+3.0 * f); ch.push_back(q);
        }
        else if(mode==1){ // WARM
          q.setLowShelf (fs,150.0,1.0,+4.0 * f); ch.push_back(q);
          q.setHighShelf(fs,8000.0,1.0,-1.0 * f); ch.push_back(q);
        }
        else if(mode==2){ // NOISE
          const double hp =  60.0 + (150.0 -  60.0) * f;
          const double lp = 16000.0 - (16000.0 - 12000.0) * f;
          q.setHighPass(fs,hp,0.707); ch.push_back(q);
          q.setLowPass(fs,lp,0.707); ch.push_back(q);
        }
        else if(mode==3){ // AIR
          q.setHighShelf(fs,12000.0,1.2,+4.0 * f); ch.push_back(q);
        }
      };

      std::vector<UIBiquad> chain;
      build(m, fs, chain, focus01);

      static float proc[N];
      for(int i=0;i<N;++i){ float y=in[i]; for(auto& q:chain) y=q.process(y); proc[i]=y; }

      std::vector<Cx> t(N);
      for (int i = 0; i < N; ++i) { t[i].r = proc[i] * mWindow[i]; t[i].i = 0.f; }
      FFTRadix2(t.data(), N);

      const float k2 = 2.f / (float)N;
      for (int i = 0; i < N/2; ++i)
      {
        const float re = t[i].r * k2;
        const float im = t[i].i * k2;
        const float mag = std::sqrt(re*re + im*im) + 1e-12f;
        float db = 20.f * std::log10(mag);
        db = std::max(DB_MIN, std::min(DB_MAX, db));
        mModeSpec[m][i] = db;
      }

      for (size_t i = 0; i < mModeSmooth[m].size(); ++i)
      {
        const float x = mModeSpec[m][i];
        const float s = (x > mModeSmooth[m][i])
          ? (atk*mModeSmooth[m][i] + (1.f-atk)*x)
          : (rel*mModeSmooth[m][i] + (1.f-rel)*x);
        mModeSmooth[m][i] = s;
      }
    }
  }

  static constexpr float LABEL_H = 16.f;

  inline IRECT PlotRect() const
  {
    IRECT inner = mRECT.GetPadded(-18.f);
    return IRECT(inner.L, inner.T, inner.R, inner.B - LABEL_H);
  }
  static inline float FreqToX(float f)
  {
    const float fmin=20.f, fmax=20000.f;
    f = std::max(fmin, std::min(f, fmax));
    return (std::log10(f) - std::log10(fmin)) / (std::log10(fmax) - std::log10(fmin));
  }
  static inline float DBToY(float dB, float T, float B)
  {
    float t = (dB - DB_MIN) / (DB_MAX - DB_MIN);
    return B - (B-T) * t;
  }

  void EnsureAxisCache(int)
  {
    const float fs = gSR.load(std::memory_order_relaxed);
    if (fs != mCachedSR)
    {
      for (int i = 1; i < N/2; ++i)
        mBinX[i] = FreqToX((fs * i) / (float)N);
      mCachedSR = fs;
    }
  }

  void DrawGrid(IGraphics& g)
  {
    const float RND = 18.f;
    g.FillRoundRect(IColor(255,13,15,18), mRECT, RND);
    g.PathRoundRect(mRECT, RND);
    g.PathStroke(IColor(160,40,45,55), 1.2f);

    const IRECT pr = PlotRect();

    const float dBvals[] = {0.f,-12.f,-24.f,-36.f,-48.f,-60.f};
    for (float dB : dBvals)
    {
      float y = DBToY(dB, pr.T, pr.B);
      g.DrawLine(IColor(dB==0.f ? 100 : 45, 255,255,255), pr.L, y, pr.R, y, nullptr, dB==0.f ? 1.8f : 1.f);
      char buf[16]; std::snprintf(buf, sizeof(buf), "%.0f dB", dB);
      g.DrawText(IText(11.f, TXT_DIM, "Roboto-Regular", EAlign::Near, EVAlign::Middle), buf, IRECT(pr.L+6.f, y-8.f, pr.L+60.f, y+8.f));
    }

    const float fMarks[] = {50.f,100.f,200.f,500.f,1000.f,2000.f,5000.f,10000.f,20000.f};
    for (float f : fMarks)
    {
      float x = pr.L + (pr.W() * FreqToX(f));
      g.DrawLine(IColor(30,255,255,255), x, pr.T, x, pr.B, nullptr, 1.f);

      char buf[16];
      if (f >= 1000.f) std::snprintf(buf, sizeof(buf), "%.0fk", f/1000.f);
      else std::snprintf(buf, sizeof(buf), "%.0f", f);
      g.DrawText(IText(11.f, TXT_DIM, "Roboto-Regular", EAlign::Center, EVAlign::Middle), buf, IRECT(x-18.f, pr.B+2.f, x+18.f, pr.B+LABEL_H));
    }

    g.PathRect(pr); g.PathStroke(IColor(120,255,255,255), 1.2f);
  }

  ILayerPtr mGrid;
  std::vector<float> mWindow;
  std::vector<Cx>    mTmp;
  std::vector<float> mSpec, mSmooth;
  std::array<std::vector<float>,4> mModeSpec;
  std::array<std::vector<float>,4> mModeSmooth;
  std::vector<float> mBinX;
  int   mCachedW = -1;
  float mCachedSR = -1.f;
};

/*=============================  Tabs (AUTO/WARM/NOISE/AIR)  =============================*/
class ModeTabsControl final : public IControl
{
public:
  ModeTabsControl(const IRECT& r, int paramIdx,
                  float btnW = 120.f, float btnH = 40.f, float gap = 10.f)
  : IControl(r, paramIdx), mBtnW(btnW), mBtnH(btnH), mGap(gap) {}

  void Draw(IGraphics& g) override
  {
    static const char* L[4] = {"AUTO","WARM","NOISE","AIR"};
    const int mask = GetDelegate()->GetParam(GetParamIdx())->Int();

    const float bw = std::min(mBtnW, std::max(30.f, (mRECT.W() - 3.f*mGap) / 4.f));
    const float total = 4.f*bw + 3.f*mGap;
    float x = mRECT.MW() - total*0.5f;
    const float y = mRECT.MH() - mBtnH*0.5f;

    for (int i=0;i<4;i++)
    {
      IRECT b(x, y, x + bw, y + mBtnH);
      const bool on = (mask & (1<<i)) != 0;
      const float R = 8.f;

      IPattern p = IPattern::CreateLinearGradient(b.L,b.T,b.L,b.B);
      if(on){ p.AddStop(IColor(255,245,194,26),0.f); p.AddStop(IColor(255,245,194,26),1.f); }
      else  { p.AddStop(IColor(255,64,64,64),  0.f); p.AddStop(IColor(255,44,44,44),  1.f); }

      g.PathClear(); g.PathRoundRect(b,R); g.PathFill(p);
      g.PathClear(); g.PathRoundRect(b,R); g.PathStroke(IColor(140,255,255,255),1.f);
      g.PathClear(); g.PathRoundRect(b.GetPadded(-1.f),R-1.f); g.PathStroke(IColor(45,0,0,0),1.f);

      g.DrawText(IText(18.f, IColor(255,255,255,255), "Roboto-Regular", EAlign::Center, EVAlign::Middle), L[i], b);

      if(on){
        const float cx = b.R - 12.f, cy = b.T + 12.f;
        g.FillCircle(IColor(60, 246,196,92), cx, cy, 6.f);
        g.FillCircle(IColor(255,246,196,92), cx, cy, 3.4f);
        g.PathClear(); g.PathEllipse(cx, cy, 3.4f, 3.4f);
        g.PathStroke(IColor(150,255,255,255), 1.f);
      }

      x += bw + mGap;
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override { ToggleHit(x,y); }

private:
  float mBtnW, mBtnH, mGap;

  void ToggleHit(float x, float y)
  {
    const float bw = std::min(mBtnW, std::max(30.f, (mRECT.W() - 3.f*mGap) / 4.f));
    const float total = 4.f*bw + 3.f*mGap;
    float xx = mRECT.MW() - total*0.5f;
    const float yy = mRECT.MH() - mBtnH*0.5f;

    int mask = GetDelegate()->GetParam(GetParamIdx())->Int();
    for(int i=0;i<4;i++)
    {
      IRECT b(xx, yy, xx + bw, yy + mBtnH);
      if(b.Contains(x,y))
      {
        mask ^= (1<<i);
        IParam* p = GetDelegate()->GetParam(GetParamIdx());
        GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized(mask));
        SetDirty(false);
        return;
      }
      xx += bw + mGap;
    }
  }
};

/*=============================  License Dialog - Serial Entry Control  =============================*/
class LicenseSerialEntry final : public ITextControl
{
public:
  LicenseSerialEntry(const IRECT& bounds, IPlugEffect* plugin)
  : ITextControl(bounds, "XXXX-XXXX-XXXX-XXXX", IText(16.f, IColor(120, 200, 200, 200), "Roboto-Regular", EAlign::Center, EVAlign::Middle))
  , mPlugin(plugin), mSerial("")
  {
    mIgnoreMouse = false;
  }
  
  void OnAttached() override
  {
    ITextControl::OnAttached();
    UpdateDisplay();
  }
  
  void SetSerial(const std::string& serial)
  {
    mSerial = serial;
    UpdateDisplay();
    SetDirty(false);
  }
  
  std::string GetSerial() const { return mSerial; }
  
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    // Permitir que el usuario haga clic para enfocar
    SetDirty(false);
    ITextControl::OnMouseDown(x, y, mod);
  }
  
  bool OnKeyDown(float x, float y, const IKeyPress& key) override
  {
    // Ctrl+V para pegar - usar GetUI() para obtener las modificaciones de teclado
    // Por ahora, solo manejar entrada directa de caracteres
    
    if (key.VK == kVK_BACK || key.VK == kVK_DELETE)
    {
      if (!mSerial.empty())
      {
        // Eliminar último carácter alfanumérico
        std::string clean;
        for (char c : mSerial)
          if (std::isalnum(c))
            clean += std::toupper(c);
        if (!clean.empty())
          clean.pop_back();
        mSerial = FormatSerial(clean);
        UpdateDisplay();
      }
      return true;
    }
    
    if (key.utf8[0] != '\0')
    {
      char c = key.utf8[0];
      if (std::isalnum(c))
      {
        std::string clean;
        for (char ch : mSerial)
          if (std::isalnum(ch))
            clean += std::toupper(ch);
        clean += std::toupper(c);
        mSerial = FormatSerial(clean);
        UpdateDisplay();
        return true;
      }
    }
    
    // Enter o Tab para activar
    if (key.VK == kVK_RETURN || key.VK == kVK_TAB)
    {
      if (mSerial.length() == 19 && mPlugin)
      {
        LicenseManager& lm = LicenseManager::GetInstance();
        if (lm.StoreSerial(mSerial, static_cast<Plugin*>(mPlugin)))
        {
          if (mPlugin->GetUI())
          {
            // Ocultar todos los controles del diálogo
            for (int i = 100; i <= 108; ++i)
              mPlugin->GetUI()->HideControl((int)kCtrlTagLicenseDialog + i, true);
            mPlugin->RefreshLicenseUI();
            mPlugin->GetUI()->SetAllControlsDirty();
          }
        }
      }
      return true;
    }
    
    return false;
  }
  
private:
  void UpdateDisplay()
  {
    if (mSerial.empty())
    {
      SetStr("XXXX-XXXX-XXXX-XXXX");
      mText.mTextEntryFGColor = IColor(120, 200, 200, 200);
    }
    else
    {
      SetStr(mSerial.c_str());
      mText.mTextEntryFGColor = IColor(255, 255, 255, 255);
    }
  }
  
  IPlugEffect* mPlugin;
  std::string mSerial;
};

/*=============================  Plugin  =============================*/
IPlugEffect::IPlugEffect(const iplug::InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  // Inicializar LicenseManager con ID único del plugin (hacerlo al final del constructor por seguridad)
  // Parámetros principales
  GetParam((int)kParamMix)->InitDouble("Mix", 100.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamGain)->InitDouble("Focus", 50.0, 0.0, 100.0, 0.1, "%");
  GetParam((int)kParamOutput)->InitDouble("Output", 2.0, -12.0, 12.0, 0.1, "dB");
  GetParam((int)kParamBypass)->InitBool("Bypass", false);
  
  // Profile bitmask
  GetParam((int)kParamProfile)->InitInt("Modes", 0, 0, 15);
  GetParam((int)kParamAuto)->InitBool("Auto", false);
  GetParam((int)kParamWarm)->InitBool("Warm", false);
  GetParam((int)kParamNoise)->InitBool("Noise", false);
  GetParam((int)kParamAir)->InitBool("Air", false);
  
  // HPF entrada
  GetParam((int)kParamHPFFreq)->InitDouble("HPF Freq", 80.0, 20.0, 200.0, 1.0, "Hz");
  
  // Preamp
  GetParam((int)kParamPreampDrive)->InitDouble("Preamp Drive", 0.0, 0.0, 12.0, 0.1, "dB");
  
  // De-esser
  GetParam((int)kParamDeesserAmount)->InitDouble("De-esser Amount", 0.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamDeesserFreq)->InitDouble("De-esser Freq", 7000.0, 5000.0, 9000.0, 100.0, "Hz");
  GetParam((int)kParamDeesserThreshold)->InitDouble("De-esser Threshold", -20.0, -40.0, 0.0, 1.0, "dB");
  GetParam((int)kParamDeesserRatio)->InitDouble("De-esser Ratio", 4.0, 2.0, 10.0, 0.5, ":1");
  
  // Compresor principal
  GetParam((int)kParamCompThreshold)->InitDouble("Comp Threshold", -20.0, -40.0, 0.0, 1.0, "dB");
  GetParam((int)kParamCompRatio)->InitDouble("Comp Ratio", 3.0, 1.0, 10.0, 0.1, ":1");
  GetParam((int)kParamCompAttack)->InitDouble("Comp Attack", 10.0, 0.1, 100.0, 0.1, "ms");
  GetParam((int)kParamCompRelease)->InitDouble("Comp Release", 100.0, 10.0, 500.0, 1.0, "ms");
  
  // Compresión paralela
  GetParam((int)kParamCompMix)->InitDouble("Comp Mix", 25.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamCompParaThreshold)->InitDouble("Para Comp Threshold", -25.0, -40.0, 0.0, 1.0, "dB");
  GetParam((int)kParamCompParaRatio)->InitDouble("Para Comp Ratio", 4.0, 2.0, 8.0, 0.1, ":1");
  GetParam((int)kParamCompParaHPF)->InitDouble("Para Comp HPF", 120.0, 60.0, 180.0, 1.0, "Hz");
  
  // EQ tono
  GetParam((int)kParamWarmAmount)->InitDouble("Warm Amount", 0.0, -3.0, 3.0, 0.1, "dB");
  GetParam((int)kParamAirAmount)->InitDouble("Air Amount", 0.0, 0.0, 6.0, 0.1, "dB");
  
  // Limiter / AutoGain
  GetParam((int)kParamLimiterThreshold)->InitDouble("Limiter Threshold", -0.5, -6.0, 0.0, 0.1, "dB");
  GetParam((int)kParamLimiterOn)->InitBool("Limiter On", true);
  GetParam((int)kParamAutoGainTarget)->InitDouble("AutoGain Target", -12.0, -24.0, -12.0, 0.1, "dBFS");
  GetParam((int)kParamAutoGainOn)->InitBool("AutoGain On", true);
  
  // Oversampling
  GetParam((int)kParamOS)->InitInt("OS", 1, 1, 4);

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* g)
  {
    g->AttachCornerResizer(EUIResizerMode::Size, false);
    g->EnableMouseOver(true); g->EnableTooltips(true);
   #ifndef OS_IOS
    g->AttachPopupMenuControl(DEFAULT_LABEL_TEXT);
   #endif
    g->AttachTextEntryControl();

    F1UI::EnsureRoboto(g);
    const IVStyle STYLE = MakeUnifiedStyle();

    const IRECT c  = g->GetBounds();
    const IRECT bg = c;
    g->AttachControl(new F1UI::BrushedPanel(bg));

    // CABECERA
    const float headerH = 60.f;
    const IRECT rHeader(bg.L + 18.f, bg.T + 12.f,
                        bg.R - 18.f, bg.T + 12.f + headerH);

    g->AttachControl(new F1UI::HeaderBarControl(rHeader));

    const float leftPad  = 26.f;
    const float rightPad = 26.f;

    // Marca izquierda
    g->AttachControl(new ITextControl(
      IRECT(rHeader.L + leftPad, rHeader.T + 10.f,
            rHeader.L + leftPad + 260.f, rHeader.T + 32.f),
      "FUTURE ONE PLUGINS",
      IText(16.f, CLR_TEXT, "Roboto-Regular", EAlign::Near, EVAlign::Middle)));

    // Nombre plugin derecha
    g->AttachControl(new ITextControl(
      IRECT(rHeader.R - rightPad - 220.f, rHeader.T + 6.f,
            rHeader.R - rightPad,          rHeader.T + 34.f),
      "AUTO MIC RACK",
      IText(24.f, CLR_ACCENT, "Roboto-Regular", EAlign::Far, EVAlign::Middle)));

    g->AttachControl(new ITextControl(
      IRECT(rHeader.R - rightPad - 220.f, rHeader.T + 30.f,
            rHeader.R - rightPad,          rHeader.T + 52.f),
      "AUTO VOICE STRIP",
      IText(11.f, CLR_TEXT, "Roboto-Regular", EAlign::Far, EVAlign::Middle)));

    // Espectro + Medidor (bajado respecto a la cabecera)
    const float kSpecSideMargin = 24.f;
    const float kSpecTop        = rHeader.B + 16.f;
    const float kSpecH          = 222.f;

    const float kMeterTotalW    = 76.f;
    const float kGapSpecMeter   = 10.f;
    const float kRightMargin    = 24.f;

    const float specLeft  = bg.L + kSpecSideMargin;
    const float specRight = bg.R - kRightMargin - kMeterTotalW - kGapSpecMeter;
    const IRECT rSpec( specLeft, kSpecTop, specRight, kSpecTop + kSpecH );

    const IRECT rMeter( specRight + kGapSpecMeter, rSpec.T,
                        specRight + kGapSpecMeter + kMeterTotalW, rSpec.B );

    g->AttachControl(new F6SpectrumControl(rSpec), (int)kTagPlot);
    g->AttachControl(new F1UI::PostMeterControl(rMeter), (int)kCtrlTagMeter);

    // KNOB principal
    const float tabsH=60.f, bottom=24.f, gapAboveTabs=20.f;
    const float bigW=201.6f*0.80f, bigH=194.0f*0.80f;
    float bigTop = bg.B - bottom - tabsH - gapAboveTabs - bigH;
    const float focusCenterX = bg.MW();
    const IRECT rFocus(focusCenterX - bigW*0.5f, bigTop, 
                       focusCenterX + bigW*0.5f, bigTop + bigH);

    g->AttachControl(new F1UI::FlatPointerKnob(rFocus, (int)kParamGain, -225.f, 45.f));
    g->AttachControl(new ITextControl(
      IRECT(rFocus.L, rFocus.T-32.f, rFocus.R, rFocus.T-14.f),
      "MIC RACK",
      IText(26.f, CLR_TEXT, "Roboto-Regular", EAlign::Center)));

    g->AttachControl(new ICaptionControl(
      IRECT(rFocus.L, rFocus.B+6.f, rFocus.R, rFocus.B+26.f),
      (int)kParamGain,
      IText(14.f, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));

    // MIX
    const float mixW=109.8f, mixH=104.4f;
    const float mixY=rFocus.MH()-mixH*0.5f;
    const IRECT rMix = {bg.L+58.f, mixY, bg.L+58.f+mixW, mixY+mixH};

    g->AttachControl(new F1UI::FlatPointerKnob(rMix, (int)kParamMix, -240.f, 30.f));
    g->AttachControl(new ITextControl(IRECT(rMix.L, rMix.T-22.f, rMix.R, rMix.T-4.f),
                                      "MIX", IText(16.f, CLR_TEXT, "Roboto-Regular", EAlign::Center)));
    g->AttachControl(new ICaptionControl(
      IRECT(rMix.L, rMix.B+4.f, rMix.R, rMix.B+26.f),
      (int)kParamMix,
      IText(14.f, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));

    // GAIN pequeño
    const float gainW = 76.f, gainH = 76.f;
    const float gainLeftBase = std::min(rFocus.R + 32.f, bg.R - 24.f - gainW);
    const float gainLeft = gainLeftBase + 20.f;
    const float gainTop  = rFocus.MH() - gainH*0.5f + 0.f;
    const IRECT rGain(gainLeft, gainTop, gainLeft + gainW, gainTop + gainH);

    g->AttachControl(new F1UI::FlatPointerKnob(rGain, (int)kParamOutput, -225.f, 45.f));
    g->AttachControl(new ITextControl(
      IRECT(rGain.L, rGain.T-20.f, rGain.R, rGain.T-2.f),
      "GAIN",
      IText(16.f, CLR_TEXT, "Roboto-Regular", EAlign::Center)));
    g->AttachControl(new ICaptionControl(
      IRECT(rGain.L, rGain.B+4.f, rGain.R, rGain.B+24.f),
      (int)kParamOutput,
      IText(13.f, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));

    // BYPASS pill
    const float pillBaseW = 120.f, pillBaseH = 38.f;
    const float pillScale = 2.f/3.f;
    const float pillWsmall = pillBaseW * pillScale;
    const float pillHsmall = pillBaseH * pillScale;

    const float bypassLeft = gainLeft + (gainW - pillWsmall)*0.5f;
    const float bypassTop  = gainTop + gainH + 50.f;

    const IRECT rBypass(bypassLeft, bypassTop, bypassLeft + pillWsmall, bypassTop + pillHsmall);

    g->AttachControl(new F1UI::PillToggleControl(rBypass,
                                                 (int)kParamBypass, "BYPASS"));

    // Tabs modos
    const IRECT tabsRect(bg.L + 24.f, bg.B - 4.f - tabsH, bg.R - 24.f, bg.B - 4.f);
    g->AttachControl(new ModeTabsControl(tabsRect, (int) kParamProfile, 120.f, 40.f, 10.f));
    
    // ===== License Dialog - New Implementation from Scratch =====
    // Crear el diálogo DESPUÉS de todos los otros controles para que esté encima (z-order más alto)
    const IRECT dialogBounds = g->GetBounds();
    const IRECT panelR = dialogBounds.GetCentredInside(420.f, 280.f);
    
    // Fondo oscuro semi-transparente
    auto* dimBG = new IPanelControl(dialogBounds, IColor(220, 0, 0, 0));
    dimBG->Hide(true); // Oculto inicialmente
    g->AttachControl(dimBG, (int)kCtrlTagLicenseDialog + 100);
    
    // Panel central del diálogo
    auto* panel = new IPanelControl(panelR, IColor(255, 35, 38, 45));
    panel->Hide(true); // Oculto inicialmente
    g->AttachControl(panel, (int)kCtrlTagLicenseDialog + 1);
    
    // Título
    const IRECT titleR = panelR.GetFromTop(50.f).GetPadded(-20.f);
    auto* title = new ITextControl(titleR, "LICENSE REQUIRED",
                                    IText(24.f, IColor(255, 246, 196, 92), "Roboto-Regular", EAlign::Center, EVAlign::Middle));
    title->Hide(true);
    g->AttachControl(title, (int)kCtrlTagLicenseDialog + 2);
    
    // Mensaje
    const IRECT msgR = IRECT(panelR.L + 20.f, titleR.B + 15.f, panelR.R - 20.f, titleR.B + 60.f);
    auto* msg = new ITextControl(msgR, "Please enter your serial number or click DEMO to continue",
                                  IText(14.f, IColor(240, 235, 235, 235), "Roboto-Regular", EAlign::Center, EVAlign::Middle));
    msg->Hide(true);
    g->AttachControl(msg, (int)kCtrlTagLicenseDialog + 3);
    
    // Campo de entrada del serial (visual)
    const IRECT serialR = IRECT(panelR.L + 30.f, msgR.B + 20.f, panelR.R - 130.f, msgR.B + 55.f);
    auto* serialBox = new IPanelControl(serialR, IColor(255, 18, 20, 24));
    serialBox->Hide(true);
    g->AttachControl(serialBox, (int)kCtrlTagLicenseDialog + 4);
    
    // Control de entrada de serial (visible pero funcional)
    LicenseSerialEntry* serialEntry = new LicenseSerialEntry(serialR, this);
    serialEntry->Hide(true);
    g->AttachControl(serialEntry, (int)kCtrlTagLicenseDialog + 5);
    
    // Botón PASTE (a la derecha del campo de entrada)
    const IRECT pasteR = IRECT(serialR.R + 10.f, serialR.T, panelR.R - 30.f, serialR.B);
    auto onPaste = [=, this](IControl*)
    {
      std::string clip = GetClipboardText();
      if (serialEntry)
      {
        std::string formatted = FormatSerial(clip);
        serialEntry->SetSerial(formatted);
        if (GetUI()) GetUI()->SetAllControlsDirty();
      }
    };
    auto* pasteBtn = new IVButtonControl(pasteR, onPaste, "PASTE");
    pasteBtn->Hide(true);
    g->AttachControl(pasteBtn, (int)kCtrlTagLicenseDialog + 6);
    
    // Botones DEMO y ACTIVATE
    const IRECT btnArea = IRECT(panelR.L + 20.f, panelR.B - 55.f, panelR.R - 20.f, panelR.B - 15.f);
    const float btnW = (btnArea.W() - 15.f) / 2.f;
    
    // Botón DEMO
    const IRECT demoR = IRECT(btnArea.L, btnArea.T, btnArea.L + btnW, btnArea.B);
    auto onDemo = [=, this](IControl*)
    {
      LicenseManager& lm = LicenseManager::GetInstance();
      lm.SetDemoMode(true);
      if (GetUI())
      {
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 100, true); // dimBG
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 1, true);   // panel
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 2, true);   // title
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 3, true);   // msg
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 4, true);   // serialBox
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 5, true);   // serialEntry
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 6, true);   // pasteBtn
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 7, true);   // demoBtn
        GetUI()->HideControl((int)kCtrlTagLicenseDialog + 8, true);   // actBtn
        RefreshLicenseUI();
        GetUI()->SetAllControlsDirty();
      }
    };
    auto* demoBtn = new IVButtonControl(demoR, onDemo, "DEMO");
    demoBtn->Hide(true);
    g->AttachControl(demoBtn, (int)kCtrlTagLicenseDialog + 7);
    
    // Botón ACTIVATE
    const IRECT actR = IRECT(btnArea.R - btnW, btnArea.T, btnArea.R, btnArea.B);
    auto onActivate = [=, this](IControl*)
    {
      if (serialEntry)
      {
        std::string serial = serialEntry->GetSerial();
        if (serial.length() == 19)
        {
          LicenseManager& lm = LicenseManager::GetInstance();
          if (lm.StoreSerial(serial, static_cast<Plugin*>(this)))
          {
            // Serial válido - ocultar diálogo
            if (GetUI())
            {
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 100, true); // dimBG
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 1, true);   // panel
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 2, true);   // title
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 3, true);   // msg
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 4, true);   // serialBox
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 5, true);   // serialEntry
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 6, true);   // pasteBtn
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 7, true);   // demoBtn
              GetUI()->HideControl((int)kCtrlTagLicenseDialog + 8, true);   // actBtn
              RefreshLicenseUI();
              GetUI()->SetAllControlsDirty();
            }
          }
        }
      }
    };
    auto* actBtn = new IVButtonControl(actR, onActivate, "ACTIVATE");
    actBtn->Hide(true);
    g->AttachControl(actBtn, (int)kCtrlTagLicenseDialog + 8);
  };
#endif // IPLUG_EDITOR
}

/*=============================  UI Lifecycle  =============================*/
#if IPLUG_EDITOR
void IPlugEffect::OnUIOpen()
{
  Plugin::OnUIOpen();
  
  // Inicializar LicenseManager solo cuando se abre la UI (más seguro)
  LicenseManager& lm = LicenseManager::GetInstance();
  lm.Initialize(PLUGIN_LICENSE_ID);
  lm.LoadSerial(static_cast<Plugin*>(this));
  
  // Only show dialog if not licensed AND not in demo mode
  if (!lm.IsLicensed() && !lm.IsDemoMode())
  {
    if (GetUI())
    {
      // Mostrar todos los controles del diálogo de licencia
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 100, false); // dimBG
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 1, false);   // panel
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 2, false);   // title
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 3, false);   // msg
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 4, false);   // serialBox
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 5, false);   // serialEntry
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 6, false);   // pasteBtn
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 7, false);   // demoBtn
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 8, false);   // actBtn
      GetUI()->SetAllControlsDirty();
    }
  }
  
  RefreshLicenseUI();
}

void IPlugEffect::RefreshLicenseUI()
{
  // Actualizar UI según estado de licencia si es necesario
  LicenseManager& lm = LicenseManager::GetInstance();
  if (GetUI())
  {
    // Ocultar todos los controles del diálogo si está licenciado O en modo demo
    if (lm.IsLicensed() || lm.IsDemoMode())
    {
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 100, true); // dimBG
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 1, true);   // panel
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 2, true);   // title
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 3, true);   // msg
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 4, true);   // serialBox
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 5, true);   // serialEntry
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 6, true);   // pasteBtn
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 7, true);   // demoBtn
      GetUI()->HideControl((int)kCtrlTagLicenseDialog + 8, true);   // actBtn
    }
    GetUI()->SetAllControlsDirty();
  }
}
#endif // IPLUG_EDITOR

/*--- OnIdle: espectro + medidor + auto knob ---*/
void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  if (GetUI())
  {
    if (auto* c = GetUI()->GetControlWithTag((int)kTagPlot))
      c->SetDirty(false);

    if (auto* cM = GetUI()->GetControlWithTag((int)kCtrlTagMeter))
    {
      if (auto* m = dynamic_cast<F1UI::PostMeterControl*>(cM))
      {
        m->DecayClip(1.f/float(PLUG_FPS));
        m->SetPeakRMS(gUIPeakDB.load(std::memory_order_relaxed),
                      gUIRMSDB.load(std::memory_order_relaxed),
                      gUIClip.exchange(false, std::memory_order_relaxed));
      }
    }
  }

  // AUTO ajusta FOCUS y MIX según RMS cuando AUTO (bit0) está activo
  {
    const int  pmask  = GetParam((int) kParamProfile)->Int();
    const bool bypass = GetParam((int) kParamBypass)->Bool();
    const bool autoOn = ((pmask & 0x1) != 0) && !bypass;

#if IPLUG_EDITOR
    if (GetUI() && autoOn)
    {
      const float rmsDB = gUIRMSDB.load(std::memory_order_relaxed);

      const double targetRMS = GetParam((int)kParamAutoGainTarget)->Value();
      double delta = targetRMS - (double)rmsDB;
      if (delta >  12.0) delta =  12.0;
      if (delta < -12.0) delta = -12.0;

      const double focusTargetPct = std::clamp(50.0 + delta * 2.0, 0.0, 100.0);
      IParam* pFocus = GetParam((int)kParamGain);
      const double focusNormT = pFocus->ToNormalized(focusTargetPct);

      const double a = 0.20;
      if (sAutoFocusNorm < 0.0) sAutoFocusNorm = focusNormT;
      sAutoFocusNorm = sAutoFocusNorm + a * (focusNormT - sAutoFocusNorm);
      SendParameterValueFromUI((int)kParamGain, sAutoFocusNorm);

      const double mixTargetPct = std::clamp(80.0 + delta * 1.5, 0.0, 100.0);
      IParam* pMix = GetParam((int)kParamMix);
      const double mixNormT = pMix->ToNormalized(mixTargetPct);

      if (sAutoMixNorm < 0.0) sAutoMixNorm = mixNormT;
      sAutoMixNorm = sAutoMixNorm + a * (mixNormT - sAutoMixNorm);
      SendParameterValueFromUI((int)kParamMix, sAutoMixNorm);
    }
    else
    {
      sAutoFocusNorm = -1.0;
      sAutoMixNorm   = -1.0;
    }
#else
    (void) autoOn;
#endif
  }
#endif // IPLUG_EDITOR
}

/*=============================  DSP "Mic Rack" con bitmask =============================*/
#if IPLUG_DSP

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_PI_2
#define M_PI_2 1.57079632679489661923
#endif

// RBJ biquad
struct Biquad
{
  double b0=1., b1=0., b2=0., a1=0., a2=0.;
  double z1L=0., z2L=0., z1R=0., z2R=0.;

  inline void reset() { z1L=z2L=z1R=z2R=0.; }

  inline void setHighPass(double fs, double fc, double Q)
  {
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q);
    const double a0 = 1.0 + alpha;
    b0 =  (1.0 + c)/2.0 / a0;  b1 = -(1.0 + c)     / a0;  b2 =  (1.0 + c)/2.0 / a0;
    a1 =  -2.0*c        / a0;  a2 =   (1.0 - alpha)/ a0;
  }

  inline void setLowPass(double fs, double fc, double Q)
  {
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q);
    const double a0 = 1.0 + alpha;
    b0 = (1.0 - c)/2.0 / a0;  b1 =  1.0 - c     / a0;  b2 = (1.0 - c)/2.0 / a0;
    a1 = -2.0*c       / a0;   a2 = (1.0 - alpha)/ a0;
  }

  inline void setPeak(double fs, double fc, double Q, double gainDB)
  {
    const double A = std::pow(10.0, gainDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q);
    const double a0 = 1.0 + alpha/A;
    b0 = (1.0 + alpha*A) / a0;  b1 = (-2.0*c)        / a0;  b2 = (1.0 - alpha*A) / a0;
    a1 = (-2.0*c)        / a0;  a2 = (1.0 - alpha/A) / a0;
  }

  inline void setLowShelf(double fs, double fc, double slope, double gainDB)
  {
    const double A = std::pow(10.0, gainDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/2.0 * std::sqrt((A + 1.0/A) * (1.0/slope - 1.0) + 2.0);
    const double a0 = (A+1) + (A-1)*c + 2*std::sqrt(A)*alpha;
    b0 =  A * ((A+1) - (A-1)*c + 2*std::sqrt(A)*alpha) / a0;
    b1 =  2*A * ((A-1) - (A+1)*c) / a0;
    b2 =  A * ((A+1) - (A-1)*c - 2*std::sqrt(A)*alpha) / a0;
    a1 = -2 * ((A-1) + (A+1)*c) / a0;
    a2 = ((A+1) + (A-1)*c - 2*std::sqrt(A)*alpha) / a0;
  }

  inline void setHighShelf(double fs, double fc, double slope, double gainDB)
  {
    const double A = std::pow(10.0, gainDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/2.0 * std::sqrt((A + 1.0/A) * (1.0/slope - 1.0) + 2.0);
    const double a0 = (A+1) - (A-1)*c + 2*std::sqrt(A)*alpha;
    b0 =  A * ((A+1) + (A-1)*c + 2*std::sqrt(A)*alpha) / a0;
    b1 = -2*A * ((A-1) + (A+1)*c) / a0;
    b2 =  A * ((A+1) + (A-1)*c - 2*std::sqrt(A)*alpha) / a0;
    a1 =  2 * ((A-1) - (A+1)*c) / a0;
    a2 = ((A+1) - (A-1)*c - 2*std::sqrt(A)*alpha) / a0;
  }

  inline float processL(float x)
  {
    const double y = b0*x + z1L; z1L = b1*x + z2L - a1*y; z2L = b2*x - a2*y; return (float) y;
  }
  inline float processR(float x)
  {
    const double y = b0*x + z1R; z1R = b1*x + z2R - a1*y; z2R = b2*x - a2*y; return (float) y;
  }
};

// Cadena Mic Rack
struct MicRackChain
{
  enum { kMaxStages = 12 };
  Biquad st[kMaxStages];
  int    nStages   = 0;
  int    lastMask  = -1;
  double lastSR    = 0.0;
  double lastFocus = -1.0;

  void update(double fs, int mask, double focus01)
  {
    if (fs == lastSR && mask == lastMask && focus01 == lastFocus) return;
    lastSR = fs; lastMask = mask; lastFocus = focus01;

    for (int i=0;i<kMaxStages;i++){ st[i].reset(); st[i].b0=1.; st[i].b1=st[i].b2=st[i].a1=st[i].a2=0.; }
    nStages = 0;

    auto addAUTO = [&](){
      const double f = focus01;
      st[nStages++].setHighPass (fs,   80.0, 0.707);
      st[nStages++].setPeak     (fs, 3000.0, 1.0, +2.0 * f);
      st[nStages++].setHighShelf(fs, 8000.0, 1.0, +3.0 * f);
    };
    auto addWARM = [&](){
      const double f = focus01;
      st[nStages++].setLowShelf (fs, 150.0, 1.0, +4.0 * f);
      st[nStages++].setHighShelf(fs, 8000.0, 1.0, -1.0 * f);
    };
    auto addNOISE = [&](){
      const double f = focus01;
      const double hp =  60.0 + (150.0 -  60.0) * f;
      const double lp = 16000.0 - (16000.0 - 12000.0) * f;
      st[nStages++].setHighPass (fs,  hp, 0.707);
      st[nStages++].setLowPass  (fs,  lp, 0.707);
    };
    auto addAIR = [&](){
      const double f = focus01;
      st[nStages++].setHighShelf(fs, 12000.0, 1.0, +6.0 * f);
    };

    if (mask & 0x1) addAUTO();
    if (mask & 0x2) addWARM();
    if (mask & 0x4) addNOISE();
    if (mask & 0x8) addAIR();
  }

  inline void process(float& L, float& R)
  {
    for (int i=0;i<nStages;i++){ L = st[i].processL(L); R = st[i].processR(R); }
  }
};

static MicRackChain gChain;

void IPlugEffect::OnReset()
{
  Plugin::OnReset();
  gChain.lastSR   = 0.0;
  gChain.lastMask = -1;
  gChain.lastFocus= -1.0;

  gUIPeakDB.store(-90.f, std::memory_order_relaxed);
  gUIRMSDB.store(-90.f, std::memory_order_relaxed);
  gUIClip.store(false,   std::memory_order_relaxed);
}

void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  // El plugin siempre procesa audio normalmente
  // El sistema de licencia solo muestra el diálogo en la UI
  // Esto permite que la DAW cargue el plugin sin problemas
  
  const double fs = GetSampleRate();
  gSR.store((float)fs, std::memory_order_relaxed);

  const double focus01 = std::clamp(GetParam((int)kParamGain)->Value() / 100.0, 0.0, 1.0);
  const double mix01   = GetParam((int)kParamMix)->Value() / 100.0;
  const bool   bypass  = GetParam((int)kParamBypass)->Bool();
  const int    mask    = GetParam((int)kParamProfile)->Int();
  const double outDB   = GetParam((int)kParamOutput)->Value();
  const float  outLin  = (float) iplug::DBToAmp(outDB);

  gChain.update(fs, mask, focus01);

  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();

  float  peakAbs = 0.f;
  double sumSq   = 0.0;
  int    count   = 0;
  bool   clipped = false;

  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn>0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn>1 ? (float)inputs[1][s] : inL);

    float dryL = inL, dryR = inR;
    float wetL = inL, wetR = inR;

    if (!bypass && gChain.nStages > 0)
    {
      gChain.process(wetL, wetR);

      const float t = (float)mix01;
      const float cs = std::cos((float)M_PI_2 * (1.f - t));
      const float sn = std::sin((float)M_PI_2 * t);
      wetL = cs * dryL + sn * wetL;
      wetR = cs * dryR + sn * wetR;
    }
    else
    {
      wetL = dryL; wetR = dryR;
    }

    wetL *= outLin;
    wetR *= outLin;

    if (nOut>0) outputs[0][s] = wetL;
    if (nOut>1) outputs[1][s] = wetR;

    const float an = (nOut>1 ? 0.5f*(wetL + wetR) : wetL);
    RBPush(an);

    const float aL = std::fabs(wetL);
    const float aR = (nOut>1 ? std::fabs(wetR) : aL);
    peakAbs = std::max(peakAbs, std::max(aL, aR));
    sumSq  += (double)aL*(double)aL + (double)aR*(double)aR;
    count  += (nOut>1 ? 2 : 1);
    if (aL >= 0.999f || aR >= 0.999f) clipped = true;
  }

  const float eps  = 1e-12f;
  const float pkDB = 20.f * std::log10(std::max(peakAbs, eps));
  const float rms  = (count>0) ? std::sqrt((float)(sumSq / (double)count)) : 0.f;
  const float rmsDB= 20.f * std::log10(std::max(rms, eps));

  gUIPeakDB.store(pkDB,  std::memory_order_relaxed);
  gUIRMSDB.store(rmsDB,  std::memory_order_relaxed);
  if (clipped) gUIClip.store(true, std::memory_order_relaxed);
}
#endif // IPLUG_DSP
