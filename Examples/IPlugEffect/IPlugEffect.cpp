// IPlugEffect.cpp — DSP mejorado (YIN + smoothing + hard-robotic limpio)
#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include <string>
#include <vector>
#include <cmath>

using namespace iplug;
using namespace igraphics;

// ====================== UI pack (igual que antes) ======================
namespace UIW
{
  static const IColor AmberL (255, 0xFF,0xC5,0x3D);
  static const IColor Graphite(255, 0x2B,0x2F,0x36);
  static const IColor VisorBG (255, 0x1F,0x23,0x2A);
  static const IColor GreyLight(255,0xEB,0xEE,0xF3);
  static const IColor TextBlack(255,0x11,0x11,0x11);
  static const IColor TextLight(255,0xE6,0xE6,0xE6);
  static const IColor HaloWhite12(30,255,255,255);

  static constexpr float R_PANEL = 16.f;
  static constexpr float R_PILL  = 10.f;

  inline void EnsureRoboto(IGraphics* g){
  #ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
  #else
    g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
  #endif
  }

  struct FlatKnobStyle {
    IColor rim=IColor(255,10,12,14),
           faceTop=IColor(255,64,68,72),
           faceBot=IColor(255,32,34,38),
           mark=AmberL;
    float faceFrac=0.94f, markThk=4.0f, innerFrac=0.24f, outerFrac=0.965f;
  };

  class FlatPointerKnob final : public IKnobControlBase
  {
  public:
    FlatPointerKnob(const IRECT& b, int paramIdx, float startDeg=-225.f, float endDeg=45.f, const FlatKnobStyle& st={})
    : IKnobControlBase(b, paramIdx), mStart(startDeg), mEnd(endDeg), mSt(st) { SetGearing(4.0); mDisablePrompt=true; }

    void Draw(IGraphics& g) override
    {
      const float r  = std::min(mRECT.W(), mRECT.H()) * 0.5f;
      const float cx = mRECT.MW(), cy = mRECT.MH();

      g.FillCircle(mSt.rim, cx, cy, r);

      IPattern face = IPattern::CreateLinearGradient(cx, cy - r*mSt.faceFrac, cx, cy + r*mSt.faceFrac);
      face.AddStop(mSt.faceTop, 0.0f); face.AddStop(mSt.faceBot, 1.0f);
      g.PathClear(); g.PathCircle(cx, cy, r*mSt.faceFrac); g.PathFill(face);

      const float ang = (mStart * 3.14159265f/180.f) + (float)GetValue()*((mEnd-mStart) * 3.14159265f/180.f);
      const float r1 = r*mSt.innerFrac, r2 = r*mSt.outerFrac;

      IStrokeOptions so; so.mCapOption = ELineCap::Round;
      g.PathClear(); g.PathMoveTo(cx + r1*std::cos(ang), cy + r1*std::sin(ang));
      g.PathLineTo(cx + r2*std::cos(ang), cy + r2*std::sin(ang));
      g.PathStroke(HaloWhite12, mSt.markThk+1.f, so, nullptr);

      g.PathClear(); g.PathMoveTo(cx + r1*std::cos(ang), cy + r1*std::sin(ang));
      g.PathLineTo(cx + r2*std::cos(ang), cy + r2*std::sin(ang));
      g.PathStroke(mSt.mark, mSt.markThk, so, nullptr);

      g.PathClear(); g.PathCircle(cx, cy, r*mSt.faceFrac);
      g.PathStroke(IColor(50,0,0,0), r*0.02f);
    }
  private:
    float mStart, mEnd; FlatKnobStyle mSt;
  };

  class PillToggle final : public IControl
  {
  public:
    using Action = std::function<void(bool on)>;
    PillToggle(const IRECT& r, const char* label, Action onToggle, float fontPx=18.f, bool offDark=false)
    : IControl(r), mLabel(label), mFont(fontPx), mOffDark(offDark), mAction(std::move(onToggle)) {}

    void Draw(IGraphics& g) override
    {
      const IColor bg = mOn ? AmberL : (mOffDark ? Graphite : GreyLight);
      const IColor tx = mOn ? TextBlack : (mOffDark ? TextLight : TextBlack);
      g.FillRoundRect(bg, mRECT, R_PILL);
      g.PathClear(); g.PathRoundRect(mRECT, R_PILL);
      g.PathStroke(mOn || mOffDark ? IColor(80,0,0,0) : AmberL, mOn || mOffDark ? 1.0f : 2.0f);
      g.DrawText(IText((int)mFont, tx, "Roboto-Regular", EAlign::Center, EVAlign::Middle), mLabel.c_str(), mRECT);
    }

