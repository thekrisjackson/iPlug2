#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include <cmath>
#include <algorithm>
#include <atomic>
#include <vector>
#include <cstdio>

using namespace iplug;
using namespace igraphics;

/*=============================  Colores + helpers  =============================*/
static const IColor ALU_TOP = IColor(255, 243,245,247);
static const IColor ALU_MID = IColor(255, 230,235,240);
static const IColor ALU_BOT = IColor(255, 219,224,230);

static const IColor CLR_TEXT    = IColor(255, 30, 30, 30);
static const IColor TXT_LIGHT   = IColor(235,235,235,235);
static const IColor TXT_DIM     = IColor(200,215,215,215);
static const IColor NEEDLE_DARK = IColor(255, 32, 32, 32);

static inline IRECT DRect(const IRECT& c, float x, float y, float w, float h){ return {c.L+x, c.T+y, c.L+x+w, c.T+y+h}; }
static inline IRECT CenterTop(const IRECT& c, float w, float h, float top){ const float xx=c.MW()-w*0.5f; return {xx,top,xx+w,top+h}; }
static inline float DegToRad(float d){ return d * 3.14159265358979f / 180.f; }

static inline IVStyle MakeUnifiedStyle()
{
  IVStyle s = DEFAULT_STYLE;
  s.roundness = 0.35f;
  s.frameThickness = 1.0f;
  s.drawFrame = true;
  s.drawShadows = false;
  s.labelText = IText(16, TXT_LIGHT, "Roboto-Regular", EAlign::Center, EVAlign::Middle);
  s.valueText = IText(14, TXT_DIM,   "Roboto-Regular", EAlign::Center, EVAlign::Top);

  s = s.WithColor(kBG, IColor(255, 22, 24, 27))
       .WithColor(kFG, IColor(255, 246, 196, 92))
       .WithColor(kFR, IColor(150, 255, 255, 255))
       .WithColor(kPR, IColor(255, 137, 207, 240))
       .WithColor(kHL, IColor(200, 255, 255, 255));
  return s;
}

/*=============================  Ring-buffer + SR  =============================*/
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

/*=============================  Panel cacheado  =============================*/
class PanelMetalLayerControl final : public IControl
{
public:
  PanelMetalLayerControl(const IRECT& bounds) : IControl(bounds) {}
  void Draw(IGraphics& g) override
  {
    if(!mLayer || mLayer->Bounds()!=mRECT) { g.StartLayer(this, mRECT); DrawMetal(g,mRECT); mLayer=g.EndLayer(); }
    g.DrawLayer(mLayer);
  }
  void OnResize() override { mLayer=nullptr; }
  void OnRescale() override { mLayer=nullptr; }
private:
  ILayerPtr mLayer;
  void DrawMetal(IGraphics& gg, const IRECT& rin)
  {
    // --- Card blanca con sombra, estilo mockup ---
    // 1) Rect redondeado (usar int-pixel para nitidez)
    IRECT r = { std::floor(rin.L+0.5f), std::floor(rin.T+0.5f),
                std::floor(rin.R+0.5f), std::floor(rin.B+0.5f) };

    const float R = 26.f; // radio grande como en la maqueta

    // 2) Sombra (falsa “drop shadow” con dos capas suaves)
    IRECT sh1 = r.GetPadded(10.f);   // un poco más grande
    IRECT sh2 = r.GetPadded(5.f);
    gg.FillRoundRect(IColor(22, 0, 0, 0), sh1, R+4.f);
    gg.FillRoundRect(IColor(18, 0, 0, 0), sh2, R+2.f);

    // 3) Tarjeta blanca (cara plana)
    const IColor CARD = IColor(255, 255, 255, 255);     // blanco puro
    gg.FillRoundRect(CARD, r, R);

    // 4) Borde gris muy claro
    gg.PathClear(); gg.PathRoundRect(r, R);
    gg.PathStroke(IColor(110, 220, 224, 230), 1.2f);    // #DCE0E6 aprox

    // 5) Línea interna sutil (realce)
    IRECT in = r.GetPadded(-1.0f);
    gg.PathClear(); gg.PathRoundRect(in, R-1.f);
    gg.PathStroke(IColor(40, 255, 255, 255), 1.0f);     // highlight muy suave
  }
};

