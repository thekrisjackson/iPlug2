#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <functional>

using namespace iplug;
using namespace igraphics;

static inline IRECT XYWH(float x, float y, float w, float h) { return IRECT::MakeXYWH(x, y, w, h); }

// ======================= Estado UI =======================
static int gRootNote = 0; // 0=C, 1=C#, ..., 11=B

// ======================= Knob metálico grande (custom) =======================
class BigMetalKnob : public IKnobControlBase
{
public:
  BigMetalKnob(const IRECT& bounds, int paramIdx, const IColor& ring, const IColor& cap, float capDiameter)
  : IKnobControlBase(bounds, paramIdx), mRingColor(ring), mCapColor(cap), mCapDiameter(capDiameter)
  {
    SetTooltip("Tune Amount");
  }

  void Draw(IGraphics& g) override
  {
    const IRECT r = mRECT;
    // Anillo exterior
    g.FillEllipse(mRingColor, r);
    g.DrawEllipse(IColor(255, 20, 22, 26), r, nullptr, 1.4f);

    // Cap interior
    const IRECT cap = XYWH(r.MW() - mCapDiameter*0.5f, r.MH() - mCapDiameter*0.5f, mCapDiameter, mCapDiameter);
    g.FillEllipse(mCapColor, cap);

    // Indicador
    const float cx = r.MW(), cy = r.MH();
    const float PI = 3.14159265359f;
    const float ang = (-PI * 0.75f) + (float)GetValue() * (PI * 1.5f);
    const float r0  = cap.W() * 0.10f;
    const float r1  = cap.W() * 0.46f;
    const float x0  = cx + std::cos(ang) * r0;
    const float y0  = cy + std::sin(ang) * r0;
    const float x1  = cx + std::cos(ang) * r1;
    const float y1  = cy + std::sin(ang) * r1;
    g.DrawLine(IColor(255, 230, 230, 230), x0, y0, x1, y1, nullptr, 3.0f);
  }

private:
  IColor mRingColor, mCapColor;
  float  mCapDiameter;
};

// ======================= Dropdown overlay modal =======================
class DropdownOverlay : public IControl
{
public:
  DropdownOverlay(const IRECT& bounds,
                  const std::vector<std::string>& items,
                  int initialIdx,
                  const IText& textStyle,
                  const IColor& textColor,
                  std::function<void(int)> onSelect,
                  const IColor& ring)
  : IControl(bounds)
  , mItems(items)
  , mIndex((int)std::max(0, std::min((int)items.size()-1, initialIdx)))
  , mText(textStyle), mTextColor(textColor)
  , mOnSelect(onSelect), mRing(ring)
  {}

  // Sin 'override' para máxima compatibilidad entre ramas
  bool IsHitTestable() const { return mOpen; }
  void SetAnchor(const IRECT& anchor) { mAnchor = anchor; }
  void SetIndex(int idx) { mIndex = std::max(0, std::min((int)mItems.size()-1, idx)); }
  void Show() { mOpen = true; SetDirty(false); }
  void Close(){ mOpen = false; SetDirty(false); }

  void Draw(IGraphics& g) override
  {
    if (!mOpen) return;
    // Velo modal
    g.FillRect(IColor(120, 0,0,0), mRECT);

    // Menú
    const IRECT menu = MenuRect();
    g.FillRoundRect(IColor(235, 28, 32, 36), menu, 6.f);
    g.DrawRoundRect(mRing, menu, 6.f, nullptr, 1.f);

    const int N = (int)mItems.size();
    for (int i=0;i<N;++i)
    {
      IRECT itR = ItemRect(menu, i);
      const bool hot = (i == mHot);
      if (hot) g.FillRect(IColor(255, 60, 64, 70), itR);
      g.DrawText(mText, mItems[i].c_str(), itR);
    }
  }

  void OnMouseDown(float, float, const IMouseMod&) override {}
  void OnMouseUp(float x, float y, const IMouseMod&) override
  {
    if (!mOpen) return;
    IRECT menu = MenuRect();
    if (menu.Contains(x, y))
    {
      int idx = HitIndex(menu, y);
      if (idx >= 0 && idx < (int)mItems.size())
      {
        mIndex = idx;
        if (mOnSelect) mOnSelect(mIndex);
      }
    }
    Close();
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    if (!mOpen) return;
    IRECT menu = MenuRect();
    mHot = menu.Contains(x,y) ? HitIndex(menu, y) : -1;
    SetDirty(false);
  }