    void OnMouseDown(float, float, const IMouseMod&) override { mOn=!mOn; SetDirty(false); if(mAction) mAction(mOn); }
    void Set(bool on){ mOn = on; SetDirty(false); }

  private:
    std::string mLabel; float mFont=18.f; bool mOffDark=false; bool mOn=false; Action mAction;
  };
} // namespace UIW

// ============================ Plugin ============================
IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  GetParam(kGain)->InitDouble("Gain", 50.0, 0.0, 100.0, 0.01, "%");

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() { return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT)); };

  mLayoutFunc = [&](IGraphics* g)
  {
    g->AttachPanelBackground(IColor(255,255,255,255));
    g->AttachCornerResizer(EUIResizerMode::Scale, false);
    UIW::EnsureRoboto(g);

    const IRECT b = g->GetBounds();

    g->AttachControl(new ITextControl(b.GetFromTop(72.f).GetPadded(-10.f),
      "FUTURE ONE PLUGINS", IText{28.f, UIW::TextBlack, "Roboto-Regular", EAlign::Center, EVAlign::Middle}));

    IRECT panel = b.GetFromTop(210.f).GetPadded(-32.f).GetTranslated(0, 30.f);
    panel = IRECT(panel.L+20.f, panel.T+20.f, panel.R-20.f, panel.B-20.f);

    g->AttachControl(new ILambdaControl(panel.GetTranslated(5,8),
      [](ILambdaControl*, IGraphics& G, IRECT& r){ G.FillRoundRect(IColor(60,0,0,0), r, UIW::R_PANEL); }))->SetDisabled(true);
    g->AttachControl(new ILambdaControl(panel,
      [](ILambdaControl*, IGraphics& G, IRECT& r){
        IPattern bg = IPattern::CreateLinearGradient(r.MW(), r.T, r.MW(), r.B);
        bg.AddStop(UIW::VisorBG, 0.0); bg.AddStop(IColor(255,23,27,33), 1.0);
        G.PathClear(); G.PathRoundRect(r, UIW::R_PANEL); G.PathFill(bg);
        G.PathClear(); G.PathRoundRect(r, UIW::R_PANEL); G.PathStroke(IColor(140,55,55,55),1.2f);
        G.PathClear(); G.PathRoundRect(r.GetPadded(-2.f), UIW::R_PANEL-2.f); G.PathStroke(IColor(180,18,20,24),1.0f);
      }))->SetDisabled(true);

    g->AttachControl(new ITextControl(panel.GetCentredInside(panel.W()-60.f, panel.H()-40.f),
      "— —", IText{56.f, UIW::AmberL, "Roboto-Regular", EAlign::Center, EVAlign::Middle}), kTagKeyText);

    const float rowH=28.f;
    IRECT row = IRECT(panel.L+22.f, panel.B-rowH-14.f, panel.R-22.f, panel.B-14.f);
    g->AttachControl(new ITextControl(row.GetFromLeft(120.f), "Confidence",
      IText{16.f, UIW::TextLight, "Roboto-Regular", EAlign::Near, EVAlign::Middle}), kTagConfLabel);
    IRECT barBG = row.GetReducedFromLeft(130.f).GetCentredInside(row.W()-220.f,6.f);
    g->AttachControl(new ILambdaControl(barBG, [](ILambdaControl*, IGraphics& G, IRECT& r){ G.FillRect(IColor(110,70,70,70), r); }))->SetDisabled(true);
    g->AttachControl(new ILambdaControl(barBG, [](ILambdaControl*, IGraphics& G, IRECT& r){ G.FillRect(UIW::AmberL, IRECT(r.L,r.T,r.L,r.B)); }), kTagConfBar)->SetDisabled(true);
    g->AttachControl(new ITextControl(row.GetFromRight(60.f), "0%", IText{16.f, UIW::TextLight, "Roboto-Regular", EAlign::Far, EVAlign::Middle}), kTagConfValue);

    const float K=220.f;
    IRECT knob = IRECT(b.MW()-K*0.5f, panel.B+56.f, b.MW()+K*0.5f, panel.B+56.f+K);
    g->AttachControl(new ITextControl(IRECT(knob.L, knob.T-38.f, knob.R, knob.T-6.f), "TUNE",
      IText{18.f, UIW::TextBlack, "Roboto-Regular", EAlign::Center, EVAlign::Middle}));
    g->AttachControl(new UIW::FlatPointerKnob(knob, kGain, -225.f, 45.f), kTagTuneKnob);

    g->AttachControl(new ITextControl(knob.GetPadded(-K*0.30f), "—",
      IText{36.f, UIW::AmberL, "Roboto-Regular", EAlign::Center, EVAlign::Middle}), kTagKnobCenterNote);

    const float footW=16.f, footH=12.f, gap=24.f;
    auto drawFoot = [](ILambdaControl*, IGraphics& G, IRECT& r){ G.FillRoundRect(IColor(255,95,95,95), r, 3.f); G.DrawRoundRect(IColor(120,0,0,0), r, 3.f, nullptr, 1.0f); };
    g->AttachControl(new ILambdaControl(IRECT(knob.MW()-gap-footW, knob.B+8.f, knob.MW()-gap, knob.B+20.f), drawFoot))->SetDisabled(true);
    g->AttachControl(new ILambdaControl(IRECT(knob.MW()+gap, knob.B+8.f, knob.MW()+gap+footW, knob.B+20.f), drawFoot))->SetDisabled(true);

    const float BW=132.f, BH=44.f, GAP=28.f;
    IRECT autoR   = IRECT(knob.L - GAP - BW, knob.MH()-BH*0.5f, knob.L - GAP,     knob.MH()+BH*0.5f);
    IRECT bypassR = IRECT(knob.R + GAP,      knob.MH()-BH*0.5f, knob.R + GAP + BW, knob.MH()+BH*0.5f);

    auto* pAuto = new UIW::PillToggle(autoR, "AUTO", [this,g](bool on){ mAutoOn.store(on); if(IControl* k=g->GetControlWithTag(kTagTuneKnob)) k->SetDisabled(on); }, 20.f, false);
    g->AttachControl(pAuto, kTagAutoBtn); pAuto->Set(false);

    auto* pByp = new UIW::PillToggle(bypassR, "BYPASS", [this](bool on){ mBypass.store(on); }, 18.f, true);
    g->AttachControl(pByp, kTagBypassBtn); pByp->Set(false);

    const float lblGap=14.f, lblW=120.f, lblTop=knob.B+52.f, lblBot=lblTop+34.f;
    g->AttachControl(new ITextControl(IRECT(knob.L-lblGap-lblW,lblTop,knob.L-lblGap,lblBot),"NATURAL",IText{18.f,UIW::TextBlack,"Roboto-Regular",EAlign::Far,EVAlign::Middle}));
    g->AttachControl(new ITextControl(IRECT(knob.R+lblGap,lblTop,knob.R+lblGap+lblW,lblBot),"ROBOTIC",IText{18.f,UIW::TextBlack,"Roboto-Regular",EAlign::Near,EVAlign::Middle}));
  };