/*=============================  Overlays de KNOB (mock-up)  =============================*/
class BigKnobOverlayV2 final : public IControl
{
public:
  BigKnobOverlayV2(const IRECT& b, int paramIdx, float start=-225.f, float end=45.f)
  : IControl(b,paramIdx), mStart(start), mEnd(end) { mIgnoreMouse = true; mDisablePrompt = true; }

  void Draw(IGraphics& g) override
  {
    const float v   = (float) GetDelegate()->GetParam(GetParamIdx())->GetNormalized();
    const float a0  = DegToRad(mStart), a1 = DegToRad(mEnd);
    const float ang = a0 + v * (a1 - a0);

    const float cx = mRECT.MW(), cy = mRECT.MH();
    const float R  = std::min(mRECT.W(), mRECT.H()) * 0.5f - 4.f;

    // 1) Sombra de caída (mock-up)
    g.FillEllipse(IColor(50, 0, 0, 0), cx + 2.0f, cy + 5.0f, R + 8.0f, R + 8.0f);

    // 2) Bisel exterior doble
    g.PathClear(); g.PathEllipse(cx, cy, R + 1.6f, R + 1.6f);
    g.PathStroke(IColor(110, 0, 0, 0), 2.0f);
    g.PathClear(); g.PathEllipse(cx, cy, R + 0.2f, R + 0.2f);
    g.PathStroke(IColor(200, 255,255,255), 1.2f);

    // 3) Cara plana (degradado muy ligero vertical)
    IPattern face = IPattern::CreateLinearGradient(cx, cy - (R-3.f), cx, cy + (R-3.f));
    face.AddStop(IColor(255, 238,241,244), 0.0f);   // top
    face.AddStop(IColor(255, 210,216,224), 1.0f);   // bottom
    g.PathClear(); g.PathEllipse(cx, cy, R - 3.0f, R - 3.0f); g.PathFill(face);

    // 4) Anillo oscuro (mata cualquier “rayita” del IVKnob)
    const IColor ringDark = IColor(255, 120,125,135);
    g.FillEllipse(ringDark, cx, cy, R - 1.0f, R - 1.0f);
    g.FillEllipse(IColor(255, 220,226,233), cx, cy, R - 4.3f, R - 4.3f);

    // 5) Highlight superior fino
    IRECT hi = IRECT(mRECT.L+3.f, mRECT.T+3.f, mRECT.R-3.f, mRECT.T + std::min(8.f, mRECT.H()*0.18f));
    IPattern ph = IPattern::CreateLinearGradient(hi.MW(), hi.T, hi.MW(), hi.B);
    ph.AddStop(IColor(90, 255,255,255), 0.0f);
    ph.AddStop(IColor(0,  255,255,255), 1.0f);
    g.PathClear(); g.PathEllipse(cx, hi.MH()+1.f, R - 5.4f, (hi.H()+2.f)/2.f); g.PathFill(ph);

    // 6) Aro interior suave
    g.PathClear(); g.PathEllipse(cx, cy, R - 5.2f, R - 5.2f);
    g.PathStroke(IColor(80, 0, 0, 0), 1.0f);

    // 7) Puntero fino negro
    const float rNeedle = R - 14.0f;
    g.DrawLine(IColor(255, 30, 30, 30), cx, cy,
               cx + rNeedle*std::cos(ang), cy + rNeedle*std::sin(ang), nullptr, 2.6f);
  }

  bool IsHit(float, float) const override { return false; }

private:
  float mStart, mEnd;
};

class MixKnobOverlayV2 final : public IControl
{
public:
  MixKnobOverlayV2(const IRECT& b, int paramIdx, float start=-240.f, float end=30.f)
  : IControl(b,paramIdx), mStart(start), mEnd(end) { mIgnoreMouse = true; mDisablePrompt = true; }

