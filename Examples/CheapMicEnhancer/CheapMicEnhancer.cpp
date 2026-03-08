// =============================================================================
// Future One — Cheap Mic Enhancer
// Adaptive voice enhancement for cheap mics: analysis + input-type profiles
// + adaptive HPF, denoise, EQ, compression, warmth. AUTO On/Off/Locked.
// =============================================================================

#include "CheapMicEnhancer.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"
#include <cmath>
#include <algorithm>
#include <vector>
#include <iterator>
#include <ctime>
#include <cstring>

using namespace iplug;
using namespace igraphics;

namespace {

constexpr float kPI = 3.14159265f;

// Stable one-pole HPF: y[n] = a*y[n-1] + x[n] - x[n-1] (no blow-up, clean DC block)
inline float onePoleHPFStable(float x, float& x1, float& y1, float a)
{
  float y = a * y1 + x - x1;
  x1 = x;
  y1 = y;
  return y;
}

inline float onePoleLPF(float x, float& z, float coef)
{
  z = z + (1.f - coef) * (x - z);
  return z;
}

inline float onePoleCoef(float fcHz, float sr) { return std::exp(-2.f * kPI * std::min(fcHz, sr * 0.4f) / sr); }

inline float softSat(float x, float drive = 1.2f)
{
  if (x > -0.0001f && x < 0.0001f) return x;
  return std::tanh(x * drive) / drive;
}

inline float smoothEnv(float x, float& state, float coefUp, float coefDown)
{
  float env = std::fabs(x);
  if (env > state) state = state + (1.f - coefUp) * (env - state);
  else             state = state * coefDown + env * (1.f - coefDown);
  return state;
}

// Smooth a value toward target (single-pole smoother)
inline void smoothToward(float& state, float target, float coef) { state = state + (1.f - coef) * (target - state); }

// Equal-power dry/wet mix
inline float equalPowerMix(float dry, float wet, float mix01)
{
  float d = std::cos(mix01 * 0.5f * kPI);
  float w = std::sin(mix01 * 0.5f * kPI);
  return dry * d + wet * w;
}

} // namespace

// -----------------------------------------------------------------------------
// A/B snapshot helpers
// -----------------------------------------------------------------------------
static void SaveSnapshot(double* dst, CheapMicEnhancer* plug)
{
  dst[0] = plug->GetParam(kFocus)->Value();
  dst[1] = plug->GetParam(kMix)->Value();
  dst[2] = plug->GetParam(kOutputGain)->Value();
  dst[3] = plug->GetParam(kAutoState)->Value();
  dst[4] = plug->GetParam(kInputType)->Value();
  dst[5] = plug->GetParam(kBypass)->Value();
}

static void LoadSnapshot(double* src, CheapMicEnhancer* plug)
{
  plug->GetParam(kFocus)->Set(src[0]);
  plug->GetParam(kMix)->Set(src[1]);
  plug->GetParam(kOutputGain)->Set(src[2]);
  plug->GetParam(kAutoState)->Set(src[3]);
  plug->GetParam(kInputType)->Set(src[4]);
  plug->GetParam(kBypass)->Set(src[5]);
}

static void ApplyQuickPreset(int presetIdx, CheapMicEnhancer* plug)
{
  if (!plug) return;
  switch (presetIdx)
  {
    case 0: // USB Podcast Clean
      plug->GetParam(kInputType)->Set((double)kInputUSB);
      plug->GetParam(kFocus)->Set(58.0);
      plug->GetParam(kMix)->Set(92.0);
      plug->GetParam(kOutputGain)->Set(0.0);
      plug->GetParam(kAutoState)->Set((double)kAutoOn);
      plug->GetParam(kBypass)->Set(false);
      break;
    case 1: // Cheap Condenser Vocal
      plug->GetParam(kInputType)->Set((double)kInputCheapCondenser);
      plug->GetParam(kFocus)->Set(52.0);
      plug->GetParam(kMix)->Set(88.0);
      plug->GetParam(kOutputGain)->Set(0.5);
      plug->GetParam(kAutoState)->Set((double)kAutoOn);
      plug->GetParam(kBypass)->Set(false);
      break;
    case 2: // Gaming Mic Rescue
      plug->GetParam(kInputType)->Set((double)kInputHeadsetPodcast);
      plug->GetParam(kFocus)->Set(68.0);
      plug->GetParam(kMix)->Set(100.0);
      plug->GetParam(kOutputGain)->Set(-0.5);
      plug->GetParam(kAutoState)->Set((double)kAutoOn);
      plug->GetParam(kBypass)->Set(false);
      break;
    case 3: // Stream Voice Fix
      plug->GetParam(kInputType)->Set((double)kInputStreamMic);
      plug->GetParam(kFocus)->Set(60.0);
      plug->GetParam(kMix)->Set(94.0);
      plug->GetParam(kOutputGain)->Set(0.0);
      plug->GetParam(kAutoState)->Set((double)kAutoLocked);
      plug->GetParam(kBypass)->Set(false);
      break;
    default:
      break;
  }
}

static void ResetPluginToDefault(CheapMicEnhancer* plug)
{
  if (!plug) return;
  plug->GetParam(kFocus)->Set(50.0);
  plug->GetParam(kMix)->Set(100.0);
  plug->GetParam(kOutputGain)->Set(0.0);
  plug->GetParam(kAutoState)->Set((double)kAutoOn);
  plug->GetParam(kInputType)->Set((double)kInputUSB);
  plug->GetParam(kBypass)->Set(false);
}

// -----------------------------------------------------------------------------
// Input type profiles: bias the algorithm per mic type (not fixed EQ presets)
// -----------------------------------------------------------------------------
static InputTypeProfile GetInputTypeProfile(int inputType)
{
  InputTypeProfile p;
  switch (inputType)
  {
    case kInputUSB:
      p.hpfBaseMin = 70.f;  p.hpfBaseMax = 90.f;
      p.denoiseStrength = 0.7f;
      p.mudCutBias = 0.3f;  p.boxyCutBias = 0.2f;  p.nasalCutBias = 0.2f;
      p.presenceBias = 0.2f;  p.harshCutBias = 0.6f;  p.hissCutBias = 0.6f;
      p.warmthBias = 0.55f;  p.compStrength = 0.4f;
      break;
    case kInputCheapCondenser:
      p.hpfBaseMin = 60.f;  p.hpfBaseMax = 85.f;
      p.denoiseStrength = 0.45f;
      p.mudCutBias = 0.35f;  p.boxyCutBias = 0.65f;  p.nasalCutBias = 0.25f;
      p.presenceBias = 0.1f;  p.harshCutBias = 0.5f;  p.hissCutBias = 0.5f;
      p.warmthBias = 0.5f;  p.compStrength = 0.35f;
      break;
    case kInputHeadsetPodcast:
      p.hpfBaseMin = 90.f;  p.hpfBaseMax = 120.f;
      p.denoiseStrength = 0.75f;
      p.mudCutBias = 0.2f;  p.boxyCutBias = 0.3f;  p.nasalCutBias = 0.7f;
      p.presenceBias = 0.15f;  p.harshCutBias = 0.65f;  p.hissCutBias = 0.55f;
      p.warmthBias = 0.6f;  p.compStrength = 0.6f;
      break;
    case kInputStreamMic:
    default:
      p.hpfBaseMin = 70.f;  p.hpfBaseMax = 100.f;
      p.denoiseStrength = 0.4f;
      p.mudCutBias = 0.4f;  p.boxyCutBias = 0.2f;  p.nasalCutBias = 0.15f;
      p.presenceBias = 0.1f;  p.harshCutBias = 0.45f;  p.hissCutBias = 0.4f;
      p.warmthBias = 0.45f;  p.compStrength = 0.55f;
      break;
  }
  return p;
}

// -----------------------------------------------------------------------------
// UI V3 ULTRA PREMIUM
// -----------------------------------------------------------------------------
namespace Layout
{
  constexpr float W = 760.f;
  constexpr float H = 430.f;

  constexpr float SideW = 110.f;
  constexpr float MainL = SideW;

  constexpr float TitleY = 16.f;
  constexpr float SepY = 60.f;

  constexpr float InputX = MainL + 28.f;
  constexpr float InputLabelY = 84.f;
  constexpr float InputY = 104.f;
  constexpr float InputW = 188.f;
  constexpr float InputH = 34.f;

  constexpr float KnobY = 120.f;
  constexpr float KnobSize = 122.f;
  constexpr float KnobGap = 34.f;

  constexpr float Knob1X = MainL + 54.f;
  constexpr float Knob2X = Knob1X + KnobSize + KnobGap;
  constexpr float Knob3X = Knob2X + KnobSize + KnobGap;