  // Sin 'override' para máximas compatibilidades
  void OnKeyDown(const IKeyPress& key)
  {
    if (!mOpen) return;
    if (key.VK == kVK_ESCAPE) Close();
  }

private:
  IRECT MenuRect() const
  {
    const float rowH = 22.f;
    const float h = (float)mItems.size() * rowH + 8.f;
    float uiH = (float)(GetUI() ? GetUI()->Height() : PLUG_HEIGHT);
    float top = mAnchor.B + 6.f;
    if (top + h > uiH) top = mAnchor.T - 6.f - h;
    return XYWH(mAnchor.L, top, mAnchor.W(), h);
  }
  IRECT ItemRect(const IRECT& menu, int i) const
  {
    const float rowH = 22.f;
    const float top = menu.T + 4.f + i*rowH;
    return XYWH(menu.L + 6.f, top, menu.W() - 12.f, rowH);
  }
  int HitIndex(const IRECT& menu, float y) const
  {
    const float rowH = 22.f;
    int idx = (int) std::floor((y - (menu.T + 4.f)) / rowH);
    if (idx < 0 || idx >= (int)mItems.size()) return -1;
    return idx;
  }

private:
  std::vector<std::string> mItems;
  int mIndex = 0, mHot = -1;
  bool mOpen = false;
  IRECT mAnchor;
  IText mText;
  IColor mTextColor;
  std::function<void(int)> mOnSelect;
  IColor mRing;
};

// ======================= Botón que abre el overlay =======================
class DropdownButton : public IControl
{
public:
  DropdownButton(const IRECT& bounds, const char* label, const IText& textStyle,
                 const IColor& btn, const IColor& ring, const IColor& shadow,
                 const IColor& textColor)
  : IControl(bounds)
  , mLabel(label), mText(textStyle), mBtn(btn), mRing(ring), mShadow(shadow), mTextColor(textColor)
  {}

  bool IsHitTestable() const { return true; }
  void SetOverlay(DropdownOverlay* ov) { mOverlay = ov; }
  void SetIndexGetter(std::function<int()> g) { mGetIndex = g; }
  void SetItemsGetter(std::function<const std::vector<std::string>&()> g) { mGetItems = g; }

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(mShadow, mRECT.GetVShifted(3.f), 9.f);
    g.FillRoundRect(mBtn, mRECT, 9.f);
    g.DrawRoundRect(mRing, mRECT, 9.f, nullptr, 1.f);

    const int idx = mGetIndex ? mGetIndex() : 0;
    const char* txt = mLabel.c_str();
    if (mGetItems)
    {
      auto& it = mGetItems();
      if (idx >= 0 && idx < (int)it.size()) mCurrent = it[idx];
      txt = mCurrent.c_str();
    }
    g.DrawText(mText, txt, mRECT);

    // chevron
    const float cx = mRECT.R - 14.f;
    const float cy = mRECT.MH();
    g.FillTriangle(mTextColor, cx-5.f, cy-2.f, cx+5.f, cy-2.f, cx, cy+4.f);
  }

  void OnMouseUp(float, float, const IMouseMod&) override
  {
    if (mOverlay)
    {
      mOverlay->SetAnchor(mRECT);
      mOverlay->Show();
      SetDirty(false);
    }
  }

private:
  std::string mLabel, mCurrent;
  IText mText;
  IColor mBtn, mRing, mShadow, mTextColor;
  DropdownOverlay* mOverlay = nullptr;
  std::function<int()> mGetIndex;
  std::function<const std::vector<std::string>&()> mGetItems;
};

