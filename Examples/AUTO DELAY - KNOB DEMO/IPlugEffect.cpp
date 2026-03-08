// ===================== IPlugEffect.cpp (AUTO DELAY + Spectrum fino –60 dB)

#include "IPlugEffect.h"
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

using namespace iplug;
using namespace iplug::igraphics;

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

      char nbuf[16]; std::snprintf(nbuf,sizeof(nbuf), "%.1f dB", mDispPeak);
      IColor ncol = (mDispPeak>0.f) ? st.badgeOV : st.badgeOK;
      IRECT nb(mBody.R-70.f, mBody.T-3.f, mBody.R-6.f, mBody.T+12.f);
      g.FillRoundRect(st.badgeBG, nb, 3.5f);
      g.DrawText(IText(10, ncol, "Roboto-Regular", EAlign::Center, EVAlign::Middle), nbuf, nb);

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

// ======================== Spectrum fino (–60 dB) ======================
class SpectrumControl final : public IControl
{
public:
  static constexpr int kBands = kSpecBands;
  SpectrumControl(const IRECT& r) : IControl(r)
  {
    mOut.fill(0.f);
  }

  void Draw(IGraphics& g) override
  {
    const float R = 18.f;
    IRECT panel = mRECT;
    IRECT inner = panel.GetPadded(-14.f);

    IPattern bg = IPattern::CreateLinearGradient(panel.MW(), panel.T, panel.MW(), panel.B);
    bg.AddStop(IColor(255, 31,35,42), 0.0f);
    bg.AddStop(IColor(255, 23,27,33), 1.0f);

    g.PathClear(); g.PathRoundRect(panel, R); g.PathFill(bg);
    g.PathClear(); g.PathRoundRect(panel, R); g.PathStroke(IColor(255, 45,51,60), 1.2f);
    g.PathClear(); g.PathRoundRect(panel.GetPadded(-2.f), R-2.f); g.PathStroke(IColor(255, 18,20,24), 1.0f);

    const float kLabelW  = 52.f;
    const float kXLabelH = 16.f;
    IRECT bars = inner.GetReducedFromLeft(kLabelW).GetReducedFromBottom(kXLabelH);
    IRECT xlab = inner.GetFromBottom(kXLabelH);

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

    static const float kFx[] = {20,50,100,200,500,1000,2000,5000,10000};
    auto XForF = [&](float f)->float {
      const float fLo=20.f, fHi=16000.f;
      float t=(std::log(f)-std::log(fLo))/(std::log(fHi)-std::log(fLo));
      return bars.L + t * bars.W();
    };
    for (float f : kFx)
      g.DrawLine(IColor(60,120,126,134), XForF(f), bars.T, XForF(f), bars.B);

    const float step = (bars.W() - 2.f) / (float)(kBands-1);
    for (int i=0;i<kBands;i++)
    {
      const float x = bars.L + i * step;
      const float h = mOut[i] * bars.H();
      g.DrawLine(IColor(28,255,255,255), x, bars.B, x, bars.B - h, nullptr, 5.0f);   // halo
      g.DrawLine(IColor(255,255,212, 88), x, bars.B, x, bars.B - h, nullptr, 3.0f);  // trazo ámbar
    }

    for (float f : kFx)
    {
      const float x = XForF(f);
      char buf[16]; if (f>=1000.f) std::snprintf(buf,sizeof(buf),"%.0fk", f/1000.f);
      else                         std::snprintf(buf,sizeof(buf),"%.0f",  f);
      g.DrawText(IText(11, IColor(210,190,196,202), nullptr, EAlign::Center, EVAlign::Middle),
                 buf, IRECT(x-18.f, xlab.T, x+18.f, xlab.B));
    }
  }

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
static std::atomic<float> gVisPeakLin { 0.0f };
static std::atomic<float> gVisRmsLin  { 0.0f };
static std::atomic<bool>  gVisClip    { false };

// ======================== Plugin ================================
IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  GetParam(kParamMix)->InitDouble("Mix", 50., 0., 100., 0.1, "%");
  GetParam(kParamFocus)->InitDouble("Time", 375., 1., 2000., 0.1, "ms");
  GetParam(kParamBypass)->InitBool("Bypass", false);
  GetParam(kParamProfile)->InitEnum("Profile", 0, 4, "", IParam::kFlagsNone, "",
                                    "VOCAL","DRUM","INSTRUMENT","BASS");
  GetParam(kParamAuto)->InitBool("Auto", true);

  // ===== Licencia: lee disco + valida (show panel si no hay) =====
  mLic.InitFromDisk();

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

    // === Espectro + Medidor ===
    const float specH  = 220.f;
    const float gapOut = 24.f;
    const float meterW = 56.f;
    const float meterGap = 18.f;

