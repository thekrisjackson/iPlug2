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

/*=============================  Helpers / colores  =============================*/
static const IColor CLR_TEXT = IColor(255, 30,30,30);
static const IColor TXT_DIM  = IColor(200,215,215,215);

static inline IRECT DRect(const IRECT& c, float x, float y, float w, float h){ return {c.L+x, c.T+y, c.L+x+w, c.T+y+h}; }
static inline IRECT CenterTop(const IRECT& c, float w, float h, float top){ const float xx=c.MW()-w*0.5f; return {xx,top,xx+w,top+h}; }
static inline float DegToRad(float d){ return d * 3.14159265358979f / 180.f; }

/*=============================  Fondo satinado cacheado (sin HasLayerSupport)  =============================*/
class PanelMetalLayerControl final : public IControl
{
public:
  PanelMetalLayerControl(const IRECT& bounds) : IControl(bounds) {}
  void Draw(IGraphics& g) override
  {
    // Intento de dibujar en layer
    if(!mLayer || mLayer->Bounds()!=mRECT)
    {
      g.StartLayer(this, mRECT);
      DrawMetal(g, mRECT);
      mLayer = g.EndLayer();
    }
    // Si hay layer válido lo usamos, si no, dibujamos directo (fallback)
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
    const float R = 26.f;

    gg.FillRoundRect(IColor(26,0,0,0), r.GetPadded(10.f), R+6.f);
    gg.FillRoundRect(IColor(20,0,0,0),  r.GetPadded(6.f),  R+3.f);

    IPattern satin = IPattern::CreateLinearGradient(r.MW(), r.T, r.MW(), r.B);
    satin.AddStop(IColor(255,255,255,255), 0.00f);
    satin.AddStop(IColor(255,248,250,253), 0.45f);
    satin.AddStop(IColor(255,242,245,248), 1.00f);
    gg.PathClear(); gg.PathRoundRect(r, R); gg.PathFill(satin);

    gg.PathClear(); gg.PathRoundRect(r, R);
    gg.PathStroke(IColor(120,255,255,255), 1.4f, IStrokeOptions(), nullptr);
    gg.PathClear(); gg.PathRoundRect(r.GetPadded(-0.8f), R-0.8f);
    gg.PathStroke(IColor(90,190,195,205), 1.2f, IStrokeOptions(), nullptr);

    IRECT rsheen(r.L+6.f, r.T+6.f, r.R-6.f, r.T+6.f+std::min(32.f, r.H()*0.18f));
    IPattern sheen = IPattern::CreateLinearGradient(rsheen.MW(), rsheen.T, rsheen.MW(), rsheen.B);
    sheen.AddStop(IColor(80,255,255,255), 0.0f);
    sheen.AddStop(IColor(0, 255,255,255), 1.0f);
    gg.PathClear(); gg.PathRoundRect(rsheen, R-8.f); gg.PathFill(sheen);

    IRECT frame = r.GetPadded(-10.f);
    gg.PathClear(); gg.PathRoundRect(frame, R-10.f);
    gg.PathStroke(IColor(80,220,224,230), 1.0f, IStrokeOptions(), nullptr);
  }
};

/*=============================  Ring-buffers PRE/POST  =============================*/
static constexpr uint32_t RB_CAP = 1u<<15;
alignas(64) static float gRBPre [RB_CAP];      // Espectro PRE (mono avg)
alignas(64) static float gRBPost[RB_CAP];      // Espectro POST (mono avg)
alignas(64) static float gRBPostL[RB_CAP];     // Medidor L
alignas(64) static float gRBPostR[RB_CAP];     // Medidor R

static std::atomic<uint32_t> gRBWritePre{0};
static std::atomic<uint32_t> gRBWritePost{0};  // índice común para Post mono + L/R
static std::atomic<float>    gSR{48000.f};

