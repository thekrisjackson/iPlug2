// ===================== IPlugEffect.cpp (SKIA build)
// Cambios integrados:
// • Tabs perfil −5 px (525→520)
// • ROOMS/BYPASS bajados +10 px extra (total +25)
// • AUTO con debounce (estabilidad + cooldown)
// • SpectrumControl: “kHz” SIEMPRE visibles (reserva franja inferior y dibuja etiquetas AL FINAL)

// ================================== includes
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
#include <functional>
#include <cctype>
#include <atomic>

using namespace iplug;

// --------------------- helpers
static inline float DegToRad(float d){ return d * 3.14159265358979323846f / 180.f; }
static inline float Clip01 (float x){ return std::max(0.f, std::min(1.f, x)); }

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

// ====== señales simples entre audio/UI (AUTO) ======
static std::atomic<float> gAutoRMS { 0.0f };
static int                gAutoIdleTick = 0;

// ====== Debounce/cooldown para AUTO (no toca el .h) ======
static int   sAutoCooldownTicks = 0;       // contador de espera tras aplicar (OnIdle lo decrementa)
static const int kAutoCooldownTicks = 24;  // ~24 idles (≈ 1 s aprox. según host)

static int   sStableProfile = -1;
static int   sStableProfileCount = 0;
static const int kStableNeeded = 3;        // requerimos 3 decisiones iguales seguidas

static int   sStableRoom = -1;
static int   sStableRoomCount = 0;

// ====== estilos/controles UI ======
namespace ig = igraphics;

class PanelMetalLayerControl final : public ig::IControl
{
public:
  PanelMetalLayerControl(const ig::IRECT& bounds) : ig::IControl(bounds) {}
  void Draw(ig::IGraphics& g) override
  {
    if(!mLayer || mLayer->Bounds()!=mRECT)
    {
      g.StartLayer(this, mRECT);
      g.FillRect(ig::IColor(255,244,246,248), mRECT);
      g.DrawRect(ig::IColor(110,0,0,0), mRECT);
      mLayer = g.EndLayer();
    }
    g.DrawLayer(mLayer);
  }
  void OnResize() override { mLayer=nullptr; }
  void OnRescale() override { mLayer=nullptr; }
private:
  ig::ILayerPtr mLayer;
};

class BigKnobOverlayV2 final : public ig::IControl
{
public:
  BigKnobOverlayV2(const ig::IRECT& b, int paramIdx, float start=-225.f, float end=45.f)
  : ig::IControl(b,paramIdx), mStart(start), mEnd(end) { mIgnoreMouse = true; mDisablePrompt = true; }
  void Draw(ig::IGraphics& g) override
  {
    const float v   = (float) GetDelegate()->GetParam(GetParamIdx())->GetNormalized();
    const float a0  = DegToRad(mStart), a1 = DegToRad(mEnd);
    const float ang = a0 + v * (a1 - a0);
    const float cx = mRECT.MW(), cy = mRECT.MH();
    const float R  = std::min(mRECT.W(), mRECT.H()) * 0.5f - 4.f;
    g.FillEllipse(ig::IColor(255,238,241,244), cx, cy, R-3.f, R-3.f);
    g.PathClear(); g.PathEllipse(cx, cy, R-5.2f, R-5.2f); g.PathStroke(ig::IColor(90,0,0,0), 1.0f);
    const float rNeedle = R - 14.f;
    g.DrawLine(ig::IColor(255,30,30,30), cx, cy, cx + rNeedle*std::cos(ang), cy + rNeedle*std::sin(ang), nullptr, 2.6f);
  }
  bool IsHit(float, float) const override { return false; }
private: float mStart, mEnd;
};

class MixKnobOverlayV2 final : public ig::IControl
{
public:
  MixKnobOverlayV2(const ig::IRECT& b, int paramIdx, float start=-240.f, float end=30.f)
  : ig::IControl(b,paramIdx), mStart(start), mEnd(end) { mIgnoreMouse = true; mDisablePrompt = true; }
  void Draw(ig::IGraphics& g) override
  {
    const float v   = (float) GetDelegate()->GetParam(GetParamIdx())->GetNormalized();
    const float a0  = DegToRad(mStart), a1 = DegToRad(mEnd);
    const float ang = a0 + v * (a1 - a0);
    const float cx = mRECT.MW(), cy = mRECT.MH();
    const float R  = std::min(mRECT.W(), mRECT.H()) * 0.5f - 4.f;
    g.FillEllipse(ig::IColor(255,255,218,88), cx, cy, R-3.f, R-3.f);
    g.PathClear(); g.PathEllipse(cx, cy, R-5.0f, R-5.0f); g.PathStroke(ig::IColor(90,0,0,0), 1.0f);
    const float rNeedle = R - 12.f;
    g.DrawLine(ig::IColor(255,30,30,30), cx, cy, cx + rNeedle*std::cos(ang), cy + rNeedle*std::sin(ang), nullptr, 2.6f);
  }
  bool IsHit(float, float) const override { return false; }
private: float mStart, mEnd;
};