  constexpr float KnobLabelY = 258.f;
  constexpr float KnobRangeY = 280.f;

  constexpr float AutoX = 638.f;
  constexpr float AutoLabelY = 90.f;
  constexpr float AutoY = 100.f;
  constexpr float AutoW = 108.f;
  constexpr float AutoH = 118.f;

  constexpr float MeterLabelX = 590.f;
  constexpr float MeterBarX = 642.f;
  constexpr float MeterY = 206.f;
  constexpr float MeterBarW = 58.f;
  constexpr float MeterBarH = 10.f;
  constexpr float MeterGap = 8.f;

  constexpr float LedX = MainL + 150.f;
  constexpr float LedY = 330.f;
  constexpr float LedW = 430.f;
  constexpr float LedH = 24.f;

  constexpr float BypassX = 16.f;
  constexpr float BypassY = 324.f;
  constexpr float BypassW = 100.f;
  constexpr float BypassH = 42.f;

  constexpr float TagX = 520.f;
  constexpr float TagY = 20.f;
  constexpr float TagW = 205.f;
  constexpr float TagH = 22.f;

  constexpr float PresetX = 270.f;
  constexpr float PresetY = 84.f;
  constexpr float PresetW = 180.f;
  constexpr float PresetH = 28.f;

  constexpr float ABX = 460.f;
  constexpr float ABY = 84.f;
  constexpr float ABW = 62.f;
  constexpr float ABH = 28.f;

  constexpr float ResetX = 530.f;
  constexpr float ResetY = 84.f;
  constexpr float ResetW = 72.f;
  constexpr float ResetH = 28.f;

  constexpr float PresetTitleX = 270.f;
  constexpr float PresetTitleY = 114.f;
  constexpr float PresetTitleW = 200.f;
  constexpr float PresetTitleH = 16.f;

  constexpr float KnobValueY = 301.f;

  constexpr float AutoLedX = AutoX + AutoW - 18.f;
  constexpr float AutoLedY = AutoY + 8.f;
  constexpr float AutoLedW = 12.f;
  constexpr float AutoLedH = 12.f;

  constexpr float AutoStatusX = AutoX - 8.f;
  constexpr float AutoStatusY = AutoY + AutoH + 10.f;
  constexpr float AutoStatusW = AutoW + 16.f;
  constexpr float AutoStatusH = 18.f;

  constexpr float InputHintX = InputX;
  constexpr float InputHintY = InputY + InputH + 8.f;
  constexpr float InputHintW = 220.f;
  constexpr float InputHintH = 16.f;

  constexpr float TagHintY = 44.f;
  constexpr float TagHintH = 14.f;

  constexpr float OutputLabelX = LedX;
  constexpr float OutputLabelY = LedY + LedH + 8.f;
  constexpr float OutputLabelW = LedW;
  constexpr float OutputLabelH = 16.f;
}

namespace UIColors
{
  const IColor BgMain      = IColor(255, 248, 247, 244);
  const IColor BgMain2     = IColor(255, 242, 240, 236);
  const IColor Side        = IColor(255, 30, 35, 44);
  const IColor SideEdge    = IColor(255, 56, 60, 68);

  const IColor DarkPanel   = IColor(255, 37, 42, 50);
  const IColor DarkPanel2  = IColor(255, 56, 61, 70);
  const IColor DarkPanel3  = IColor(255, 26, 30, 36);

  const IColor Amber       = IColor(255, 232, 171, 44);
  const IColor Amber2      = IColor(255, 255, 207, 92);
  const IColor AmberGlow   = IColor(80, 255, 190, 70);

  const IColor TitleGrey   = IColor(255, 165, 165, 165);
  const IColor TextDark    = IColor(255, 50, 50, 50);
  const IColor TextMid     = IColor(255, 112, 112, 112);
  const IColor TextLight   = IColor(255, 226, 226, 226);

  const IColor Line        = IColor(255, 205, 202, 198);

  const IColor KnobRing    = IColor(255, 82, 86, 95);
  const IColor KnobRing2   = IColor(255, 216, 216, 216);
  const IColor KnobDark    = IColor(255, 22, 25, 32);
  const IColor KnobGloss   = IColor(255, 55, 60, 70);

  const IColor MeterOff    = IColor(255, 27, 30, 36);
  const IColor MeterFrame  = IColor(255, 63, 68, 76);

  const IColor Shadow      = IColor(42, 0, 0, 0);
}

// -----------------------------------------------------------------------------
// PREMIUM KNOB V3 (glow when AUTO ON/LOCKED)
// -----------------------------------------------------------------------------
class PremiumKnobControl : public IControl
{
public:
  PremiumKnobControl(const IRECT& bounds, int paramIdx, int autoParamIdx)
  : IControl(bounds, paramIdx), mAutoParamIdx(autoParamIdx) {}

  void Draw(IGraphics& g) override
  {
    const double norm = std::max(0., std::min(1., GetValue()));
    const float cx = mRECT.MW();
    const float cy = mRECT.MH();

    const float rOuter = mRECT.W() * 0.46f;
    const float rInner = rOuter * 0.79f;
    const float rCore  = rOuter * 0.45f;

    const float startA = -2.45f;
    const float endA   =  0.45f;
    const float ang    = startA + (float) norm * (endA - startA);

    int autoState = 0;
    if (GetDelegate())
    {
      IParam* p = GetDelegate()->GetParam(mAutoParamIdx);
      if (p)
        autoState = (int) std::round(p->Value());
    }
    const bool autoActive = (autoState == 1 || autoState == 2);

    g.FillCircle(UIColors::Shadow, cx + 1.8f, cy + 2.2f, rOuter + 2.f);

    if (autoActive)
    {
      g.FillCircle(UIColors::AmberGlow, cx, cy, rOuter + 8.f);
      g.FillCircle(IColor(26, 255, 200, 72), cx, cy, rOuter + 4.f);
    }

    g.FillCircle(UIColors::KnobRing, cx, cy, rOuter);
    g.FillCircle(UIColors::KnobRing2, cx, cy, rOuter - 2.5f);
    g.FillCircle(UIColors::BgMain, cx, cy, rInner + 3.3f);

    if (autoActive)
      g.DrawArc(IColor(110, 255, 190, 70), cx, cy, rInner + 1.f, startA, ang, nullptr, 7.f);
    g.DrawArc(UIColors::Amber, cx, cy, rInner + 1.f, startA, ang, nullptr, 4.1f);

    for (int i = 0; i < 7; ++i)
    {
      const float t = (float) i / 6.f;
      const float a = startA + t * (endA - startA);
      const float x1 = cx + std::cos(a) * (rInner + 6.f);
      const float y1 = cy + std::sin(a) * (rInner + 6.f);
      const float x2 = cx + std::cos(a) * (rInner + 12.f);
      const float y2 = cy + std::sin(a) * (rInner + 12.f);
      g.DrawLine(IColor(255, 198, 194, 188), x1, y1, x2, y2, nullptr, 1.f);
    }

    g.FillCircle(UIColors::KnobDark, cx, cy, rCore + 10.f);
    g.FillCircle(UIColors::KnobGloss, cx, cy - 3.5f, rCore + 4.f);
    g.FillCircle(UIColors::KnobDark, cx, cy + 3.f, rCore);
    g.FillCircle(IColor(36, 255, 255, 255), cx - rCore * 0.32f, cy - rCore * 0.45f, rCore * 0.28f);

    const float px = cx + std::cos(ang) * (rCore + 8.f);
    const float py = cy + std::sin(ang) * (rCore + 8.f);
    g.DrawLine(IColor(255, 250, 250, 247), cx, cy, px, py, nullptr, 2.2f);
    g.FillCircle(IColor(255, 240, 240, 238), px, py, 1.4f);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mLastY = y;
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    double next = GetValue() - dY * 0.0045;
    next = std::max(0., std::min(1., next));
    SetValueFromUserInput(next);
    mLastY = y;
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (!GetDelegate()) return;
    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    if (!p) return;
    double def = p->GetDefault(true);
    SetValueFromUserInput(def);
  }

private:
  int mAutoParamIdx = -1;
  float mLastY = 0.f;
};

// -----------------------------------------------------------------------------
// CUSTOM DROPDOWN LOOK
// -----------------------------------------------------------------------------
class MenuFrameControl : public IControl
{
public:
  MenuFrameControl(const IRECT& bounds)
  : IControl(bounds) {}

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(UIColors::DarkPanel, mRECT, 4.f);
    g.DrawRoundRect(UIColors::DarkPanel2, mRECT, 4.f, nullptr, 0.9f);

