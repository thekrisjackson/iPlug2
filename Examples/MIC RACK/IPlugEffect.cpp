#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include <cmath>

using namespace iplug;

/* Define PI locally to avoid M_PI macro issues on MSVC */
static constexpr double kPI = 3.1415926535897932384626433832795;

/* ========================= Small DSP helpers ========================= */
struct Biquad
{
  double b0=1,b1=0,b2=0,a1=0,a2=0;
  double z1L=0,z2L=0,z1R=0,z2R=0;
  inline float processL(float x){ const double y=b0*x+z1L; z1L=b1*x-a1*y+z2L; z2L=b2*x-a2*y; return (float)y; }
  inline float processR(float x){ const double y=b0*x+z1R; z1R=b1*x-a1*y+z2R; z2R=b2*x-a2*y; return (float)y; }
  inline void reset(){ z1L=z2L=z1R=z2R=0.0; }
};

static void designLowShelf(Biquad& q, double sr, double f0, double Q, double gDB)
{
  const double A = std::pow(10.0, gDB/40.0);
  const double w0 = 2.0*kPI*f0/sr;
  const double alpha = std::sin(w0)/(2.0*Q);
  const double c = std::cos(w0);

  const double b0 =    A*((A+1)-(A-1)*c+2.0*std::sqrt(A)*alpha);
  const double b1 =  2*A*((A-1)-(A+1)*c);
  const double b2 =    A*((A+1)-(A-1)*c-2.0*std::sqrt(A)*alpha);
  const double a0 =       (A+1)+(A-1)*c+2.0*std::sqrt(A)*alpha;
  const double a1 =   -2*((A-1)+(A+1)*c);
  const double a2 =       (A+1)+(A-1)*c-2.0*std::sqrt(A)*alpha;

  q.b0=b0/a0; q.b1=b1/a0; q.b2=b2/a0; q.a1=a1/a0; q.a2=a2/a0;
}

static void designHighShelf(Biquad& q, double sr, double f0, double Q, double gDB)
{
  const double A = std::pow(10.0, gDB/40.0);
  const double w0 = 2.0*kPI*f0/sr;
  const double alpha = std::sin(w0)/(2.0*Q);
  const double c = std::cos(w0);

  const double b0 =    A*((A+1)+(A-1)*c+2.0*std::sqrt(A)*alpha);
  const double b1 = -2*A*((A-1)+(A+1)*c);
  const double b2 =    A*((A+1)+(A-1)*c-2.0*std::sqrt(A)*alpha);
  const double a0 =       (A+1)-(A-1)*c+2.0*std::sqrt(A)*alpha;
  const double a1 =    2*((A-1)-(A+1)*c);
  const double a2 =       (A+1)-(A-1)*c-2.0*std::sqrt(A)*alpha;

  q.b0=b0/a0; q.b1=b1/a0; q.b2=b2/a0; q.a1=a1/a0; q.a2=a2/a0;
}

struct SimpleGate
{
  float envL=0.f,envR=0.f,atk=5.f,rel=80.f; double sr=44100.0;
  void setTimes(double s,float a,float r){ sr=s; atk=a; rel=r; }
  inline float proc(float x,float& e,float thr,float minG){
    const float aA=std::exp(-1.0f/(0.001f*atk*(float)sr));
    const float aR=std::exp(-1.0f/(0.001f*rel*(float)sr));
    const float lv=std::fabs(x);
    e=(lv>e)?(aA*e+(1.f-aA)*lv):(aR*e+(1.f-aR)*lv);
    const float g=(e<thr)?minG:1.f; return x*g;
  }
  inline void processStereo(float& L,float& R,float thr,float minG){ L=proc(L,envL,thr,minG); R=proc(R,envR,thr,minG);} };