#endif
}

#if IPLUG_DSP
static inline double HzToMidi(double f){ return 69.0 + 12.0*std::log2(std::max(1e-9, f/440.0)); }
static inline double MidiToHz(double m){ return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); }

// Interpolación cúbica 4 puntos
static inline float Cubic4(const float* s, int N, double x)
{
  int i1=(int)x; double t=x-(double)i1;
  int i0=i1-1; if(i0<0) i0=0;
  int i2=i1+1; if(i2>=N) i2=N-1;
  int i3=i1+2; if(i3>=N) i3=N-1;
  float a=s[i0], b=s[i1], c=s[i2], d=s[i3];
  float t2=(float)(t*t), t3=(float)(t*t*t);
  return 0.5f*(2.f*b + (-a+c)*(float)t + (2.f*a-5.f*b+4.f*c-d)*t2 + (-a+3.f*b-3.f*c+d)*t3);
}

// Soft-clip muy suave
static inline float SoftClip(float x){ return x * (1.0f / (1.0f + 0.28f * x * x)); }

// --------- YIN (CMND) ---------
double IPlugEffect::YinF0(const float* x, int N, int sr, float& pOut)
{
  // Rango 70..1000 Hz típico voz
  int tauMin = std::max(2, sr/1000); // ~1 kHz
  int tauMax = std::min(N/2-1, sr/70);

  if(tauMax <= tauMin+2) { pOut=0.f; return 0.0; }

  static thread_local std::vector<double> d, cmnd;
  d.assign(tauMax+2, 0.0);
  cmnd.assign(tauMax+2, 0.0);

  // Diferencia acumulada
  for (int tau=tauMin; tau<=tauMax; ++tau)
  {
    double sum=0.0;
    for (int n=0; n< N - tau; ++n)
    {
      double diff = (double)x[n] - (double)x[n+tau];
      sum += diff*diff;
    }
    d[tau] = sum;
  }

  // CMND
  double running = 0.0;
  for (int tau=tauMin; tau<=tauMax; ++tau)
  {
    running += d[tau];
    cmnd[tau] = (running>0.0) ? d[tau] / (running / (double)(tau - tauMin + 1)) : 1.0;
  }

  // Buscar primer mínimo por debajo del umbral
  const double thresh = 0.1; // 0.1–0.2 típico
  int best = -1;
  for (int tau=tauMin+1; tau<=tauMax-1; ++tau)
  {
    if (cmnd[tau] < thresh && cmnd[tau] <= cmnd[tau-1] && cmnd[tau] <= cmnd[tau+1])
    { best = tau; break; }
  }
  if(best < 0)
  {
    // Si no cruza el umbral, coge el mínimo global
    best = std::min_element(cmnd.begin()+tauMin, cmnd.begin()+tauMax+1) - cmnd.begin();
  }

  // Interpolación parabólica alrededor del mínimo
  double tau = (double) best;
  if (best>tauMin && best<tauMax)
  {
    double y1 = cmnd[best-1], y2 = cmnd[best], y3 = cmnd[best+1];
    double denom = (y1 - 2.0*y2 + y3);
    if (std::abs(denom) > 1e-12)
      tau = (double)best + 0.5*(y1 - y3)/denom;
  }

  // Periodicidad inversa al CMND en el mínimo
  pOut = (float) (1.0 - std::min(1.0, cmnd[best]));
  if (pOut < 0.05f) return 0.0; // aperiodic: no voiced

  return (tau>0.0) ? (double)sr / tau : 0.0;
}

