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

using namespace iplug;
using namespace igraphics;

static inline float DegToRad(float d){ return d * 3.14159265358979f / 180.f; }
static inline float Clip01(float x){ return std::max(0.f, std::min(1.f, x)); }

// ======================== Subdivisiones ===================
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

static inline float DenormKill(float x){ return (std::fabs(x) < 1e-18f) ? 0.f : x; }

// ======================== Panel tarjeta blanca =================
class PanelMetalLayerControl final : public IControl
{
public:
  PanelMetalLayerControl(const IRECT& bounds) : IControl(bounds) {}
  void Draw(IGraphics& g) override
  {
    if(!mLayer || mLayer->Bounds()!=mRECT)
    {
      g.StartLayer(this, mRECT);
      DrawCard(g, mRECT);
      mLayer = g.EndLayer();
    }
    g.DrawLayer(mLayer);
  }
  void OnResize() override { mLayer=nullptr; }
  void OnRescale() override { mLayer=nullptr; }
private:
  ILayerPtr mLayer;
  static void DrawCard(IGraphics& gg, IRECT r)
  {
    r = { std::floor(r.L+0.5f), std::floor(r.T+0.5f),
          std::floor(r.R+0.5f), std::floor(r.B+0.5f) };
    const float R = 24.f;
    gg.FillRoundRect(IColor(22,0,0,0), r.GetPadded(10.f), R+4.f);
    gg.FillRoundRect(IColor(18,0,0,0), r.GetPadded( 6.f), R+2.f);
    gg.FillRoundRect(IColor(255,244,246,248), r, R);
    gg.PathClear(); gg.PathRoundRect(r, R);                     gg.PathStroke(IColor(140,0,0,0), 1.0f);
    gg.PathClear(); gg.PathRoundRect(r.GetPadded(-1.f), R-1.f); gg.PathStroke(IColor(120,0,0,0), 1.0f);
  }
};

// ======================== Overlays de knobs ======================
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
    g.FillEllipse(IColor(255,238,241,244), cx, cy, R-3.f, R-3.f);
    g.PathClear(); g.PathEllipse(cx, cy, R-5.2f, R-5.2f); g.PathStroke(IColor(90,0,0,0), 1.0f);
    const float rNeedle = R - 14.f;
    g.DrawLine(IColor(255,30,30,30), cx, cy, cx + rNeedle*std::cos(ang), cy + rNeedle*std::sin(ang), nullptr, 2.6f);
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
    g.FillEllipse(IColor(255,255,218,88), cx, cy, R-3.f, R-3.f);
    g.PathClear(); g.PathEllipse(cx, cy, R-5.0f, R-5.0f); g.PathStroke(IColor(90,0,0,0), 1.0f);
    const float rNeedle = R - 12.f;
    g.DrawLine(IColor(255,30,30,30), cx, cy, cx + rNeedle*std::cos(ang), cy + rNeedle*std::sin(ang), nullptr, 2.6f);
  }
  bool IsHit(float, float) const override { return false; }
private:
  float mStart, mEnd;
};

// ======================== PillToggle =============================
enum class PillStyle { kDark, kAmber, kWhite };

class PillToggleControl final : public IControl
{
public:
  PillToggleControl(const IRECT& r, int paramIdx, const char* label, PillStyle style = PillStyle::kAmber)
  : IControl(r,paramIdx), mLabel(label), mStyle(style) {}