static void DrawTabLike(ig::IGraphics& g, const ig::IRECT& b,
                        bool selected, const char* label, float fontSize)
{
  const float R = 18.f;

  g.FillRoundRect(ig::IColor(24,0,0,0), b.GetTranslated(1.4f, 2.6f), R+1.0f);

  ig::IPattern base = ig::IPattern::CreateLinearGradient(b.MW(), b.T, b.MW(), b.B);
  if (selected) { base.AddStop(ig::IColor(255,255,218,88), 0.0f); base.AddStop(ig::IColor(255,245,194,26), 1.0f); }
  else          { base.AddStop(ig::IColor(255, 75, 83,93), 0.0f); base.AddStop(ig::IColor(255, 44, 49,58), 1.0f); }
  g.PathClear(); g.PathRoundRect(b, R); g.PathFill(base);
  g.PathClear(); g.PathRoundRect(b, R); g.PathStroke(ig::IColor(130,255,255,255), 1.1f);

  g.DrawText(ig::IText((int)fontSize, ig::IColor(255,255,255,255), nullptr, ig::EAlign::Center, ig::EVAlign::Middle), label, b);
}

class AutoTabPill final : public ig::IControl
{
public:
  AutoTabPill(const ig::IRECT& r, int paramIdx)
  : ig::IControl(r, paramIdx) {}

  void Draw(ig::IGraphics& g) override
  {
    const bool autoOn = GetDelegate()->GetParam(GetParamIdx())->Bool();
    DrawTabLike(g, mRECT, autoOn, "AUTO", 32.f);
  }

  void OnMouseDown(float, float, const ig::IMouseMod&) override
  {
    if (IParam* p = GetDelegate()->GetParam(GetParamIdx()))
    {
      const bool cur = p->Bool();
      GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized(cur ? 0.0 : 1.0));
      SetDirty(false);
    }
  }
};

class RoomsTabPill final : public ig::IControl
{
public:
  RoomsTabPill(const ig::IRECT& r, int paramIdx)
  : ig::IControl(r, paramIdx) {}

  void Draw(ig::IGraphics& g) override
  {
    static const char* kNames[6] = {"SMALL ROOM","STUDIO","CHAMBER","PLATE","HALL","CATHEDRAL"};
    const int idx = std::clamp(GetDelegate()->GetParam(GetParamIdx())->Int(), 0, 5);
    DrawTabLike(g, mRECT, true, kNames[idx], 16.f);
  }

  void OnMouseDown(float, float, const ig::IMouseMod&) override
  {
    ig::IPopupMenu menu;
    menu.AddItem("Small Room");
    menu.AddItem("Studio");
    menu.AddItem("Chamber");
    menu.AddItem("Plate");
    menu.AddItem("Hall");
    menu.AddItem("Cathedral");

    const int idx = GetDelegate()->GetParam(GetParamIdx())->Int();
    menu.CheckItemAlone(std::clamp(idx, 0, 5));

    if (auto* ui = GetUI())
    {
      ui->CreatePopupMenu(*this, menu, mRECT);
      const int chosen = menu.GetChosenItemIdx();
      if (chosen >= 0)
      {
        if (IParam* p = GetDelegate()->GetParam(GetParamIdx()))
          GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized((double)chosen));
        SetDirty(false);
      }
    }
  }
};

class BypassTabPill final : public ig::IControl
{
public:
  BypassTabPill(const ig::IRECT& r, int paramIdx)
  : ig::IControl(r, paramIdx) {}

  void Draw(ig::IGraphics& g) override
  {
    const bool bypassOn = GetDelegate()->GetParam(GetParamIdx())->Bool();
    const bool selected = !bypassOn; // amarillo cuando efecto ACTIVO
    DrawTabLike(g, mRECT, selected, "BYPASS", 16.f);
  }

  void OnMouseDown(float, float, const ig::IMouseMod&) override
  {
    if (IParam* p = GetDelegate()->GetParam(GetParamIdx()))
    {
      const bool cur = p->Bool();
      GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized(cur ? 0.0 : 1.0));
      SetDirty(false);
    }
  }
};

class ModeTabsControl final : public ig::IControl
{
public:
  ModeTabsControl(const ig::IRECT& r, int paramIdx, std::initializer_list<const char*> labels)
  : ig::IControl(r,paramIdx), mLabels(labels) {}