    const float cy = mRECT.MH();
    g.FillCircle(UIColors::Amber, mRECT.R - 22.f, cy, 1.8f);
    g.FillCircle(UIColors::Amber, mRECT.R - 12.f, cy, 1.8f);
  }
};

// -----------------------------------------------------------------------------
// AUTO FRAME
// -----------------------------------------------------------------------------
class AutoFrameControl : public IControl
{
public:
  AutoFrameControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(UIColors::DarkPanel, mRECT, 4.f);
    g.DrawRoundRect(UIColors::DarkPanel2, mRECT, 4.f, nullptr, 0.9f);

    const int state = (int) std::round(GetValue() * 2.0);
    if (state == 1 || state == 2)
    {
      IRECT led(mRECT.R - 18.f, mRECT.T + 8.f, mRECT.R - 6.f, mRECT.T + 20.f);
      g.FillCircle(UIColors::AmberGlow, led.MW(), led.MH(), 6.2f);
      g.FillCircle(UIColors::Amber2, led.MW(), led.MH(), 3.6f);
    }
  }
};

// -----------------------------------------------------------------------------
// BAR METER
// -----------------------------------------------------------------------------
class SimpleBarControl : public IControl
{
public:
  SimpleBarControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    const double v = std::max(0., std::min(1., GetValue()));

    g.FillRoundRect(UIColors::MeterOff, mRECT, 2.2f);
    g.DrawRoundRect(UIColors::MeterFrame, mRECT, 2.2f, nullptr, 0.8f);

    if (v > 0.001)
    {
      IRECT fill = mRECT;
      fill.R = fill.L + (float) v * fill.W();
      g.FillRoundRect(UIColors::AmberGlow, fill, 2.2f);
      g.FillRoundRect(UIColors::Amber, IRECT(fill.L, fill.T + 1.f, fill.R, fill.B - 1.f), 2.f);
    }
  }
};

// -----------------------------------------------------------------------------
// LED STRIP (amber / orange / red + glow)
// -----------------------------------------------------------------------------
class LEDStripControl : public IControl
{
public:
  LEDStripControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    const double v = std::max(0., std::min(1., GetValue()));

    g.FillRoundRect(UIColors::MeterOff, mRECT, 4.f);
    g.DrawRoundRect(UIColors::MeterFrame, mRECT, 4.f, nullptr, 0.8f);

    const int segments = 36;
    const float innerPad = 5.f;
    const float usableW = mRECT.W() - innerPad * 2.f;
    const float segGap = 1.3f;
    const float segW = (usableW - segGap * (segments - 1)) / segments;

    for (int i = 0; i < segments; ++i)
    {
      const float x = mRECT.L + innerPad + i * (segW + segGap);
      IRECT seg(x, mRECT.T + 4.f, x + segW, mRECT.B - 4.f);

      const double threshold = (double)(i + 1) / segments;
      const bool lit = (v >= threshold);

      IColor c = UIColors::MeterOff;
      IColor glow = IColor(0, 0, 0, 0);

      if (lit)
      {
        if (i >= 32)
        {
          c = IColor(255, 255, 92, 70);
          glow = IColor(70, 255, 92, 70);
        }
        else if (i >= 26)
        {
          c = IColor(255, 255, 156, 52);
          glow = IColor(60, 255, 156, 52);
        }
        else
        {
          c = UIColors::Amber;
          glow = UIColors::AmberGlow;
        }
        g.FillRoundRect(glow, IRECT(seg.L - 0.5f, seg.T - 0.5f, seg.R + 0.5f, seg.B + 0.5f), 1.4f);
      }

      g.FillRoundRect(c, seg, 1.2f);
    }
  }
};

// -----------------------------------------------------------------------------
// BYPASS PILL
// -----------------------------------------------------------------------------
class BypassFrameControl : public IControl
{
public:
  BypassFrameControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(UIColors::DarkPanel3, mRECT, 5.f);
    g.DrawRoundRect(UIColors::DarkPanel2, mRECT, 5.f, nullptr, 0.9f);

    const bool on = GetValue() > 0.5;
    if (on)
    {
      g.FillCircle(UIColors::AmberGlow, mRECT.L + 16.f, mRECT.MH(), 8.f);
      g.FillCircle(UIColors::Amber2, mRECT.L + 16.f, mRECT.MH(), 4.8f);
    }
  }
};

// -----------------------------------------------------------------------------
// V4 FULL CUSTOM CONTROLS
// -----------------------------------------------------------------------------

class CustomDropdownControl : public IControl
{
public:
  CustomDropdownControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    const bool hover = mMouseIsOver;

    IColor bg      = hover ? IColor(255, 44, 50, 60) : UIColors::DarkPanel;
    IColor border  = hover ? UIColors::Amber : UIColors::DarkPanel2;
    IColor textCol = UIColors::TextLight;

    g.FillRoundRect(bg, mRECT, 4.f);
    g.DrawRoundRect(border, mRECT, 4.f, nullptr, 1.f);

    const char* txt = "";
    WDL_String display;
    if (GetDelegate())
    {
      IParam* p = GetDelegate()->GetParam(GetParamIdx());
      if (p)
      {
        p->GetDisplay(display);
        txt = display.Get();
      }
    }

    IRECT textR = mRECT.GetPadded(-12.f);
    textR.R -= 24.f;

    g.DrawText(IText(14, textCol, "Roboto-Regular", EAlign::Near), txt, textR);

    const float cx = mRECT.R - 14.f;
    const float cy = mRECT.MH();
    g.DrawLine(UIColors::Amber, cx - 5.f, cy - 2.f, cx, cy + 3.f, nullptr, 1.6f);
    g.DrawLine(UIColors::Amber, cx, cy + 3.f, cx + 5.f, cy - 2.f, nullptr, 1.6f);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!GetUI() || !GetDelegate()) return;

    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    if (!p) return;

    IPopupMenu menu;
    const int nItems = p->NDisplayTexts();
    const int currentIdx = (int) std::round(p->Value());

    for (int i = 0; i < nItems; ++i)
    {
      const char* itemText = p->GetDisplayTextAtIdx(i);
      menu.AddItem(itemText ? itemText : "", -1, i == currentIdx ? IPopupMenu::Item::kChecked : IPopupMenu::Item::kNoFlags);
    }

    GetUI()->CreatePopupMenu(*this, menu, x, y);
  }

  void OnPopupMenuSelection(IPopupMenu* pSelectedMenu, int valIdx) override
  {
    if (!pSelectedMenu || !GetDelegate()) return;
    const int chosen = pSelectedMenu->GetChosenItemIdx();
    if (chosen < 0) return;
    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    if (p)
    {
      SetValueFromUserInput(p->ToNormalized((double)chosen));
    }
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    mMouseIsOver = true;
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mMouseIsOver = false;
    SetDirty(false);
  }

private:
  bool mMouseIsOver = false;
};

class CustomAutoControl : public IControl
{
public:
  CustomAutoControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    const int state = (int) std::round(GetValue() * 2.0);

    g.FillRoundRect(UIColors::DarkPanel, mRECT, 4.f);
    g.DrawRoundRect(UIColors::DarkPanel2, mRECT, 4.f, nullptr, 1.f);

    const float rowH = mRECT.H() / 3.f;
    const char* labels[3] = { "OFF", "ON", "LOCKED" };

    for (int i = 0; i < 3; ++i)
    {
      IRECT row(mRECT.L + 2.f, mRECT.T + i * rowH + 2.f, mRECT.R - 2.f, mRECT.T + (i + 1) * rowH - 2.f);

      const bool active = (i == state);
      const bool hover = (i == mHoverIndex);

      IColor bg = UIColors::DarkPanel;
      IColor txt = UIColors::TextLight;

      if (active)
      {
        g.FillRoundRect(IColor(95, 255, 190, 70), IRECT(row.L - 1.f, row.T - 1.f, row.R + 1.f, row.B + 1.f), 3.5f);
        g.FillRoundRect(UIColors::AmberGlow, row, 3.f);
        g.FillRoundRect(UIColors::Amber, IRECT(row.L, row.T + 1.f, row.R, row.B - 1.f), 3.f);
        txt = IColor(255, 30, 30, 30);
      }
      else if (hover)
      {
        bg = IColor(255, 48, 54, 62);
        g.FillRoundRect(bg, row, 3.f);
      }

      g.DrawText(IText(13, txt, "Roboto-Regular", EAlign::Center), labels[i], row);

      if (i < 2)
        g.DrawLine(IColor(255, 70, 74, 82), row.L + 6.f, row.B + 1.f, row.R - 6.f, row.B + 1.f, nullptr, 0.8f);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    const float rowH = mRECT.H() / 3.f;
    int idx = (int)((y - mRECT.T) / rowH);
    idx = std::max(0, std::min(2, idx));
    SetValueFromUserInput(idx / 2.0);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    const float rowH = mRECT.H() / 3.f;
    mHoverIndex = (int)((y - mRECT.T) / rowH);
    mHoverIndex = std::max(0, std::min(2, mHoverIndex));
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mHoverIndex = -1;
    SetDirty(false);
  }

private:
  int mHoverIndex = -1;
};