  void Draw(IGraphics& g) override
  {
    const bool on = GetDelegate()->GetParam(GetParamIdx())->Bool();
    const float R = 12.f;
    IRECT b = mRECT;

    g.FillRoundRect(IColor(18,0,0,0), b.GetTranslated(2.8f,5.f), R+1.5f);
    g.FillRoundRect(IColor(24,0,0,0), b.GetTranslated(1.6f,3.f), R+1.0f);

    IPattern base = IPattern::CreateLinearGradient(b.MW(), b.T, b.MW(), b.B);
    if(mStyle == PillStyle::kWhite) {
      if(on) { base.AddStop(IColor(255,255,218, 88), 0.0f); base.AddStop(IColor(255,245,194, 26), 1.0f); }
      else   { base.AddStop(IColor(255,248,248,248), 0.0f); base.AddStop(IColor(255,238,238,238), 1.0f); }
    } else if(mStyle == PillStyle::kAmber) {
      if(on) { base.AddStop(IColor(255,255,218, 88), 0.0f); base.AddStop(IColor(255,245,194, 26), 1.0f); }
      else   { base.AddStop(IColor(255,210,180, 70), 0.0f); base.AddStop(IColor(255,190,160, 30), 1.0f); }
    } else {
      if(on) { base.AddStop(IColor(255,105,112,120),0.0f); base.AddStop(IColor(255, 70, 77,85),1.0f); }
      else   { base.AddStop(IColor(255, 75, 83, 93),0.0f); base.AddStop(IColor(255, 44, 49,58),1.0f); }
    }
    g.PathClear(); g.PathRoundRect(b, R); g.PathFill(base);

    if(mStyle == PillStyle::kWhite)
    {
      g.PathClear(); g.PathRoundRect(b.GetPadded(-0.8f), R-0.8f); g.PathStroke(IColor(60,0,0,0), 1.0f);
      IRECT inner = IRECT(b.L+4, b.B-9, b.R-4, b.B-3);
      IPattern shade = IPattern::CreateLinearGradient(inner.MW(), inner.T, inner.MW(), inner.B);
      shade.AddStop(IColor(45,0,0,0), 0.0f); shade.AddStop(IColor(0,0,0,0), 1.0f);
      g.PathClear(); g.PathRoundRect(inner, std::max(2.f, R-6.f)); g.PathFill(shade);
    }

    g.PathClear(); g.PathRoundRect(b, R); g.PathStroke(IColor(130,255,255,255), 1.1f);
    g.PathClear(); g.PathRoundRect(b.GetPadded(-1.3f), R-1.3f); g.PathStroke(IColor(70,0,0,0), 1.1f);
    IRECT hi = IRECT(b.L+3.f, b.T+2.f, b.R-3.f, b.T + std::min(10.f, b.H()*0.28f));
    IPattern ph = IPattern::CreateLinearGradient(hi.MW(), hi.T, hi.MW(), hi.B);
    ph.AddStop(IColor(90,255,255,255), 0.0f); ph.AddStop(IColor(0,255,255,255), 1.0f);
    g.PathClear(); g.PathRoundRect(hi, std::max(2.f, R-3.f)); g.PathFill(ph);

    IColor txt = (mStyle == PillStyle::kWhite || mStyle == PillStyle::kAmber) ? IColor(255,30,30,30) : IColor(255,255,255,255);
    g.DrawText(IText(16, IColor(40,0,0,0), "Roboto-Regular", EAlign::Center, EVAlign::Middle),
               mLabel.c_str(), b.GetTranslated(0.f, 1.f));
    g.DrawText(IText(16, txt, "Roboto-Regular", EAlign::Center, EVAlign::Middle),
               mLabel.c_str(), b);
  }

  void OnMouseDown(float, float, const IMouseMod&) override
  {
    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    const double newNorm = p->Bool() ? 0.0 : 1.0;
    GetDelegate()->SendParameterValueFromUI(GetParamIdx(), newNorm);
    SetDirty(false);
  }
private:
  std::string mLabel;
  PillStyle mStyle;
};

// ======================== Tabs estilo Focus ======================
class ModeTabsControl final : public IControl
{
public:
  ModeTabsControl(const IRECT& r, int paramIdx, std::initializer_list<const char*> labels)
  : IControl(r,paramIdx), mLabels(labels) {}

