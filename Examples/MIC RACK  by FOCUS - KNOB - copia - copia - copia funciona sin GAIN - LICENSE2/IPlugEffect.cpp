#include "IPlugEffect.h"
#include "config.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"
#include "LicenseManager.h" // solo header; el .cpp debe compilarse como unidad aparte

#include <cmath>
#include <algorithm>
#include <atomic>
#include <vector>
#include <array>
#include <cstdio>
#include <string>
#include <cstring>
#include <cctype>
#include <sstream>
#include <iostream>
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

/*============================= Helpers =============================*/
static inline double ClampDouble(double v, double lo, double hi)
{
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

static inline float ClampFloat(float v, float lo, float hi)
{
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

/*============================= Tags UI / Medidor =============================*/
// Valores que pintará el medidor en UI
std::atomic<float> gUIPeakDB{-90.f}, gUIRMSDB{-90.f};
std::atomic<bool>  gUIClip{false};

// Norms de AUTO que calcula el DSP (0..1) y publica para que UI anime knobs
static std::atomic<float> gAutoFocusNorm{-1.f};
static std::atomic<float> gAutoMixNorm{-1.f};

/*=============================  F1UI: Style + Background  =============================*/
namespace F1UI {

inline void EnsureRoboto(IGraphics* g)
{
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

// Panel satinado cacheado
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

    gg.FillRect(IColor(26,0,0,0), r.GetPadded(10.f));
    gg.FillRect(IColor(20,0,0,0), r.GetPadded(6.f));

    IPattern sat = IPattern::CreateLinearGradient(r.MW(), r.T, r.MW(), r.B);
    sat.AddStop(IColor(255,255,255,255), 0.0f);
    sat.AddStop(IColor(255,248,250,253), 0.45f);
    sat.AddStop(IColor(255,242,245,248), 1.0f);

    gg.PathClear(); gg.PathRect(r); gg.PathFill(sat);
    gg.PathClear(); gg.PathRect(r); gg.PathStroke(IColor(120,255,255,255),1.4f);
    gg.PathClear(); gg.PathRect(r.GetPadded(-0.8f)); gg.PathStroke(IColor(90,190,195,205),1.2f);

    IRECT rs(r.L+6, r.T+6, r.R-6, r.T+6+std::min(32.f, r.H()*0.18f));
    IPattern sh=IPattern::CreateLinearGradient(rs.MW(), rs.T, rs.MW(), rs.B);
    sh.AddStop(IColor(80,255,255,255),0.0f); sh.AddStop(IColor(0,255,255,255),1.0f);
    gg.PathClear(); gg.PathRect(rs); gg.PathFill(sh);

    IRECT fr=r.GetPadded(-10.f);
    gg.PathClear(); gg.PathRect(fr); gg.PathStroke(IColor(80,220,224,230),1.0f);
  }
};

// Header simple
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

    g.DrawLine(IColor(70,160,170,180), b.L+10.f, b.B-1.0f, b.R-10.f, b.B-1.0f, nullptr, 1.0f);
  }
};

/*=============================  FlatPointerKnob =============================*/
struct FlatKnobStyle {
  IColor rim     = IColor(255, 10,12,14);
  IColor faceTop = IColor(255, 64,68,72);
  IColor faceBot = IColor(255, 32,34,38);
  IColor mark    = IColor(255,240,188,36);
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
    using namespace igraphics;
    
    // Centro y radio del knob
    const float r = std::min(mRECT.W(), mRECT.H()) * 0.5f;
    const float cx = mRECT.MW();
    const float cy = mRECT.MH();

    // ===== 0) FONDO / ANILLO BASE =====
    // Anillo exterior (rim)
    IColor rimColor(255, 10, 12, 14); // gris oscuro
    IColor faceTop(255, 64, 68, 72); // gradiente arriba
    IColor faceBot(255, 32, 34, 38); // gradiente abajo

    g.FillCircle(rimColor, cx, cy, r);

    // Cara del knob con gradiente
    IPattern face = IPattern::CreateLinearGradient(
      cx, cy - r * 0.9f,
      cx, cy + r * 0.9f
    );
    face.AddStop(faceTop, 0.0f);
    face.AddStop(faceBot, 1.0f);

    const float faceFrac = 0.94f; // tamaño del disco interior
    g.PathClear();
    g.PathCircle(cx, cy, r * faceFrac);
    g.PathFill(face);

    // ===== 1) CALCULAR ÁNGULO DE LA AGUJA =====
    const float startDeg = mStart; // p. ej. -225.f
    const float endDeg = mEnd; // p. ej. 45.f
    const float kPI = 3.14159265358979323846f;
    const float ang = (startDeg * kPI / 180.f) + (float)GetValue() * ((endDeg - startDeg) * kPI / 180.f);

    // Radio interior y exterior de la aguja
    const float innerFrac = 0.24f; // punto donde empieza la aguja
    const float outerFrac = 0.965f; // hasta casi el borde
    const float r1 = r * innerFrac;
    const float r2 = r * outerFrac;
    const float x1 = cx + r1 * std::cos(ang);
    const float y1 = cy + r1 * std::sin(ang);
    const float x2 = cx + r2 * std::cos(ang);
    const float y2 = cy + r2 * std::sin(ang);