static inline void RBPushPre(float s){
  uint32_t w = gRBWritePre.load(std::memory_order_relaxed);
  gRBPre[w & (RB_CAP-1)] = s;
  gRBWritePre.store(w + 1, std::memory_order_release);
}
static inline void RBPushPostStereo(float l, float r){
  uint32_t w = gRBWritePost.load(std::memory_order_relaxed);
  const uint32_t idx = w & (RB_CAP-1);
  gRBPost [idx] = 0.5f*(l+r); // espectro mono
  gRBPostL[idx] = l;          // medidor L
  gRBPostR[idx] = r;          // medidor R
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

/*=============================  Espectro + medidor lateral POST  =============================*/
class F6SpectrumControl final : public IControl
{
public:
  static constexpr int   N      = 1024;
  static constexpr float OCT_BW = 1.f/6.f;

  F6SpectrumControl(const IRECT& bounds) : IControl(bounds)
  {
    // Ventana Hann y ganancia coherente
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

    // Colores por modo
    IColor preFillCol, postLineCol;
    {
      int mode = 0;
      if (GetDelegate())
        mode = GetDelegate()->GetParam((int)kParamProfile)->Int(); // 0..3
      switch (mode)
      {
        case 0: preFillCol=IColor(100,246,128,186); postLineCol=IColor(255,250,220,250); break; // VOCAL
        case 1: preFillCol=IColor(100,246,196, 92); postLineCol=IColor(255,240,240,240); break; // DRUM
        case 2: preFillCol=IColor(100, 72,200,200); postLineCol=IColor(255,220,245,245); break; // INSTR
        case 3: default:   preFillCol=IColor(100, 92,160,246); postLineCol=IColor(255,220,230,255); break; // BASS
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
    else            DrawAxes(g, pr); // fallback improbable

    const float L=pr.L, T=pr.T, B=pr.B, W=pr.W();
    const int   pixels = std::max(1, (int)W);
    const int   stride = std::max(1, (int)mOctPost.size() / pixels);

    // PRE (relleno)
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

    // POST (línea)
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

  /*====== Medidor: +12 … -42 dB ======*/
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
    const int   H  = std::max(1, (int) std::floor(0.010f * fs)); // 10 ms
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

/*=============================  Tabs (gradiente radial corregido) =============================*/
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
    if (total > mRECT.W()){ const float k = mRECT.W()/total; w*=k; gap*=k; startX = mRECT.L; }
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
        SetDirty(false); return;
      }
      xx += w + gap;
    }
  }
};

/*=============================  Knob vectorial (limpio) =============================*/
#if IPLUG_EDITOR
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

    g.FillCircle(mSt.rim, cx, cy, r);

    IPattern face = IPattern::CreateLinearGradient(cx, cy - r*mSt.faceFrac,
                                                   cx, cy + r*mSt.faceFrac);
    face.AddStop(mSt.faceTop, 0.0f);
    face.AddStop(mSt.faceBot, 1.0f);
    g.PathClear(); g.PathCircle(cx, cy, r*mSt.faceFrac);
    g.PathFill(face);

    const float ang = DegToRad(mStart) + (float)GetValue() * DegToRad(mEnd - mStart);
    const float r1  = r * mSt.innerFrac;
    const float r2  = r * mSt.outerFrac;
    const float x1  = cx + r1 * std::cos(ang);
    const float y1  = cy + r1 * std::sin(ang);
    const float x2  = cx + r2 * std::cos(ang);
    const float y2  = cy + r2 * std::sin(ang);

    IStrokeOptions so; so.mCapOption = ELineCap::Round;
    g.PathClear(); g.PathMoveTo(x1,y1); g.PathLineTo(x2,y2);
    g.PathStroke(mSt.mark, mSt.markThk, so, nullptr);

    g.PathClear(); g.PathCircle(cx, cy, r*mSt.faceFrac);
    g.PathStroke(IColor(50, 0,0,0), r * 0.02f, IStrokeOptions(), nullptr);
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
    if(on){ p.AddStop(IColor(255,245,194,26), 0.f); p.AddStop(IColor(255,245,194,26), 1.f); }
    else  { p.AddStop(IColor(255, 64,64,64), 0.f); p.AddStop(IColor(255, 44,44,44), 1.f); }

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
  // Escala segura para evitar canvas 0x0 (Skia/DPI raros)
  mMakeGraphicsFunc = [&]() {
    float scale = GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT);
    if (!(scale > 0.f) || !std::isfinite(scale)) scale = 1.f;
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, scale);
  };

  mLayoutFunc = [&](IGraphics* g)
  {
    g->AttachPanelBackground(IColor(255, 13,15,18));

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

    const IRECT c  = g->GetBounds();
    const IRECT bg = DRect(c, 1.f, 1.f, 560.f, 610.f);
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
    pFocus->SetTooltip("Cantidad de realce/atenuación (±24 dB)");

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
    pMix->SetTooltip("Cantidad de señal procesada (0–100%)");

    const float pillW=120.f, pillH=38.f;
    const float centerY = rFocus.MH();
    float pillLeft = std::min(rFocus.R + 34.f, bg.R - 24.f - pillW);
    float pillTop  = centerY - pillH*0.5f;
    g->AttachControl(new PillToggleControl(IRECT(pillLeft, pillTop, pillLeft+pillW, pillTop+pillH),
                                           (int)kParamBypass, "BYPASS"));

    const IRECT tabsRect(bg.L+24.f, bg.B-24.f-pillH, bg.R-24.f, bg.B-24.f);
    g->AttachControl(new ModeTabsControl(tabsRect, (int)kParamProfile));
  };