  void Draw(IGraphics& g) override
  {
    const float v   = (float) GetDelegate()->GetParam(GetParamIdx())->GetNormalized();
    const float a0  = DegToRad(mStart), a1 = DegToRad(mEnd);
    const float ang = a0 + v * (a1 - a0);

    const float cx = mRECT.MW(), cy = mRECT.MH();
    const float R  = std::min(mRECT.W(), mRECT.H()) * 0.5f - 4.f;

    // 1) Sombra de caída
    g.FillEllipse(IColor(50, 0, 0, 0), cx + 2.0f, cy + 5.0f, R + 8.0f, R + 8.0f);

    // 2) Bisel exterior doble
    g.PathClear(); g.PathEllipse(cx, cy, R + 1.6f, R + 1.6f);
    g.PathStroke(IColor(110, 0, 0, 0), 2.0f);
    g.PathClear(); g.PathEllipse(cx, cy, R + 0.2f, R + 0.2f);
    g.PathStroke(IColor(200, 255,255,255), 1.2f);

    // 3) Cara ámbar (gradiente ligero)
    IPattern face = IPattern::CreateLinearGradient(cx, cy - (R-3.f), cx, cy + (R-3.f));
    face.AddStop(IColor(255, 255,218, 88), 0.0f); // top
    face.AddStop(IColor(255, 245,194, 26), 1.0f); // bottom
    g.PathClear(); g.PathEllipse(cx, cy, R - 3.0f, R - 3.0f); g.PathFill(face);

    // 4) Anillo oscuro + relleno interior
    const IColor ringDark = IColor(255, 120,125,135);
    g.FillEllipse(ringDark, cx, cy, R - 1.0f, R - 1.0f);
    g.FillEllipse(IColor(255, 247,205, 40), cx, cy, R - 4.1f, R - 4.1f);

    // 5) Highlight superior fino
    IRECT hi = IRECT(mRECT.L+3.f, mRECT.T+3.f, mRECT.R-3.f, mRECT.T + std::min(8.f, mRECT.H()*0.18f));
    IPattern ph = IPattern::CreateLinearGradient(hi.MW(), hi.T, hi.MW(), hi.B);
    ph.AddStop(IColor(80, 255,255,255), 0.0f);
    ph.AddStop(IColor(0,  255,255,255), 1.0f);
    g.PathClear(); g.PathEllipse(cx, hi.MH()+1.f, R - 5.2f, (hi.H()+2.f)/2.f); g.PathFill(ph);

    // 6) Aro interior
    g.PathClear(); g.PathEllipse(cx, cy, R - 4.8f, R - 4.8f);
    g.PathStroke(IColor(90, 0, 0, 0), 1.0f);

    // 7) Puntero fino negro
    const float rNeedle = R - 12.0f;
    g.DrawLine(IColor(255, 30, 30, 30), cx, cy,
               cx + rNeedle*std::cos(ang), cy + rNeedle*std::sin(ang), nullptr, 2.6f);
  }

  bool IsHit(float, float) const override { return false; }

private:
  float mStart, mEnd;
};

/*=============================  Botón BYPASS (pill) =============================*/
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
      p.AddStop(IColor(255, 245,194,26), 0.f);
      p.AddStop(IColor(255, 245,194,26), 1.f);
    }
    else{
      p.AddStop(IColor(255, 64,64,64), 0.f);
      p.AddStop(IColor(255, 44,44,44), 1.f);
    }
    g.PathClear(); g.PathRoundRect(mRECT,R); g.PathFill(p);
    g.PathClear(); g.PathRoundRect(mRECT,R); g.PathStroke(IColor(140,255,255,255),1.f);
    g.PathClear(); g.PathRoundRect(mRECT.GetPadded(-1.f),R-1.f); g.PathStroke(IColor(45,0,0,0),1.f);
    IText t(18, IColor(255,255,255,255), "Roboto-Regular", EAlign::Center, EVAlign::Middle);
    g.DrawText(t, mLabel.c_str(), mRECT);
  }
  void OnMouseDown(float, float, const IMouseMod&) override
  {
    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    const bool v = !p->Bool();
    GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized(v ? 1.0 : 0.0));
    SetDirty(false);
  }