  void Draw(ig::IGraphics& g) override
  {
    const int n = (int)mLabels.size();
    const int sel = GetDelegate()->GetParam(GetParamIdx())->Int();

    const float gap = 16.f;
    const float w   = (mRECT.W() - gap*(n-1)) / (float)n;
    const float h   = mRECT.H();
    const float R   = 18.f;
    float x = mRECT.L;

    for (int i=0;i<n;i++)
    {
      ig::IRECT b(x, mRECT.T, x+w, mRECT.T+h);

      g.FillRoundRect(ig::IColor(24,0,0,0), b.GetTranslated(1.4f,2.6f), R+1.0f);

      ig::IPattern base = ig::IPattern::CreateLinearGradient(b.MW(), b.T, b.MW(), b.B);
      if (i==sel) { base.AddStop(ig::IColor(255,255,218,88),0.0f); base.AddStop(ig::IColor(255,245,194,26),1.0f); }
      else        { base.AddStop(ig::IColor(255, 75, 83,93),0.0f); base.AddStop(ig::IColor(255, 44, 49,58),1.0f); }
      g.PathClear(); g.PathRoundRect(b, R); g.PathFill(base);

      g.PathClear(); g.PathRoundRect(b, R); g.PathStroke(ig::IColor(130,255,255,255), 1.1f);

      const char* text = mLabels.begin()[i];
      g.DrawText(ig::IText(16, ig::IColor(255,255,255,255), nullptr, ig::EAlign::Center, ig::EVAlign::Middle),
                 text, b);

      x += w + gap;
    }
  }