  void Draw(IGraphics& g) override
  {
    const int n = (int)mLabels.size();
    const int sel = GetDelegate()->GetParam(GetParamIdx())->Int();

    const float gap = 16.f;
    const float w   = (mRECT.W() - gap*(n-1)) / (float)n;
    const float h   = mRECT.H();
    const float R   = 12.f;
    float x = mRECT.L;

    for (int i=0;i<n;i++)
    {
      IRECT b(x, mRECT.T, x+w, mRECT.T+h);

      g.FillRoundRect(IColor(18,0,0,0), b.GetTranslated(2.6f,4.8f), R+1.5f);
      g.FillRoundRect(IColor(24,0,0,0), b.GetTranslated(1.4f,2.8f), R+1.0f);

      IPattern base = IPattern::CreateLinearGradient(b.MW(), b.T, b.MW(), b.B);
      if (i==sel) { base.AddStop(IColor(255,255,218,88),0.0f); base.AddStop(IColor(255,245,194,26),1.0f); }
      else        { base.AddStop(IColor(255, 75, 83,93),0.0f); base.AddStop(IColor(255, 44, 49,58),1.0f); }
      g.PathClear(); g.PathRoundRect(b, R); g.PathFill(base);

      g.PathClear(); g.PathRoundRect(b, R); g.PathStroke(IColor(130,255,255,255), 1.1f);
      g.PathClear(); g.PathRoundRect(b.GetPadded(-1.2f), R-1.2f); g.PathStroke(IColor(70,0,0,0), 1.1f);

      IRECT hi = IRECT(b.L+3.f, b.T+2.f, b.R-3.f, b.T + std::min(10.f, b.H()*0.28f));
      IPattern ph = IPattern::CreateLinearGradient(hi.MW(), hi.T, hi.MW(), hi.B);
      ph.AddStop(IColor(90,255,255,255), 0.0f); ph.AddStop(IColor(0,255,255,255), 1.0f);
      g.PathClear(); g.PathRoundRect(hi, std::max(2.f, R-3.f)); g.PathFill(ph);

      const char* text = mLabels.begin()[i];
      g.DrawText(IText(16, IColor(40,0,0,0), "Roboto-Regular", EAlign::Center, EVAlign::Middle),
                 text, b.GetTranslated(0.f, 1.f));
      g.DrawText(IText(16, IColor(255,255,255,255), "Roboto-Regular", EAlign::Center, EVAlign::Middle),
                 text, b);

      x += w + gap;
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override { Hit(x,y); }
  void OnMouseDrag (float x, float y, float, float, const IMouseMod&) override { Hit(x,y); }

private:
  void Hit(float x, float y)
  {
    const int n = (int)mLabels.size();
    const float gap = 16.f, w = (mRECT.W()-gap*(n-1))/ (float)n, h = mRECT.H();
    float xx=mRECT.L;
    for(int i=0;i<n;i++)
    {
      IRECT b(xx, mRECT.T, xx+w, mRECT.T+h);
      if(b.Contains(x,y))
      {
        IParam* p = GetDelegate()->GetParam(GetParamIdx());
        GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized((double)i));
        SetDirty(false); return;
      }
      xx += w + gap;
    }
  }
  std::vector<const char*> mLabels;
};

// ======================== Spectrum (panel con recuadro) ==========
class SpectrumControl final : public IControl
{
public:
  static constexpr int kBands = 24;
  SpectrumControl(const IRECT& r) : IControl(r)
  { mIn.fill(0.f); mOut.fill(0.f); }