/* ========================= Plugin ========================= */
IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  // Parámetros
  GetParam((int)kParamMix  )->InitDouble("Mix",   100.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamFocus)->InitDouble("Focus",  12.0, -24.0, 24.0, 0.1, "dB");
  GetParam((int)kParamBypass)->InitBool("Bypass", false);
  GetParam((int)kParamAuto )->InitBool("AUTO",  false);
  GetParam((int)kParamNoise)->InitBool("NOISE", false);
  GetParam((int)kParamAir  )->InitBool("AIR",   true);
  GetParam((int)kParamWarm )->InitBool("WARM",  true);  // ← coincide con tu archivo original
  // (Mix/Focus/Bypass/Auto/Noise/Air/Warm ya estaban en tu .cpp) :contentReference[oaicite:1]{index=1}

#if IPLUG_EDITOR
  //=================== UI ===================
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* pGraphics) {
    using namespace igraphics;

    // Estilo oscuro IV
    const IVColorSpec colors{
      DEFAULT_BGCOLOR.WithBrightness(0.12f),
      DEFAULT_FGCOLOR,
      IColor(255, 230, 230, 230),
      IColor(255,  80, 180, 255),
      IColor(255,  40,  40,  40),
      DEFAULT_X1COLOR,
      DEFAULT_X2COLOR
    };
    IVStyle style = DEFAULT_STYLE.WithLabelText(IText(14.f))
                                 .WithValueText(IText(14.f))
                                 .WithShowLabel(true)
                                 .WithShowValue(true)
                                 .WithDrawShadows(false)
                                 .WithColorSpec(colors);

    // Setup base
    pGraphics->AttachCornerResizer(EUIResizerMode::Scale, false);
    pGraphics->AttachPanelBackground(colors.mBG);
    pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN); // usa tu macro de config.h :contentReference[oaicite:2]{index=2}

    const IRECT b = pGraphics->GetBounds().GetPadded(-18.f);
    const IRECT header = b.SubRectVertical(8, 0).GetFromTop(56.f);
    const IRECT body   = b.GetFromBottom(b.H() - header.H());

    // Header
    pGraphics->AttachControl(new IVLabelControl(header, "MICK RACK", style.WithShowValue(false)));

    // Helpers
    auto Cols4 = [](const IRECT& r, float pad = 6.f)
    {
      return std::array<IRECT,4>{
        r.SubRectHorizontal(4,0).GetPadded(-pad),
        r.SubRectHorizontal(4,1).GetPadded(-pad),
        r.SubRectHorizontal(4,2).GetPadded(-pad),
        r.SubRectHorizontal(4,3).GetPadded(-pad)
      };
    };

    // Filas
    IRECT row1 = body.FracRectVertical(3.f, 0).GetPadded(-6.f);
    IRECT row2 = body.FracRectVertical(3.f, 1).GetPadded(-6.f);
    IRECT row3 = body.FracRectVertical(3.f, 2).GetPadded(-6.f);

    // Mix (knob grande centrado)
    {
      IRECT mixRect = row1.SubRectHorizontal(3, 1).GetCentredInside(120.f);
      pGraphics->AttachControl(new IVKnobControl(mixRect, (int) kParamMix, "Mix", style), kCtrlTagMix);
    }

    // Focus (slider horizontal, muestra dB)
    {
      IRECT focusRect = row1.SubRectHorizontal(3, 2).GetPadded(-6.f).GetFromTop(80.f);
      pGraphics->AttachControl(new IVSliderControl(focusRect, (int) kParamFocus, "Focus", style), kCtrlTagFocus);
    }

    // Grupo de toggles + LEDs (AUTO / NOISE / AIR / WARM)
    {
      auto cols = Cols4(row2);

      // LED que pinta en función del parámetro (bool)
      class ParamLED : public IControl
      {
      public:
        ParamLED(const IRECT& bounds, int paramIdx) : IControl(bounds) { mParamIdx = paramIdx; }
        void Draw(IGraphics& g) override
        {
          const bool on = GetParam()->Bool();
          g.FillRect(on ? IColor(255,  90, 250,  90) : IColor(255, 50, 50, 50), mRECT);
          g.DrawRect(COLOR_BLACK, mRECT, nullptr, 1.0f);
        }
      };

      struct ToggleSpec { int param; const char* label; int tag; int ledTag; };
      ToggleSpec ts[4] = {
        { (int) kParamAuto,  "AUTO",  kCtrlTagAuto,  kCtrlTagAutoLED  },
        { (int) kParamNoise, "NOISE", kCtrlTagNoise, kCtrlTagNoiseLED },
        { (int) kParamAir,   "AIR",   kCtrlTagAir,   kCtrlTagAirLED   },
        { (int) kParamWarm,  "WARM",  kCtrlTagWarm,  kCtrlTagWarmLED  }
      };

      for (int i=0;i<4;i++)
      {
        IRECT cell = cols[i];
        IRECT btn  = cell.GetFromTop(64.f);
        IRECT led  = cell.GetFromBottom(24.f).GetCentredInside(16.f);

        pGraphics->AttachControl(new IVToggleControl(btn, ts[i].param, ts[i].label, style.WithShowValue(false)), ts[i].tag);
        pGraphics->AttachControl(new ParamLED(led, ts[i].param), ts[i].ledTag);
      }
    }

    // Mensaje inferior
    pGraphics->AttachControl(new ITextControl(row3, "Listo.", IText(14.f)));
  };