void IPlugEffect::UpdatePitchClass(float f0, float energy)
{
  if(!(f0>1.f)) return;
  double midi = HzToMidi(f0);
  int pc = ((int) std::round(midi)) % 12; if(pc<0) pc+=12;
  for (int i=0;i<12;++i) mHist[i] *= 0.98f;
  mHist[pc] += std::min(1.f, energy*5.f);
}

void IPlugEffect::GuessKeyScale(int& tonicPC, bool& isMinor, float& conf)
{
  static const int M[7] = {0,2,4,5,7,9,11};
  static const int m[7] = {0,2,3,5,7,8,10};
  float best=-1.f; int bestT=0; bool bestMin=false;

  for(int t=0;t<12;++t)
  {
    float Sm=0.f, Smin=0.f;
    for(int k=0;k<7;++k){ Sm   += mHist[(t+M[k])%12]; Smin += mHist[(t+m[k])%12]; }
    if(Sm>best){ best=Sm; bestT=t; bestMin=false; }
    if(Smin>best){ best=Smin; bestT=t; bestMin=true; }
  }
  tonicPC = bestT; isMinor = bestMin;
  float total=0.f; for(float v : mHist) total += v;
  conf = (total>0.f) ? std::min(1.f, best/(total*0.9f)) : 0.f;
}

int IPlugEffect::NearestMidiInScale(double midi, int tonicPC, bool isMinor)
{
  static const int majorPCs[7] = {0,2,4,5,7,9,11};
  static const int minorPCs[7] = {0,2,3,5,7,8,10};
  const int base = (int) std::floor(midi);

  int best = base; int bestDist = 128;
  for(int off=-6; off<=6; ++off)
  {
    int cand = base + off;
    int pc = (cand % 12 + 12) % 12;
    int rel = (pc - tonicPC + 12) % 12;

    const int* set = isMinor ? minorPCs : majorPCs;
    bool inScale=false; for(int i=0;i<7;++i) if(rel==set[i]){ inScale=true; break; }
    if(!inScale) continue;

    int d = std::abs(cand - (int)std::round(midi));
    if (d < bestDist) { best = cand; bestDist = d; }
  }
  return best;
}