  void OnMouseDown(float x, float y, const ig::IMouseMod&) override { Hit(x,y); }
  void OnMouseDrag (float x, float y, float, float, const ig::IMouseMod&) override { Hit(x,y); }

private:
  void Hit(float x, float y)
  {
    const int n = (int)mLabels.size();
    const float gap = 16.f, w = (mRECT.W()-gap*(n-1))/ (float)n, h = mRECT.H();
    float xx=mRECT.L;
    for(int i=0;i<n;i++)
    {
      ig::IRECT b(xx, mRECT.T, xx+w, mRECT.T+h);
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

// ====== SpectrumControl con franja de etiquetas kHz reservada y texto dibujado AL FINAL ======
class SpectrumControl final : public ig::IControl
{
public:
  static constexpr int kBands = 24;
  SpectrumControl(const ig::IRECT& r) : ig::IControl(r)
  {
    mIn.fill(0.f); mOut.fill(0.f); mHold.fill(0.f); mHoldTime.fill(0.f);
  }

  void Draw(ig::IGraphics& g) override
  {
    using namespace ig;

    const float R = 18.f;
    IRECT panel = mRECT;
    IRECT inner = panel.GetPadded(-14.f);

    // Fondo/Marco
    IPattern bg = IPattern::CreateLinearGradient(panel.MW(), panel.T, panel.MW(), panel.B);
    bg.AddStop(IColor(255, 36, 40, 46), 0.0f);
    bg.AddStop(IColor(255, 28, 32, 37), 1.0f);

    g.PathClear(); g.PathRoundRect(panel, R); g.PathFill(bg);
    g.PathClear(); g.PathRoundRect(panel, R); g.PathStroke(IColor(255, 72,78,86), 1.2f);
    g.PathClear(); g.PathRoundRect(panel.GetPadded(-2.f), R-2.f); g.PathStroke(IColor(255, 15,17,20), 1.2f);

    // ← RESERVA FRANJA para etiquetas X (kHz)
    const float kLabelW  = 42.f;  // columna izquierda (dB)
    const float kXLabelH = 16.f;  // franja inferior para kHz
    IRECT bars = inner.GetReducedFromLeft(kLabelW).GetReducedFromBottom(kXLabelH);
    IRECT xlab = inner.GetFromBottom(kXLabelH); // donde dibujar '50 100 200 500 1k 2k 5k 10k'

    // Líneas horizontales (dB) y etiquetas dB (izquierda)
    static const float kDbLines[] = {0,-12,-24,-36,-48,-60};
    for (float db : kDbLines)
    {
      const float t = ::Clip01((db + 60.f) / 60.f);
      const float y = bars.B - t * bars.H();
      g.DrawLine(IColor(140, 120,126,134), bars.L, y, bars.R, y, nullptr, (db==0)?1.4f:1.0f);

      char txt[16]; std::snprintf(txt, sizeof(txt), "%-2.0f dB", db);
      g.DrawText(IText(11, IColor(200,170,176,182), nullptr, EAlign::Near, EVAlign::Middle),
                 txt, IRECT(inner.L, y-8.f, inner.L+kLabelW-6.f, y+8.f));
    }

    // Guías verticales (freq) – solo líneas, SIN texto aún
    static const float kFreqs[] = {50,100,200,500,1000,2000,5000,10000};
    for (float f : kFreqs)
    {
      const float x = XForFreq(f, bars);
      g.DrawLine(IColor(80,120,126,134), x, bars.T, x, bars.B);
    }

    // Barras (IN/OUT + HOLD)
    const float gap = 3.f;
    const float w   = (bars.W() - gap*(kBands-1)) / (float)kBands;
    float x = bars.L;

    for (int i=0; i<kBands; ++i)
    {
      const float hIn   = mIn [i] * bars.H();
      const float hOut  = mOut[i] * bars.H();
      const float hHold = mHold[i] * bars.H();

      g.FillRoundRect(IColor(160, 90,140,200), IRECT(x, bars.B - hIn,  x + w, bars.B), 2.5f);
      g.FillRoundRect(IColor(255,255,212, 88), IRECT(x, bars.B - hOut, x + w, bars.B), 2.5f);
      g.DrawLine(IColor(230,255,212, 88), x, bars.B - hHold, x + w, bars.B - hHold, nullptr, 1.2f);

      x += w + gap;
    }

    // === ETIQUETAS DE FRECUENCIA (dibujar AL FINAL, en la franja xlab) ===
    for (float f : kFreqs)
    {
      const float x = XForFreq(f, bars);
      char buf[16];
      if (f >= 1000.f) std::snprintf(buf, sizeof(buf), "%.0fk", f/1000.f);
      else             std::snprintf(buf, sizeof(buf), "%.0f",  f);

      g.DrawText(IText(11, IColor(210,170,176,182), nullptr, EAlign::Center, EVAlign::Middle),
                 buf, IRECT(x-18.f, xlab.T, x+18.f, xlab.B));
    }
  }

  void SetSpectra(const float* in, const float* out, int n)
  {
    const float holdRel = 0.92f;
    for (int i=0; i<kBands && i<n; ++i)
    {
      mIn [i] = 0.8f * mIn [i] + 0.2f * in [i];
      mOut[i] = 0.8f * mOut[i] + 0.2f * out[i];

      if (mOut[i] < mHold[i]) mHold[i] *= holdRel;
      else { mHold[i] = mOut[i]; mHoldTime[i] = 0.6f; }
    }
    SetDirty(false);
  }

  void OnResize() override { mFrame=nullptr; }
  void OnRescale() override { mFrame=nullptr; }

private:
  std::array<float,kBands> mIn{}, mOut{}, mHold{}, mHoldTime{};
  ig::ILayerPtr mFrame;

  float XForFreq(float f, const ig::IRECT& r) const
  {
    const float fLo = 50.f, fHi = 16000.f;
    const float t = (std::log(f) - std::log(fLo)) / (std::log(fHi) - std::log(fLo));
    return r.L + t * r.W();
  }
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

  GetParam(kParamRoom)->InitEnum("Room", 1, 6);
  GetParam(kParamRoom)->SetDisplayText(0, "Small Room");
  GetParam(kParamRoom)->SetDisplayText(1, "Studio");
  GetParam(kParamRoom)->SetDisplayText(2, "Chamber");
  GetParam(kParamRoom)->SetDisplayText(3, "Plate");
  GetParam(kParamRoom)->SetDisplayText(4, "Hall");
  GetParam(kParamRoom)->SetDisplayText(5, "Cathedral");

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](ig::IGraphics* g)
  {
    g->AttachPanelBackground(ig::IColor(255,244,246,248));
    g->AttachCornerResizer(ig::EUIResizerMode::Scale, false);
    g->EnableMouseOver(true);
    g->EnableTooltips(true);
   #ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
   #endif

    const ig::IColor kDark(0xFF2A3037);
    const float kRowGapTop = 21.f;
    const float kKnobSize  = 104.f;

    ig::IRECT card = g->GetBounds().GetPadded(-16.f);
    g->AttachControl(new PanelMetalLayerControl(card));

    // --- Cabecera SIN “×”
    ig::IRECT brandR = card.GetFromTop(28);
    g->AttachControl(new ig::ITextControl(brandR.GetTranslated(0.f, 1.f),
      "FUTURE ONE  PLUGINS",
      ig::IText(18, ig::IColor(90,0,0,0), nullptr, ig::EAlign::Center, ig::EVAlign::Middle)));
    g->AttachControl(new ig::ITextControl(brandR,
      "FUTURE ONE  PLUGINS",
      ig::IText(18, kDark, nullptr, ig::EAlign::Center, ig::EVAlign::Middle)));

    ig::IRECT titleR = card.GetReducedFromTop(28).GetFromTop(48);
    g->AttachControl(new ig::ITextControl(titleR.GetTranslated(0.f, 2.f),
      "AUTO REVERB",
      ig::IText(36, ig::IColor(90,0,0,0), nullptr, ig::EAlign::Center, ig::EVAlign::Middle)));
    g->AttachControl(new ig::ITextControl(titleR,
      "AUTO REVERB",
      ig::IText(36, ig::IColor(255,0,0,0), nullptr, ig::EAlign::Center, ig::EVAlign::Middle)));

    // Espectro
    const float specTopBlock = 28 + 44 + 10;
    const float specH        = 220.f;
    ig::IRECT specR   = card.GetReducedFromTop(specTopBlock).GetFromTop(specH).GetPadded(-20.f);
    g->AttachControl(new SpectrumControl(specR), kTagSpectrum);
    mSpecUI = g->GetControlWithTag(kTagSpectrum);

    // AUTO (texto grande)
    const float kAutoW = 160.f;
    ig::IRECT autoRow  = card.GetReducedFromTop(specTopBlock + specH + 16.f).GetFromTop(60);
    ig::IRECT autoBtnR = autoRow.GetCentredInside(kAutoW, 50.f).GetTranslated(0.f, -10.f);
    g->AttachControl(new AutoTabPill(autoBtnR, (int)kParamAuto), kTagAutoBtn);

    // Fila de knobs (subida 10 px)
    const float rowTop = autoRow.B + kRowGapTop - 10.f;

    const ig::IVStyle kKnobStyle = ig::DEFAULT_STYLE.WithDrawFrame(false)
                                             .WithShowLabel(false).WithShowValue(false)
                                             .WithColor(ig::kFG, kDark)
                                             .WithColor(ig::kBG, ig::IColor(0,0,0,0))
                                             .WithColor(ig::kFR, ig::IColor(0,0,0,0));

    ig::IRECT rTime(autoRow.MW() - kKnobSize*0.5f, rowTop,
                    autoRow.MW() + kKnobSize*0.5f, rowTop + kKnobSize);
    g->AttachControl(new ig::IVKnobControl(rTime, (int)kParamFocus, "", kKnobStyle));
    g->AttachControl(new BigKnobOverlayV2(rTime, (int)kParamFocus, -225.f, 45.f));

    // ROOMS & BYPASS alineados (bajar +10 px adicionales => +25 total)
    const float rightPad = 30.f;
    const float roomsW   = 140.f;
    const float roomsH   = 28.f;
    const float bypX     = card.R - roomsW - rightPad;
    const float margin   = 8.f;
    const float bypY     = (rTime.MH() - roomsH * 0.5f - 4.f) + 25.f; // <- antes +15
    const float roomsY   = bypY - margin - roomsH;

    ig::IRECT roomsBtn(bypX, roomsY, bypX + roomsW, roomsY + roomsH);
    roomsBtn = roomsBtn.Intersect(card);
    g->AttachControl(new RoomsTabPill(roomsBtn, (int)kParamRoom));

    ig::IRECT bypBtn(bypX, bypY, bypX + roomsW, bypY + roomsH);
    g->AttachControl(new BypassTabPill(bypBtn, (int)kParamBypass), kTagBypass);

    // MIX
    ig::IRECT rMix(card.L + 70.f, rowTop, card.L + 70.f + kKnobSize, rowTop + kKnobSize);
    g->AttachControl(new ig::IVKnobControl(rMix, (int)kParamMix, "", kKnobStyle));
    g->AttachControl(new MixKnobOverlayV2(rMix, (int)kParamMix, -240.f, 30.f));

    auto drawLabel = [&](const ig::IRECT& knobR, const char* txt)
    {
      ig::IRECT lab(knobR.L, knobR.T - 22.f, knobR.R, knobR.T - 2.f);
      g->AttachControl(new ig::ITextControl(lab.GetTranslated(0.f, 2.f),
                        txt, ig::IText(18, ig::IColor(110, 0, 0, 0), nullptr, ig::EAlign::Center)));
      g->AttachControl(new ig::ITextControl(lab,
                        txt, ig::IText(18, ig::IColor(0xFF2A3037), nullptr, ig::EAlign::Center)));
    };
    drawLabel(rMix,  "MIX");
    drawLabel(rTime, "REVERB GAIN");

    auto attachValueBelow = [&](const ig::IRECT& knobR, int param)
    {
      ig::IRECT valR(knobR.L, knobR.B + 6.f, knobR.R, knobR.B + 26.f);
      g->AttachControl(new ig::ILambdaControl(valR,
        [=](ig::ILambdaControl* pC, ig::IGraphics& gg, ig::IRECT& rr)
      {
        const bool autoOn = pC->GetDelegate()->GetParam((int)kParamAuto)->Bool();
        if(param == kParamFocus && autoOn)
        {
          const double norm = pC->GetDelegate()->GetParam((int)kParamFocus)->GetNormalized();
          const int idx = QDivIndexFromNorm(norm);
          char buf[32]; std::snprintf(buf, sizeof(buf), "%s (SYNC)", kQDIVS[idx].name);
          gg.DrawText(ig::IText(14, ig::IColor(0xFF2A3037), nullptr, ig::EAlign::Center), buf, rr);
        }
        else
        {
          const double v = pC->GetDelegate()->GetParam(param)->Value();
          char buf[48];
          if(param == kParamMix) std::snprintf(buf, sizeof(buf), "%.1f %%", v);
          else                   std::snprintf(buf, sizeof(buf), "%.1f ms", v);
          gg.DrawText(ig::IText(14, ig::IColor(0xFF2A3037), nullptr, ig::EAlign::Center), buf, rr);
        }
      }));
    };
    attachValueBelow(rMix,  (int)kParamMix);
    attachValueBelow(rTime, (int)kParamFocus);

    // Tabs de perfil (-5 px de ancho total → 520)
    {
      ig::IRECT tabsR = card.GetFromBottom(88.f).GetCentredInside(520.f, 26.f);
      tabsR.Translate(0.f, 5.f);
      g->AttachControl(new ModeTabsControl(tabsR, (int)kParamProfile,
                        {"VOCAL","DRUM","INSTRUMENT","BASS"}));
    }

    // Si AUTO está ON al abrir el UI, evalúa
    if (GetParam((int)kParamAuto)->Bool())
      ApplyAutoTargetsUI();
  };
#endif
}

// ====== DSP simple + espectro ======
namespace {
struct Comb { std::vector<float> buf; int idx=0; float fb=0.7f; float damp=0.3f; float z=0.f;
  void setLen(int n){ buf.assign(std::max(2,n),0.f); idx=0; z=0.f; }
  inline float process(float x){ float y=buf[idx]; z=(1.f-damp)*y+damp*z; buf[idx]=x+fb*z; if(++idx>=(int)buf.size()) idx=0; return y; } };
struct Allpass { std::vector<float> buf; int idx=0; float g=0.7f;
  void setLen(int n){ buf.assign(std::max(2,n),0.f); idx=0; }
  inline float process(float x){ float y=-x+buf[idx]; buf[idx]=x+y*g; if(++idx>=(int)buf.size()) idx=0; return y; } };
struct AutoReverbDSP
{
  static constexpr int kNCombs=4, kNAll=2;
  Comb combL[kNCombs], combR[kNCombs]; Allpass apL[kNAll], apR[kNAll];
  std::vector<float> preL, preR; int w=0; int readDist=0; float sr=44100.f;
  void Reset(double sampleRate)
  {
    sr=(float)sampleRate;
    const float combMs[kNCombs]={29.7f,37.1f,41.1f,43.7f};
    for(int i=0;i<kNCombs;i++){ int n=(int)std::round(combMs[i]*0.001f*sr); combL[i].setLen(n); combR[i].setLen(n+23); }
    const float apMs[kNAll]={5.0f,7.7f};
    for(int i=0;i<kNAll;i++){ int n=(int)std::round(apMs[i]*0.001f*sr); apL[i].setLen(n); apR[i].setLen(n+11); }
    const int preMax=std::max(2,(int)std::round(0.120f*sr)); preL.assign(preMax,0.f); preR.assign(preMax,0.f); w=0; readDist=0;
  }
  void UpdateParams(float rt60Ms,float dampTone,float preDelayMs)
  {
    rt60Ms=std::max(1.f,rt60Ms); const float rt60=rt60Ms*0.001f;
    for(int i=0;i<kNCombs;i++){ float tL=(float)combL[i].buf.size()/sr; float tR=(float)combR[i].buf.size()/sr;
      combL[i].fb=std::pow(10.f,(-3.f*tL)/rt60); combR[i].fb=std::pow(10.f,(-3.f*tR)/rt60);
      combL[i].damp=dampTone; combR[i].damp=dampTone; }
    readDist=std::clamp((int)std::round(preDelayMs*0.001f*sr),0,(int)preL.size()-1);
  }
  inline void Process(float inL,float inR,float& outL,float& outR)
  {
    const int size=(int)preL.size(); int r=w-readDist; if(r<0) r+=size;
    float xL=preL[r], xR=preR[r]; preL[w]=inL; preR[w]=inR; if(++w>=size) w=0;
    float sumL=0.f,sumR=0.f; for(int i=0;i<kNCombs;i++){ sumL+=combL[i].process(xL); sumR+=combR[i].process(xR); }
    sumL*=1.f/(float)kNCombs; sumR*=1.f/(float)kNCombs;
    for(int i=0;i<kNAll;i++){ sumL=apL[i].process(sumL); sumR=apR[i].process(sumR); }
    outL=sumL; outR=sumR;
  }
};
static AutoReverbDSP sRev;
} // namespace

void IPlugEffect::OnReset()
{
  mSampleRate = GetSampleRate();

  for (int n = 0; n < kSpecFFTSize; ++n)
    mHann[n] = 0.5f * (1.f - std::cos(2.f * 3.14159265358979f * (float)n / (float)(kSpecFFTSize-1)));

  const float fLo = 50.f, fHi = 16000.f;
  for (int i = 0; i < (int)mBandFreq.size(); ++i)
  {
    const float t = (float)i / (float)(mBandFreq.size()-1);
    mBandFreq[i] = fLo * std::pow(fHi/fLo, t);
  }
  for (int b = 0; b < (int)mBandFreq.size(); ++b)
  {
    const float kbin = std::round((float)kSpecFFTSize * mBandFreq[b] / (float)mSampleRate);
    const float w    = 2.f * 3.14159265358979f * kbin / (float)kSpecFFTSize;
    mGoertCos[b] = std::cos(w); mGoertSin[b] = std::sin(w);
  }

  mDLSize = (int)(mSampleRate * (kMaxDelayMs/1000.0)) + 2;
  for(int ch=0; ch<2; ++ch) mDL[ch].assign(mDLSize, 0.f);
  mWIdx = 0; mDelaySamps = (float)(0.375 * mSampleRate);

  mSpecWritePos = 0; mSpecSmooth.fill(0.f); mSpecInSmooth.fill(0.f); mSpecDirty = true;

  sRev.Reset(mSampleRate);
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

void IPlugEffect::OnParamChangeUI(int paramIdx, EParamSource /*source*/)
{
  if (paramIdx == kParamAuto)
  {
    // reset estabilidad/cooldown cuando el usuario toca AUTO
    sStableProfile = -1; sStableProfileCount = 0;
    sStableRoom    = -1; sStableRoomCount    = 0;
    sAutoCooldownTicks = 0;
    ApplyAutoTargetsUI();
  }
}

// ---- AUTO: decide perfil/room/time/mix y escribe a parámetros (UI thread) ----
void IPlugEffect::ApplyAutoTargetsUI()
{
  const bool autoOn = GetParam((int)kParamAuto)->Bool();
  if (!autoOn)
    return;

  // 1) Perfil desde espectro suavizado
  auto sumRange = [&](float fmin, float fmax)->float {
    float s=0.f;
    for (size_t i=0; i<mSpecInSmooth.size(); ++i)
      if (mBandFreq[i] >= fmin && mBandFreq[i] <= fmax) s += mSpecInSmooth[i];
    return s;
  };

  const float low   = sumRange(  50.f, 180.f);
  const float lowM  = sumRange( 180.f, 400.f);
  const float mid   = sumRange( 400.f, 2000.f);
  const float pres  = sumRange(2000.f, 5000.f);
  const float high  = sumRange(5000.f,16000.f);

  constexpr int kProfileVocal = 0;
  constexpr int kProfileDrum  = 1;
  constexpr int kProfileInstr = 2;
  constexpr int kProfileBass  = 3;

  int decidedProfile = kProfileInstr;
  if (low > (mid+pres+high)*0.8f)                                   decidedProfile = kProfileBass;
  else if ((pres + high) > (mid*0.9f) && (low + lowM) > (mid*0.4f)) decidedProfile = kProfileDrum;
  else if ((pres + mid*0.6f) > (low + high))                        decidedProfile = kProfileVocal;

  // 2) Tempo
  const double bpm  = std::max(1.0, (double)GetTempo());
  const double qnMs = 60000.0 / bpm;

  // 3) Room por tempo + RMS
  const float rms = gAutoRMS.load(std::memory_order_relaxed);
  int room = 1; // Studio
  if (bpm < 90.0 || rms < 0.08f) room = 4;        // Hall
  if (bpm < 70.0 || rms < 0.05f) room = 5;        // Cathedral
  if (bpm > 140.0 && rms > 0.12f) room = 0;       // Small
  if (room == 1 && decidedProfile == kProfileVocal) room = 2; // Vocal -> Chamber

  // 4) Focus (ms) según brillo
  float hi=0.f, tot=1e-6f;
  for (size_t i=0;i<mSpecInSmooth.size();++i){ tot += mSpecInSmooth[i]; if (mBandFreq[i] > 3000.f) hi += mSpecInSmooth[i]; }
  const float spectralBright = Clip01(hi / tot);

  const double baseMs    = kQDIVS[QDivIndexFromNorm(0.5)].mult * qnMs;  // ~ negra
  const double timeScale = 0.6 + (1.0 - spectralBright)*0.8;            // brillante -> más corto
  const double targetFocusMs = std::clamp(baseMs * timeScale, 50.0, 2000.0);

  // 5) Mix según perfil + RMS
  double baseMix = 35.0;
  if (decidedProfile == kProfileVocal)      baseMix = 28.0;
  else if (decidedProfile == kProfileDrum)  baseMix = 22.0;
  else if (decidedProfile == kProfileBass)  baseMix = 30.0;
  baseMix -= std::min<double>(12.0, (double)rms * 60.0);

  // 6) Estabilidad (debounce) en perfil y room
  if (decidedProfile == sStableProfile) ++sStableProfileCount;
  else { sStableProfile = decidedProfile; sStableProfileCount = 1; }

  if (room == sStableRoom) ++sStableRoomCount;
  else { sStableRoom = room; sStableRoomCount = 1; }

  const bool stableEnough = (sStableProfileCount >= kStableNeeded) && (sStableRoomCount >= kStableNeeded);
  if (!stableEnough)
  {
    // Solo actualiza BPM guardado para no disparar por cambio mínimo
    mLastAutoBPM = bpm;
    return;
  }

  // 7) Aplicación definitiva y activar cooldown
  auto sendUI = [&](int p, double plain){
    if (IParam* prm = GetParam(p))
      SendParameterValueFromUI(p, prm->ToNormalized(plain));
  };

  sendUI((int)kParamProfile, (double) sStableProfile);
  sendUI((int)kParamFocus,   targetFocusMs);
  sendUI((int)kParamMix,     std::clamp(baseMix, 5.0, 60.0));
  sendUI((int)kParamRoom,    (double) sStableRoom);

  // Cooldown para evitar “baile” continuo
  sAutoCooldownTicks = kAutoCooldownTicks;
  mLastAutoBPM = bpm;
}

void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  if (mSpecDirty.load(std::memory_order_relaxed))
  {
    if (auto* ui = GetUI())
    {
      if (!mSpecUI) mSpecUI = ui->GetControlWithTag(kTagSpectrum);
      if (mSpecUI)
        if (auto* sc = dynamic_cast<SpectrumControl*>(mSpecUI))
          sc->SetSpectra(mSpecInSmooth.data(), mSpecSmooth.data(), SpectrumControl::kBands);
    }
    mSpecDirty.store(false, std::memory_order_relaxed);
  }
#endif

  const bool autoOn = GetParam((int)kParamAuto)->Bool();

  // Decrementar cooldown si está activo
  if (sAutoCooldownTicks > 0)
    --sAutoCooldownTicks;

  if (autoOn && sAutoCooldownTicks == 0)
  {
    const double bpm = std::max(1.0, (double)GetTempo());
    const bool bpmChanged = (std::abs(bpm - mLastAutoBPM) > 0.01);
    if (bpmChanged || (++gAutoIdleTick % 6 == 0))
      ApplyAutoTargetsUI();
  }
}

#if defined(IPLUG_DSP)
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();

  const float mix    = (float) (GetParam((int)kParamMix)->Value() / 100.0);
  const bool  bypass = GetParam((int)kParamBypass)->Bool();
  const bool  autoOn = GetParam((int)kParamAuto)->Bool();
  const int   prof   = GetParam((int)kParamProfile)->Int();
  const float timeMs = (float) GetParam((int)kParamFocus)->Value();
  const int   roomIx = GetParam((int)kParamRoom)->Int();

  auto dampFromProfile = [&](int p)->float {
    switch(p){
      case 0: return 0.55f; case 1: return 0.25f;
      case 2: return 0.40f; case 3: return 0.70f;
      default:return 0.40f;
    }
  };

  static const float kRoomTimeMul[6] = {0.75f, 0.95f, 1.05f, 1.10f, 1.30f, 1.60f};
  static const float kRoomDampMul[6] = {0.95f, 1.00f, 1.05f, 1.00f, 0.95f, 0.90f};
  const float timeRoom = timeMs * kRoomTimeMul[std::clamp(roomIx,0,5)];
  const float dampTone = dampFromProfile(prof) * kRoomDampMul[std::clamp(roomIx,0,5)];

  float preDelayMs = 10.f;
  if(autoOn)
  {
    const double bpm = std::max(1.0, (double)GetTempo());
    const double qnMs = 60000.0 / bpm;
    const int idx = QDivIndexFromNorm(GetParam((int)kParamFocus)->GetNormalized());
    preDelayMs = (float) std::min(120.0, kQDIVS[idx].mult * qnMs);
  }

  sRev.UpdateParams(timeRoom, dampTone, preDelayMs);

  // --- medición RMS para AUTO ---
  double acc = 0.0;
  int    cnt = 0;

  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn > 0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn > 1 ? (float)inputs[1][s] : inL);
    const float monoIn  = 0.5f * (inL + inR);