#endif // IPLUG_EDITOR
}

#if IPLUG_DSP
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();
  const double sr = GetSampleRate();

  const double mix01   = GetParam((int)kParamMix)->Value() / 100.0;
  const double focusDB = GetParam((int)kParamFocus)->Value();
  const double focus01 = (focusDB + 24.0) / 48.0;
  const bool   bypass  = GetParam((int)kParamBypass)->Bool();
  const bool doNoise = GetParam((int)kParamNoise)->Bool();
  const bool doAir   = GetParam((int)kParamAir  )->Bool();
  const bool doWarm  = GetParam((int)kParamWarm )->Bool();

  static Biquad lsTilt, hsTilt, lsWarm, hsAir; static SimpleGate gate; static bool inited=false;
  if(!inited){ gate.setTimes(sr, 5.f, 80.f); inited=true; }

  { const double tilt = (focus01 - 0.5) * 2.0;
    designHighShelf(hsTilt, sr, 6000.0, 0.707, 12.0*tilt);
    designLowShelf (lsTilt, sr, 150.0,  0.707, -12.0*tilt); }
  if(doAir)  designHighShelf(hsAir,  sr, 10000.0, 0.707, 9.0); else designHighShelf(hsAir,  sr, 10000.0, 0.707, 0.0);
  if(doWarm) designLowShelf (lsWarm, sr, 120.0,  0.707, 6.0); else designLowShelf (lsWarm, sr, 120.0,  0.707, 0.0);

  const float thrGate=0.010f, minGain=0.05f;

  for (int s=0; s<nFrames; ++s)
  {
    float L = (nIn>0) ? (float)inputs[0][s] : 0.f;
    float R = (nIn>1) ? (float)inputs[1][s] : L;
    const float dryL=L, dryR=R;

    if(doNoise) gate.processStereo(L, R, thrGate, minGain);
    L = lsTilt.processL(L); R = lsTilt.processR(R);
    L = hsTilt.processL(L); R = hsTilt.processR(R);
    L = lsWarm.processL(L); R = lsWarm.processR(R);
    L = hsAir .processL(L); R = hsAir .processR(R);

    const float tiltAmt = (float)std::fabs((focus01 - 0.5) * 2.0);
    const float makeup = 1.0f + 0.12f*tiltAmt; L *= makeup; R *= makeup;

    L = (float)((1.0-mix01)*dryL + mix01*L);
    R = (float)((1.0-mix01)*dryR + mix01*R);
    if(bypass) { L = dryL; R = dryR; }

    if(nOut>0) outputs[0][s] = L;
    if(nOut>1) outputs[1][s] = R;
  }
}
#endif

void IPlugEffect::OnIdle() {}