class CustomBypassControl : public IControl
{
public:
  CustomBypassControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    const bool on = GetValue() > 0.5;
    const bool hover = mMouseIsOver;

    IColor bg = hover ? IColor(255, 40, 46, 54) : UIColors::DarkPanel3;
    IColor border = on ? UIColors::Amber2 : UIColors::DarkPanel2;
    IColor txt = on ? UIColors::Amber2 : UIColors::TextLight;

    g.FillRoundRect(bg, mRECT, 7.f);
    if (on)
      g.FillRoundRect(UIColors::AmberGlow, IRECT(mRECT.L - 1.f, mRECT.T - 1.f, mRECT.R + 1.f, mRECT.B + 1.f), 7.5f);
    g.DrawRoundRect(border, mRECT, 7.f, nullptr, 1.f);

    const float ledX = mRECT.L + 16.f;
    const float ledY = mRECT.MH();

    if (on)
      g.FillCircle(UIColors::AmberGlow, ledX, ledY, 7.f);

    g.FillCircle(on ? UIColors::Amber2 : IColor(255, 74, 78, 86), ledX, ledY, 4.2f);

    g.DrawText(IText(14, txt, "Roboto-Regular", EAlign::Center),
               "BYPASS",
               IRECT(mRECT.L + 20.f, mRECT.T, mRECT.R, mRECT.B));
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    SetValueFromUserInput(GetValue() > 0.5 ? 0.0 : 1.0);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    mMouseIsOver = true;
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mMouseIsOver = false;
    SetDirty(false);
  }

private:
  bool mMouseIsOver = false;
};

// -----------------------------------------------------------------------------
// V4.1 ADDITIONS
// -----------------------------------------------------------------------------

class KnobValueTextControl : public IControl
{
public:
  KnobValueTextControl(const IRECT& bounds, int paramIdx, const char* suffix = "")
  : IControl(bounds, paramIdx), mSuffix(suffix) {}

  void Draw(IGraphics& g) override
  {
    if (!GetDelegate()) return;

    IParam* p = GetDelegate()->GetParam(GetParamIdx());
    if (!p) return;

    WDL_String valueStr;
    p->GetDisplay(valueStr, true);

    WDL_String full;
    full.Set(valueStr.Get());

    if (mSuffix && std::strlen(mSuffix) > 0)
    {
      full.Append(" ");
      full.Append(mSuffix);
    }

    g.DrawText(
      IText(13, UIColors::TextMid, "Roboto-Regular", EAlign::Center),
      full.Get(),
      mRECT
    );
  }

private:
  const char* mSuffix = "";
};

// -----------------------------------------------------------------------------
// TOOLTIP (for future hover use; optional fixed hint below)
// -----------------------------------------------------------------------------
class TooltipControl : public IControl
{
public:
  TooltipControl(const IRECT& bounds) : IControl(bounds) {}

  void SetText(const char* txt)
  {
    mText.Set(txt);
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    if (mText.GetLength() == 0) return;
    g.FillRoundRect(IColor(235, 30, 34, 40), mRECT, 5.f);
    g.DrawRoundRect(IColor(255, 70, 74, 80), mRECT, 5.f, nullptr, 0.8f);
    g.DrawText(IText(11, UIColors::TextLight, "Roboto-Regular", EAlign::Center), mText.Get(), mRECT);
  }

private:
  WDL_String mText;
};

class FixedHintUnderTagControl : public IControl
{
public:
  FixedHintUnderTagControl(const IRECT& bounds) : IControl(bounds) {}
  void Draw(IGraphics& g) override
  {
    g.DrawText(IText(10, UIColors::TextMid, "Roboto-Regular", EAlign::Near),
      "FOCUS: overall fix strength   MIX: dry / wet   AUTO: adaptive / frozen / manual",
      mRECT);
  }
};

class PresetTitleControl : public IControl
{
public:
  PresetTitleControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    const char* txt = "USB Podcast Clean";
    int idx = 0;
    if (GetDelegate())
    {
      IParam* p = GetDelegate()->GetParam(GetParamIdx());
      if (p)
        idx = (int) std::round(p->Value());
    }
    switch (idx)
    {
      case 0: txt = "USB Podcast Clean"; break;
      case 1: txt = "Cheap Condenser Vocal"; break;
      case 2: txt = "Gaming Mic Rescue"; break;
      case 3: txt = "Stream Voice Fix"; break;
    }
    g.DrawText(
      IText(12, UIColors::TextMid, "Roboto-Regular", EAlign::Near),
      txt,
      mRECT
    );
  }
};

class DynamicPremiumTagControl : public IControl
{
public:
  DynamicPremiumTagControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    const char* txt = "AUTO FIX FOR CHEAP MICS";
    IColor fill = IColor(255, 238, 236, 230);
    IColor border = IColor(255, 210, 206, 198);
    IColor text = UIColors::TextMid;

    int idx = 0;
    if (GetDelegate())
    {
      IParam* p = GetDelegate()->GetParam(GetParamIdx());
      if (p)
        idx = (int) std::round(p->Value());
    }

    int autoState = 0;
    if (GetDelegate())
    {
      IParam* a = GetDelegate()->GetParam(kAutoState);
      if (a) autoState = (int) std::round(a->Value());
    }
    if (autoState == 1) text = UIColors::Amber;
    else if (autoState == 2) text = IColor(255, 255, 220, 120);

    switch (idx)
    {
      case 0:
        txt = "USB MIC MODE";
        fill = IColor(255, 238, 236, 230);
        border = IColor(255, 210, 206, 198);
        break;

      case 1:
        txt = "CHEAP CONDENSER MODE";
        fill = IColor(255, 241, 238, 232);
        border = IColor(255, 214, 208, 198);
        break;

      case 2:
        txt = "HEADSET / PODCAST MODE";
        fill = IColor(255, 236, 233, 228);
        border = IColor(255, 208, 202, 194);
        break;

      case 3:
        txt = "STREAM MIC MODE";
        fill = IColor(255, 240, 237, 231);
        border = IColor(255, 213, 207, 198);
        break;
    }

    g.FillRoundRect(fill, mRECT, 5.f);
    g.DrawRoundRect(border, mRECT, 5.f, nullptr, 0.8f);

    g.DrawText(
      IText(12, text, "Roboto-Regular", EAlign::Center),
      txt,
      mRECT
    );
  }
};

class AnimatedAutoLedControl : public IControl
{
public:
  AnimatedAutoLedControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    const int state = (int) std::round(GetValue() * 2.0);
    const bool on = (state == 1 || state == 2);

    float pulse = 0.f;

    if (on)
    {
      const double t = std::fmod((double) std::clock() / (double) CLOCKS_PER_SEC, 10.0);
      pulse = 0.5f + 0.5f * std::sin((float)(t * 4.5));
    }

    const float cx = mRECT.MW();
    const float cy = mRECT.MH();

    if (on)
    {
      const float glowR = 5.5f + pulse * 2.5f;
      g.FillCircle(UIColors::AmberGlow, cx, cy, glowR);
      g.FillCircle(UIColors::Amber, cx, cy, 4.2f);
      g.FillCircle(UIColors::Amber2, cx, cy, 2.1f);
    }
    else
    {
      g.FillCircle(IColor(255, 64, 68, 76), cx, cy, 4.f);
    }
  }
};

class AutoStatusTextControl : public IControl
{
public:
  AutoStatusTextControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    int idx = 0;
    if (GetDelegate())
    {
      IParam* p = GetDelegate()->GetParam(GetParamIdx());
      if (p)
        idx = (int) std::round(p->Value());
    }

    const char* txt = "manual mode";
    IColor col = UIColors::TextMid;

    switch (idx)
    {
      case 0:
        txt = "manual mode";
        col = UIColors::TextMid;
        break;
      case 1:
        txt = "adaptive analysis";
        col = UIColors::Amber;
        break;
      case 2:
        txt = "frozen profile";
        col = IColor(255, 255, 220, 120);
        break;
    }

    g.DrawText(
      IText(12, col, "Roboto-Regular", EAlign::Center),
      txt,
      mRECT
    );
  }
};