#endif
}

/*=============================  OnIdle  =============================*/
void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  if (GetUI())
    if (auto* c = GetUI()->GetControlWithTag(kTagPlot))
      c->SetDirty(false);
#endif
}

/*=============================  DSP  =============================*/
#if IPLUG_DSP

// --- Biquad RBJ (low-shelf, high-shelf, band-pass, high-pass) ---
struct Biquad {
  float b0=1.f,b1=0.f,b2=0.f,a1=0.f,a2=0.f, z1=0.f,z2=0.f;
  inline float process(float x){
    const float y = b0*x + z1;
    z1 = b1*x - a1*y + z2;
    z2 = b2*x - a2*y;
    return y;
  }
  static inline void lowshelf(Biquad& q, float fs, float fc, float gainDB, float S=0.7f){
    const float A = std::pow(10.f, gainDB/40.f);
    const float w0 = 2.f*3.14159265358979f*fc/fs;
    const float cw = std::cos(w0), sw = std::sin(w0);
    const float alpha = sw/2.f * std::sqrt((A + 1.f/A)*(1.f/S - 1.f) + 2.f);
    const float a0 =   (A+1.f) + (A-1.f)*cw + 2.f*std::sqrt(A)*alpha;
    q.b0 = A*((A+1.f) - (A-1.f)*cw + 2.f*std::sqrt(A)*alpha) / a0;
    q.b1 = 2.f*A*((A-1.f) - (A+1.f)*cw) / a0;
    q.b2 = A*((A+1.f) - (A-1.f)*cw - 2.f*std::sqrt(A)*alpha) / a0;
    q.a1 = -2.f*((A-1.f) + (A+1.f)*cw) / a0;
    q.a2 = ((A+1.f) + (A-1.f)*cw - 2.f*std::sqrt(A)*alpha) / a0;
  }
  static inline void highshelf(Biquad& q, float fs, float fc, float gainDB, float S=0.7f){
    const float A = std::pow(10.f, gainDB/40.f);
    const float w0 = 2.f*3.14159265358979f*fc/fs;
    const float cw = std::cos(w0), sw = std::sin(w0);
    const float alpha = sw/2.f * std::sqrt((A + 1.f/A)*(1.f/S - 1.f) + 2.f);
    const float a0 =   (A+1.f) - (A-1.f)*cw + 2.f*std::sqrt(A)*alpha;
    q.b0 = A*((A+1.f) + (A-1.f)*cw + 2.f*std::sqrt(A)*alpha) / a0;
    q.b1 = -2.f*A*((A-1.f) + (A+1.f)*cw) / a0;
    q.b2 = A*((A+1.f) + (A-1.f)*cw - 2.f*std::sqrt(A)*alpha) / a0;
    q.a1 =  2.f*((A-1.f) - (A+1.f)*cw) / a0;
    q.a2 = ((A+1.f) - (A-1.f)*cw - 2.f*std::sqrt(A)*alpha) / a0;
  }
  static inline void bandpass(Biquad& q, float fs, float fc, float Q){
    const float w0=2.f*3.14159265358979f*fc/fs;
    const float cw=std::cos(w0), sw=std::sin(w0);
    const float alpha = sw/(2.f*Q);
    const float a0 = 1.f + alpha;
    q.b0 =  alpha/a0;
    q.b1 =  0.f;
    q.b2 = -alpha/a0;
    q.a1 = -2.f*cw/a0;
    q.a2 = (1.f - alpha)/a0;
  }
  static inline void highpass(Biquad& q, float fs, float fc, float Q=0.707f){
    const float w0=2.f*3.14159265358979f*fc/fs;
    const float cw=std::cos(w0), sw=std::sin(w0);
    const float alpha = sw/(2.f*Q);
    const float a0 = 1.f + alpha;
    q.b0 =  (1.f + cw)*0.5f / a0;
    q.b1 = -(1.f + cw)      / a0;
    q.b2 =  (1.f + cw)*0.5f / a0;
    q.a1 = -2.f*cw / a0;
    q.a2 = (1.f - alpha) / a0;
  }
};