// ======================= Utilidades de afinación =======================
static inline double HzToMidi(double hz){ if (hz <= 0.0) return 0.0; return 69.0 + 12.0 * std::log2(hz / 440.0); }
static inline double MidiToHz(double midi){ return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

static const uint16_t kScaleMaskMajor      = 0b101011010101; // Ionian
static const uint16_t kScaleMaskMinor      = 0b101101011010; // Aeolian
static const uint16_t kScaleMaskDorian     = 0b101101010110;
static const uint16_t kScaleMaskPhrygian   = 0b110101011010;
static const uint16_t kScaleMaskLydian     = 0b101010110101;
static const uint16_t kScaleMaskMixolydian = 0b101011010110;
static const uint16_t kScaleMaskLocrian    = 0b110101101010;

static inline uint16_t ScaleMaskForIndex(int idx)
{
  switch (idx)
  {
    case 0: return kScaleMaskMajor; case 1: return kScaleMaskMinor; case 2: return kScaleMaskDorian;
    case 3: return kScaleMaskPhrygian; case 4: return kScaleMaskLydian; case 5: return kScaleMaskMixolydian;
    case 6: return kScaleMaskLocrian; default: return kScaleMaskMajor;
  }
}

static inline double NearestMidiInScale(double midi, int root, int scaleIdx)
{
  const int noteInt = (int) std::floor(midi + 0.5);
  const double frac = midi - noteInt;
  const int octave = noteInt / 12;
  const int pitch  = (noteInt % 12 + 12) % 12;
  const uint16_t mask = ScaleMaskForIndex(scaleIdx);

  for (int d = 0; d <= 6; ++d)
  {
    int up   = (pitch - root + d + 12) % 12;
    int down = (pitch - root - d + 12) % 12;
    if ((mask >> up) & 1)   return (octave * 12 + root + up) + frac;
    if (d > 0 && ((mask >> down) & 1)) return (octave * 12 + root + down) + frac;
  }
  return (double) noteInt;
}

// F0 por autocorrelación simple (mono)
static double DetectF0_Hz(const sample* x, int n, double sr, double fMin = 80.0, double fMax = 1000.0)
{
  if (n < 16) return 0.0;
  int lagMin = (int) std::floor(sr / fMax);
  int lagMax = (int) std::ceil(sr / fMin);
  lagMin = std::max(lagMin, 2);
  lagMax = std::min(lagMax, n - 2);
  if (lagMin >= lagMax) return 0.0;

  double mean = 0.0;
  for (int i=0;i<n;++i) mean += x[i];
  mean /= n;

  double bestCorr = 0.0; int bestLag = 0;
  for (int lag = lagMin; lag <= lagMax; ++lag)
  {
    double corr = 0.0;
    for (int i = 0; i < n - lag; ++i) corr += (x[i] - mean) * (x[i + lag] - mean);
    if (corr > bestCorr) { bestCorr = corr; bestLag = lag; }
  }
  return bestLag > 0 ? sr / (double)bestLag : 0.0;
}

// Pitch-shift por remuestreo lineal con rampa de razón por bloque
static void PitchShiftResampleRamped(const sample* in, sample* out, int nFrames, double rStart, double rEnd)
{
  if (rStart <= 0.0 || rEnd <= 0.0) { std::copy(in, in + nFrames, out); return; }
  const double dr = (rEnd - rStart) / std::max(1, nFrames-1);
  double r = rStart, src = 0.0;
  for (int s = 0; s < nFrames; ++s)
  {
    if (s > 0) r += dr;
    src += 1.0 / r;

    int i0 = (int) std::floor(src), i1 = i0 + 1;
    double t = src - i0;
    sample y = 0.0f;
    if (i0 >= 0 && i1 < nFrames) y = (sample)((1.0 - t) * in[i0] + t * in[i1]);
    else if (i0 >= 0 && i0 < nFrames) y = in[i0];
    out[s] = y;
  }
}

// ============================================================================

IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  // Parámetros
  GetParam(kParamMain)->InitDouble("Tune", 1.0, 0.0, 1.0, 0.001);
  GetParam(kParamMix)->InitDouble("Mix", 100.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamScale)->InitEnum("Scale", 0, 7, "", IParam::kFlagsNone, "",
                                  "Major","Minor","Dorian","Phrygian","Lydian","Mixolydian","Locrian");
  GetParam(kParamBypass)->InitBool("Bypass", false);

#if IPLUG_EDITOR
  // Firma estándar como en Examples/IPlugEffect
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS);
  };

  mLayoutFunc = [&](IGraphics* g)
  {
    // Base
    g->AttachCornerResizer(EUIResizerMode::Scale, false);
    g->AttachPanelBackground(IColor(255, 0x3B, 0x3E, 0x42)); // #3B3E42
    g->EnableMouseOver(true);
    g->AttachTextEntryControl();
    g->LoadFont(ROBOTO_NAME, ROBOTO_FN);

    // Paleta
    const IColor cPanel   = IColor(255, 0x11, 0x14, 0x18);
    const IColor cPanelSt = IColor(64,  0x00, 0x00, 0x00);
    const IColor cSpec    = IColor(255, 0x74, 0xB8, 0xFF);
    const IColor cRing    = IColor(255, 0x1E, 0x21, 0x25);
    const IColor cBtn     = IColor(255, 0x2D, 0x30, 0x34);
    const IColor cText    = IColor(255, 0xE0, 0xE2, 0xE4);
    const IColor cBrand   = IColor(255, 190, 190, 190);
    const IColor cCap     = IColor(255, 0x45, 0x49, 0x4E);
    const IColor cShadow  = IColor(60, 0,0,0);

    // Tipos
    const IText textBtn   { 18.f, cText,  ROBOTO_NAME, EAlign::Center, EVAlign::Middle };
    const IText textLabel { 21.f, cText,  ROBOTO_NAME, EAlign::Center, EVAlign::Middle };
    const IText textBrand { 20.f, cBrand, ROBOTO_NAME, EAlign::Far,    EVAlign::Bottom };

    // Espectro (con mouse deshabilitado para no bloquear)
    const IRECT rSpec = XYWH(36.f, 32.f, 440.f, 120.f);
    const float rSpecRadius = 14.f;
    auto* cPanelDraw = new ILambdaControl(rSpec, [=](ILambdaControl*, IGraphics& gg, IRECT& r){
      gg.FillRoundRect(cPanel, r, rSpecRadius);
      gg.DrawRoundRect(cPanelSt, r, rSpecRadius, nullptr, 1.f);
    });
    cPanelDraw->SetMouseEventsDisabled(true);
    g->AttachControl(cPanelDraw);

    auto* cBars = new ILambdaControl(rSpec.GetPadded(-12.f), [=](ILambdaControl*, IGraphics& gg, IRECT rr)
    {
      const float w = 3.f, gap = 2.f;
      const int N = (int) std::floor((rr.W() + gap) / (w + gap));
      const float total = (w * N) + gap * (N - 1);
      const float x0 = rr.L + std::floor((rr.W() - total) * 0.5f);

      auto cluster = [&](float startX, int count, float heightScale)
      {
        for (int i = 0; i < count; ++i)
        {
          float t = (float)i / (float)(count - 1);
          float bell = std::pow(1.f - std::fabs(t * 2.f - 1.f), 1.35f);
          float h = (rr.H() * 0.10f + (rr.H() * 0.70f * bell)) * heightScale;
          float x = startX + i * (w + gap);
          gg.FillRoundRect(cSpec, XYWH(x, rr.B - h, w, h), 1.f);
        }
      };

      const int half = N / 2;
      const int c1 = (int)std::floor(0.42f * half);
      const int c2 = (int)std::floor(0.44f * half);
      const int c3 = (int)std::floor(0.36f * half);

      float xL = x0 + rr.W() * 0.06f;
      float xC = x0 + rr.W() * 0.45f;
      float xR = x0 + rr.W() * 0.78f;

      cluster(xL, c1, 0.95f);
      cluster(xC, c2, 1.10f);
      cluster(xR, c3, 0.70f);
    });
    cBars->SetMouseEventsDisabled(true);
    g->AttachControl(cBars);

    // ===== Botones =====
    static std::vector<std::string> kKeys  = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    static std::vector<std::string> kModes = {"Major","Minor","Dorian","Phrygian","Lydian","Mixolydian","Locrian"};

    // Fondos de botón (sin ratón)
    const IRECT rTune  = XYWH(56.f, 178.f, 120.f, 48.f);
    const IRECT rScale = XYWH(336.f, 178.f, 120.f, 48.f);
    auto* cTuneBG  = new ILambdaControl(rTune,  [=](ILambdaControl*, IGraphics& gg, IRECT r){
      gg.FillRoundRect(cShadow, r.GetVShifted(3.f), 9.f);
      gg.FillRoundRect(cBtn, r, 9.f);
      gg.DrawRoundRect(cRing, r, 9.f, nullptr, 1.0f);
    });
    cTuneBG->SetMouseEventsDisabled(true);
    g->AttachControl(cTuneBG);

    auto* cScaleBG = new ILambdaControl(rScale, [=](ILambdaControl*, IGraphics& gg, IRECT r){
      gg.FillRoundRect(cShadow, r.GetVShifted(3.f), 9.f);
      gg.FillRoundRect(cBtn, r, 9.f);
      gg.DrawRoundRect(cRing, r, 9.f, nullptr, 1.0f);
    });
    cScaleBG->SetMouseEventsDisabled(true);
    g->AttachControl(cScaleBG);

    // Botones interactivos
    auto* btnTune  = new DropdownButton(rTune,  "TUNE",  textBtn, cBtn, cRing, cShadow, cText);
    btnTune->SetIndexGetter([&](){ return gRootNote; });
    btnTune->SetItemsGetter([&]()->const std::vector<std::string>&{ return kKeys; });
    g->AttachControl(btnTune);

    auto* btnScale = new DropdownButton(rScale, "SCALE", textBtn, cBtn, cRing, cShadow, cText);
    btnScale->SetIndexGetter([&](){ return GetParam(kParamScale)->Int(); });
    btnScale->SetItemsGetter([&]()->const std::vector<std::string>&{ return kModes; });
    g->AttachControl(btnScale);

    // ===== Knob central (+30 px) =====
    const float cBigX = 256.f, cBigY = 310.f;
    const float bigOD = 180.f, bigCap = 150.f;
    const IRECT rBig = XYWH(cBigX - bigOD*0.5f, cBigY - bigOD*0.5f, bigOD, bigOD);
    g->AttachControl(new BigMetalKnob(rBig, kParamMain, cRing, cCap, bigCap));

    // ===== MIX (+20 px) =====
    const IRECT rMixLabel = XYWH(105.f - 60.f, 370.f - 12.f, 120.f, 24.f);
    g->AttachControl(new ITextControl(rMixLabel, "MIX", textLabel, IColor(0,0,0,0), false));

    const float cMixX = 105.f, cMixY = 400.f, mixD = 60.f;
    const IRECT rMixKnob = XYWH(cMixX - mixD*0.5f, cMixY - mixD*0.5f, mixD, mixD);

    // Ticks (sin ratón)
    auto* cTicks = new ILambdaControl(rMixKnob.GetPadded(18.f), [=](ILambdaControl*, IGraphics& gg, IRECT r){
      const IColor tick = IColor(160, 180, 180, 185);
      const float cx = r.MW(), cy = r.MH();
      const float rad = (r.W() * 0.36f);
      const float PI = 3.14159265359f;
      const int NTicks = 11;
      for (int i=0; i<NTicks; ++i){
        float a = -PI*0.75f + i*(PI*1.5f/(NTicks-1));
        float x0 = cx + std::cos(a)*(rad+4.f);
        float y0 = cy + std::sin(a)*(rad+4.f);
        float x1 = cx + std::cos(a)*(rad+9.f);
        float y1 = cy + std::sin(a)*(rad+9.f);
        gg.DrawLine(tick, x0, y0, x1, y1, nullptr, 1.5f);
      }
    });
    cTicks->SetMouseEventsDisabled(true);
    g->AttachControl(cTicks);

    { IVStyle s = DEFAULT_STYLE; s.showLabel = false; s.showValue = false; s.roundness = 1.f;
      g->AttachControl(new IVKnobControl(rMixKnob, kParamMix, "", s));
    }

    // ===== BYPASS (+10 px) =====
    const IRECT rBypLabel = XYWH(407.f - 60.f, 360.f - 12.f, 120.f, 24.f);
    g->AttachControl(new ITextControl(rBypLabel, "BYPASS", textLabel, IColor(0,0,0,0), false));

    const float cBypX = 407.f, cBypY = 390.f, bypD = 50.f;
    const IRECT rByp = XYWH(cBypX - bypD*0.5f, cBypY - bypD*0.5f, bypD, bypD);

    // Botón base (sin ratón)
    auto* cBypBG = new ILambdaControl(rByp, [=](ILambdaControl*, IGraphics& gg, IRECT r){
      gg.FillEllipse(IColor(60,0,0,0), r.GetVShifted(4.f));
      gg.FillEllipse(cBtn,  r);
      gg.DrawEllipse(cRing, r, nullptr, 1.2f);
    });
    cBypBG->SetMouseEventsDisabled(true);
    g->AttachControl(cBypBG);

    // Hit area clicable
    {
      auto* hit = new ILambdaControl(rByp, [](ILambdaControl*, IGraphics&, IRECT&){});
      hit->SetActionFunction([](IControl* c){
        auto& d = *c->GetDelegate();
        IParam* p = d.GetParam(kParamBypass);
        const double nv = p->Bool() ? 0.0 : 1.0;
        d.SendParameterValueFromUI(kParamBypass, p->ToNormalized(nv));
      });
      g->AttachControl(hit);
    }

    const IRECT rLED = XYWH(cBypX - 4.f, cBypY - 4.f, 8.f, 8.f);
    auto* cLED = new ILambdaControl(rLED, [=](ILambdaControl*, IGraphics& gg, IRECT r){
      gg.FillEllipse(IColor(255, 235, 235, 235), r);
    });
    cLED->SetMouseEventsDisabled(true);
    g->AttachControl(cLED);

    // Branding (+10 px)
    const IRECT rBrand = XYWH(295.f, 479.f - 40.f, 195.f, 40.f);
    g->AttachControl(new ITextControl(rBrand, "FUTURE ONE\nPLUGINS", textBrand, IColor(0,0,0,0), false));

    // ===== OVERLAYS (topmost) =====
    auto* ovTune = new DropdownOverlay(g->GetBounds(), kKeys, gRootNote, textBtn, cText,
      [&](int idx){ gRootNote = idx; }, cRing);
    g->AttachControl(ovTune);
    btnTune->SetOverlay(ovTune);

    auto* ovScale = new DropdownOverlay(g->GetBounds(), kModes, GetParam(kParamScale)->Int(), textBtn, cText,
      [&](int idx){
        auto& d = *g->GetDelegate();
        IParam* p = d.GetParam(kParamScale);
        d.SendParameterValueFromUI(kParamScale, p->ToNormalized((double)idx));
      }, cRing);
    g->AttachControl(ovScale);
    btnScale->SetOverlay(ovScale);
  };