class InputHintTextControl : public IControl
{
public:
  InputHintTextControl(const IRECT& bounds, int paramIdx)
  : IControl(bounds, paramIdx) {}

  void Draw(IGraphics& g) override
  {
    int idx = 0;
    if (GetDelegate())
    {
      IParam* p = GetDelegate()->GetParam(GetParamIdx());
      if (p)
        idx = (int) std::round(p->Value());
    }

    const char* txt = "optimized for basic usb microphones";

    switch (idx)
    {
      case 0: txt = "optimized for basic usb microphones"; break;
      case 1: txt = "optimized for low-cost condensers"; break;
      case 2: txt = "optimized for headset and podcast mics"; break;
      case 3: txt = "optimized for streaming voice mics"; break;
      default: break;
    }

    g.DrawText(
      IText(11, UIColors::TextMid, "Roboto-Regular", EAlign::Near),
      txt,
      mRECT
    );
  }
};

class OutputLabelControl : public IControl
{
public:
  OutputLabelControl(const IRECT& bounds)
  : IControl(bounds) {}

  void Draw(IGraphics& g) override
  {
    g.DrawText(
      IText(12, UIColors::TextMid, "Roboto-Regular", EAlign::Center),
      "OUTPUT",
      mRECT
    );
  }
};

// -----------------------------------------------------------------------------
// BACKGROUND
// -----------------------------------------------------------------------------
class CheapMicBackgroundControl : public IControl
{
public:
  CheapMicBackgroundControl(const IRECT& bounds) : IControl(bounds) {}

  void Draw(IGraphics& g) override
  {
    const IRECT b = mRECT;

    g.FillRect(UIColors::BgMain, b);
    g.FillRect(UIColors::BgMain2, IRECT(Layout::MainL, b.H() * 0.56f, b.W(), b.H()));

    g.FillRect(UIColors::Side, IRECT(0, 0, Layout::SideW, b.H()));
    g.FillRect(UIColors::SideEdge, IRECT(Layout::SideW - 1.5f, 0, Layout::SideW + 1.5f, b.H()));

    g.DrawText(IText(27, UIColors::TitleGrey, "Roboto-Regular", EAlign::Far),
      "FUTURE ONE — ",
      IRECT(Layout::MainL + 12.f, Layout::TitleY, 420.f, 48.f));

    g.DrawText(IText(27, IColor(255, 201, 124, 36), "Roboto-Regular", EAlign::Near),
      "CHEAP MIC ENHANCER",
      IRECT(424.f, Layout::TitleY, 742.f, 48.f));

    g.DrawLine(UIColors::Line, Layout::MainL + 14.f, Layout::SepY, 742.f, Layout::SepY, nullptr, 1.4f);
    g.DrawLine(IColor(35, 255, 255, 255), Layout::MainL + 14.f, Layout::SepY + 1.2f, 742.f, Layout::SepY + 1.2f, nullptr, 0.8f);

    g.DrawText(IText(16, UIColors::TextMid, "Roboto-Regular", EAlign::Near),
      "INPUT TYPE",
      IRECT(Layout::InputX, Layout::InputLabelY, Layout::InputX + 160.f, Layout::InputLabelY + 18.f));

    DrawKnobLabel(g, Layout::Knob1X, "FOCUS");
    DrawKnobLabel(g, Layout::Knob2X, "MIX");
    DrawKnobLabel(g, Layout::Knob3X, "OUTPUT");

    DrawRangeLabels(g, Layout::Knob1X, "MIN", "MAX");
    DrawRangeLabels(g, Layout::Knob2X, "DRY", "WET");
    DrawRangeLabels(g, Layout::Knob3X, "-20", "+10");

    g.DrawText(IText(22, UIColors::TextMid, "Roboto-Regular", EAlign::Center),
      "AUTO",
      IRECT(Layout::AutoX, Layout::AutoLabelY, Layout::AutoX + Layout::AutoW, Layout::AutoLabelY + 22.f));

    static const char* labels[] = { "N", "NOISE", "BOX", "HISS", "HARSH" };
    for (int i = 0; i < 5; ++i)
    {
      const float y = Layout::MeterY + i * (Layout::MeterBarH + Layout::MeterGap);
      g.DrawText(IText(13, UIColors::TextMid, "Roboto-Regular", EAlign::Near),
        labels[i],
        IRECT(Layout::MeterLabelX, y - 1.f, Layout::MeterLabelX + 46.f, y + 12.f));
    }

    g.DrawLine(
      IColor(255, 214, 210, 204),
      Layout::LedX,
      Layout::LedY - 8.f,
      Layout::LedX + Layout::LedW,
      Layout::LedY - 8.f,
      nullptr,
      1.f
    );
  }

private:
  void DrawKnobLabel(IGraphics& g, float x, const char* txt)
  {
    g.DrawText(IText(22, UIColors::TextMid, "Roboto-Regular", EAlign::Center),
      txt,
      IRECT(x - 8.f, Layout::KnobLabelY, x + Layout::KnobSize + 8.f, Layout::KnobLabelY + 24.f));
  }

  void DrawRangeLabels(IGraphics& g, float x, const char* left, const char* right)
  {
    g.DrawText(IText(13, UIColors::TextMid, "Roboto-Regular", EAlign::Near),
      left,
      IRECT(x, Layout::KnobRangeY, x + 44.f, Layout::KnobRangeY + 16.f));

    g.DrawText(IText(13, UIColors::TextMid, "Roboto-Regular", EAlign::Far),
      right,
      IRECT(x + Layout::KnobSize - 44.f, Layout::KnobRangeY, x + Layout::KnobSize, Layout::KnobRangeY + 16.f));
  }
};