// ======== DSP principal ========
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int nChans = NOutChansConnected();
  mSR = GetSampleRate();
  if((int)mSh.size()!=nChans) mSh.assign(nChans, ShiftState{});

  // BYPASS
  if(mBypass.load())
  {
    for(int c=0;c<nChans;++c) memcpy(outputs[c], inputs[c], sizeof(sample)*nFrames);
    return;
  }

  // Mezcla a mono para análisis
  static thread_local std::vector<float> mono;
  mono.resize(nFrames);
  double energySum=0.;
  for(int s=0;s<nFrames;++s)
  {
    double acc=0.; for(int c=0;c<nChans;++c) acc += inputs[c][s];
    float m = (float)(acc / (double) std::max(1, nChans));
    mono[s] = m;
    energySum += (double)m*(double)m;
  }
  const float energy = (float)(energySum / std::max(1, nFrames));

  // ====== F0 con YIN + voiced ======
  float yinProb=0.f;
  const double f0 = YinF0(mono.data(), nFrames, mSR, yinProb);
  const bool voiced = (f0>60.0 && f0<1200.0 && yinProb>0.1f);

  // ====== LÓGICA DE BLOQUEO (key/scale) ======
  const float silenceThresh = 1e-6f;
  const int   silenceNeed   = (int)(0.6 * mSR); // 600 ms
  if(energy < silenceThresh)  mSilenceSamples += nFrames; else mSilenceSamples = 0;
  if(mSilenceSamples > silenceNeed) { mKeyLocked.store(false); mLockHoldSamples = 0; }

  int   tonicPC = mPitchClass.load();
  bool  isMin   = (mIsMinor.load()!=0);
  float conf    = mConfidence.load();

  if(!mKeyLocked.load() && voiced)
  {
    UpdatePitchClass((float)f0, energy);
    GuessKeyScale(tonicPC, isMin, conf);

    const float lockConf = 0.75f;
    const int   lockTime = (int)(0.8 * mSR);
    if(conf >= lockConf) mLockHoldSamples += nFrames; else mLockHoldSamples = 0;
    if(mLockHoldSamples > lockTime) mKeyLocked.store(true);
  }

  mPitchClass.store(tonicPC);
  mIsMinor.store(isMin?1:0);
  mConfidence.store(conf);

  // ====== Cantidad de efecto ======
  const float userAmt = (float)(GetParam(kGain)->Value()/100.0f);
  float amount = userAmt;
  const bool hardRobotic = (userAmt >= 0.995f); // knob a tope => hard correction

  // Nota target y AUTO (si no voiced, salir dry)
  if(!voiced)
  {
    for(int c=0;c<nChans;++c) memcpy(outputs[c], inputs[c], sizeof(sample)*nFrames);
    mAutoAmount.store(0.f);
    mCurNotePC.store(-1);
    return;
  }

  const double midiIn = HzToMidi(f0);
  int midiTgt = NearestMidiInScale(midiIn, tonicPC>=0?tonicPC:9, isMin);

  // Mediana en semitonos para evitar saltitos (robusto)
  const double midiTgtSm = AddTargetAndMedian((double)midiTgt);
  midiTgt = (int) std::round(midiTgtSm);

  int noteForUI  = ((midiTgt % 12) + 12) % 12;

  if(mAutoOn.load() && !hardRobotic)
  {
    const double cents = std::abs((midiIn - (double)midiTgt) * 100.0);
    const double need  = std::clamp(cents/100.0, 0.0, 1.0);
    const double confW = 0.4 + 0.6*conf;
    amount = (float) std::clamp( need * confW, 0.0, 1.0 );
  }
  else if(hardRobotic) amount = 1.0f;

  mCurNotePC.store(noteForUI);
  mHasNote.store(noteForUI>=0);
  mAutoAmount.store(amount);

  // Si amount≈0 → dry
  if(amount <= 0.0005f)
  {
    for(int c=0;c<nChans;++c) memcpy(outputs[c], inputs[c], sizeof(sample)*nFrames);
    return;
  }

  // ====== NOTE-HOLD por canal (≈38 ms en hard-robotic) ======
  const int baseHold = hardRobotic ? (int)(0.038 * mSR) : (int)(0.012 * mSR);
  std::vector<int> midiTgtHeld(nChans, midiTgt);
  for(int c=0;c<nChans;++c)
  {
    auto& S = mSh[c];
    if(S.holdLeft > 0 && midiTgt != S.lastMidiTgt)
    {
      midiTgtHeld[c] = S.lastMidiTgt;
      S.holdLeft -= nFrames;
      if(S.holdLeft < 0) S.holdLeft = 0;
    }
    else
    {
      midiTgtHeld[c] = midiTgt;
      if(midiTgt != S.lastMidiTgt) S.holdLeft = baseHold;
      S.lastMidiTgt = midiTgtHeld[c];
    }
  }

  // ====== Constantes de slew (más rápido a tope) ======
  const double tauSec   = hardRobotic ? 0.004 : 0.010; // 4 ms vs 10 ms
  const double alphaB   = std::exp(- (double)nFrames / (tauSec * (double)mSR));
  const double oneMinusB= 1.0 - alphaB;

  // ====== Shifter por canal ======
  for(int c=0;c<nChans;++c)
  {
    auto& S = mSh[c];

    // Fuente: tail + input (con low-pass y pre-gain)
    const int tailN = (int) S.tail.size();
    const int srcN  = tailN + nFrames;
    static thread_local std::vector<float> src;
    src.resize(srcN);
    if(tailN>0) memcpy(src.data(), S.tail.data(), sizeof(float)*tailN);

    const float cut = 12000.f;
    const float a = std::exp(-2.0f * 3.14159265f * cut / (float)mSR);
    for(int i=0;i<nFrames;++i)
    {
      float x = (float) inputs[c][i];
      S.lp_z1 = (1.f - a) * x + a * S.lp_z1;  // LPF
      src[tailN+i] = 0.7071f * S.lp_z1;       // −3 dB pre-gain
    }

    // Ratio al target (clamp de cents por bloque si hard-robotic)
    const double fTargetC = MidiToHz((double)midiTgtHeld[c]);
    double ratioHardC = fTargetC / std::max(1e-6, f0);
    if(hardRobotic)
    {
      double cents = 1200.0 * std::log2(std::max(1e-6, ratioHardC));
      const double maxStep = 150.0;
      cents = std::clamp(cents, -maxStep, maxStep);
      ratioHardC = std::pow(2.0, cents/1200.0);
    }
    const double ratioC   = 1.0 + (ratioHardC - 1.0) * amount;
    const double incTarget= 1.0 / std::max(0.1, ratioC);

    // Slew por bloque → incSm
    S.incSm = alphaB * S.incSm + oneMinusB * incTarget;

    double idx = S.readIdx;
    double inc = S.incSm;

    // Resample con cúbica + micro-slew + soft-clip
    const double microA = hardRobotic ? 0.9988 : 0.9995;
    const double microB = 1.0 - microA;

    for(int s=0;s<nFrames;++s)
    {
      double xi = std::clamp(idx, 0.0, (double)(srcN - 2));
      float y = Cubic4(src.data(), srcN, xi);
      outputs[c][s] = SoftClip(y);

      idx += inc;
      inc = microA * inc + microB * incTarget;
    }

    // Persistencia
    const int keep = std::min(srcN, 1024);
    S.tail.assign(src.data() + (srcN - keep), src.data() + srcN);
    idx -= (double)(srcN - keep);
    idx = std::clamp(idx, 0.0, (double)(keep - 3));
    S.readIdx = idx;
  }
}
#endif // IPLUG_DSP

