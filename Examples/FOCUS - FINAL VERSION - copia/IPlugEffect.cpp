// IPlugEffect.cpp — versión completa con IVAmberKnob SOLO en FOCUS (clase incrustada)
#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

using namespace iplug;
using namespace igraphics;

/*====================  Clase incrustada: IVAmberKnob  ====================*/
class IVAmberKnob : public IKnobControlBase
{
public:
  IVAmberKnob(const IRECT& bounds, int paramIdx,
              IColor amber = IColor(255,234,177,38),    // aro + aguja
              IColor face  = IColor(255, 26, 31,36),    // cara
              IColor tickC = IColor(255, 10, 15,20),    // ticks
              IColor bg    = IColor(255,245,246,248))   // fondo
  : IKnobControlBase(bounds, paramIdx)
  , mAmber(amber), mFace(face), mTick(tickC), mBG(bg)
  {
    mDisablePrompt = true;
  }

  // ajustes
  void SetGlobalRotation(float degrees) { mROT = degrees; }
  void SetSweepFromUp(float negativeDeg, float positiveDeg) { mSweepNeg = negativeDeg; mSweepPos = positiveDeg; }
  void SetTickAngles(float degA, float degB) { mTickA = degA; mTickB = degB; }

  void Draw(IGraphics& g) override
  {
    const IRECT& b = mRECT;
    g.FillRect(mBG, b);

    const float cx = b.MW();
    const float cy = b.MH();
    const float R  = 0.46f * (float) std::min(b.W(), b.H());
    const float ringThick = R * 0.10f;
    const float rFace = R - ringThick + 0.5f;

    // aro ámbar
    g.FillCircle(mAmber, cx, cy, R);

    // cara + borde sutil
    g.FillCircle(mFace, cx, cy, rFace);
    g.PathClear(); g.PathCircle(cx, cy, rFace);
    g.PathStroke(IColor(32,0,0,0), 2.f);

    // aguja (0° = arriba, +horario)
    const float t        = (float) GetValue(); // 0..1
    const float deg2rad  = 3.14159265358979323846f / 180.f;
    const float degFromUp = mSweepNeg + t * (mSweepPos - mSweepNeg);
    const float theta     = (degFromUp - 90.f + mROT) * deg2rad;

    const float nLen = rFace * 0.56f;
    const float nW   = std::max(2.f, rFace * 0.085f);

    const float ax0 = cx + std::cos(theta) * (rFace - nLen);
    const float ay0 = cy + std::sin(theta) * (rFace - nLen);
    const float ax1 = cx + std::cos(theta) * (rFace - 6.f);
    const float ay1 = cy + std::sin(theta) * (rFace - 6.f);

    g.PathClear();
    g.PathMoveTo(ax0, ay0);
    g.PathLineTo(ax1, ay1);
    g.PathStroke(mAmber, nW);

    // ticks exteriores
    const float gap = ringThick * 0.55f;
    const float rTickStart = R + gap;
    const float rTickEnd   = rTickStart + R * 0.18f;
    const float tW         = std::max(2.f, R * 0.05f);

    auto tickAbs = [&](float degAbs) // 0=right, +cw
    {
      const float th = (degAbs + mROT) * deg2rad;
      const float x0 = cx + std::cos(th) * rTickStart;
      const float y0 = cy + std::sin(th) * rTickStart;
      const float x1 = cx + std::cos(th) * rTickEnd;
      const float y1 = cy + std::sin(th) * rTickEnd;
      g.PathClear();
      g.PathMoveTo(x0, y0); g.PathLineTo(x1, y1);
      g.PathStroke(mTick, tW);
    };
    tickAbs(mTickA);
    tickAbs(mTickB);
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    IKnobControlBase::OnMouseDrag(x, y, dX, dY, mod);
  }

private:
  IColor mAmber, mFace, mTick, mBG;
  float  mROT      = 0.f;       // rotación global (grados)
  float  mSweepNeg = -150.f;    // desde ARRIBA
  float  mSweepPos = +150.f;
  float  mTickA    = 240.f;     // 0=right, +cw
  float  mTickB    = 300.f;
};
/*======================================================================*/