private: std::string mLabel;
};

/*=============================  Espectro FFT (PRE) =============================*/
class F6SpectrumControl final : public IControl
{
public:
  static constexpr int N = 1024;
  static constexpr float DB_MIN = -72.f, DB_MAX = 0.f;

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

    EnsureAxisCache((int)W);

    const int pixels = std::max(1, (int)W);
    const int stride = std::max(1, (int)mSpec.size() / pixels);

    // Relleno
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

    // Línea blanca suavizada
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

    DrawMarkers(g, plot);
  }

  void OnResize() override { mGrid = nullptr; mCachedW = -1; }
  void OnRescale() override { mGrid = nullptr; mCachedW = -1; }

private:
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
      g.DrawText(IText(11, TXT_DIM, "Roboto-Regular", EAlign::Near, EVAlign::Middle), buf, IRECT(pr.L+6.f, y-8.f, pr.L+60.f, y+8.f));
    }

    const float fMarks[] = {50.f,100.f,200.f,500.f,1000.f,2000.f,5000.f,10000.f,20000.f};
    for (float f : fMarks)
    {
      float x = pr.L + (pr.W() * FreqToX(f));
      g.DrawLine(IColor(30,255,255,255), x, pr.T, x, pr.B, nullptr, 1.f);

      char buf[16];
      if (f >= 1000.f) std::snprintf(buf, sizeof(buf), "%.0fk", f/1000.f);
      else std::snprintf(buf, sizeof(buf), "%.0f", f);
      g.DrawText(IText(11, TXT_DIM, "Roboto-Regular", EAlign::Center, EVAlign::Middle), buf, IRECT(x-18.f, pr.B+2.f, x+18.f, pr.B+LABEL_H));
    }

    g.PathRect(pr); g.PathStroke(IColor(120,255,255,255), 1.2f);
  }

  static inline const float* ProfileMarkersHz(int p)
  {
    static const float sets[4][3] = {
      {140.f,  900.f, 4000.f},
      { 60.f,  200.f, 8000.f},
      {250.f, 1500.f, 6000.f},
      { 80.f,  350.f, 3000.f}
    };
    return sets[p & 3];
  }

  void DrawMarkers(IGraphics& g, const IRECT& pr)
  {
    const int prof = GetDelegate()->GetParam((int)kParamProfile)->Int();
    const float* mk = ProfileMarkersHz(prof);
    for (int i=0; i<3; ++i)
    {
      const float x = pr.L + pr.W() * FreqToX(mk[i]);
      g.DrawLine(IColor(220, 246,196,92), x, pr.T+2.f, x, pr.B-2.f, nullptr, 2.5f);
      g.FillCircle(IColor(255, 246,196,92), x, pr.T+10.f, 3.5f);
    }
  }

  void Step()
  {
    const uint32_t w = gRBWrite.load(std::memory_order_acquire);
    if (w < (uint32_t)N) return;

    static float in[N];
    for (int i = 0; i < N; ++i)
      in[i] = gRB[(w - N + i) & (RB_CAP - 1)];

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

private:
  ILayerPtr mGrid;
  std::vector<float> mWindow;
  std::vector<Cx>    mTmp;
  std::vector<float> mSpec, mSmooth;
  std::vector<float> mBinX;
  int   mCachedW = -1;
  float mCachedSR = -1.f;
};