void IPlugEffect::OnIdle()
{
  static const char* kNames[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};

  if(IGraphics* g = GetUI())
  {
    if(IControl* c = g->GetControlWithTag(kTagKnobCenterNote))
      if(auto* t = c->As<ITextControl>())
        t->SetStr(mCurNotePC.load()>=0 ? kNames[mCurNotePC.load()] : "—");

    if(IControl* k = g->GetControlWithTag(kTagTuneKnob))
      if(mAutoOn.load()){ k->SetValue(mAutoAmount.load()); k->SetDirty(false); }

    if(!mKeyLocked.load())
    {
      const int   key = mPitchClass.load();
      const bool  min = (mIsMinor.load()!=0);
      const float cf  = mConfidence.load();

      if(IControl* c = g->GetControlWithTag(kTagKeyText))
        if(auto* t = c->As<ITextControl>())
          t->SetStr(key>=0 ? (std::string(kNames[key]) + (min?" minor":" major")).c_str() : "— —");

      if(IControl* cv = g->GetControlWithTag(kTagConfValue))
        if(auto* t = cv->As<ITextControl>())
        {
          char buf[16]; std::snprintf(buf, sizeof(buf), "%d%%", (int)std::lround(cf*100.f));
          t->SetStr(buf);
        }

      if(IControl* bar = g->GetControlWithTag(kTagConfBar)) bar->SetDirty(false);
    }
  }

  Plugin::OnIdle();
}