IPlugEffect::IPlugEffect(const iplug::InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  // ------------------ Parámetros ------------------
  GetParam((int)kParamMix)->InitDouble("Mix",   100.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamFocus)->InitDouble("Focus", 0.0, -24.0, 24.0, 0.1, "dB");
  GetParam((int)kParamBypass)->InitBool("Bypass", false);
  GetParam((int)kParamProfile)->InitEnum("Profile", 1, 4, "", IParam::kFlagsNone, "",
                                         "VOCAL","DRUM","INSTRUMENT","BASS");

#if IPLUG_EDITOR
  // ------------------ Editor ------------------
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* g)
  {
    g->AttachPanelBackground(IColor(255,245,246,248));
    g->AttachCornerResizer(EUIResizerMode::Size, false);
    g->EnableMouseOver(true);
    g->EnableTooltips(true);

   #ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
   #else
    g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
   #endif

    const IRECT B = g->GetBounds();

    // ------------------ FOCUS (IVAmberKnob) ------------------
    const float bigW = 220.f, bigH = 210.f;
    const IRECT rFocus = B.GetCentredInside(bigW, bigH).GetVShifted(-20.f);

    auto* pFocus = new IVAmberKnob(rFocus, (int)kParamFocus);
    pFocus->SetSweepFromUp(-150.f, +150.f);   // opcional
    pFocus->SetTickAngles(240.f, 300.f);      // opcional
    // pFocus->SetGlobalRotation(0.f);        // opcional

    g->AttachControl(pFocus, 101);

    // título + caption externos
    g->AttachControl(new ITextControl(
      IRECT(rFocus.L, rFocus.T-26.f, rFocus.R, rFocus.T-6.f),
      "FOCUS", IText(26, IColor(255, 32, 32, 32), "Roboto-Regular", EAlign::Center)));

    g->AttachControl(new ICaptionControl(
      IRECT(rFocus.L, rFocus.B+6.f, rFocus.R, rFocus.B+26.f),
      (int)kParamFocus,
      IText(12, IColor(255, 32, 32, 32), "Roboto-Regular", EAlign::Center, EVAlign::Middle),
      IColor(0,0,0,0), true
    ));

    pFocus->SetTooltip("Cantidad de realce/atenuación (±24 dB)");

    // ------------------ MIX (knob vectorial estándar) ------------------
    const IRECT rMix = IRECT(B.L + 40.f, rFocus.MH()-60.f, B.L + 40.f + 120.f, rFocus.MH()+60.f);
    g->AttachControl(new IVKnobControl(rMix, (int)kParamMix, "MIX"));
    g->AttachControl(new ICaptionControl(
      IRECT(rMix.L, rMix.B+6.f, rMix.R, rMix.B+26.f),
      (int)kParamMix,
      IText(12, IColor(255, 32, 32, 32), "Roboto-Regular", EAlign::Center, EVAlign::Middle),
      IColor(0,0,0,0), true
    ));

    // ------------------ BYPASS ------------------
    const IRECT rByp(rFocus.R + 30.f, rFocus.T + 20.f, rFocus.R + 30.f + 140.f, rFocus.T + 56.f);
    g->AttachControl(new IVSwitchControl(rByp, (int)kParamBypass, "BYPASS"));

    // ------------------ PROFILE tabs ------------------
    const IRECT rTabs = IRECT(B.L + 24.f, B.B - 52.f, B.R - 24.f, B.B - 24.f);
    g->AttachControl(new IVTabSwitchControl(rTabs, (int)kParamProfile));
  };
#endif // IPLUG_EDITOR
}

/*====================  OnIdle  ====================*/
void IPlugEffect::OnIdle()
{
  // sin uso aquí
}

/*====================  DSP  ====================*/
#if IPLUG_DSP
void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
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
