#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include <cmath>
#include <algorithm>
#include <atomic>
#include <vector>
#include <array>
#include <complex>
#include <cstdio>

using namespace iplug;
using namespace igraphics;

/*=============================  TAGS UI  =============================*/
// kTagPlot viene del .h (NO redefinir)
constexpr int kCtrlTagMeter = 1001; // tag del medidor (UI)

/*=============================  Colores + helpers  =============================*/
static const IColor CLR_TEXT  = IColor(255, 30, 30, 30);
static const IColor TXT_LIGHT = IColor(235,235,235,235);
static const IColor TXT_DIM   = IColor(200,215,215,215);

static inline IRECT DRect(const IRECT& c, float x, float y, float w, float h){ return {c.L+x, c.T+y, c.L+x+w, c.T+y+h}; }
static inline IRECT CenterTop(const IRECT& c, float w, float h, float top){ const float xx=c.MW()-w*0.5f; return {xx,top,xx+w,top+h}; }
static inline float DegToRad(float d){ return d * 3.141592653589793f / 180.f; }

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

/*=============================  Fondo “card” con biselado pro (cacheado) =============================*/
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
    IRECT r = { std::floor(rin.L+0.5f), std::floor(rin.T+0.5f),
                std::floor(rin.R+0.5f), std::floor(rin.B+0.5f) };

    const float R  = 26.f;
    const IRECT ro = r;                 // outer
    const IRECT ri = r.GetPadded(-2.f); // inner (bisel)
    const IRECT rx = r.GetPadded(-8.f); // interior “pulido”

    // Sombras exteriores
    gg.FillRoundRect(IColor(18, 0, 0, 0), ro.GetPadded(6.f), R+5.f);
    gg.FillRoundRect(IColor(28, 0, 0, 0), ro.GetPadded(3.f), R+2.f);

    // Aluminio satinado
    IPattern alu = IPattern::CreateLinearGradient(ro.MW(), ro.T, ro.MW(), ro.B);
    alu.AddStop(IColor(255, 243,245,247), 0.00f);
    alu.AddStop(IColor(255, 236,239,244), 0.45f);
    alu.AddStop(IColor(255, 228,233,239), 1.00f);
    gg.PathClear(); gg.PathRoundRect(ro, R); gg.PathFill(alu);

    // Borde exterior
    gg.PathClear(); gg.PathRoundRect(ro, R); gg.PathStroke(IColor(140, 25, 25, 25), 1.4f);

    // Bisel interior (highlight arriba + sombra abajo)
    IPattern hi = IPattern::CreateLinearGradient(ri.MW(), ri.T, ri.MW(), ri.B);
    hi.AddStop(IColor(110, 255,255,255), 0.0f);
    hi.AddStop(IColor(  0, 255,255,255), 0.6f);
    gg.PathClear(); gg.PathRoundRect(ri, R-2.f); gg.PathStroke(hi, 1.1f);

    IPattern sh = IPattern::CreateLinearGradient(ri.MW(), ri.T, ri.MW(), ri.B);
    sh.AddStop(IColor(  0, 0,0,0), 0.3f);
    sh.AddStop(IColor(110,  0,0,0), 1.0f);
    gg.PathClear(); gg.PathRoundRect(ri.GetPadded(-0.5f), R-2.5f); gg.PathStroke(sh, 1.1f);

    // Pulido interior sutil
    IPattern polish = IPattern::CreateRadialGradient(rx.MW(), rx.MH(), rx.W()*0.75f);
    polish.AddStop(IColor(22, 255,255,255), 0.0f);
    polish.AddStop(IColor( 0, 255,255,255), 1.0f);
    gg.PathClear(); gg.PathRoundRect(rx, R-8.f); gg.PathFill(polish);
  }
};

/*=============================  Ring-buffers PRE/POST =============================*/
static constexpr uint32_t RB_CAP = 1u<<15;

// PRE (por si lo quieres usar)
alignas(64) static float gRB[RB_CAP];
static std::atomic<uint32_t> gRBWrite{0};
static inline void RBPrePush(float s)
{
  uint32_t w = gRBWrite.load(std::memory_order_relaxed);
  gRB[w & (RB_CAP-1)] = s;
  gRBWrite.store(w + 1, std::memory_order_release);
}

// POST (espectro+medidor)
alignas(64) static float gRBPost[RB_CAP];
static std::atomic<uint32_t> gRBPostWrite{0};
static inline void RBPostPush(float s)
{
  uint32_t w = gRBPostWrite.load(std::memory_order_relaxed);
  gRBPost[w & (RB_CAP-1)] = s;
  gRBPostWrite.store(w + 1, std::memory_order_release);
}

// SR para UI
static std::atomic<float> gSR{48000.f};