    IStrokeOptions so;
    so.mCapOption = ELineCap::Round;
    IColor markColor(255, 0xFF, 0xC5, 0x3D); // ámbar
    IColor haloColor(30, 255, 255, 255); // halo blanquito
    const float markThk = 4.0f;

    // ===== 2) HALO DE LA AGUJA (debajo de la aguja real) =====
    g.PathClear();
    g.PathMoveTo(x1, y1);
    g.PathLineTo(x2, y2);
    g.PathStroke(haloColor, markThk + 1.0f, so, nullptr);

    // ===== 3) AGUJA PRINCIPAL =====
    g.PathClear();
    g.PathMoveTo(x1, y1);
    g.PathLineTo(x2, y2);
    g.PathStroke(markColor, markThk, so, nullptr);

    // ===== 4) PUNTO FINAL (en vez de círculo grande encima) =====
    IColor tipColor(255, 255, 255, 255);
    g.FillCircle(tipColor, x2, y2, 2.0f);

    // ===== 5) PEQUEÑO CONTORNO DEL DISCO (detalle bonito) =====
    g.PathClear();
    g.PathCircle(cx, cy, r * faceFrac);
    g.PathStroke(IColor(50, 0, 0, 0), r * 0.02f);
  }

private:
  float mStart, mEnd; FlatKnobStyle mSt;
};

/*=============================  PillToggle =============================*/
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

/*=============================  PostMeter =============================*/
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

/*=============================  Colores + estilo =============================*/
static const IColor CLR_TEXT    = IColor(255, 30, 30, 30);
static const IColor TXT_LIGHT   = IColor(235,235,235,235);
static const IColor TXT_DIM     = IColor(200,215,215,215);
static const IColor CLR_ACCENT  = IColor(255,246,196,92);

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

/*=============================  Ring-buffer para espectro =============================*/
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

/*=============================  FFT radix-2 =============================*/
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

/*=============================  Control Espectro =============================*/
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

    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    Step();

    if (!mGrid || mGrid->Bounds() != mRECT) { g.StartLayer(this, mRECT); DrawGrid(g); mGrid = g.EndLayer(); }
    g.DrawLayer(mGrid);

    const IRECT plot = PlotRect();
    const float L=plot.L, T=plot.T, B=plot.B, W=plot.W();

    EnsureAxisCache();

    const int pixels = std::max(1, (int)W);
    const int stride = std::max(1, (int)mSpec.size() / pixels);

    // relleno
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

    // suavizado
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
  }

  void OnResize() override  { mGrid = nullptr; }
  void OnRescale() override { mGrid = nullptr; }

private:
  void Step()
  {
    const uint32_t w = gRBWrite.load(std::memory_order_acquire);
    if (w < (uint32_t)N) return;

    static float in[N];
    for (int i = 0; i < N; ++i)
      in[i] = gRB[(w - N + i) & (RB_CAP - 1)];

    // FFT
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

    // suavizado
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

  void EnsureAxisCache()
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
  std::vector<float> mSpec, mSmooth, mBinX;
  float mCachedSR = -1.f;
};

/*=============================  Tabs modos (bitmask) =============================*/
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

  void OnMouseDown(float x, float y, const IMouseMod&) override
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

private:
  float mBtnW, mBtnH, mGap;
};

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

  WinHttpScopedHandle session(WinHttpOpen(L"FutureOne MicRack/1.0",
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
} // namespace

/*=============================  JSON Parsing helpers  =============================*/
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

/*=============================  License API Response  =============================*/
struct MicRackLicenseResponse
{
  bool requestSucceeded = false;
  bool ok = false;
  bool activated = false;
  std::string status;
  std::string serial;
  std::string email;
  std::string product = "MICRACK";
  DWORD httpStatus = 0;
  std::string rawResponse;
  std::string error;

  bool loginRequired = false;
  std::string loginUrl;
};

static void FO_DebugLog(const std::string& text);

static MicRackLicenseResponse MIC_RACK_CheckLicense(const std::string& serial, const std::string& email)
{
  MicRackLicenseResponse result;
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
  {
    FO_DebugLog("License: valid (online activation), status=" + result.status);
  }
  else if (!result.ok && result.error.empty())
    result.error = "License server rejected the request";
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
  std::string line = "[MIC_RACK] " + text + "\n";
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
    std::string dir = std::string(appDataPath) + "\\FutureOne\\MicRack";
    CreateDirectoryA((std::string(appDataPath) + "\\FutureOne").c_str(), nullptr);
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir + "\\activation_log.txt";
  }
  return "activation_log.txt";
#else
  const char* home = getenv("HOME");
  if (home)
    return std::string(home) + "/.config/FutureOne/MicRack/activation_log.txt";
  return "activation_log.txt";
#endif
}