/*=============================  Tabs (Vocal/Drum/Instrument/Bass)  =============================*/
class ModeTabsControl final : public IControl
{
public:
  ModeTabsControl(const IRECT& r, int paramIdx) : IControl(r,paramIdx){}
  void Draw(IGraphics& g) override
  {
    static const char* L[4] = {"VOCAL","DRUM","INSTRUMENT","BASS"};
    const int sel = GetDelegate()->GetParam(GetParamIdx())->Int();
    const float gap = 22.f;
    const float w = (mRECT.W() - gap*3.f)/4.f;
    const float h = mRECT.H();
    float x = mRECT.L;

    for (int i=0;i<4;i++){
      IRECT b(x, mRECT.T, x+w, mRECT.T+h);
      const float R = 8.f;

      IPattern p = IPattern::CreateLinearGradient(b.L,b.T,b.L,b.B);
      if(i==sel){
        p.AddStop(IColor(255, 245,194,26), 0.f);
        p.AddStop(IColor(255, 245,194,26), 1.f);
      }
      else{
        p.AddStop(IColor(255, 64,64,64), 0.f);
        p.AddStop(IColor(255, 44,44,44), 1.f);
      }

      g.PathClear(); g.PathRoundRect(b,R); g.PathFill(p);
      g.PathClear(); g.PathRoundRect(b,R); g.PathStroke(IColor(140,255,255,255),1.f);
      g.PathClear(); g.PathRoundRect(b.GetPadded(-1.f),R-1.f); g.PathStroke(IColor(45,0,0,0),1.f);

      IText t(18, IColor(255,255,255,255), "Roboto-Regular", EAlign::Center, EVAlign::Middle);
      g.DrawText(t, L[i], b);

      x += w + gap;
    }
  }
  void OnMouseDown(float x, float y, const IMouseMod&) override { Hit(x,y); }
  void OnMouseDrag(float x, float y, float, float, const IMouseMod&) override { Hit(x,y); }
private:
  void Hit(float x, float y)
  {
    const float gap=22.f, w=(mRECT.W()-gap*3.f)/4.f, h=mRECT.H(); float xx=mRECT.L;
    for(int i=0;i<4;i++){
      IRECT b(xx, mRECT.T, xx+w, mRECT.T+h);
      if(b.Contains(x,y)){
        IParam* p = GetDelegate()->GetParam(GetParamIdx());
        GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized((double)i));
        SetDirty(false); return;
      }
      xx += w + gap;
    }
  }
};