/*=============================  FFT =============================*/
struct Cx { float r,i; };
static inline int ilog2i(int n) { int r = 0; while ((1 << r) < n) ++r; return r; }
static inline void FFTRadix2(Cx* a, int n)
{
  int j=0;
  for (int i=1;i<n;i++) { int bit = n>>1; for (; j&bit; bit>>=1) j &= ~bit; j |= bit; if (i<j) std::swap(a[i], a[j]); }
  const int L = ilog2i(n);
  static int   sCachedN = 0;
  static float sWcos[32], sWsin[32];
  if (sCachedN != n) { for (int s=1; s<=L; ++s){ const int len = 1<<s; const float ang = -2.f * 3.141592653589793f / (float)len; sWcos[s]=std::cos(ang); sWsin[s]=std::sin(ang);} sCachedN=n; }
  for (int s=1; s<=L; ++s)
  {
    const int len = 1 << s; const float wlenr = sWcos[s], wleni = sWsin[s];
    for (int i=0;i<n;i+=len)
    {
      float wr=1.f, wi=0.f; const int half=len>>1;
      for (int k=0;k<half;k++)
      {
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

/*=============================  Espectro POST con ÁREAS por modo =============================*/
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

    for (int m=0;m<4;++m){
      mModeSpec[m].resize(N/2);
      mModeSmooth[m].assign(N/2, DB_MIN);
    }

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

    // Área base (POST)
    g.PathClear();
    bool first = true;
    for (int i = 1; i < (int)mSpec.size(); i += stride)
    {
      const float x = L + W * mBinX[i];
      const float y = DBToY(mSpec[i], T, B);
      if (first) { g.PathMoveTo(x, y); first = false; } else { g.PathLineTo(x, y); }
    }
    g.PathLineTo(L+W, B); g.PathLineTo(L, B); g.PathClose();
    g.PathFill(IColor(70, 255,215,80));

    // Línea base suavizada
    g.PathClear(); first = true;
    for (int i = 1; i < (int)mSmooth.size(); i += stride)
    {
      const float x = L + W * mBinX[i];
      const float y = DBToY(mSmooth[i], T, B);
      if (first) { g.PathMoveTo(x, y); first = false; } else { g.PathLineTo(x, y); }
    }
    g.PathStroke(IColor(255,235,235,235), 1.8f);

    // Áreas por modo (activos)
    const int mask = GetDelegate()->GetParam((int)kParamProfile)->Int();
    const IColor modeStroke[4] = {
      IColor(255,246,196, 92), // AUTO
      IColor(255,255,140, 60), // WARM
      IColor(255,180,120,255), // NOISE
      IColor(255,120,210,255)  // AIR
    };
    auto WithAlpha = [](IColor c, int a){ return IColor(a, c.R, c.G, c.B); };
    IStrokeOptions so; so.mJoinOption=ELineJoin::Round; so.mCapOption=ELineCap::Round;

    for (int m=0; m<4; ++m)
    {
      if (!(mask & (1<<m))) continue;

      // Relleno
      g.PathClear();
      bool firstM = true;
      for (int i = 1; i < (int)mModeSmooth[m].size(); i += stride)
      {
        const float x = L + W * mBinX[i];
        const float y = DBToY(mModeSmooth[m][i], T, B);
        if (firstM) { g.PathMoveTo(x, y); firstM = false; } else { g.PathLineTo(x, y); }
      }
      g.PathLineTo(L+W, B); g.PathLineTo(L, B); g.PathClose();
      g.PathFill(WithAlpha(modeStroke[m], 70));

      // Trazo
      g.PathClear(); firstM = true;
      for (int i = 1; i < (int)mModeSmooth[m].size(); i += stride)
      {
        const float x = L + W * mBinX[i];
        const float y = DBToY(mModeSmooth[m][i], T, B);
        if (firstM) { g.PathMoveTo(x, y); firstM = false; } else { g.PathLineTo(x, y); }
      }
      g.PathStroke(WithAlpha(modeStroke[m], 170), 1.5f, so, nullptr);
    }
  }

  void OnResize() override { mGrid = nullptr; }
  void OnRescale() override { mGrid = nullptr; }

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

  void EnsureAxisCache()
  {
    const float fs = gSR.load(std::memory_order_relaxed);
    if (fs != mCachedSR)
    {
      for (int i = 1; i < N/2; ++i) mBinX[i] = FreqToX((fs * i) / (float)N);
      mCachedSR = fs;
    }
  }

  void DrawGrid(IGraphics& g)
  {
    const float RND = 18.f;
    g.FillRoundRect(IColor(255,13,15,18), mRECT, RND);
    g.PathRoundRect(mRECT, RND); g.PathStroke(IColor(160,40,45,55), 1.2f);

    const IRECT pr = PlotRect();

    const float dBvals[] = {0.f,-12.f,-24.f,-36.f,-48.f,-60.f};
    for (float dB : dBvals)
    {
      float y = DBToY(dB, pr.T, pr.B);
      g.DrawLine(IColor(dB==0.f ? 100 : 45, 255,255,255), pr.L, y, pr.R, y, nullptr, dB==0.f ? 1.8f : 1.f);
      char buf[16]; std::snprintf(buf, sizeof(buf), "%.0f dB", dB);
      g.DrawText(IText(11, TXT_DIM, "Roboto-Regular", EAlign::Near, EVAlign::Middle),
                 buf, IRECT(pr.L+6.f, y-8.f, pr.L+60.f, y+8.f));
    }
    const float fMarks[] = {50.f,100.f,200.f,500.f,1000.f,2000.f,5000.f,10000.f,20000.f};
    for (float f : fMarks)
    {
      float x = pr.L + (pr.W() * FreqToX(f));
      g.DrawLine(IColor(30,255,255,255), x, pr.T, x, pr.B, nullptr, 1.f);
      char buf[16];
      if (f >= 1000.f) std::snprintf(buf, sizeof(buf), "%.0fk", f/1000.f);
      else std::snprintf(buf, sizeof(buf), "%.0f", f);
      g.DrawText(IText(11, TXT_DIM, "Roboto-Regular", EAlign::Center, EVAlign::Middle),
                 buf, IRECT(x-18.f, pr.B+2.f, x+18.f, pr.B+LABEL_H));
    }
    g.PathRect(pr); g.PathStroke(IColor(120,255,255,255), 1.2f);
  }

  void Step()
  {
    const uint32_t w  = gRBPostWrite.load(std::memory_order_acquire);
    if (w < (uint32_t)N) return;

    static float in[N];
    for (int i = 0; i < N; ++i)
    {
      const uint32_t idx = (w - N + i) & (RB_CAP - 1);
      in[i] = gRBPost[idx];
    }

    // ===== FFT base (POST) =====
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

    // ===== Suavizado (una sola vez) =====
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

    // ===== Overlays por modo =====
    const int mask = GetDelegate()->GetParam((int)kParamProfile)->Int();

    struct UIBiquad {
      double b0=1,b1=0,b2=0,a1=0,a2=0; double z1=0,z2=0;
      float process(float x){ const double y=b0*x+z1; z1=b1*x+z2-a1*y; z2=b2*x-a2*y; return (float)y; }
      void setHighPass(double Fs,double fc,double Q){ const double w0=2.0*M_PI*fc/Fs,c=std::cos(w0),s=std::sin(w0); const double a=s/(2.0*Q),a0=1.0+a; b0=(1.0+c)/2.0/a0; b1=-(1.0+c)/a0; b2=(1.0+c)/2.0/a0; a1=-2.0*c/a0; a2=(1.0-a)/a0; }
      void setLowPass (double Fs,double fc,double Q){ const double w0=2.0*M_PI*fc/Fs,c=std::cos(w0),s=std::sin(w0); const double a=s/(2.0*Q),a0=1.0+a; b0=(1.0-c)/2.0/a0; b1=(1.0-c)/a0; b2=(1.0-c)/2.0/a0; a1=-2.0*c/a0; a2=(1.0-a)/a0; }
      void setPeak    (double Fs,double fc,double Q,double g){ const double A=std::pow(10.0,g/40.0); const double w0=2.0*M_PI*fc/Fs,c=std::cos(w0),s=std::sin(w0); const double a=s/(2.0*Q),a0=1.0+a/A; b0=(1.0+a*A)/a0; b1=(-2.0*c)/a0; b2=(1.0-a*A)/a0; a1=(-2.0*c)/a0; a2=(1.0-a/A)/a0; }
      void setLowShelf(double Fs,double fc,double slope,double g){ const double A=std::pow(10.0,g/40.0); const double w0=2.0*M_PI*fc/Fs,c=std::cos(w0),s=std::sin(w0); const double a=s/2.0*std::sqrt((A+1.0/A)*(1.0/slope-1.0)+2.0); const double a0=(A+1)+(A-1)*c+2*std::sqrt(A)*a; b0=A*((A+1)-(A-1)*c+2*std::sqrt(A)*a)/a0; b1=2*A*((A-1)-(A+1)*c)/a0; b2=A*((A+1)-(A-1)*c-2*std::sqrt(A)*a)/a0; a1=-2*((A-1)+(A+1)*c)/a0; a2=((A+1)+(A-1)*c-2*std::sqrt(A)*a)/a0; }
      void setHighShelf(double Fs,double fc,double slope,double g){ const double A=std::pow(10.0,g/40.0); const double w0=2.0*M_PI*fc/Fs,c=std::cos(w0),s=std::sin(w0); const double a=s/2.0*std::sqrt((A+1.0/A)*(1.0/slope-1.0)+2.0); const double a0=(A+1)-(A-1)*c+2*std::sqrt(A)*a; b0=A*((A+1)+(A-1)*c+2*std::sqrt(A)*a)/a0; b1=-2*A*((A-1)+(A+1)*c)/a0; b2=A*((A+1)+(A-1)*c-2*std::sqrt(A)*a)/a0; a1=2*((A-1)-(A+1)*c)/a0; a2=((A+1)-(A-1)*c-2*std::sqrt(A)*a)/a0; }
    };

    auto build = [&](int mode, double Fs, std::vector<UIBiquad>& ch){
      ch.clear(); UIBiquad q;
      if(mode==0){ q.setHighPass(Fs,80.0,0.707); ch.push_back(q); q.setPeak(Fs,3000.0,1.0,+2.0); ch.push_back(q); q.setHighShelf(Fs,8000.0,1.0,+3.0); ch.push_back(q); }
      else if(mode==1){ q.setLowShelf(Fs,150.0,1.0,+4.0); ch.push_back(q); q.setHighShelf(Fs,8000.0,1.0,-1.0); ch.push_back(q); }
      else if(mode==2){ q.setHighPass(Fs,120.0,0.707); ch.push_back(q); q.setLowPass(Fs,12000.0,0.707); ch.push_back(q); }
      else if(mode==3){ q.setHighShelf(Fs,12000.0,1.0,+6.0); ch.push_back(q); }
    };

    for (int m=0;m<4;++m)
    {
      if(!(mask & (1<<m))) continue;

      std::vector<UIBiquad> chain; build(m, fs, chain);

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

private:
  ILayerPtr mGrid;
  std::vector<float> mWindow;
  std::vector<Cx>    mTmp;
  std::vector<float> mSpec, mSmooth;
  std::array<std::vector<float>,4> mModeSpec;
  std::array<std::vector<float>,4> mModeSmooth;
  std::vector<float> mBinX;
  float  mCachedSR = -1.f;
};

/*=============================  AUTO: objetivos de Focus/Mix =============================*/
static inline void ComputeAutoTargets(int mask, double& tgtFocus, double& tgtMix)
{
  tgtFocus = 8.0;   // dB
  tgtMix   = 88.0;  // %

  if (mask & 0x4) {        // NOISE
    tgtFocus = 11.0; tgtMix = 94.0;
  }
  else if (mask & 0x8) {   // AIR
    tgtFocus = 9.0;  tgtMix = 90.0;
  }
  else if (mask & 0x2) {   // WARM
    tgtFocus = 7.0;  tgtMix = 86.0;
  }
}

/*=============================  Tabs (pill; LEDs por color; AUTO mueve Focus/Mix) =============================*/
class ModeTabsControl final : public IControl
{
public:
  ModeTabsControl(const IRECT& r, int paramIdx, float btnW, float btnH, float gap=18.f)
  : IControl(r,paramIdx), mBtnW(btnW), mBtnH(btnH), mGap(gap) {}

  void Draw(IGraphics& g) override
  {
    static const char* L[4] = {"AUTO","WARM","NOISE","AIR"};
    const int mask = GetDelegate()->GetParam(GetParamIdx())->Int();

    const IColor ledC[4] = {
      IColor(255,246,196, 92), // AUTO
      IColor(255,255,140, 60), // WARM
      IColor(255,180,120,255), // NOISE
      IColor(255,120,210,255)  // AIR
    };

    const float total = mBtnW*4.f + mGap*3.f;
    float x = mRECT.MW() - total*0.5f;
    const float y = mRECT.MH() - mBtnH*0.5f;
    const float R = 8.f;

    for (int i=0;i<4;i++)
    {
      const bool on = (mask & (1<<i)) != 0;
      IRECT b(x, y, x+mBtnW, y+mBtnH);

      IPattern p = IPattern::CreateLinearGradient(b.L, b.T, b.L, b.B);
      if (on) { p.AddStop(IColor(255,245,194,26), 0.f); p.AddStop(IColor(255,245,194,26), 1.f); }
      else    { p.AddStop(IColor(255, 64, 64, 64), 0.f); p.AddStop(IColor(255, 44, 44, 44), 1.f); }

      g.PathClear(); g.PathRoundRect(b, R); g.PathFill(p);
      g.PathClear(); g.PathRoundRect(b, R); g.PathStroke(IColor(140, 0, 0, 0), 1.f);

      IText t(18, COLOR_WHITE, "Roboto-Regular", EAlign::Center, EVAlign::Middle);
      g.DrawText(t, L[i], b);

      // LED por modo (color) + halo
      if(on){
        const IColor c = ledC[i];
        const float cx = b.R - 14.f, cy = b.MH();
        g.FillCircle(IColor(70, c.R, c.G, c.B), cx, cy, 6.0f); // halo
        g.FillCircle(c, cx, cy, 3.6f);                         // núcleo
        g.PathClear(); g.PathEllipse(cx, cy, 3.6f, 3.6f);
        g.PathStroke(IColor(160,255,255,255), 1.f);
      }

      x += mBtnW + mGap;
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override { ToggleHit(x,y); }
  void OnMouseDrag(float x, float y, float, float, const IMouseMod&) override { ToggleHit(x,y); }

private:
  float mBtnW, mBtnH, mGap;

  void NudgeAutoTargets(int newMask)
  {
    double tgtFocus, tgtMix;
    ComputeAutoTargets(newMask, tgtFocus, tgtMix);

    IEditorDelegate* d = GetDelegate();
    if (!d) return;

    if (IParam* pF = d->GetParam((int)kParamFocus))
      d->SendParameterValueFromUI((int)kParamFocus, pF->ToNormalized(tgtFocus));
    if (IParam* pM = d->GetParam((int)kParamMix))
      d->SendParameterValueFromUI((int)kParamMix, pM->ToNormalized(tgtMix));
  }

  void ToggleHit(float x, float y)
  {
    const float total = mBtnW*4.f + mGap*3.f;
    float xx = mRECT.MW() - total*0.5f;
    const float yy = mRECT.MH() - mBtnH*0.5f;

    int mask = GetDelegate()->GetParam(GetParamIdx())->Int();

    for(int i=0;i<4;i++)
    {
      IRECT b(xx, yy, xx+mBtnW, yy+mBtnH);
      if(b.Contains(x,y))
      {
        const bool wasAutoOn = (mask & 0x1) != 0; // AUTO antes
        mask ^= (1<<i); // toggle bit i

        IParam* pModes = GetDelegate()->GetParam(GetParamIdx());
        GetDelegate()->SendParameterValueFromUI(GetParamIdx(), pModes->ToNormalized(mask));

        const bool nowAutoOn = (mask & 0x1) != 0;
        if (i == 0 && !wasAutoOn && nowAutoOn)
          NudgeAutoTargets(mask);

        SetDirty(false);
        return;
      }
      xx += mBtnW + mGap;
    }
  }
};

/*=============================  F1UI: Knobs + Botón “pill” + Medidor =============================*/
namespace F1UI {

/*------------------  Knob plano con puntero (aguja NEGRA, aro fino)  ------------------*/
struct FlatKnobStyle
{
  IColor rim      = IColor(255,  25,  25,  25);
  IColor faceTop  = IColor(255, 255,218, 88);
  IColor faceBot  = IColor(255, 245,194, 26);
  IColor mark     = IColor(255,  30,  30,  30); // aguja negra
  float  faceFrac = 0.89f;
  float  innerFrac= 0.20f;
  float  outerFrac= 0.68f;
  float  markThk  = 4.0f;
};

class FlatPointerKnob final : public IKnobControlBase
{
public:
  FlatPointerKnob(const IRECT& b, int paramIdx,
                  float startDeg = -225.f, float endDeg = 45.f,
                  const FlatKnobStyle& st = {})
  : IKnobControlBase(b, paramIdx), mStart(startDeg), mEnd(endDeg), mSt(st)
  {
    SetGearing(4.0);
  }

  void Draw(IGraphics& g) override
  {
    const float r  = std::min(mRECT.W(), mRECT.H()) * 0.5f;
    const float cx = mRECT.MW(), cy = mRECT.MH();

    // aro externo negro
    g.FillCircle(mSt.rim, cx, cy, r);

    // cara
    IPattern face = IPattern::CreateLinearGradient(cx, cy - r*mSt.faceFrac, cx, cy + r*mSt.faceFrac);
    face.AddStop(mSt.faceTop, 0.0f);
    face.AddStop(mSt.faceBot, 1.0f);
    g.PathClear();
    g.PathCircle(cx, cy, r*mSt.faceFrac);
    g.PathFill(face);

    // puntero (negro)
    const float kPI = 3.141592653589793f;
    const float ang = float(mStart * kPI/180.f) + float(GetValue()) * float((mEnd - mStart) * kPI/180.f);
    const float r1  = r * mSt.innerFrac, r2 = r * mSt.outerFrac;

    IStrokeOptions so; so.mCapOption = ELineCap::Round;
    g.PathClear();
    g.PathMoveTo(cx + r1*std::cos(ang), cy + r1*std::sin(ang));
    g.PathLineTo(cx + r2*std::cos(ang), cy + r2*std::sin(ang));
    g.PathStroke(mSt.mark, mSt.markThk, so, nullptr);

    // fino contorno
    g.PathClear();
    g.PathCircle(cx, cy, r*mSt.faceFrac);
    g.PathStroke(IColor(60, 0, 0, 0), r * 0.02f);
  }

private:
  float mStart, mEnd;
  FlatKnobStyle mSt;
};

/*------------------  Botón “pill”  ------------------*/
class PillToggleControl final : public IControl
{
public:
  PillToggleControl(const IRECT& r, int paramIdx, const char* label = "")
  : IControl(r, paramIdx), mLabel(label) {}

  void Draw(IGraphics& g) override
  {
    const bool on = GetDelegate()->GetParam(GetParamIdx())->Bool();
    IPattern p = IPattern::CreateLinearGradient(mRECT.L, mRECT.T, mRECT.L, mRECT.B);
    if (on) { p.AddStop(IColor(255,245,194,26), 0.f); p.AddStop(IColor(255,245,194,26), 1.f); }
    else    { p.AddStop(IColor(255, 64, 64, 64), 0.f); p.AddStop(IColor(255, 44, 44, 44), 1.f); }

    g.PathClear(); g.PathRoundRect(mRECT, 8.f); g.PathFill(p);
    g.PathClear(); g.PathRoundRect(mRECT, 8.f); g.PathStroke(IColor(140, 0, 0, 0), 1.f);

    IText t(14, COLOR_WHITE, "Roboto-Regular", EAlign::Center, EVAlign::Middle);
    g.DrawText(t, mLabel.Get(), mRECT);

    if (on) {
      const float cx = mRECT.R - 14.f, cy = mRECT.MH();
      g.FillCircle(IColor(255,246,196,92), cx, cy, 3.4f);
      g.PathClear(); g.PathEllipse(cx, cy, 3.4f, 3.4f);
      g.PathStroke(IColor(150,255,255,255), 1.f);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override { if (mRECT.Contains(x,y)) Toggle(); }
  void OnMouseDrag (float x, float y, float, float, const IMouseMod&) override { if (mRECT.Contains(x,y)) Toggle(); }

private:
  WDL_String mLabel;
  void Toggle()
  {
    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    const bool now = !p->Bool();
    GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized(now));
    SetDirty(false);
  }
};

/*------------------  Medidor post (peak + RMS + clip)  ------------------*/
struct MeterStyle
{
  float dBMin = -60.f, dBMax = 6.f;
  IColor base    = IColor(255, 38, 38, 38);
  IColor fillRMS = IColor(255,  96, 183, 255);
  IColor fillPK  = IColor(255, 246, 196,  92);
  IColor tick    = IColor(255, 180, 180, 180);
  IColor clip    = IColor(255, 255,  64,  64);
};

class PostMeterControl final : public IControl
{
public:
  PostMeterControl(const IRECT& b) : IControl(b) { mIgnoreMouse=true; mDisablePrompt=true; }

  void SetPeakRMS(float pkDB, float rmsDB, bool clipped)
  {
    mPeakDB  = pkDB;
    mRMSDB   = rmsDB;
    if (clipped) mClipTimer = 0.25f; // 250 ms hold
    SetDirty(false);
  }

  void DecayClip(float dt)
  {
    if (mClipTimer > 0.f) { mClipTimer -= dt; if (mClipTimer < 0.f) mClipTimer = 0.f; SetDirty(false); }
  }

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(mST.base, mBody, mBodyRadius);

    const float yRMS = DBToY(mRMSDB);
    const float yPK  = DBToY(mPeakDB);

    g.FillRect(mST.fillRMS, IRECT(mBar.L, yRMS, mBar.R, mBar.B));
    g.FillRect(mST.fillPK,  IRECT(mBar.L, yPK,  mBar.R, mBar.B));

    // Ticks fijos a -60,-48,-36,-24,-12,0,+6
    {
      static const float kTicks[] = { -60.f, -48.f, -36.f, -24.f, -12.f, 0.f, 6.f };
      IText t(10, IColor(230, 230, 230, 230), "Roboto-Regular", EAlign::Near, EVAlign::Middle);

      for (float dB : kTicks)
      {
        if (dB < mST.dBMin || dB > mST.dBMax) continue;

        const float y = DBToY(dB);
        const bool isZero = std::fabs(dB) < 0.5f;
        g.DrawLine(isZero ? IColor(255,200,200,200) : mST.tick,
                   mScale.L, y, mScale.R, y, nullptr, isZero ? 1.8f : 1.0f);

        char buf[12];
        if (isZero) std::snprintf(buf, sizeof(buf), "0");
        else        std::snprintf(buf, sizeof(buf), "%+.0f", dB);

        g.DrawText(t, buf, IRECT(mScale.L+2.f, y-7.f, mScale.R-2.f, y+7.f));
      }
    }

    if (mClipTimer > 0.f) {
      g.FillRect(mST.clip, mBar.GetFromTop(4.f));
    }
  }

  void OnResize() override  { Layout(); }
  void OnRescale() override { Layout(); }

private:
  MeterStyle mST;
  float mPeakDB = -60.f, mRMSDB = -60.f, mClipTimer = 0.f;
  float mBodyRadius = 8.f;
  IRECT mBody, mScale, mBar;

  void Layout()
  {
    IRECT b = mRECT.GetPadded(-8.f);
    mBody   = b;
    mScale  = b.ReduceFromLeft(24.f);  // espacio para números
    mBar    = b.ReduceFromRight(12.f);
  }

  static inline float ClampDB(float x, float lo, float hi) { return std::max(lo, std::min(x, hi)); }

  float DBToY(float dB) const
  {
    dB = ClampDB(dB, mST.dBMin, mST.dBMax);
    const float t = (dB - mST.dBMin) / (mST.dBMax - mST.dBMin);
    return mBar.B - t * mBar.H();
  }
};

} // namespace F1UI

/*=============================  Plugin  =============================*/
IPlugEffect::IPlugEffect(const iplug::InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  GetParam((int)kParamMix)->InitDouble("Mix", 100.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamFocus)->InitDouble("Focus", 0.0, -24.0, 24.0, 0.1, "dB");
  GetParam((int)kParamBypass)->InitBool("Bypass", false);
  // [AIR NOISE WARM AUTO]
  GetParam((int)kParamProfile)->InitInt("Modes", 1, 0, 15); // AUTO ON por defecto

  // Inicializa Focus/Mix si AUTO está ON al cargar
  {
    const int mask0 = GetParam((int)kParamProfile)->Int();
    double tF=8.0, tM=88.0;
    ComputeAutoTargets(mask0, tF, tM);
    GetParam((int)kParamFocus)->Set(tF);
    GetParam((int)kParamMix)->Set(tM);
  }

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

    const IRECT c  = g->GetBounds();
    const IRECT bg = DRect(c, 1.f, 1.f, 560.f, 610.f);
    g->AttachControl(new PanelMetalLayerControl(bg));

    // Cabecera (reducida aprox 1/3)
    g->AttachControl(new ITextControl(IRECT(bg.L+20.f, bg.T+10.f, bg.L+20.f+360.f, bg.T+48.f),
                                      "FUTURE ONE PLUGINS",
                                      IText(30, CLR_TEXT, "Roboto-Regular", EAlign::Near, EVAlign::Top)));
    g->AttachControl(new ITextControl(IRECT(bg.R-20.f-260.f, bg.T+10.f, bg.R-20.f, bg.T+50.f),
                                      "MIC RACK",
                                      IText(35, CLR_TEXT, "Roboto-Regular", EAlign::Far, EVAlign::Top)));

    // Espectro (POST)
    const float kSpecSideMargin = 24.f;
    const float kSpecTop        = bg.T + 72.f;
    const float kSpecH          = 222.f;
    const IRECT rSpec(bg.L + kSpecSideMargin, kSpecTop, bg.R - kSpecSideMargin, kSpecTop + kSpecH);
    g->AttachControl(new F6SpectrumControl(rSpec), kTagPlot);

    // Medidor (POST) embebido
    {
      const float meterW = 26.f;
      const IRECT rMeter(rSpec.R-8.f-meterW, rSpec.T+8.f, rSpec.R-8.f, rSpec.B-8.f);
      g->AttachControl(new F1UI::PostMeterControl(rMeter), kCtrlTagMeter);
    }

    // GAIN (texto 5px más arriba)
    const float tabsH=65.f, bottom=24.f, gapAboveTabs=20.f;
    const float bigW=201.6f*0.80f, bigH=194.0f*0.80f;
    const float bigTop = bg.B - bottom - tabsH - gapAboveTabs - bigH;
    const IRECT rFocus = CenterTop(c, bigW, bigH, bigTop);

    g->AttachControl(new ITextControl(IRECT(rFocus.L, rFocus.T-27.f, rFocus.R, rFocus.T-9.f),
                                      "GAIN",
                                      IText(26, CLR_TEXT, "Roboto-Regular", EAlign::Center)));

    F1UI::FlatKnobStyle stFocus;
    stFocus.rim     = IColor(255, 25,25,25);
    stFocus.faceTop = IColor(255,255,218, 88);
    stFocus.faceBot = IColor(255,245,194, 26);
    stFocus.faceFrac= 0.89f;
    stFocus.mark    = IColor(255, 30,30,30);
    g->AttachControl(new F1UI::FlatPointerKnob(rFocus, (int)kParamFocus, -225.f, 45.f, stFocus));

    g->AttachControl(new ICaptionControl(
      IRECT(rFocus.L, rFocus.B+6.f, rFocus.R, rFocus.B+26.f),
      (int)kParamFocus,
      IText(14, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));

    // MIX (ámbar como GAIN)
    const float mixW=109.8f, mixH=104.4f;
    const float mixY=rFocus.MH()-mixH*0.5f;
    const IRECT rMix(bg.L+58.f, mixY, bg.L+58.f+mixW, mixY+mixH);
    F1UI::FlatKnobStyle mixSt = stFocus; // mismo estilo ámbar
    g->AttachControl(new F1UI::FlatPointerKnob(rMix, (int)kParamMix, -240.f, 30.f, mixSt));
    g->AttachControl(new ITextControl(IRECT(rMix.L, rMix.T-22.f, rMix.R, rMix.T-4.f),
                                      "MIX", IText(16, CLR_TEXT, "Roboto-Regular", EAlign::Center)));
    g->AttachControl(new ICaptionControl(
      IRECT(rMix.L, rMix.B+4.f, rMix.R, rMix.B+26.f),
      (int)kParamMix,
      IText(14, CLR_TEXT, "Roboto-Regular", EAlign::Center, EVAlign::Middle)
    ));

    // BYPASS pill — +20 px a la derecha
    const float pillW=100.f, pillH=38.f;
    const float footerTop = bg.B - bottom - tabsH;
    float pillLeft = std::min(rFocus.R + 24.f, bg.R - 24.f - pillW);
    pillLeft = std::min(pillLeft + 20.f, bg.R - 24.f - pillW); // +20px
    float pillTop  = std::min(rFocus.MH()-pillH*0.5f, footerTop - 12.f - pillH);
    g->AttachControl(new F1UI::PillToggleControl(
      IRECT(pillLeft, pillTop, pillLeft+pillW, pillTop+pillH),
      (int)kParamBypass, "BYPASS"));

    // Tabs (mismo tamaño que BYPASS)
    const IRECT tabsRect(bg.L+24.f, bg.B-24.f-65.f, bg.R-24.f, bg.B-24.f);
    g->AttachControl(new ModeTabsControl(tabsRect, (int)kParamProfile, pillW, pillH, 18.f));
  };
#endif
}

/*------------- UI idle: espectro + medidor POST -------------*/
static inline void ComputeRBPeakRMS_Post(int N, float& pkDB, float& rmsDB, bool& clip)
{
  const uint32_t w = gRBPostWrite.load(std::memory_order_acquire);
  if (w < (uint32_t)N) { pkDB = rmsDB = -90.f; clip=false; return; }

  double sum=0.0; float p=0.f; bool c=false;
  for (int i=0;i<N;++i)
  {
    const float s = gRBPost[(w - N + i) & (RB_CAP - 1)];
    const float a = std::fabs(s);
    if (a>p) p=a;
    sum += (double)s*(double)s;
    if (a>=1.f) c=true;
  }
  const float rmsAmp = (float) std::sqrt(sum / (double)N);
  pkDB  = (p      >1e-12f)? 20.f*std::log10(p)      : -90.f;
  rmsDB = (rmsAmp >1e-12f)? 20.f*std::log10(rmsAmp) : -90.f;
  clip = c;
}

void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  if (GetUI())
  {
    if (auto* c = GetUI()->GetControlWithTag(kTagPlot))
      c->SetDirty(false);

    if (auto* cm = GetUI()->GetControlWithTag(kCtrlTagMeter))
    {
      if (auto* m = dynamic_cast<F1UI::PostMeterControl*>(cm))
      {
        float pkDB, rmsDB; bool clip;
        ComputeRBPeakRMS_Post(1024, pkDB, rmsDB, clip);
        m->DecayClip(1.f/float(PLUG_FPS));
        m->SetPeakRMS(pkDB, rmsDB, clip);
      }
    }
  }
#endif
}

/*=============================  DSP (igual a tu versión)  =============================*/
#if IPLUG_DSP

struct Biquad
{
  double b0=1, b1=0, b2=0, a1=0, a2=0;
  double z1L=0, z2L=0, z1R=0, z2R=0;

  inline void reset() { z1L=z2L=z1R=z2R=0; }

  inline void setHighPass(double fs, double fc, double Q)
  {
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q);
    const double a0 = 1.0 + alpha;
    b0 =  (1.0 + c)/2.0 / a0;
    b1 = -(1.0 + c)     / a0;
    b2 =  (1.0 + c)/2.0 / a0;
    a1 =  -2.0*c        / a0;
    a2 =   (1.0 - alpha)/ a0;
  }

  inline void setLowPass(double fs, double fc, double Q)
  {
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q);
    const double a0 = 1.0 + alpha;
    b0 = (1.0 - c)/2.0 / a0;
    b1 =  1.0 - c     / a0;
    b2 = (1.0 - c)/2.0 / a0;
    a1 = -2.0*c       / a0;
    a2 = (1.0 - alpha)/ a0;
  }

  inline void setPeak(double fs, double fc, double Q, double gainDB)
  {
    const double A = std::pow(10.0, gainDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q);
    const double a0 = 1.0 + alpha/A;
    b0 = (1.0 + alpha*A) / a0;
    b1 = (-2.0*c)        / a0;
    b2 = (1.0 - alpha*A) / a0;
    a1 = (-2.0*c)        / a0;
    a2 = (1.0 - alpha/A) / a0;
  }

  inline void setLowShelf(double fs, double fc, double slope, double gainDB)
  {
    const double A = std::pow(10.0, gainDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/2.0 * std::sqrt( (A + 1.0/A) * (1.0/slope - 1.0) + 2.0 );
    const double a0 = (A+1) + (A-1)*c + 2*std::sqrt(A)*alpha;
    b0 =  A * ( (A+1) - (A-1)*c + 2*std::sqrt(A)*alpha ) / a0;
    b1 =  2*A * ( (A-1) - (A+1)*c ) / a0;
    b2 =  A * ( (A+1) - (A-1)*c - 2*std::sqrt(A)*alpha ) / a0;
    a1 = -2 * ( (A-1) + (A+1)*c ) / a0;
    a2 = ( (A+1) + (A-1)*c - 2*std::sqrt(A)*alpha ) / a0;
  }

  inline void setHighShelf(double fs, double fc, double slope, double gainDB)
  {
    const double A = std::pow(10.0, gainDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/2.0 * std::sqrt( (A + 1.0/A) * (1.0/slope - 1.0) + 2.0 );
    const double a0 = (A+1) - (A-1)*c + 2*std::sqrt(A)*alpha;
    b0 =  A * ( (A+1) + (A-1)*c + 2*std::sqrt(A)*alpha ) / a0;
    b1 = -2*A * ( (A-1) + (A+1)*c ) / a0;
    b2 =  A * ( (A+1) + (A-1)*c - 2*std::sqrt(A)*alpha ) / a0;
    a1 =  2 * ( (A-1) - (A+1)*c ) / a0;
    a2 = ( (A+1) - (A-1)*c - 2*std::sqrt(A)*alpha ) / a0;
  }

  inline void processLR(float& L, float& R)
  {
    const double yL = b0*L + z1L;  z1L = b1*L + z2L - a1*yL;  z2L = b2*L - a2*yL;  L = (float) yL;
    const double yR = b0*R + z1R;  z1R = b1*R + z2R - a1*yR;  z2R = b2*R - a2*yR;  R = (float) yR;
  }
};

struct MicRackChain
{
  enum { kMaxStages = 12 };
  Biquad st[kMaxStages];
  int    nStages = 0;
  int    lastMask = -1;
  double lastSR = 0.0;

  void update(double fs, int mask)
  {
    if (fs == lastSR && mask == lastMask) return;
    lastSR = fs;
    lastMask = mask;
    for (int i=0;i<kMaxStages;i++){ st[i].reset(); st[i].b0=1; st[i].b1=st[i].b2=st[i].a1=st[i].a2=0; }
    nStages = 0;

    auto addAUTO = [&](){
      st[nStages++].setHighPass (fs, 80.0, 0.707);
      st[nStages++].setPeak     (fs, 3000.0, 1.0, +2.0);
      st[nStages++].setHighShelf(fs, 8000.0, 1.0, +3.0);
    };
    auto addWARM = [&](){
      st[nStages++].setLowShelf (fs, 150.0, 1.0, +4.0);
      st[nStages++].setHighShelf(fs, 8000.0, 1.0, -1.0);
    };
    auto addNOISE = [&](){
      st[nStages++].setHighPass (fs, 120.0, 0.707);
      st[nStages++].setLowPass  (fs, 12000.0, 0.707);
    };
    auto addAIR = [&](){
      st[nStages++].setHighShelf(fs, 12000.0, 1.0, +6.0);
    };

    if (mask & 0x1) addAUTO();
    if (mask & 0x2) addWARM();
    if (mask & 0x4) addNOISE();
    if (mask & 0x8) addAIR();
  }

  inline void process(float& L, float& R)
  {
    float yl=L, yr=R;
    for (int i=0;i<nStages;i++){ st[i].processLR(yl, yr); }
    L = yl; R = yr;
  }
};

static MicRackChain gChain;

void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  const double fs = GetSampleRate();
  gSR.store((float)fs, std::memory_order_relaxed);

  const double mix01   = GetParam((int)kParamMix)->Value() / 100.0;
  const double gainDB  = GetParam((int)kParamFocus)->Value();
  const float  gainLin = (float) iplug::DBToAmp(gainDB);
  const bool   bypass  = GetParam((int)kParamBypass)->Bool();
  const int    mask    = GetParam((int)kParamProfile)->Int();

  gChain.update(fs, mask);

  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();

  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn>0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn>1 ? (float)inputs[1][s] : inL);

    RBPrePush(nIn>1 ? 0.5f*(inL+inR) : inL); // PRE

    float dryL = inL, dryR = inR;
    float wetL = inL, wetR = inR;

    if (!bypass && gChain.nStages > 0)
    {
      gChain.process(wetL, wetR);
      wetL *= gainLin; wetR *= gainLin;
      wetL = (float)((1.0 - mix01)*dryL + mix01*wetL);
      wetR = (float)((1.0 - mix01)*dryR + mix01*wetR);
    }
    else
    {
      wetL = dryL; wetR = dryR;
    }

    if (nOut>0) outputs[0][s] = wetL;
    if (nOut>1) outputs[1][s] = wetR;

    RBPostPush(nOut>1 ? 0.5f*(wetL+wetR) : wetL); // POST
  }
}
#endif // IPLUG_DSP