  void Draw(IGraphics& g) override
  {
    const float R  = 18.f;
    const IRECT panel = mRECT;
    const IRECT bezel = panel.GetPadded(-4.f);
    const IRECT inner = bezel.GetPadded(-18.f);

    if(!mFrameLayer || mFrameLayer->Bounds()!=panel)
    {
      g.StartLayer(this, panel);
      g.FillRoundRect(IColor(26, 0,0,0), panel.GetTranslated(2.f,4.f), R+2.f);
      IPattern bg = IPattern::CreateLinearGradient(bezel.MW(), bezel.T, bezel.MW(), bezel.B);
      bg.AddStop(IColor(255, 30, 36, 43), 0.0f);
      bg.AddStop(IColor(255, 20, 24, 29), 1.0f);
      g.PathClear(); g.PathRoundRect(bezel, R); g.PathFill(bg);
      g.PathClear(); g.PathRoundRect(bezel, R);                      g.PathStroke(IColor(255, 39, 45, 52), 2.0f);
      g.PathClear(); g.PathRoundRect(bezel.GetPadded(-1.8f), R-1.8f); g.PathStroke(IColor(255, 24, 28, 34), 1.0f);

      IColor grid = IColor(80, 180, 190, 200);
      const int kHL = 4;
      for(int i=0;i<kHL;i++)
      {
        const float y = inner.T + (inner.H() * (float)i / (float)(kHL-1));
        g.DrawLine(grid, inner.L, y, inner.R, y, nullptr, 1.0f);
      }
      auto xAtFreq = [&](float f)->float
      {
        const float fLo = 50.f, fHi = 16000.f;
        float t = (std::log(f) - std::log(fLo)) / (std::log(fHi) - std::log(fLo));
        return inner.L + t * inner.W();
      };
      const float marks[] = {50.f, 100.f, 1000.f, 2000.f, 10000.f};
      for(float f : marks)
      {
        const float x = xAtFreq(f);
        g.DrawLine(IColor(70, 180, 190, 200), x, inner.T, x, inner.B, nullptr, 1.0f);
      }
      auto drawLabel = [&](float y, const char* txt)
      {
        g.DrawText(IText(12, IColor(100, 200, 210, 220), "Roboto-Regular", EAlign::Near, EVAlign::Middle),
                   txt, IRECT(panel.L+16, y-7.f, inner.L-6.f, y+7.f));
      };
      drawLabel(inner.B, "−00 dB");
      drawLabel(inner.T + inner.H()*1.f/3.f, "−14 dB");
      drawLabel(inner.T, "−24 dB");
      auto drawX = [&](float f, const char* txt)
      {
        const float x = xAtFreq(f);
        g.DrawText(IText(12, IColor(100, 200, 210, 220), "Roboto-Regular", EAlign::Center),
                   txt, IRECT(x-40, inner.B+6.f, x+40, inner.B+24.f));
      };
      drawX(50.f, "50"); drawX(100.f, "100"); drawX(1000.f, "1k"); drawX(2000.f, "2k"); drawX(10000.f, "10k");
      mFrameLayer = g.EndLayer();
    }
    g.DrawLayer(mFrameLayer);

    const IRECT content = bezel.GetPadded(-18.f);
    for (int i=0;i<kBands;i++)
    {
      const float x0 = content.L + i * ((content.W()-2.f) / (float)(kBands-1));
      const float h  = content.H() * Clip01(mOut[i]);
      g.DrawLine(IColor(235, 255,218, 88), x0, content.B, x0, content.B - h, nullptr, 4.0f);
      g.DrawLine(IColor(120, 255,218, 88), x0, content.B, x0, content.B - h, nullptr, 7.0f);
    }
  }

  void OnMsgFromDelegate(int msgTag, int dataSize, const void* pData) override
  {
    if(msgTag != 1) return;
    const int n = dataSize / (int)sizeof(float);
    if(n >= 2 * kBands)
    {
      const float* f = (const float*) pData;
      std::memcpy(mIn.data(),  f,                 sizeof(float)*kBands);
      std::memcpy(mOut.data(), f + kBands,        sizeof(float)*kBands);
      SetDirty(false);
    }
  }