    float outL = inL, outR = inR;

    if(!bypass)
    {
      float wetL=0.f, wetR=0.f;
      sRev.Process(inL, inR, wetL, wetR);
      outL = (1.f - mix)*inL + mix*wetL;
      outR = (1.f - mix)*inR + mix*wetR;
    }

    acc += (double)monoIn * (double)monoIn;
    ++cnt;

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

  if (cnt > 0)
  {
    float rms = (float) std::sqrt(acc / (double)cnt);
    rms = std::min(1.0f, rms * 2.0f); // normalización aproximada
    const float prev = gAutoRMS.load(std::memory_order_relaxed);
    gAutoRMS.store(prev*0.95f + rms*0.05f, std::memory_order_relaxed);
  }

  if(mSpecWritePos >= kSpecFFTSize)
  {
    auto goertzelBandIdx = [&](const float* buf, int b)->float
    {
      const float coeff = 2.f * mGoertCos[b];
      float s1=0.f, s2=0.f;
      for (int n=0;n<kSpecFFTSize;n++)
      {
        const float x = buf[n] * mHann[n];
        const float s0 = x + coeff * s1 - s2; s2 = s1; s1 = s0;
      }
      const float real = s1 - s2 * mGoertCos[b];
      const float imag = s2 * mGoertSin[b];
      float mag = std::sqrt(real*real + imag*imag);
      float db = 20.f * std::log10(std::max(mag, 1e-9f));
      return Clip01((db + 60.f) / 60.f);
    };

    for(int b=0;b<(int)mSpecInSmooth.size();b++)
    {
      const float vi = goertzelBandIdx(mSpecBuf.data(),    b);
      const float vo = goertzelBandIdx(mSpecBufOut.data(), b);
      mSpecInSmooth[b] = 0.80f * mSpecInSmooth[b] + 0.20f * vi;
      mSpecSmooth  [b] = 0.80f * mSpecSmooth  [b] + 0.20f * vo;
    }
    mSpecWritePos = 0;
    mSpecDirty.store(true, std::memory_order_relaxed);
  }
}
#endif