/*=============================  Plugin  =============================*/
IPlugEffect::IPlugEffect(const iplug::InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  GetParam((int)kParamMix)->InitDouble("Mix", 100.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamFocus)->InitDouble("Focus", 0.0, -24.0, 24.0, 0.1, "dB");
  GetParam((int)kParamBypass)->InitBool("Bypass", false);
  GetParam((int)kParamProfile)->InitEnum("Profile", 1, 4, "", IParam::kFlagsNone, "",
                                         "VOCAL","DRUM","INSTRUMENT","BASS");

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

   #ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
   #else
    g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
   #endif

    const IVStyle STYLE = MakeUnifiedStyle();

    IVStyle KNOBSTYLE = STYLE;
    KNOBSTYLE.drawFrame = false;
    KNOBSTYLE.frameThickness = 0.f;
    KNOBSTYLE = KNOBSTYLE.WithColor(kBG, IColor(0,0,0,0))
                         .WithColor(kFR, IColor(0,0,0,0));

    IVStyle FOCUS_NAKED = KNOBSTYLE;
    FOCUS_NAKED = FOCUS_NAKED.WithColor(kFG, IColor(0,0,0,0))
                             .WithColor(kBG, IColor(0,0,0,0))
                             .WithColor(kFR, IColor(0,0,0,0));

    IVStyle MIX_NAKED = FOCUS_NAKED;

    const IRECT c  = g->GetBounds();
    const IRECT bg = DRect(c, 1.f, 1.f, 560.f, 610.f);
    g->AttachControl(new PanelMetalLayerControl(bg));

    g->AttachControl(new ITextControl(IRECT(bg.L+20.f, bg.T+10.f, bg.L+20.f+260.f, bg.T+38.f),
                                      "FUTURE ONE PLUGINS",
                                      IText(22, CLR_TEXT, "Roboto-Regular", EAlign::Near, EVAlign::Top)));
    g->AttachControl(new ITextControl(IRECT(bg.R-20.f-180.f, bg.T+10.f, bg.R-20.f, bg.T+38.f),
                                      "FOCUS",
                                      IText(26, CLR_TEXT, "Roboto-Regular", EAlign::Far, EVAlign::Top)));

    // Espectro
    const float kSpecSideMargin = 24.f;
    const float kSpecTop        = bg.T + 72.f;
    const float kSpecH          = 222.f;
    const IRECT rSpec(bg.L + kSpecSideMargin, kSpecTop, bg.R - kSpecSideMargin, kSpecTop + kSpecH);
    g->AttachControl(new F6SpectrumControl(rSpec), kTagPlot);

    // FOCUS (0 dB a las 12)
    const float tabsH=65.f, bottom=24.f, gapAboveTabs=20.f;
    const float bigW=201.6f*0.80f, bigH=194.0f*0.80f;
    const float bigTop = bg.B - bottom - tabsH - gapAboveTabs - bigH;
    const IRECT rFocus = CenterTop(c, bigW, bigH, bigTop);

    auto* pFocus = new IVKnobControl(
      rFocus, (int)kParamFocus, "",
      FOCUS_NAKED, false, false,
      -225.f, 45.f
    );
    g->AttachControl(pFocus);

    g->AttachControl(new ITextControl(IRECT(rFocus.L, rFocus.T-22.f, rFocus.R, rFocus.T-4.f),
                                      "FOCUS", IText(26, CLR_TEXT, "Roboto-Regular", EAlign::Center)));
    g->AttachControl(new ICaptionControl(
      IRECT(rFocus.L, rFocus.B+6.f, rFocus.R, rFocus.B+26.f),
      (int)kParamFocus,
      IText(14, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));
    g->AttachControl(new BigKnobOverlayV2(rFocus, (int)kParamFocus, -225.f, 45.f));

    // MIX (0% a las 7)
    const float mixW=109.8f, mixH=104.4f;
    const float mixY=rFocus.MH()-mixH*0.5f;
    const IRECT rMix = {bg.L+58.f, mixY, bg.L+58.f+mixW, mixY+mixH};

    auto* pMix = new IVKnobControl(
      rMix, (int)kParamMix, "",
      MIX_NAKED, false, false,
      -240.f, 30.f
    );
    g->AttachControl(pMix);
    g->AttachControl(new MixKnobOverlayV2(rMix, (int)kParamMix, -240.f, 30.f));

    g->AttachControl(new ITextControl(IRECT(rMix.L, rMix.T-22.f, rMix.R, rMix.T-4.f),
                                      "MIX", IText(16, CLR_TEXT, "Roboto-Regular", EAlign::Center)));
    g->AttachControl(new ICaptionControl(
      IRECT(rMix.L, rMix.B+4.f, rMix.R, rMix.B+26.f),
      (int)kParamMix,
      IText(14, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));

    // BYPASS pill
    const float pillW=120.f, pillH=38.f;
    const float footerTop = bg.B - bottom - tabsH;
    float pillLeft = std::min(rFocus.R + 24.f, bg.R - 24.f - pillW);
    float pillTop  = std::min(rFocus.MH()-pillH*0.5f, footerTop - 12.f - pillH);
    g->AttachControl(new PillToggleControl(IRECT(pillLeft, pillTop, pillLeft+pillW, pillTop+pillH),
                                           (int)kParamBypass, "BYPASS"));

    // Tabs
    const IRECT tabsRect(bg.L+24.f, bg.B-24.f-65.f, bg.R-24.f, bg.B-24.f);
    g->AttachControl(new ModeTabsControl(tabsRect, (int)kParamProfile));
  };
#endif
}

/*--- UI idle: repintado del espectro ---*/
void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  if (GetUI())
    if (auto* c = GetUI()->GetControlWithTag(kTagPlot))
      c->SetDirty(false);
#endif
}

#if IPLUG_DSP
void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  gSR.store((float)GetSampleRate(), std::memory_order_relaxed);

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

    RBPush(nIn>1 ? 0.5f*(inL+inR) : inL); // PRE al espectro

    float wetL = inL, wetR = inR;
    if (!bypass)
    {
      const float procL = (float)(inL * focusG);
      const float procR = (float)(inR * focusG);
      wetL = (float)(mix01 * procL + (1.0 - mix01) * inL);
      wetR = (float)(mix01 * procR + (1.0 - mix01) * inR);
    }

    if (nOut>0) outputs[0][s] = wetL;
    if (nOut>1) outputs[1][s] = wetR;
  }
}
#endif