// Estados / memoria (local estática RT-safe)
static float sPrevSR = 0.f;
static Biquad sLS_L, sLS_R, sHS_L, sHS_R; // shelves por canal
static Biquad sBP_M;                      // band-pass para de-esser (Mid)
static Biquad sHP_S;                      // high-pass para quitar low en S
static float  sEnvF=0.f, sEnvS=0.f;       // envolventes transient (M)
static float  sEnvSib=0.f;                // envolvente sibilancia (M)
static float  sAutoG=1.f;                 // auto-level suavizado
static float  sFocus=0.f;                 // smoothing del macro FOCUS

void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  gSR.store((float)GetSampleRate(), std::memory_order_relaxed);
  const float fs = (float)GetSampleRate();

  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();

  // Parámetros
  const double mix01   = GetParam((int)kParamMix)->Value() / 100.0;
  const double focusDB = GetParam((int)kParamFocus)->Value();          // -24..+24 dB
  const bool   bypass  = GetParam((int)kParamBypass)->Bool();
  const int    mode    = GetParam((int)kParamProfile)->Int();          // 0..3

  // Macro FOCUS normalizado + smoothing (~50 ms)
  const float tFocusRaw = (float) std::clamp((focusDB + 24.0) / 48.0, 0.0, 1.0);
  const float aFoc = std::exp(-1.f / (0.050f * fs));
  sFocus = aFoc*sFocus + (1.f-aFoc)*tFocusRaw;

  // Reconfigurar filtros al cambiar SR
  if (fs != sPrevSR || sPrevSR == 0.f)
    sPrevSR = fs;

  // Centros por modo
  const float fcLow  = (mode==3)?  90.f : (mode==1)? 120.f : (mode==2)? 200.f : 150.f;   // Bass/Drum/Instr/Vocal
  const float fcHigh = (mode==3)?1500.f : (mode==1)? 4000.f: (mode==2)? 3000.f: 2500.f;

  // Ganancias por modo (escala con FOCUS suavizado)
  const float gLow  = (-4.0f  * ((mode==3)?0.5f: (mode==1)?0.9f:(mode==2)?0.8f:1.0f)) * sFocus; // dB
  const float gHigh = ( +6.0f * ((mode==1)?1.2f:(mode==2)?0.9f:(mode==0)?1.0f:0.6f)) * sFocus;  // dB

  Biquad::lowshelf (sLS_L, fs, fcLow,  gLow, 0.7f);
  Biquad::lowshelf (sLS_R, fs, fcLow,  gLow, 0.7f);
  Biquad::highshelf(sHS_L, fs, fcHigh, gHigh,0.7f);
  Biquad::highshelf(sHS_R, fs, fcHigh, gHigh,0.7f);

  // De-esser (solo Vocal): banda ~6 kHz, Q=2
  const bool deessOn = (mode==0);
  if (deessOn)
    Biquad::bandpass(sBP_M, fs, 6000.f, 2.0f);

  // HP real en S para "mono-low"
  Biquad::highpass(sHP_S, fs, 120.f, 0.707f);

  // Transients / armónicos / width
  const float transAmt = 0.4f * sFocus * ((mode==1)? 1.2f : (mode==0)? 0.9f : 1.0f);
  const float driveAmt = 0.7f * sFocus * ((mode==3)? 1.2f : (mode==1)? 1.0f : 0.7f);
  const float widthAmt = 0.3f * sFocus * ((mode==2)? 0.35f: 0.25f);

  // Envolventes (transients)
  const float aF = std::exp(-1.f / (0.005f * fs)); // 5 ms
  const float aS = std::exp(-1.f / (0.050f * fs)); // 50 ms

  // Envolvente sibilancia
  const float aDSAtk = std::exp(-1.f / (0.003f * fs)); // 3 ms
  const float aDSRel = std::exp(-1.f / (0.080f * fs)); // 80 ms
  const float dsThresh = 0.12f;                         // umbral simple
  const float dsAmt    = 0.45f * sFocus;               // intensidad global

  // Auto-Level (por bloque)
  const float makeKeep = 0.60f;
  double preSum=0.0, postSum=0.0;

  // PRIMERA PASADA: calcular wet (sin auto-gain) y acumular RMS
  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn>0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn>1 ? (float)inputs[1][s] : inL);

    // Feed PRE para el RTA
    RBPushPre(nIn>1 ? 0.5f*(inL+inR) : inL);

    // (1) Pre-shape musical con shelves
    float xL = sLS_L.process(inL);
    float xR = sLS_R.process(inR);
    xL = sHS_L.process(xL);
    xR = sHS_R.process(xR);

    // Mid/Side base
    float M = 0.70710678f*(xL + xR);
    float S = 0.70710678f*(xL - xR);

    // (1b) De-esser (solo Vocal): cancelar banda sibilante del Mid
    if (deessOn)
    {
      const float sib = sBP_M.process(M);
      const float e = std::fabs(sib);
      sEnvSib = (e > sEnvSib) ? (aDSAtk*sEnvSib + (1.f-aDSAtk)*e)
                               : (aDSRel*sEnvSib + (1.f-aDSRel)*e);
      const float above = std::max(0.f, sEnvSib - dsThresh);
      const float red = std::min(0.8f, dsAmt * above * 4.0f);
      M -= red * sib;
    }

    // (2) Transients (Mid): refuerzo de ataque suave
    {
      const float absM = std::fabs(M);
      sEnvF = (absM > sEnvF)? (aF*sEnvF + (1.f-aF)*absM) : (aS*sEnvF + (1.f-aS)*absM);
      sEnvS = aS*sEnvS + (1.f-aS)*absM;
      const float trans = std::max(0.f, sEnvF - sEnvS);
      const float tBoost = 1.f + transAmt * std::min(0.5f, trans*2.0f);
      M *= tBoost;
    }

    // (3) Armónicos limpios (tanh suave) en M/S
    const float drive = 1.f + 1.8f*driveAmt;
    auto sat = [&](float x){ const float y = std::tanh(drive*x); return x + 0.25f*driveAmt*(y-x); };
    M = sat(M);
    S = sat(S);

    // (4) M/S: mono-low correcto en S (HP) + width
    S = sHP_S.process(S);
    S *= (1.f + widthAmt);

    // Back to L/R
    float wetL = 0.70710678f*(M + S);
    float wetR = 0.70710678f*(M - S);

    // Acumular para auto-level
    preSum  += 0.5*(inL*inL + inR*inR);
    postSum += 0.5*(wetL*wetL + wetR*wetR);

    // Mix paralelo global (por ahora sin auto-gain)
    float outL = (float)(mix01 * wetL + (1.0 - mix01) * inL);
    float outR = (float)(mix01 * wetR + (1.0 - mix01) * inR);

    // Bypass hard
    if (bypass) { outL = inL; outR = inR; }

    // Escribimos a los buffers de salida (aplicaremos auto-gain después)
    if (nOut>0) outputs[0][s] = outL;
    if (nOut>1) outputs[1][s] = outR;
  }

  // Auto-Level: calcular make-up y suavizar
  const float preRMS  = (float) std::sqrt(preSum  / std::max(1, nFrames));
  const float postRMS = (float) std::sqrt(postSum / std::max(1, nFrames));
  float wantG = 1.f;
  if (preRMS > 1e-4f && postRMS > 1e-6f) {  // ignora bloques casi silencio
    const float target  = (postRMS > 0.f) ? (preRMS / postRMS) : 1.f;
    wantG   = 1.f + makeKeep * (target - 1.f);
  }
  const float aML     = std::exp(-1.f / (0.050f * fs));  // ~50 ms
  sAutoG = aML*sAutoG + (1.f-aML)*wantG;

  // SEGUNDA PASADA: aplicar auto-gain y empujar a ring-buffers (medidor final correcto)
  if (!bypass && nOut>0) {
    for (int s=0; s<nFrames; ++s) {
      outputs[0][s] = (iplug::sample)(outputs[0][s] * sAutoG);
      if (nOut>1) outputs[1][s] = (iplug::sample)(outputs[1][s] * sAutoG);
      // POST: espectro (mono avg) + medidor L/R (ya con auto-gain)
      const float l = (nOut>0 ? (float)outputs[0][s] : 0.f);
      const float r = (nOut>1 ? (float)outputs[1][s] : l);
      RBPushPostStereo(l, r);
    }
  }
  else {
    // Bypass o sin salidas: igualmente alimentar el RTA con lo que salió
    for (int s=0; s<nFrames; ++s) {
      const float l = (nOut>0 ? (float)outputs[0][s] : 0.f);
      const float r = (nOut>1 ? (float)outputs[1][s] : l);
      RBPushPostStereo(l, r);
    }
  }
}
#endif