    IRECT visorArea = card.GetReducedFromTop(28+48+12).GetFromTop(specH).GetPadded(-gapOut);
    IRECT specR  = visorArea.GetReducedFromRight(meterW + meterGap);
    IRECT meterR = IRECT(specR.R + meterGap, specR.T, specR.R + meterGap + meterW, specR.B);
    specR  = specR.GetTranslated(0.f, -15.f);
    meterR = meterR.GetTranslated(0.f, -15.f);

    g->AttachControl(new SpectrumControl(specR), kTagSpectrum);
    g->AttachControl(new UIW::PostMeterControl(meterR), kTagMeter);

    // === AUTO ===
    IRECT autoRow  = card.GetReducedFromTop(28+48+12+specH+16).GetFromTop(60);
    IRECT autoBtnR = autoRow.GetCentredInside(180.f, 46.f).GetTranslated(0.f, -25.f);
    g->AttachControl(new UIW::PillToggleParam(autoBtnR, (int)kParamAuto, "AUTO", 28.f, /*offDark*/false), kTagAutoBtn);

    // === Knobs ===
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

    // === BYPASS ===
    const float bypW=132.f, bypH=32.f, rightPad=30.f;
    const float bypX = card.R - bypW - rightPad;
    float bypY = rTime.MH() - bypH*0.5f + 8.f;
    bypY -= 15.f;
    g->AttachControl(new UIW::PillToggleParam(IRECT(bypX, bypY, bypX+bypW, bypY+bypH),
                                              (int)kParamBypass, "BYPASS", 16.f, /*offDark*/true), kTagBypass);

    // === Tabs de perfil ===
    {
      IRECT pillsBase = card.GetFromBottom(92).GetCentredInside(520.f, 26.f);
      IRECT pills = pillsBase.GetTranslated(0, +15.f);
      g->AttachControl(new UIW::PillEnumParam(pills, (int)kParamProfile,
                         {"VOCAL","DRUM","INSTRUMENT","BASS"}, 16.f, 16.f));
    }

    // ===== Panel de licencia =====
    iplug::lic_hmac::AttachLicenseUI(g, *this, mLic, mLicTags);
  };
#endif

  // ====== Buffers delay ======
  mSampleRate = 48000;
  mDLSize = (int) (mSampleRate * (kMaxDelayMs/1000.0)) + 2;
  mDL[0].assign(mDLSize, 0.f);
  mDL[1].assign(mDLSize, 0.f);
  mWIdx = 0;
  mDelaySamps = 0.375f * (float)mSampleRate; // 375 ms
}

// ============================ RESET =============================
void IPlugEffect::OnReset()
{
  mSampleRate = (int) GetSampleRate();

  for (int n = 0; n < kSpecFFTSize; ++n)
    mHann[n] = 0.5f * (1.f - std::cos(2.f * 3.14159265358979f * (float)n / (float)(kSpecFFTSize-1)));

  const float fLo = 50.f, fHi = 16000.f;
  for (int i = 0; i < kSpecBands; ++i)
  {
    const float t = (float)i / (float)(kSpecBands-1);
    mBandFreq[i] = fLo * std::pow(fHi/fLo, t);
  }

  mDLSize = (int) (mSampleRate * (kMaxDelayMs/1000.0)) + 2;
  mDL[0].assign(mDLSize, 0.f);
  mDL[1].assign(mDLSize, 0.f);
  mWIdx = 0;
  mDelaySamps = 0.375f * (float)mSampleRate;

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

void IPlugEffect::OnParamChangeUI(int paramIdx, EParamSource)
{
  if(paramIdx == kParamAuto)
  {
    const bool on = GetParam(kParamAuto)->Bool();
    if(on)
    {
      mAutoPrimePending = true;
      mLastAutoPushedMs  = -1.0;
      mLastAutoPushedMix = -1.0;
      mAutoCooldown      = 0;
      ApplyAutoTargetsUI(/*force=*/true);
    }
  }
}

void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  if(GetParam(kParamAuto)->Bool())
    ApplyAutoTargetsUI(/*force=*/mAutoPrimePending);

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

  // ===== DEMO scheduling (solo si no hay licencia) =====
  iplug::lic_hmac::DemoSchedule(mLic, nFrames, GetSampleRate());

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
          if(bpmMeas >= 60.f && bpmMeas <= 180.f)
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

  // Espectro (Goertzel, –60 dB → 0..1)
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
      return Clip01((db + 60.f) / 60.f);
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

  // ===== DEMO mute =====
  iplug::lic_hmac::DemoApplyMute(mLic, outputs, nFrames, nOut);
}
#endif

// ====== Estado (incluye licencia) ======
bool IPlugEffect::SerializeState(IByteChunk& chunk) const
{
  bool ok = Plugin::SerializeState(chunk);
  iplug::lic_hmac::SerializeInto(const_cast<iplug::lic_hmac::Module&>(mLic), chunk, ok);
  return ok;
}

int IPlugEffect::UnserializeState(const IByteChunk& chunk, int startPos)
{
  int pos = Plugin::UnserializeState(chunk, startPos);
  return iplug::lic_hmac::UnserializeFrom(mLic, chunk, pos);
}