// -----------------------------------------------------------------------------
// Constructor
// -----------------------------------------------------------------------------
CheapMicEnhancer::CheapMicEnhancer(const InstanceInfo& info) : Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  GetParam(kFocus)->InitDouble("FOCUS", 50., 0., 100., 1., "%");
  GetParam(kMix)->InitDouble("MIX", 100., 0., 100., 1., "%");
  GetParam(kOutputGain)->InitDouble("OUTPUT", 0., -20., 20., 0.5, "dB");
  GetParam(kAutoState)->InitEnum("AUTO", (int)kAutoOn, 3, "", IParam::kFlagStepped, "", "Off", "On", "Locked");
  GetParam(kInputType)->InitEnum("Input Type", (int)kInputUSB, 4, "", IParam::kFlagStepped, "", "USB Mic", "Cheap Condenser", "Headset / Podcast", "Stream Mic");
  GetParam(kBypass)->InitBool("Bypass", false);
  GetParam(kABSlot)->InitEnum("AB Slot", 0, 2, "", IParam::kFlagStepped, "", "A", "B");
  GetParam(kCopyAToB)->InitBool("Copy A to B", false);
  GetParam(kCopyBToA)->InitBool("Copy B to A", false);
  GetParam(kPresetSelect)->InitEnum("Preset", 0, 4, "", IParam::kFlagStepped, "",
    "USB Podcast Clean",
    "Cheap Condenser Vocal",
    "Gaming Mic Rescue",
    "Stream Voice Fix");
  GetParam(kResetAll)->InitBool("Reset All", false);
  GetParam(kMeterN)->InitDouble("Meter N", 0., 0., 1., 0.01, ""); GetParam(kMeterNoise)->InitDouble("Meter Noise", 0., 0., 1., 0.01, "");
  GetParam(kMeterBox)->InitDouble("Meter Box", 0., 0., 1., 0.01, ""); GetParam(kMeterHiss)->InitDouble("Meter Hiss", 0., 0., 1., 0.01, "");
  GetParam(kMeterHarsh)->InitDouble("Meter Harsh", 0., 0., 1., 0.01, ""); GetParam(kOutputMeter)->InitDouble("Output Meter", 0., 0., 1., 0.01, "");

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() { return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT)); };
  mLayoutFunc = [&](IGraphics* pGraphics)
  {
    pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
    pGraphics->AttachPanelBackground(UIColors::BgMain);
    pGraphics->AttachControl(new CheapMicBackgroundControl(pGraphics->GetBounds()));

    // top premium tag
    pGraphics->AttachControl(
      new DynamicPremiumTagControl(
        IRECT(Layout::TagX, Layout::TagY, Layout::TagX + Layout::TagW, Layout::TagY + Layout::TagH),
        kInputType
      )
    );

    // preset selector
    pGraphics->AttachControl(
      new CustomDropdownControl(
        IRECT(Layout::PresetX, Layout::PresetY, Layout::PresetX + Layout::PresetW, Layout::PresetY + Layout::PresetH),
        kPresetSelect
      )
    );

    IVStyle abStyle = DEFAULT_STYLE
      .WithColor(kBG, UIColors::DarkPanel)
      .WithColor(kFG, UIColors::TextLight)
      .WithColor(kPR, UIColors::Amber)
      .WithColor(kFR, UIColors::DarkPanel2);
    pGraphics->AttachControl(
      new IVTabSwitchControl(
        IRECT(Layout::ABX, Layout::ABY, Layout::ABX + Layout::ABW, Layout::ABY + Layout::ABH),
        kABSlot,
        std::vector<const char*>({"A", "B"}),
        "",
        abStyle,
        EVShape::Rectangle,
        EDirection::Horizontal
      )
    );

    pGraphics->AttachControl(
      new IVButtonControl(
        IRECT(Layout::ResetX, Layout::ResetY, Layout::ResetX + Layout::ResetW, Layout::ResetY + Layout::ResetH),
        [this](IControl* c) { GetParam(kResetAll)->Set(1.0); },
        "RESET",
        abStyle
      )
    );

    pGraphics->AttachControl(
      new FixedHintUnderTagControl(
        IRECT(Layout::MainL + 14.f, Layout::TagHintY, Layout::TagX - 8.f, Layout::TagHintY + Layout::TagHintH)
      )
    );

    pGraphics->AttachControl(
      new PresetTitleControl(
        IRECT(Layout::PresetTitleX, Layout::PresetTitleY, Layout::PresetTitleX + Layout::PresetTitleW, Layout::PresetTitleY + Layout::PresetTitleH),
        kPresetSelect
      )
    );

    // INPUT TYPE
    pGraphics->AttachControl(
      new CustomDropdownControl(
        IRECT(Layout::InputX, Layout::InputY, Layout::InputX + Layout::InputW, Layout::InputY + Layout::InputH),
        kInputType
      )
    );

    pGraphics->AttachControl(
      new InputHintTextControl(
        IRECT(Layout::InputHintX, Layout::InputHintY, Layout::InputHintX + Layout::InputHintW, Layout::InputHintY + Layout::InputHintH),
        kInputType
      )
    );

    // KNOBS
    pGraphics->AttachControl(
      new PremiumKnobControl(
        IRECT(Layout::Knob1X, Layout::KnobY, Layout::Knob1X + Layout::KnobSize, Layout::KnobY + Layout::KnobSize),
        kFocus,
        kAutoState
      )
    );

    pGraphics->AttachControl(
      new PremiumKnobControl(
        IRECT(Layout::Knob2X, Layout::KnobY, Layout::Knob2X + Layout::KnobSize, Layout::KnobY + Layout::KnobSize),
        kMix,
        kAutoState
      )
    );

    pGraphics->AttachControl(
      new PremiumKnobControl(
        IRECT(Layout::Knob3X, Layout::KnobY, Layout::Knob3X + Layout::KnobSize, Layout::KnobY + Layout::KnobSize),
        kOutputGain,
        kAutoState
      )
    );

    // KNOB VALUES
    pGraphics->AttachControl(
      new KnobValueTextControl(
        IRECT(Layout::Knob1X - 6.f, Layout::KnobValueY, Layout::Knob1X + Layout::KnobSize + 6.f, Layout::KnobValueY + 16.f),
        kFocus,
        ""
      )
    );

    pGraphics->AttachControl(
      new KnobValueTextControl(
        IRECT(Layout::Knob2X - 6.f, Layout::KnobValueY, Layout::Knob2X + Layout::KnobSize + 6.f, Layout::KnobValueY + 16.f),
        kMix,
        ""
      )
    );

    pGraphics->AttachControl(
      new KnobValueTextControl(
        IRECT(Layout::Knob3X - 6.f, Layout::KnobValueY, Layout::Knob3X + Layout::KnobSize + 6.f, Layout::KnobValueY + 16.f),
        kOutputGain,
        ""
      )
    );

    // AUTO
    pGraphics->AttachControl(
      new CustomAutoControl(
        IRECT(Layout::AutoX, Layout::AutoY, Layout::AutoX + Layout::AutoW, Layout::AutoY + Layout::AutoH),
        kAutoState
      )
    );

    // animated led
    pGraphics->AttachControl(
      new AnimatedAutoLedControl(
        IRECT(Layout::AutoLedX, Layout::AutoLedY, Layout::AutoLedX + Layout::AutoLedW, Layout::AutoLedY + Layout::AutoLedH),
        kAutoState
      )
    );

    pGraphics->AttachControl(
      new AutoStatusTextControl(
        IRECT(Layout::AutoStatusX, Layout::AutoStatusY, Layout::AutoStatusX + Layout::AutoStatusW, Layout::AutoStatusY + Layout::AutoStatusH),
        kAutoState
      )
    );

    // METERS
    const int meterParams[] = { kMeterN, kMeterNoise, kMeterBox, kMeterHiss, kMeterHarsh };

    for (int i = 0; i < 5; ++i)
    {
      const float y = Layout::MeterY + i * (Layout::MeterBarH + Layout::MeterGap);

      pGraphics->AttachControl(
        new SimpleBarControl(
          IRECT(Layout::MeterBarX, y, Layout::MeterBarX + Layout::MeterBarW, y + Layout::MeterBarH),
          meterParams[i]
        )
      );
    }

    // OUTPUT LED STRIP
    pGraphics->AttachControl(
      new LEDStripControl(
        IRECT(Layout::LedX, Layout::LedY, Layout::LedX + Layout::LedW, Layout::LedY + Layout::LedH),
        kOutputMeter
      )
    );

    pGraphics->AttachControl(
      new OutputLabelControl(
        IRECT(Layout::OutputLabelX, Layout::OutputLabelY, Layout::OutputLabelX + Layout::OutputLabelW, Layout::OutputLabelY + Layout::OutputLabelH)
      )
    );

    // BYPASS
    pGraphics->AttachControl(
      new CustomBypassControl(
        IRECT(Layout::BypassX, Layout::BypassY, Layout::BypassX + Layout::BypassW, Layout::BypassY + Layout::BypassH),
        kBypass
      )
    );

    pGraphics->AttachCornerResizer(EUIResizerMode::Scale, false);
  };
#endif

  SaveSnapshot(mSnapshotA, this);
  SaveSnapshot(mSnapshotB, this);
}

void CheapMicEnhancer::OnParamChange(int paramIdx)
{
  switch (paramIdx)
  {
    case kPresetSelect:
    {
      int idx = (int) std::round(GetParam(kPresetSelect)->Value());
      ApplyQuickPreset(idx, this);
      break;
    }
    case kResetAll:
    {
      if (GetParam(kResetAll)->Bool())
      {
        ResetPluginToDefault(this);
        GetParam(kResetAll)->Set(false);
      }
      break;
    }
    case kABSlot:
    {
      int slot = (int) std::round(GetParam(kABSlot)->Value());
      if (slot == 0) LoadSnapshot(mSnapshotA, this);
      else           LoadSnapshot(mSnapshotB, this);
      break;
    }
    default:
      break;
  }
}

void CheapMicEnhancer::OnReset()
{
  mSampleRate = GetSampleRate();
  for (int c = 0; c < 2; c++)
  {
    mDcBlocker_x1[c] = mDcBlocker_y1[c] = mHPF_x1[c] = mHPF_y1[c] = 0.f;
    mExpanderEnv[c] = mCompEnv[c] = 0.f;
    mExpanderGainSmoothed[c] = 1.f;
    mCompGainSmoothed[c] = 1.f;
    mLpf80[c] = mLpf250[c] = mLpf600[c] = mLpf1500[c] = mLpf4k[c] = mLpf8k[c] = mLpf12k[c] = 0.f;
    mRmsFast[c] = mRmsSlow[c] = mNoiseFloor[c] = mPeakEnv[c] = 0.f;
    mMudLp[c] = mBoxyLp[c] = mNasalLp[c] = mPresLp[c] = mHarshLp[c] = mHissLp[c] = mWarmLp[c] = 0.f;
  }
  mEnableRamp = 0.f;
  mOutputTrimSmoothed = 1.f;
  mAnalysis = CheapMicAnalysis{};
  mTargetsSmoothed = AdaptiveTargets{};
  mNoiseLearn = 0.f;
  mNoiseLearnTimer = 0.f;
}