#endif
}

// =================== DSP ===================

void IPlugEffect::OnReset()
{
  mSR = GetSampleRate();
}

static inline double smoothstep(double x){ return x*x*(3.0 - 2.0*x); }

void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const bool bypass   = GetParam(kParamBypass)->Bool();
  const double mix    = GetParam(kParamMix)->Value() * 0.01; // 0..1
  const double amount = smoothstep(GetParam(kParamMain)->Value()); // 0..1

  const int nOut = NOutChansConnected();
  const int nIn  = NInChansConnected();

  if (bypass)
  {
    for (int s = 0; s < nFrames; ++s)
      for (int ch = 0; ch < nOut; ++ch)
        outputs[ch][s] = (ch < nIn ? inputs[ch][s] : 0.f);
    return;
  }

  const sample* in0 = (nIn > 0 ? inputs[0] : nullptr);
  if (!in0)
  {
    for (int s = 0; s < nFrames; ++s)
      for (int ch = 0; ch < nOut; ++ch)
        outputs[ch][s] = 0.f;
    return;
  }

  const double f0 = DetectF0_Hz(in0, nFrames, mSR);
  const int scaleIdx = GetParam(kParamScale)->Int();

  static thread_local double sRatioPrev = 1.0;
  static thread_local double sRatioSmooth = 1.0;

  double ratioTarget = 1.0;
  if (f0 > 0.0)
  {
    const double midiIn   = HzToMidi(f0);
    const double midiSnap = NearestMidiInScale(midiIn, gRootNote, scaleIdx);
    const double dist = std::fabs(midiSnap - midiIn);
    double tighten = 1.0; if (dist < 0.15) tighten = dist / 0.15; // menos corrección si ya está cerca
    const double midiCorr = midiIn + (midiSnap - midiIn) * (amount * tighten);
    ratioTarget = MidiToHz(midiCorr) / f0;
  }

  ratioTarget = std::max(0.5, std::min(2.0, ratioTarget));

  // Suavizado temporal ~20 ms
  const double tau = 0.020;
  const double alpha = 1.0 - std::exp(-(double)nFrames / (mSR * tau));
  sRatioSmooth += (ratioTarget - sRatioSmooth) * alpha;

  // Rampa por bloque
  const double rStart = sRatioPrev;
  const double rEnd   = sRatioSmooth;
  sRatioPrev = sRatioSmooth;

  static thread_local std::vector<sample> tmpL, tmpR;
  tmpL.resize(nFrames); tmpR.resize(nFrames);

  auto PS = [&](const sample* in, sample* out){
    if (!in){ std::fill(out, out+nFrames, 0.f); return; }
    PitchShiftResampleRamped(in, out, nFrames, rStart, rEnd);
  };

  PS((nIn > 0 ? inputs[0] : nullptr), tmpL.data());
  PS((nIn > 1 ? inputs[1] : inputs[0]), tmpR.data());

  for (int s = 0; s < nFrames; ++s)
  {
    const sample dryL = (nIn > 0 ? inputs[0][s] : 0.f);
    const sample dryR = (nIn > 1 ? inputs[1][s] : dryL);
    const sample wetL = tmpL[s];
    const sample wetR = tmpR[s];

    if (nOut > 0) outputs[0][s] = (sample)((1.0 - mix) * dryL + mix * wetL);
    if (nOut > 1) outputs[1][s] = (sample)((1.0 - mix) * dryR + mix * wetR);
  }
}