  void OnResize() override { mFrameLayer=nullptr; }
  void OnRescale() override { mFrameLayer=nullptr; }

private:
  std::array<float,kBands> mIn, mOut;
  ILayerPtr mFrameLayer;
};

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

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* g)
  {
    // ===== FONDO global blanco (cubre toda la ventana) =====
    g->AttachControl(new IPanelControl(g->GetBounds(), IColor(255, 255, 255, 255)));

    g->AttachCornerResizer(EUIResizerMode::Scale, false);
    g->EnableMouseOver(true);
    g->EnableTooltips(true);
   #ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
   #endif

    const IColor kDark  (0xFF2A3037);
    const float kRowGapTop   = 21.f;
    const float kKnobSize    = 104.f;
    const float kLabelGap    = 22.f;

    const float kPillW       = 126.f; // BYPASS
    const float kPillH       = 24.f;
    const float kBypXPad     = 18.f;
    const float kBypYOffset  = -4.f;

    IRECT B = g->GetBounds().GetPadded(-12);
    IRECT card = B.GetPadded(-6.f);
    g->AttachControl(new PanelMetalLayerControl(card));

    // ---------- Títulos ----------
    IRECT brandR = card.GetFromTop(28);
    g->AttachControl(new ITextControl(brandR.GetTranslated(0.f, 1.f),
      "FUTURE ONE  ×  PLUGINS",
      IText(18, IColor(90,0,0,0), nullptr, EAlign::Center, EVAlign::Middle)));
    g->AttachControl(new ITextControl(brandR,
      "FUTURE ONE  ×  PLUGINS",
      IText(18, kDark, "Roboto-Regular", EAlign::Center, EVAlign::Middle)));

    IRECT titleR = card.GetReducedFromTop(28).GetFromTop(48);
    g->AttachControl(new ITextControl(titleR.GetTranslated(0.f, 2.f),
      "AUTO DELAY",
      IText(36, IColor(90,0,0,0), nullptr, EAlign::Center, EVAlign::Middle)));
    g->AttachControl(new ITextControl(titleR,
      "AUTO DELAY",
      IText(36, IColor(255,0,0,0), "Roboto-Regular", EAlign::Center, EVAlign::Middle)));

    // ---------- Display: SPECTRUM ----------
    IRECT disp = card.GetReducedFromTop(28+44+12).GetFromTop(200);
    g->AttachControl(new SpectrumControl(disp), kTagSpectrum);

    // ---------- AUTO ----------
    IRECT autoRow = card.GetReducedFromTop(28+44+12+200+16).GetFromTop(60);
    g->AttachControl(new PillToggleControl(autoRow.GetCentredInside(200.f, 50.f),
                                           (int)kParamAuto, "AUTO", PillStyle::kWhite), kTagAutoBtn);

    // ---------- Fila de controles ----------
    const float rowTop = autoRow.B + kRowGapTop;

    const IVStyle kKnobStyle = DEFAULT_STYLE.WithDrawFrame(false)
                                             .WithShowLabel(false)
                                             .WithShowValue(false)
                                             .WithColor(kFG, kDark)
                                             .WithColor(kBG, IColor(0,0,0,0))
                                             .WithColor(kFR, IColor(0,0,0,0));

    // TIME (etiqueta UI “GAIN DELAY”)
    IRECT rTime(autoRow.MW() - kKnobSize*0.5f, rowTop,
                autoRow.MW() + kKnobSize*0.5f, rowTop + kKnobSize);
    g->AttachControl(new IVKnobControl(rTime, (int)kParamFocus, "", kKnobStyle));
    g->AttachControl(new BigKnobOverlayV2(rTime, (int)kParamFocus, -225.f, 45.f));

    // BYPASS
    const float bypX = std::min(rTime.R + kBypXPad, card.R - kPillW - 20.f);
    const float bypY = rTime.MH() - kPillH * 0.5f + kBypYOffset;
    g->AttachControl(new PillToggleControl(IRECT(bypX, bypY, bypX + kPillW, bypY + kPillH),
                                           (int)kParamBypass, "BYPASS", PillStyle::kAmber), kTagBypass);

    // MIX (knob izquierdo)
    IRECT rMix(card.L + 70.f, rowTop, card.L + 70.f + kKnobSize, rowTop + kKnobSize);
    g->AttachControl(new IVKnobControl(rMix, (int)kParamMix, "", kKnobStyle));
    g->AttachControl(new MixKnobOverlayV2(rMix, (int)kParamMix, -240.f, 30.f));

    // Labels
    auto drawLabel = [&](const IRECT& knobR, const char* txt)
    {
      IRECT lab = IRECT(knobR.L, knobR.T - kLabelGap, knobR.R, knobR.T - 2.f);
      g->AttachControl(new ITextControl(lab.GetTranslated(0.f, 2.f),
                        txt, IText(18, IColor(110, 0, 0, 0), "Roboto-Regular", EAlign::Center)));
      g->AttachControl(new ITextControl(lab,
                        txt, IText(18, kDark, "Roboto-Regular", EAlign::Center)));
    };
    drawLabel(rMix,  "MIX");
    drawLabel(rTime, "GAIN DELAY");

    // Valores debajo
    auto attachValueBelow = [&](const IRECT& knobR, int param)
    {
      IRECT valR(knobR.L, knobR.B + 6.f, knobR.R, knobR.B + 26.f);
      g->AttachControl(new ILambdaControl(valR,
        [=](ILambdaControl* pC, IGraphics& gg, IRECT& rr)
      {
        const bool autoOn = pC->GetDelegate()->GetParam(kParamAuto)->Bool();
        if(param == kParamFocus && autoOn)
        {
          const double norm = pC->GetDelegate()->GetParam(kParamFocus)->GetNormalized();
          const int idx = QDivIndexFromNorm(norm);
          char buf[32]; std::snprintf(buf, sizeof(buf), "%s (SYNC)", kQDIVS[idx].name);
          gg.DrawText(IText(14, IColor(0xFF2A3037), "Roboto-Regular", EAlign::Center), buf, rr);
        }
        else
        {
          const double v = pC->GetDelegate()->GetParam(param)->Value();
          char buf[48];
          if(param == kParamMix) std::snprintf(buf, sizeof(buf), "%.1f %%", v);
          else                   std::snprintf(buf, sizeof(buf), "%.1f ms", v);
          gg.DrawText(IText(14, IColor(0xFF2A3037), "Roboto-Regular", EAlign::Center), buf, rr);
        }
      }));
    };
    attachValueBelow(rMix,  (int)kParamMix);
    attachValueBelow(rTime, (int)kParamFocus);

    // ---------- Tabs ----------
    IRECT pills = card.GetFromBottom(92).GetCentredInside(520.f - 40.f, 36.f - 10.f);
    g->AttachControl(new ModeTabsControl(pills, (int)kParamProfile,
                     {"VOCAL","DRUM","INSTRUMENT","BASS"}));
  };