#if IPLUG_DSP
// -----------------------------------------------------------------------------
// ProcessBlock — Adaptive AUTO chain: analysis -> targets -> processing
// -----------------------------------------------------------------------------
void CheapMicEnhancer::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const float sr = (float)mSampleRate;
  const int nChans = std::min(NOutChansConnected(), 2);
  if (nChans <= 0) return;

  const bool bypass = GetParam(kBypass)->Bool();
  const float focus01 = std::pow((float)GetParam(kFocus)->Value() / 100.f, 0.82f);  // non-linear: low-mid useful
  const float mix01 = (float)GetParam(kMix)->Value() / 100.f;
  const float outDb = (float)GetParam(kOutputGain)->Value();
  const float outGain = std::pow(10.f, outDb / 20.f);
  const int autoState = (int)(GetParam(kAutoState)->Value() + 0.5);
  const int inputType = (int)(GetParam(kInputType)->Value() + 0.5);

  InputTypeProfile profile = GetInputTypeProfile(inputType);
  const bool autoOn = (autoState == kAutoOn);
  const bool autoLocked = (autoState == kAutoLocked);
  const bool adaptive = autoOn || autoLocked;

  // One-pole coefficients (analysis: fast/slow; processing)
  const float srInv = 1.f / sr;
  const float lpf80  = onePoleCoef(80.f, sr),   lpf250 = onePoleCoef(250.f, sr),  lpf600 = onePoleCoef(600.f, sr);
  const float lpf1500 = onePoleCoef(1500.f, sr), lpf4k = onePoleCoef(4000.f, sr),  lpf8k = onePoleCoef(8000.f, sr), lpf12k = onePoleCoef(12000.f, sr);
  const float rmsFastCoef = onePoleCoef(40.f, sr), rmsSlowCoef = onePoleCoef(4.f, sr);
  const float noiseFloorCoef = onePoleCoef(0.5f, sr);
  const float targetSmoothCoef = onePoleCoef(2.f, sr);
  const float dcBlockCoef = onePoleCoef(25.f, sr);
  const float expanderAtt = onePoleCoef(80.f, sr), expanderRel = onePoleCoef(2.f, sr);
  const float compAtt = onePoleCoef(20.f, sr), compRel = onePoleCoef(6.f, sr);
  const float enableRampCoef = onePoleCoef(12.f, sr);  // ~12 Hz for smooth enable/disable

  float maxOut = 0.f;
  float meterNoise = 0.f, meterNasal = 0.f, meterBoxy = 0.f, meterHarsh = 0.f, meterHiss = 0.f;

  const float noiseLearnSamples = sr * 0.5f;

  for (int s = 0; s < nFrames; ++s)
  {
    smoothToward(mEnableRamp, bypass ? 0.f : 1.f, enableRampCoef);

    // ----- AUTO Noise Learning: first 0.5s learn noise floor -----
    if (mNoiseLearnTimer < noiseLearnSamples)
    {
      for (int c = 0; c < nChans; ++c)
        mNoiseLearn = std::max(mNoiseLearn, std::fabs((float)inputs[c][s]));
      mNoiseLearnTimer += 1.f;
    }

    for (int c = 0; c < nChans; ++c)
    {
      float x = (float)inputs[c][s];
      const float dry = x;

      if (bypass) { outputs[c][s] = (sample)x; maxOut = std::max(maxOut, std::fabs(x)); continue; }

      // ----- 1) DC / sub cleanup (stable x1/y1 HPF) -----
      x = onePoleHPFStable(x, mDcBlocker_x1[c], mDcBlocker_y1[c], dcBlockCoef);

      // ----- Analysis (always run for meters; used for targets when AUTO on) -----
      float env = std::fabs(x);
      mRmsFast[c] = mRmsFast[c] + (1.f - rmsFastCoef) * (env - mRmsFast[c]);
      mRmsSlow[c] = mRmsSlow[c] + (1.f - rmsSlowCoef) * (env - mRmsSlow[c]);
      if (env > mPeakEnv[c]) mPeakEnv[c] = mPeakEnv[c] + (1.f - rmsFastCoef) * (env - mPeakEnv[c]);
      else                   mPeakEnv[c] = mPeakEnv[c] * (1.f - 0.002f) + env * 0.002f;

      // Noise floor: learn mainly in silence so voice doesn't contaminate it
      if (mAnalysis.voiceActivity < 0.18f)
      {
        float candidate = std::min(mNoiseFloor[c] > 0.f ? mNoiseFloor[c] : env, env);
        smoothToward(mNoiseFloor[c], candidate + 1e-8f, 0.995f);
      }
      else
        smoothToward(mNoiseFloor[c], mNoiseFloor[c], 0.9995f);

      float l80 = 0.f, l250 = 0.f, l600 = 0.f, l1500 = 0.f, l4k = 0.f, l8k = 0.f, l12k = 0.f;
      onePoleLPF(x, mLpf80[c], lpf80);   l80 = mLpf80[c];
      onePoleLPF(x, mLpf250[c], lpf250); l250 = mLpf250[c];
      onePoleLPF(x, mLpf600[c], lpf600); l600 = mLpf600[c];
      onePoleLPF(x, mLpf1500[c], lpf1500); l1500 = mLpf1500[c];
      onePoleLPF(x, mLpf4k[c], lpf4k);   l4k = mLpf4k[c];
      onePoleLPF(x, mLpf8k[c], lpf8k);   l8k = mLpf8k[c];
      onePoleLPF(x, mLpf12k[c], lpf12k); l12k = mLpf12k[c];

      float rumble = l80, mud = std::max(0.f, l250 - l80), boxy = std::max(0.f, l600 - l250), nasal = std::max(0.f, l1500 - l600);
      float presence = std::max(0.f, l4k - l1500), harsh = std::max(0.f, l8k - l4k), hiss = std::max(0.f, l12k - l8k);
      float totalMid = mud + boxy + nasal + presence;
      float spectralTilt = (totalMid > 1e-6f) ? (harsh + hiss) / (totalMid + 1e-6f) : 0.5f;

      // Better voice detector: SNR-like + mid/presence to separate voice from hiss/breath/noise
      float snrLike = mRmsFast[c] / std::max(1e-6f, mNoiseFloor[c] * 3.5f);
      float midPresence = std::max(0.f, presence + nasal * 0.4f);
      float voiceScore = std::min(1.f, snrLike * 0.35f) * 0.7f + std::min(1.f, midPresence * 10.f) * 0.3f;
      voiceScore = std::max(0.f, std::min(1.f, voiceScore));
      smoothToward(mAnalysis.voiceActivity, voiceScore, 0.94f);

      smoothToward(mAnalysis.rms, mRmsFast[c], 1.f - rmsFastCoef);
      smoothToward(mAnalysis.peak, mPeakEnv[c], 1.f - rmsFastCoef);
      smoothToward(mAnalysis.noiseFloor, mNoiseFloor[c], 1.f - noiseFloorCoef * 0.5f);
      smoothToward(mAnalysis.spectralTilt, spectralTilt, 1.f - rmsSlowCoef);
      smoothToward(mAnalysis.rumble, rumble, 1.f - rmsSlowCoef);
      smoothToward(mAnalysis.mud, mud, 1.f - rmsSlowCoef);
      smoothToward(mAnalysis.boxiness, boxy, 1.f - rmsSlowCoef);
      smoothToward(mAnalysis.nasal, nasal, 1.f - rmsSlowCoef);
      smoothToward(mAnalysis.presence, presence, 1.f - rmsSlowCoef);
      smoothToward(mAnalysis.harshness, harsh, 1.f - rmsSlowCoef);
      smoothToward(mAnalysis.hiss, hiss, 1.f - rmsSlowCoef);

      meterNoise = std::max(meterNoise, mAnalysis.noiseFloor); meterNasal = std::max(meterNasal, mAnalysis.nasal);
      meterBoxy = std::max(meterBoxy, mAnalysis.boxiness); meterHarsh = std::max(meterHarsh, mAnalysis.harshness); meterHiss = std::max(meterHiss, mAnalysis.hiss);

      // ----- Compute targets: OFF = base from profile; ON = adaptive; LOCKED = freeze -----
      if (autoLocked)
      {
        // Keep mTargetsSmoothed unchanged
      }
      else
      {
        float hpfFc = profile.hpfBaseMin + (profile.hpfBaseMax - profile.hpfBaseMin) * (1.f - focus01 * 0.5f);
        if (autoOn)
        {
          float rumbleTarget = 70.f + 30.f * std::min(1.f, mAnalysis.rumble * 8.f);
          hpfFc = std::max(hpfFc, std::min(140.f, rumbleTarget * focus01 + hpfFc * (1.f - focus01)));
          if (mAnalysis.voiceActivity > 0.5f && mAnalysis.spectralTilt < 0.4f) hpfFc *= 0.95f;
        }
        float denoiseThreshDb = -42.f - 18.f * profile.denoiseStrength * focus01;
        if (autoOn) denoiseThreshDb += (1.f - mAnalysis.voiceActivity) * 6.f;
        float denoiseRatio = 1.5f + 1.5f * profile.denoiseStrength * focus01;

        float mudCut = (profile.mudCutBias + (autoOn ? std::min(0.4f, mAnalysis.mud * 2.f) : 0.f)) * focus01;
        float boxyCut = (profile.boxyCutBias + (autoOn ? std::min(0.5f, mAnalysis.boxiness * 2.f) : 0.f)) * focus01;
        float nasalCut = (profile.nasalCutBias + (autoOn ? std::min(0.5f, mAnalysis.nasal * 2.f) : 0.f)) * focus01;
        float presenceDb = (profile.presenceBias * focus01) * 2.f;
        if (autoOn && mAnalysis.presence < 0.02f && mAnalysis.voiceActivity > 0.3f) presenceDb += 1.f;
        if (autoOn && mAnalysis.spectralTilt > 0.8f) presenceDb -= 1.5f;
        float harshCut = (profile.harshCutBias + (autoOn ? std::min(0.5f, mAnalysis.harshness * 2.f) : 0.f)) * focus01;
        float hissCut = (profile.hissCutBias + (autoOn ? std::min(0.5f, mAnalysis.hiss * 3.f) : 0.f)) * focus01;
        float warmthAmount = (0.35f + 0.4f * profile.warmthBias * focus01);
        float compThreshDb = -14.f + 8.f * (1.f - profile.compStrength * focus01);
        float compRatio = 1.3f + 0.8f * profile.compStrength * focus01;
        float compAmount = profile.compStrength * focus01 * 0.7f;

        smoothToward(mTargetsSmoothed.hpfFc, hpfFc, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.denoiseThreshDb, denoiseThreshDb, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.denoiseRatio, denoiseRatio, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.mudCut, mudCut, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.boxyCut, boxyCut, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.nasalCut, nasalCut, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.presenceDb, presenceDb, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.harshCut, harshCut, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.hissCut, hissCut, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.warmthAmount, warmthAmount, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.compThreshDb, compThreshDb, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.compRatio, compRatio, targetSmoothCoef);
        smoothToward(mTargetsSmoothed.compAmount, compAmount, targetSmoothCoef);
      }

      // ----- 2) Adaptive high-pass (stable x1/y1 HPF) -----
      float hpfCoef = onePoleCoef(std::min(200.f, mTargetsSmoothed.hpfFc), sr);
      x = onePoleHPFStable(x, mHPF_x1[c], mHPF_y1[c], hpfCoef);

      // ----- 3) Noise reduction / downward expander (softer curve, gain smoothed to reduce pumping) -----
      float thresh = std::pow(10.f, mTargetsSmoothed.denoiseThreshDb / 20.f);
      mExpanderEnv[c] = smoothEnv(x, mExpanderEnv[c], expanderAtt, expanderRel);

      float expGain = 1.f;
      if (mExpanderEnv[c] < thresh * 2.4f)
      {
        float t = mExpanderEnv[c] / std::max(1e-10f, thresh);
        t = std::max(0.f, std::min(1.f, t));
        expGain = 0.35f + 0.65f * std::pow(t, std::max(1.05f, mTargetsSmoothed.denoiseRatio - 0.35f));
        expGain = std::max(0.25f, std::min(1.f, expGain));
      }
      smoothToward(mExpanderGainSmoothed[c], expGain, 0.985f);
      x *= mExpanderGainSmoothed[c];

      // ----- 3b) De-breath: attenuate 6k–12k energy when no voice (respiraciones, aire) -----
      if (mAnalysis.voiceActivity < 0.2f && mAnalysis.hiss > 0.03f)
        x *= 0.8f;

      // ----- 4) Adaptive corrective EQ (broad bands) -----
      float m250 = 0.f, m500 = 0.f, m1k = 0.f, m3k = 0.f, m6k = 0.f, m10k = 0.f;
      onePoleLPF(x, mMudLp[c], lpf250);   m250 = mMudLp[c];
      onePoleLPF(x, mBoxyLp[c], lpf600); m500 = mBoxyLp[c];
      onePoleLPF(x, mNasalLp[c], lpf1500); m1k = mNasalLp[c];
      onePoleLPF(x, mPresLp[c], lpf4k);   m3k = mPresLp[c];
      onePoleLPF(x, mHarshLp[c], lpf8k);  m6k = mHarshLp[c];
      onePoleLPF(x, mHissLp[c], lpf12k);  m10k = mHissLp[c];

      x -= mTargetsSmoothed.mudCut * 0.35f * m250;
      x -= mTargetsSmoothed.boxyCut * 0.4f * m500;
      x -= mTargetsSmoothed.nasalCut * 0.35f * (m1k - m500 * 0.5f);
      // Presence: reduce boost when hiss is high or voice is low (avoid artificial brightness)
      float effectivePresenceDb = mTargetsSmoothed.presenceDb;
      if (mAnalysis.hiss > 0.03f) effectivePresenceDb *= 0.55f;
      if (mAnalysis.voiceActivity < 0.25f) effectivePresenceDb *= 0.35f;
      if (mAnalysis.voiceActivity > 0.4f)
        x += (std::pow(10.f, effectivePresenceDb / 20.f) - 1.f) * (x - m3k);
      x -= mTargetsSmoothed.harshCut * 0.4f * (x - m6k);
      float highOnly = x - m10k;
      x -= mTargetsSmoothed.hissCut * 0.5f * highOnly;

      // ----- 5) Transparent compressor (gain smoothed to reduce movement) -----
      float compThresh = std::pow(10.f, mTargetsSmoothed.compThreshDb / 20.f);
      float compEnv = std::fabs(x);
      if (compEnv > mCompEnv[c])
        mCompEnv[c] = mCompEnv[c] + (1.f - compAtt) * (compEnv - mCompEnv[c]);
      else
        mCompEnv[c] = mCompEnv[c] * compRel + compEnv * (1.f - compRel);

      float compGain = 1.f;
      if (mCompEnv[c] > compThresh)
      {
        float over = mCompEnv[c] / std::max(1e-10f, compThresh);
        float gr = std::pow(over, -(mTargetsSmoothed.compRatio - 1.f) / mTargetsSmoothed.compRatio);
        compGain = 1.f + (gr - 1.f) * mTargetsSmoothed.compAmount;
        compGain = std::max(0.72f, std::min(1.f, compGain));
      }
      smoothToward(mCompGainSmoothed[c], compGain, 0.97f);
      x *= mCompGainSmoothed[c];

      // ----- 6) Warmth / saturation (more body, still controlled) -----
      float satDrive = 0.95f + 0.75f * mTargetsSmoothed.warmthAmount;
      float preSat = x * (1.0f + 0.18f * mTargetsSmoothed.warmthAmount);
      x = softSat(preSat, satDrive);

      // ----- 7) Dry/wet mix + output gain -----
      float processedOut = equalPowerMix(dry, x, mix01);

      // Gentle auto-trim so output doesn't jump
      float postLevel = std::fabs(processedOut);
      float targetTrim = 1.f;
      if (postLevel > 0.0001f)
      {
        float desired = std::min(1.12f, std::max(0.88f, 0.18f / postLevel));
        targetTrim = desired;
      }
      smoothToward(mOutputTrimSmoothed, targetTrim, 0.995f);
      processedOut *= mOutputTrimSmoothed;
      processedOut *= outGain;
      processedOut = std::max(-1.f, std::min(1.f, processedOut));

      // Smooth enable ramp: crossfade dry <-> processed to avoid click when enabling
      x = dry * (1.f - mEnableRamp) + processedOut * mEnableRamp;
      outputs[c][s] = (sample)x;
      maxOut = std::max(maxOut, std::fabs(x));
    }
  }

  if (maxOut > mOutputPeakHold)
    mOutputPeakHold = maxOut;
  else
    mOutputPeakHold *= 0.992f;
  GetParam(kOutputMeter)->Set(std::min(1.0, (double)mOutputPeakHold * 1.2));

#if 0  // Other meters: Set from audio thread (enable if host supports)
  GetParam(kMeterN)->Set(std::min(1.0, (double)mAnalysis.nasal * 4.0));
  GetParam(kMeterNoise)->Set(std::min(1.0, (double)mAnalysis.noiseFloor * 8.0));
  GetParam(kMeterBox)->Set(std::min(1.0, (double)mAnalysis.boxiness * 4.0));
  GetParam(kMeterHarsh)->Set(std::min(1.0, (double)mAnalysis.ha