static void FO_WriteActivationLog(const MicRackLicenseResponse& response, bool offline)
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

/*=============================  License Overlay y Dialog =============================*/
class LicenseDialogOverlay final : public IControl
{
public:
  LicenseDialogOverlay(const IRECT& bounds) : IControl(bounds) { SetIgnoreMouse(true); }
  bool IsHit(float, float) const override { return false; }
  void Draw(IGraphics& g) override { if (mVisible) g.FillRect(IColor(180, 0, 0, 0), mRECT); }
  void SetVisible(bool v) { mVisible = v; SetDirty(true); }
private:
  bool mVisible = false;
};

class LicenseDialogControl final : public IControl
{
public:
  LicenseDialogControl(const IRECT& bounds, int tag) : IControl(bounds, kNoParameter)
  {
    mEmailInput.clear();
    mSerialInput.clear();
    mSerialInput.reserve(64);
    mMessage[0] = '\0';
    mVisible = false;
    mActivateClicked = false;
    SetIgnoreMouse(false);
  }

  bool IsHit(float x, float y) const override { return mVisible && mRECT.Contains(x, y); }

  void Draw(IGraphics& g) override
  {
    if (!mVisible) return;
    const float R = 12.f;
    const IColor bgCol(240, 20, 22, 26);
    const IColor borderCol(200, 100, 105, 110);

    g.FillRoundRect(bgCol, mRECT, R);
    g.PathRoundRect(mRECT, R);
    g.PathStroke(borderCol, 2.f, IStrokeOptions(), nullptr);

    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);

    g.DrawText(IText(24, IColor(255, 245, 194, 26), "Roboto-Regular", EAlign::Center, EVAlign::Top),
               "License Activation", IRECT(content.L, content.T, content.R, content.T + 40.f));

    float y = content.T + 50.f;

    if (mMessage[0] != '\0')
    {
      IColor msgCol = (mIsValid ? IColor(255, 100, 200, 100) : IColor(255, 240, 100, 100));
      g.DrawText(IText(14, msgCol, "Roboto-Regular", EAlign::Center, EVAlign::Top),
                 mMessage, IRECT(content.L, y, content.R, y + 30.f));
      y += 35.f;
    }

    auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
    if (plug)
    {
      const LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseState::kUnlicensedDemo)
      {
        double timeLeft = lm.GetDemoTimeRemaining();
        if (timeLeft > 0.0)
        {
          char demoMsg[128];
          bool isMuted = lm.IsMuted();
          if (isMuted)
            std::snprintf(demoMsg, sizeof(demoMsg), "DEMO MODE - Muted for %.1f s", timeLeft);
          else
            std::snprintf(demoMsg, sizeof(demoMsg), "DEMO MODE - %.1f s remaining", timeLeft);

          g.DrawText(IText(12, IColor(200, 240, 200, 100), "Roboto-Regular", EAlign::Center, EVAlign::Top),
                     demoMsg, IRECT(content.L, y, content.R, y + 25.f));
          y += 30.f;
        }
      }
    }

    // Email input label
    y += 10.f;
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular", EAlign::Near, EVAlign::Top),
               "Enter Account Email:", IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;

    // Email input box
    IRECT emailRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(IColor(255, 30, 30, 30), emailRect, 8.f);
    g.PathRoundRect(emailRect, 8.f);
    g.PathStroke(IColor(255, 80, 80, 80), 1.0f, IStrokeOptions(), nullptr);

    std::string emailDisplay = mEmailInput.empty() ? std::string("your@email.com") : mEmailInput;
    IColor emailCol = mEmailInput.empty() ? IColor(150, 150, 150, 150) : IColor(255, 220, 220, 220);
    g.DrawText(IText(14, emailCol, "Roboto-Regular", EAlign::Near, EVAlign::Middle),
               emailDisplay.c_str(), emailRect.GetPadded(-8.f, -8.f, -8.f, -8.f));

    y += 50.f;

    // Serial input label
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular", EAlign::Near, EVAlign::Top),
               "Enter Serial Number:", IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;

    IRECT inputRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(IColor(255, 40, 42, 46), inputRect, 6.f);
    g.PathRoundRect(inputRect, 6.f);
    g.PathStroke(IColor(180, 120, 125, 130), 1.5f, IStrokeOptions(), nullptr);

    std::string displayText = mSerialInput;
    if (displayText.empty())
      displayText = "MICRACK-2025-XXXX-XXXX-XXX";

    IColor textCol = (displayText == "MICRACK-2025-XXXX-XXXX-XXX" ?
                      IColor(150, 150, 150, 150) : IColor(255, 255, 255, 255));
    g.DrawText(IText(13, textCol, "Roboto-Regular", EAlign::Near, EVAlign::Middle),
               displayText.c_str(), inputRect.GetPadded(-8.f, -8.f, -8.f, -8.f));

    y += 50.f;

    const float btnH = 36.f;
    IRECT activateRect(content.L, y, content.R, y + btnH);
    DrawButton(g, activateRect, "Activate", mActivateHover);

    y += btnH + 20.f;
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
    if (!mVisible) return;
    if (!mRECT.Contains(x, y)) { HideDialog(); return; }

    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);

    float yPos = content.T + 50.f;
    if (mMessage[0] != '\0') yPos += 35.f;

    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      const LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseState::kUnlicensedDemo)
      {
        if (lm.GetDemoTimeRemaining() > 0.0) yPos += 30.f;
      }
    }

    // Email input
    yPos += 10.f; // label
    yPos += 25.f; // label height
    IRECT emailRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;

    // Serial input
    yPos += 0.f; // label (already accounted for in Draw)
    yPos += 25.f; // label height
    IRECT inputRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;
    const float btnH = 36.f;
    IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 20.f;
    IRECT closeRect(content.L + content.W() * 0.25f, yPos, content.R - content.W() * 0.25f, yPos + 32.f);

    if (activateRect.Contains(x, y))
    {
      mActivateClicked = true;
      auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
      if (plug)
      {
        std::string email = mEmailInput;
        std::string serial = mSerialInput;

        // Trim email
        while (!email.empty() && std::isspace((unsigned char)email.front()))
          email.erase(email.begin());
        while (!email.empty() && std::isspace((unsigned char)email.back()))
          email.pop_back();

        if (email.empty() || email.find('@') == std::string::npos)
        {
          SetMessage("Please enter a valid email", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        if (serial.empty())
        {
          SetMessage("Please enter a serial number", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        // Clean and normalize serial
        std::string cleaned;
        for (char c : serial)
        {
          unsigned char uc = static_cast<unsigned char>(c);
          if ((uc >= 'A' && uc <= 'Z') || (uc >= 'a' && uc <= 'z') ||
              (uc >= '0' && uc <= '9') || c == '-')
            cleaned += c;
        }
        serial = cleaned;
        std::transform(serial.begin(), serial.end(), serial.begin(),
                       [](unsigned char c) { return std::toupper(c); });

        if (serial.empty())
        {
          SetMessage("Invalid serial format", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        ClearMessage();
        plug->OnLicenseEntered(email, serial);
      }
      SetDirty(true);
      mActivateClicked = false;
      return;
    }

    if (closeRect.Contains(x, y)) { HideDialog(); return; }

    if (emailRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, IText(13), emailRect, mEmailInput.c_str(), 0);
      SetDirty(true);
      return;
    }

    if (inputRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, IText(13), inputRect, mSerialInput.c_str(), 1);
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
    if (!mVisible) return;
    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);

    float yPos = content.T + 50.f;
    if (mMessage[0] != '\0') yPos += 35.f;

    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      const LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseState::kUnlicensedDemo)
      {
        if (lm.GetDemoTimeRemaining() > 0.0) yPos += 30.f;
      }
    }
    // Email input
    yPos += 10.f;
    yPos += 25.f;
    yPos += 50.f;
    
    // Serial input
    yPos += 0.f; // label (already accounted for in Draw)
    yPos += 25.f;
    yPos += 50.f;

    const float btnH = 36.f;
    IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 20.f;
    IRECT closeRect(content.L + content.W() * 0.25f, yPos, content.R - content.W() * 0.25f, yPos + 32.f);

    bool newActivateHover = activateRect.Contains(x, y);
    bool newCloseHover = closeRect.Contains(x, y);

    if (newActivateHover != mActivateHover || newCloseHover != mCloseHover)
    {
      mActivateHover = newActivateHover;
      mCloseHover = newCloseHover;
      SetDirty(true);
    }
  }

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    if (mActivateClicked) return;
    if (!str)
    {
      if (valIdx == 0)
        mEmailInput.clear();
      else
        mSerialInput.clear();
      SetDirty(true);
      ClearMessage();
      return;
    }

    std::string input = str;
    input.erase(std::remove_if(input.begin(), input.end(),
                               [](unsigned char c) {
                                 return c < 32 && c != '\t';
                               }),
                input.end());

    if (valIdx == 0)
    {
      // EMAIL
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
      // SERIAL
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
    else mMessage[0] = '\0';

    mIsValid = isValid;
    SetDirty(true);
  }

  void ClearMessage() { mMessage[0] = '\0'; SetDirty(false); }

  void Show()
  {
    mVisible = true; SetDirty(true);
    if (GetUI())
    {
      if (auto* overlay = GetUI()->GetControlWithTag(kTagLicenseDialog + 1))
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(true);
      GetUI()->SetAllControlsDirty();
    }
  }

  void HideDialog()
  {
    mVisible = false; SetDirty(true);
    if (GetUI())
    {
      if (auto* overlay = GetUI()->GetControlWithTag(kTagLicenseDialog + 1))
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(false);
      if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
      {
        const auto& lm = plug->GetLicenseManager();
        if (lm.GetStatus() != LicenseManager::LicenseState::kLicensed)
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

/*=============================  Plugin constructor =============================*/
IPlugEffect::IPlugEffect(const iplug::InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  // Parámetros principales
  GetParam((int)kParamMix)->InitDouble("Mix", 100.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamGain)->InitDouble("Focus", 50.0, 0.0, 100.0, 0.1, "%");
  GetParam((int)kParamOutput)->InitDouble("Output", 0.0, -12.0, 12.0, 0.1, "dB");
  GetParam((int)kParamBypass)->InitBool("Bypass", false);

  // Profile bitmask
  GetParam((int)kParamProfile)->InitInt("Modes", 0, 0, 15);

  // AutoGain target
  GetParam((int)kParamAutoGainTarget)->InitDouble("AutoGain Target", -12.0, -24.0, -6.0, 0.1, "dBFS");

  // Limiter
  GetParam((int)kParamLimiterThreshold)->InitDouble("Limiter Thr", -0.5, -6.0, 0.0, 0.1, "dB");
  GetParam((int)kParamLimiterOn)->InitBool("Limiter On", true);
  GetParam((int)kParamAutoGainOn)->InitBool("AutoGain On", true);

  // OS
  GetParam((int)kParamOS)->InitInt("OS", 1, 1, 4);

  mLicenseManager.LoadLicense();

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

    // Header
    const float headerH = 60.f;
    const IRECT rHeader(bg.L + 18.f, bg.T + 12.f, bg.R - 18.f, bg.T + 12.f + headerH);
    g->AttachControl(new F1UI::HeaderBarControl(rHeader));

    const float leftPad  = 26.f;
    const float rightPad = 26.f;

    g->AttachControl(new ITextControl(
      IRECT(rHeader.L + leftPad, rHeader.T + 10.f, rHeader.L + leftPad + 260.f, rHeader.T + 32.f),
      "FUTURE ONE PLUGINS",
      IText(16.f, CLR_TEXT, "Roboto-Regular", EAlign::Near, EVAlign::Middle)));

    g->AttachControl(new ITextControl(
      IRECT(rHeader.R - rightPad - 220.f, rHeader.T + 6.f, rHeader.R - rightPad, rHeader.T + 34.f),
      "AUTO MIC RACK",
      IText(24.f, CLR_ACCENT, "Roboto-Regular", EAlign::Far, EVAlign::Middle)));

    g->AttachControl(new ITextControl(
      IRECT(rHeader.R - rightPad - 220.f, rHeader.T + 30.f, rHeader.R - rightPad, rHeader.T + 52.f),
      "AUTO VOICE STRIP",
      IText(11.f, CLR_TEXT, "Roboto-Regular", EAlign::Far, EVAlign::Middle)));

    // Botón License
    const float licenseBtnW = 70.f;
    const float licenseBtnH = 28.f;
    const float licenseBtnTop = rHeader.T + 32.f + 4.f;
    IRECT licenseBtnRect(rHeader.L + leftPad, licenseBtnTop,
                         rHeader.L + leftPad + licenseBtnW, licenseBtnTop + licenseBtnH);

    class LicenseButtonControl final : public IControl
    {
    public:
      LicenseButtonControl(const IRECT& r) : IControl(r) { SetIgnoreMouse(false); }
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
          const LicenseManager& lm = plug->GetLicenseManager();
          if (lm.GetStatus() == LicenseManager::LicenseState::kLicensed) label = "Licensed";
          else if (lm.GetStatus() == LicenseManager::LicenseState::kUnlicensedDemo) label = "Demo";
          else label = "Invalid";
        }

        g.DrawText(IText(12, IColor(255, 245, 194, 26), "Roboto-Regular", EAlign::Center, EVAlign::Middle),
                   label, mRECT);
      }
      void OnMouseDown(float x, float y, const IMouseMod&) override
      {
        if (mRECT.Contains(x, y))
        {
          if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
          {
            plug->ShowLicenseDialog();
            if (GetUI()) GetUI()->SetAllControlsDirty();
          }
          SetDirty(true);
        }
      }
      void OnMouseOver(float, float, const IMouseMod&) override { mHover = true; SetDirty(false); }
      void OnMouseOut() override { mHover = false; SetDirty(false); }
    private:
      bool mHover = false;
    };
    g->AttachControl(new LicenseButtonControl(licenseBtnRect));

    // Espectro + medidor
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

    // KNOB Focus grande (con TAG)
    const float tabsH=60.f, bottom=24.f, gapAboveTabs=20.f;
    const float bigW=201.6f*0.80f, bigH=194.0f*0.80f;
    float bigTop = bg.B - bottom - tabsH - gapAboveTabs - bigH;
    const float focusCenterX = bg.MW();
    const IRECT rFocus(focusCenterX - bigW*0.5f, bigTop,
                       focusCenterX + bigW*0.5f, bigTop + bigH);

    g->AttachControl(new F1UI::FlatPointerKnob(rFocus, (int)kParamGain, -225.f, 45.f),
                     (int) kTagFocusKnob);

    g->AttachControl(new ITextControl(
      IRECT(rFocus.L, rFocus.T-32.f, rFocus.R, rFocus.T-14.f),
      "MIC RACK",
      IText(26.f, CLR_TEXT, "Roboto-Regular", EAlign::Center)));

    g->AttachControl(new ICaptionControl(
      IRECT(rFocus.L, rFocus.B+6.f, rFocus.R, rFocus.B+26.f),
      (int)kParamGain,
      IText(14.f, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));

    // MIX (con TAG)
    const float mixW=109.8f, mixH=104.4f;
    const float mixY=rFocus.MH()-mixH*0.5f;
    const IRECT rMix = {bg.L+58.f, mixY, bg.L+58.f+mixW, mixY+mixH};

    g->AttachControl(new F1UI::FlatPointerKnob(rMix, (int)kParamMix, -240.f, 30.f),
                     (int) kTagMixKnob);

    g->AttachControl(new ITextControl(IRECT(rMix.L, rMix.T-22.f, rMix.R, rMix.T-4.f),
                                      "MIX", IText(16.f, CLR_TEXT, "Roboto-Regular", EAlign::Center)));
    g->AttachControl(new ICaptionControl(
      IRECT(rMix.L, rMix.B+4.f, rMix.R, rMix.B+26.f),
      (int)kParamMix,
      IText(14.f, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));

    // Output pequeño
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
    g->AttachControl(new F1UI::PillToggleControl(rBypass, (int)kParamBypass, "BYPASS"));

    // Tabs modos
    const IRECT tabsRect(bg.L + 24.f, bg.B - 4.f - tabsH, bg.R - 24.f, bg.B - 4.f);
    g->AttachControl(new ModeTabsControl(tabsRect, (int) kParamProfile, 120.f, 40.f, 10.f));

    // Overlay + diálogo licencia
    auto* overlay = new LicenseDialogOverlay(bg);
    overlay->SetVisible(false);
    overlay->SetIgnoreMouse(true);
    g->AttachControl(overlay, kTagLicenseDialog + 1);

    const float dialogW = 480.f;
    const float dialogH = 320.f;
    IRECT dialogRect(bg.MW() - dialogW * 0.5f, bg.MH() - dialogH * 0.5f,
                     bg.MW() + dialogW * 0.5f, bg.MH() + dialogH * 0.5f);
    auto* licenseDialog = new LicenseDialogControl(dialogRect, kTagLicenseDialog);
    licenseDialog->SetIgnoreMouse(false);
    g->AttachControl(licenseDialog, kTagLicenseDialog);
  };
#endif // IPLUG_EDITOR
}

/*=============================  OnIdle =============================*/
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

  // UI-only animation de Focus/Mix en modo AUTO (no toca parámetros)
  {
    const int  pmask  = GetParam((int) kParamProfile)->Int();
    const bool bypass = GetParam((int) kParamBypass)->Bool();
    const bool autoOn = ((pmask & 0x1) != 0) && !bypass;

    if (GetUI())
    {
      if (autoOn)
      {
        const float fNorm = gAutoFocusNorm.load(std::memory_order_relaxed);
        const float mNorm = gAutoMixNorm.load(std::memory_order_relaxed);

        if (fNorm >= 0.f)
          if (auto* kF = GetUI()->GetControlWithTag((int)kTagFocusKnob))
          { kF->SetValue(fNorm); kF->SetDirty(false); }

        if (mNorm >= 0.f)
          if (auto* kM = GetUI()->GetControlWithTag((int)kTagMixKnob))
          { kM->SetValue(mNorm); kM->SetDirty(false); }
      }
      else
      {
        // restaurar visual al valor real del parámetro
        const double fReal = GetParam((int)kParamGain)->GetNormalized();
        const double mReal = GetParam((int)kParamMix )->GetNormalized();

        if (auto* kF = GetUI()->GetControlWithTag((int)kTagFocusKnob))
        { kF->SetValue(fReal); kF->SetDirty(false); }

        if (auto* kM = GetUI()->GetControlWithTag((int)kTagMixKnob))
        { kM->SetValue(mReal); kM->SetDirty(false); }
      }
    }
  }

  // licencia: si visible, repinta sin ensuciar undo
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
#endif // IPLUG_EDITOR
}

#if IPLUG_EDITOR
void IPlugEffect::OnUIOpen()
{
  Plugin::OnUIOpen();
}

#if IPLUG_EDITOR
void IPlugEffect::DoActivateLicense(const std::string& email, const std::string& serial, bool notifyUI)
{
  MicRackLicenseResponse response = MIC_RACK_CheckLicense(serial, email);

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

void IPlugEffect::OnLicenseEntered(const std::string& emailIn, const std::string& serialIn)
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

    if (isValid && mLicenseManager.GetStatus() == LicenseManager::LicenseState::kLicensed)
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
  if (!GetUI()) return;

  IControl* dlg = GetUI()->GetControlWithTag(kTagLicenseDialog);
  if (!dlg) return;

  if (auto* licenseDlg = dynamic_cast<LicenseDialogControl*>(dlg))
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
}
#endif

/*=============================  DSP  =============================*/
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

// Cadena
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

    for (int i=0;i<kMaxStages;i++)
    {
      st[i].reset();
      st[i].b0=1.; st[i].b1=st[i].b2=st[i].a1=st[i].a2=0.;
    }
    nStages = 0;

    auto addAUTO = [&]()
    {
      const double f = focus01;
      st[nStages++].setHighPass(fs, 70.0, 0.707);
      st[nStages++].setPeak    (fs, 3000.0, 1.0, +1.2 * f);
      st[nStages++].setHighShelf(fs, 8000.0, 1.0, +1.8 * f);
    };

    auto addWARM = [&]()
    {
      const double f = focus01;
      st[nStages++].setLowShelf (fs, 150.0, 1.0, +3.0 * f);
      st[nStages++].setHighShelf(fs, 8000.0, 1.0, -2.0 * f);
    };

    auto addNOISE = [&]()
    {
      const double f = focus01;
      const double hp =  60.0 + (150.0  -  60.0) * f;
      const double lp = 16000.0 - (16000.0 - 12000.0) * f;
      st[nStages++].setHighPass(fs, hp, 0.707);
      st[nStages++].setLowPass (fs, lp, 0.707);
    };

    auto addAIR = [&]()
    {
      const double f = focus01;
      st[nStages++].setHighShelf(fs, 12000.0, 1.0, +3.5 * f);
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

// AutoGain state
static double gAutoGainLin = 1.0;

static inline float SoftLimiterSample(float x, float thr)
{
  const float ax = std::fabs(x);
  if (ax <= thr) return x;

  const float sign  = (x >= 0.f) ? 1.f : -1.f;
  const float denom = (1.f - thr) + 1e-6f;
  const float over  = (ax - thr) / denom;
  const float shaped = thr + (1.f - thr) * std::tanh(over * 2.5f);

  return sign * shaped;
}

void IPlugEffect::OnReset()
{
  Plugin::OnReset();
  gChain.lastSR   = 0.0;
  gChain.lastMask = -1;
  gChain.lastFocus= -1.0;

  gAutoGainLin = 1.0;

  gUIPeakDB.store(-90.f, std::memory_order_relaxed);
  gUIRMSDB.store(-90.f, std::memory_order_relaxed);
  gUIClip.store(false,   std::memory_order_relaxed);

  gAutoFocusNorm.store(-1.f, std::memory_order_relaxed);
  gAutoMixNorm.store(-1.f, std::memory_order_relaxed);
}

void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  const double fs = GetSampleRate();
  gSR.store((float)fs, std::memory_order_relaxed);

  // Licencia (demo/mute)
  const double blockSeconds = (fs > 0.0 ? (double) nFrames / fs : 0.0);
  mLicenseManager.UpdateDemoTimer(blockSeconds);
  const bool isMuted = mLicenseManager.IsMuted();

  // Parámetros base (usuario)
  const double paramFocus01 = ClampDouble(GetParam((int)kParamGain)->Value() / 100.0, 0.0, 1.0);
  const double paramMix01   = ClampDouble(GetParam((int)kParamMix)->Value()  / 100.0, 0.0, 1.0);
  const bool   bypass       = GetParam((int)kParamBypass)->Bool();
  const int    mask         = GetParam((int)kParamProfile)->Int();
  const double outDB        = GetParam((int)kParamOutput)->Value();
  const float  outLin       = (float) iplug::DBToAmp(outDB);

  const bool   autoGainOn    = GetParam((int)kParamAutoGainOn)->Bool();
  const double autoTargetDB  = GetParam((int)kParamAutoGainTarget)->Value();
  const bool   limiterOn     = GetParam((int)kParamLimiterOn)->Bool();
  const double limThrDB      = GetParam((int)kParamLimiterThreshold)->Value();
  const float  limThrLin     = (float) iplug::DBToAmp(limThrDB);

  const bool   autoOn        = ((mask & 0x1) != 0) && !bypass;
  const bool   autoGainActive= autoGainOn && !bypass;
  const bool   limiterActive = limiterOn  && !bypass;

  // Estados AUTO (solo DSP), suavizados por bloque
  static double sDSPFocusNorm = -1.0;
  static double sDSPMixNorm   = -1.0;

  // Acumuladores de nivel
  float  peakAbs    = 0.f;
  double sumSqPre   = 0.0;
  double sumSqFinal = 0.0;
  int    count      = 0;
  bool   clipped    = false;

  // Primero: procesar sin saber aún auto target; acumulamos RMS del bloque final para AUTO
  // Para que AUTO afecte el bloque actual, lo calculamos "en línea" con una estimación
  // basada en RMS del bloque hasta el momento: aceptable para suavizado.
  double focus01 = paramFocus01;
  double mix01   = paramMix01;

  gChain.update(fs, mask, focus01);

  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();

  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn>0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn>1 ? (float)inputs[1][s] : inL);

    const float dryL = inL;
    const float dryR = inR;

    float procL = dryL;
    float procR = dryR;

    // Demo/invalid mute applied here.
    if (isMuted)
    {
      procL = 0.f;
      procR = 0.f;
    }
    else if (!bypass && gChain.nStages > 0)
    {
      float wetL = procL;
      float wetR = procR;
      gChain.process(wetL, wetR);

      const float t  = (float)mix01;
      const float cs = std::cos((float)M_PI_2 * (1.f - t));
      const float sn = std::sin((float)M_PI_2 * t);

      procL = cs * dryL + sn * wetL;
      procR = cs * dryR + sn * wetR;
    }

    if (autoGainActive)
    {
      const float aLpre = std::fabs(procL);
      const float aRpre = (nOut>1 ? std::fabs(procR) : aLpre);
      sumSqPre += (double)aLpre*(double)aLpre + (double)aRpre*(double)aRpre;
    }

    float outL = procL;
    float outR = procR;

    if (autoGainActive)
    {
      outL = (float)(outL * gAutoGainLin);
      outR = (float)(outR * gAutoGainLin);
    }

    outL *= outLin;
    outR *= outLin;

    if (limiterActive)
    {
      outL = SoftLimiterSample(outL, limThrLin);
      outR = SoftLimiterSample(outR, limThrLin);
    }

    if (nOut>0) outputs[0][s] = outL;
    if (nOut>1) outputs[1][s] = outR;

    const float an = (nOut>1 ? 0.5f*(outL + outR) : outL);
    RBPush(an);

    const float aL = std::fabs(outL);
    const float aR = (nOut>1 ? std::fabs(outR) : aL);
    peakAbs    = std::max(peakAbs, std::max(aL, aR));
    sumSqFinal+= (double)aL*(double)aL + (double)aR*(double)aR;
    count     += (nOut>1 ? 2 : 1);
    if (aL >= 0.999f || aR >= 0.999f) clipped = true;
  }

  // Métricas del bloque
  const float eps  = 1e-12f;
  const float pkDB = 20.f * std::log10(std::max(peakAbs, eps));
  const float rmsFinal = (count>0) ? std::sqrt((float)(sumSqFinal / (double)count)) : 0.f;
  const float rmsFinalDB= 20.f * std::log10(std::max(rmsFinal, eps));

  // AutoGain
  if (autoGainActive && sumSqPre > 0.0)
  {
    const float rmsPre   = std::sqrt((float)(sumSqPre / (double)count));
    const float rmsPreDB = 20.f * std::log10(std::max(rmsPre, 1e-9f));

    double delta = autoTargetDB - (double)rmsPreDB;
    if (delta >  6.0) delta =  6.0;
    if (delta < -6.0) delta = -6.0;

    const double gainTarget = std::pow(10.0, delta / 20.0);
    const double smooth = 0.03;
    gAutoGainLin = gAutoGainLin + smooth * (gainTarget - gAutoGainLin);
  }
  else
  {
    gAutoGainLin = 1.0;
  }

  // === AUTO de Focus/Mix (solo DSP + publicar a UI) ===
  if (autoOn)
  {
    double delta = autoTargetDB - (double)rmsFinalDB;
    if (delta >  8.0) delta =  8.0;
    if (delta < -8.0) delta = -8.0;

    const double fPct = ClampDouble(50.0 + delta * 0.8, 30.0, 70.0);
    const double mPct = ClampDouble(75.0 + delta * 0.5, 55.0, 95.0);

    const double fT = GetParam((int)kParamGain)->ToNormalized(fPct);
    const double mT = GetParam((int)kParamMix )->ToNormalized(mPct);

    const double a = 0.12; // suavizado por bloque (≈ estable)
    if (sDSPFocusNorm < 0.0) sDSPFocusNorm = fT;
    if (sDSPMixNorm   < 0.0) sDSPMixNorm   = mT;
    sDSPFocusNorm = sDSPFocusNorm + a * (fT - sDSPFocusNorm);
    sDSPMixNorm   = sDSPMixNorm   + a * (mT - sDSPMixNorm);

    // Publicar para que UI anime knobs (OnIdle)
    gAutoFocusNorm.store((float)sDSPFocusNorm, std::memory_order_relaxed);
    gAutoMixNorm.store  ((float)sDSPMixNorm,   std::memory_order_relaxed);
  }
  else
  {
    sDSPFocusNorm = GetParam((int)kParamGain)->GetNormalized();
    sDSPMixNorm   = GetParam((int)kParamMix )->GetNormalized();
    gAutoFocusNorm.store(-1.f, std::memory_order_relaxed);
    gAutoMixNorm.store  (-1.f, std::memory_order_relaxed);
  }

  // Actualizar cadena con el focus actual del DSP para el siguiente bloque
  gChain.update(fs, mask, sDSPFocusNorm);

  // Publicar medidor
  gUIPeakDB.store(pkDB,      std::memory_order_relaxed);
  gUIRMSDB.store(rmsFinalDB, std::memory_order_relaxed);
  if (clipped) gUIClip.store(true, std::memory_order_relaxed);
}
#endif // IPLUG_DSP

#include "LicenseManager.cpp"