#endif
}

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
#endif
}

// ==================== AUTO (decide PROFILE / TIME / MIX) ====================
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
      const double nEps = std::clamp(norm, 0.0, 1.0) + 1e-6; // epsilon alto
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
          if(bpmMeas >= kBPMmin && bpmMeas <= kBPMmax)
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

  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn > 0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn > 1 ? (float)inputs[1][s] : inL);
    const float monoIn  = 0.5f * (inL + inR);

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
        dS = mDelaySamps;
      }
    }
    else
    {
      mDelaySamps = aSmall * mDelaySamps + bSmall * targetSamps;
      dS = mDelaySamps;
    }

    float outL = inL, outR = inR;

    if(!bypass)
    {
      const float dlyL = readDelay(0, dS);
      const float dlyR = readDelay(1, dS);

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
    if(mSpecWritePos < kSpecFFTSize)
    {
      mSpecBuf   [mSpecWritePos] = monoIn;
      mSpecBufOut[mSpecWritePos] = monoOut;
      ++mSpecWritePos;
    }

    if(nOut > 0) outputs[0][s] = (sample) outL;
    if(nOut > 1) outputs[1][s] = (sample) outR;
  }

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
      float db = 20.f * std::log10(std::max(mag, 1e-10f)); // -80..0 dB
      return Clip01((db + 80.f) / 80.f);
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
