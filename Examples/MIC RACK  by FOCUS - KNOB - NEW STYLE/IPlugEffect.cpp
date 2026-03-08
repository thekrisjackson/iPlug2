#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"

using namespace iplug;

#if IPLUG_EDITOR
  #include "IControls.h"
  using namespace iplug::igraphics;
#endif

#include <atomic>
#include <algorithm>
#include <cmath>
#include <string>
#include <cctype>

// ============================= Utilidades =============================
#ifndef M_PI
  #define M_PI 3.14159265358979323846
#endif

static inline float clampf(float x, float a, float b) { return std::max(a, std::min(b, x)); }
static inline float db2lin(float dB) { return std::pow(10.f, dB/20.f); }

static std::string TrimWhitespace(const std::string& str)
{
  size_t first = str.find_first_not_of(" \t\n\r");
  if (first == std::string::npos) return "";
  size_t last = str.find_last_not_of(" \t\n\r");
  return str.substr(first, (last - first + 1));
}

// ============================= Estado compartido (RT-safe) =============================
// Métricas para UI (si decides mostrarlas)
static std::atomic<float> gUIPeakDB{-90.f};
static std::atomic<float> gUIRMSDB {-90.f};
static std::atomic<bool>  gUIClip  {false};

// Objetivos AUTO calculados en audio, aplicados en OnIdle()
static std::atomic<bool>   gAutoActive{false};
static std::atomic<double> gTgtFocus  {0.0};    // dB  (-24..+24)
static std::atomic<double> gTgtMix    {100.0};  // %   (0..100)
static std::atomic<double> gTgtHPF    {80.0};   // Hz
static std::atomic<double> gTgtPeakF  {3000.0}; // Hz
static std::atomic<double> gTgtPeakG  {2.0};    // dB
static std::atomic<double> gTgtShelfF {8000.0}; // Hz
static std::atomic<double> gTgtShelfG {3.0};    // dB

// ============================= Biquad RBJ =============================
struct Biquad
{
  double b0=1, b1=0, b2=0, a1=0, a2=0;
  double z1L=0, z2L=0, z1R=0, z2R=0;

  inline void reset(){ z1L=z2L=z1R=z2R=0; }

  inline void setHighPass(double fs, double fc, double Q)
  {
    const double w0=2.0*M_PI*fc/fs, c=std::cos(w0), s=std::sin(w0);
    const double alpha = s/(2.0*Q), a0 = 1.0 + alpha;
    b0 =  (1.0 + c)/2.0 / a0;  b1 = -(1.0 + c) / a0;  b2 =  (1.0 + c)/2.0 / a0;
    a1 =  -2.0*c / a0;         a2 =  (1.0 - alpha) / a0;
  }
  inline void setLowPass(double fs, double fc, double Q)
  {
    const double w0=2.0*M_PI*fc/fs, c=std::cos(w0), s=std::sin(w0);
    const double alpha = s/(2.0*Q), a0 = 1.0 + alpha;
    b0 = (1.0 - c)/2.0 / a0;   b1 =  (1.0 - c) / a0;  b2 = (1.0 - c)/2.0 / a0;
    a1 = -2.0*c / a0;          a2 =  (1.0 - alpha) / a0;
  }
  inline void setPeak(double fs, double fc, double Q, double gDB)
  {
    const double A = std::pow(10.0, gDB/40.0);
    const double w0=2.0*M_PI*fc/fs, c=std::cos(w0), s=std::sin(w0);
    const double alpha = s/(2.0*Q);
    const double a0 = 1.0 + alpha/A;

    b0 = 1.0 + alpha*A;   b1 = -2.0*c;       b2 = 1.0 - alpha*A;
    a1 = -2.0*c;          a2 = 1.0 - alpha/A;

    b0/=a0; b1/=a0; b2/=a0; a1/=a0; a2/=a0;
  }
  inline void setHighShelf(double fs, double fc, double Q, double gDB)
  {
    const double A = std::pow(10.0, gDB/40.0);
    const double w0=2.0*M_PI*fc/fs, c=std::cos(w0), s=std::sin(w0);
    const double alpha = s/(2.0*Q);
    const double Ap1=A+1.0, Am1=A-1.0, twoSqrtAalpha=2.0*std::sqrt(A)*alpha;
    const double a0 = Ap1 - Am1*c + twoSqrtAalpha;

    b0 = A*(Ap1 + Am1*c + twoSqrtAalpha);
    b1 = -2.0*A*(Am1 + Ap1*c);
    b2 = A*(Ap1 + Am1*c - twoSqrtAalpha);
    a1 =  2.0*(Am1 - Ap1*c);
    a2 =  Ap1 - Am1*c - twoSqrtAalpha;

    b0/=a0; b1/=a0; b2/=a0; a1/=a0; a2/=a0;
  }

  inline float procL(float x)
  {
    const double y = b0*x + z1L;
    z1L = b1*x + z2L - a1*y;
    z2L = b2*x - a2*y;
    return (float) y;
  }
  inline float procR(float x)
  {
    const double y = b0*x + z1R;
    z1R = b1*x + z2R - a1*y;
    z2R = b2*x - a2*y;
    return (float) y;
  }
};

// Cadena principal (modos AUTO/WARM/NOISE/AIR por bitmask)
struct MicRackChain
{
  static constexpr int kMax = 8;
  Biquad st[kMax];
  int n=0;

  double lastSR=0, lastHPF=0, lastPF=0, lastPG=0, lastSF=0, lastSG=0;
  int lastMask=-1;

  void update(double fs, int mask, double hpf, double pf, double pg, double sf, double sg)
  {
    if (fs==lastSR && mask==lastMask && hpf==lastHPF && pf==lastPF && pg==lastPG && sf==lastSF && sg==lastSG)
      return;

    lastSR=fs; lastMask=mask; lastHPF=hpf; lastPF=pf; lastPG=pg; lastSF=sf; lastSG=sg;
    for(int i=0;i<kMax;i++){ st[i]=Biquad(); st[i].reset(); }
    n=0;

    auto addAUTO=[&](){
      st[n++].setHighPass (fs, hpf, 0.707);
      st[n++].setPeak     (fs, pf,  1.00, pg);
      st[n++].setHighShelf(fs, sf,  0.90, sg);
    };
    auto addWARM=[&](){
      st[n++].setLowPass  (fs, 12000.0, 0.707);
      st[n++].setHighShelf(fs, 8000.0, 1.0, -1.0);
    };
    auto addNOISE=[&](){
      st[n++].setHighPass (fs, 120.0, 0.707);
    };
    auto addAIR=[&](){
      st[n++].setHighShelf(fs, 12000.0, 0.90, +6.0);
    };

    if (mask & 0x1) addAUTO();
    if (mask & 0x2) addWARM();
    if (mask & 0x4) addNOISE();
    if (mask & 0x8) addAIR();
  }

  inline void process(float& L, float& R)
  {
    for(int i=0;i<n;i++){ L=st[i].procL(L); R=st[i].procR(R); }
  }
};

// Tilt simple controlado por Focus (low shelf + high shelf opuestos)
struct TiltEQ
{
  Biquad low, high;
  double cachedSR=0, cachedFocus=1e9;

  void update(double fs, double focusDB)
  {
    if (fs==cachedSR && focusDB==cachedFocus) return;
    cachedSR=fs; cachedFocus=focusDB;

    const double gHi = clampf((float)focusDB, -24.f, +24.f) * 0.5; // ±12 dB
    const double gLo = -gHi;
    low.setHighShelf (fs, 200.0, 0.7, gLo);   // inverso -> low shelf
    high.setHighShelf(fs, 4000.0,0.7, gHi);
  }
  inline void process(float& L, float& R)
  {
    L=low.procL(L);  R=low.procR(R);
    L=high.procL(L); R=high.procR(R);
  }
};

// Limitador sencillo
struct SimpleLimiter
{
  float envL=1.f, envR=1.f;
  inline void reset(){ envL=envR=1.f; }

  inline void process(float& L, float& R, float fs)
  {
    const float atk=std::exp(-1.f/(0.001f*fs)), rel=std::exp(-1.f/(0.050f*fs));
    const float ceil=0.98f;
    const float aL=std::fabs(L), aR=std::fabs(R);
    const float gL=(aL>ceil)?(ceil/(aL+1e-12f)):1.f;
    const float gR=(aR>ceil)?(ceil/(aR+1e-12f)):1.f;
    envL=(gL<envL)?(atk*envL+(1.f-atk)*gL):(rel*envL+(1.f-rel)*gL);
    envR=(gR<envR)?(atk*envR+(1.f-atk)*gR):(rel*envR+(1.f-rel)*gR);
    L*=envL; R*=envR;
  }
};

static MicRackChain  gChain;
static TiltEQ        gTilt;
static SimpleLimiter gLim;

// ============================= Plugin =============================
IPlugEffect::IPlugEffect(const iplug::InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1)) // kNumParams viene de tu .h
{
  // Parámetros (coinciden con IPlugEffect.h)  :contentReference[oaicite:2]{index=2}
  GetParam((int)kParamMix)->InitDouble("Mix", 100.0, 0.0, 100.0, 1.0, "%");
  GetParam((int)kParamFocus)->InitDouble("Focus", 0.0, -24.0, +24.0, 0.1, "dB");
  GetParam((int)kParamBypass)->InitBool("Bypass", false);
  GetParam((int)kParamProfile)->InitInt("Modes", 1, 0, 15); // [AIR NOISE WARM AUTO] bitmask

  GetParam((int)kParamHPFFreq)->InitDouble("HPF Freq", 80.0, 20.0, 200.0, 1.0, "Hz");
  GetParam((int)kParamPeakFreq)->InitDouble("Peak Freq", 3000.0, 500.0, 8000.0, 10.0, "Hz");
  GetParam((int)kParamPeakGain)->InitDouble("Peak Gain", 2.0, -12.0, +12.0, 0.1, "dB");
  GetParam((int)kParamHighShelfFreq)->InitDouble("HighShelf Freq", 8000.0, 2000.0, 20000.0, 10.0, "Hz");
  GetParam((int)kParamHighShelfGain)->InitDouble("HighShelf Gain", 3.0, -12.0, +12.0, 0.1, "dB");

  GetParam((int)kParamVocal)->InitBool("Vocal", false);
  GetParam((int)kParamDrum)->InitBool("Drum", false);
  GetParam((int)kParamGuitar)->InitBool("Guitar", false);
  GetParam((int)kParamBass)->InitBool("Bass", false);

#if IPLUG_EDITOR
  // GUI mínima para ver moverse MIX y FOCUS
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };
  mLayoutFunc = [&](IGraphics* g) {
    g->AttachCornerResizer(EUIResizerMode::Scale, false);
    g->AttachPanelBackground(IColor(255, 22,24,27));
    g->LoadFont("Roboto-Regular", ROBOTO_FN); // macro definida en config.h en los ejemplos  :contentReference[oaicite:3]{index=3}

    const IRECT b = g->GetBounds().GetPadded(-20);
    const IVStyle style = DEFAULT_STYLE.WithColor(kFG, IColor(255,246,196,92))
                                       .WithColor(kPR, IColor(255,55,161,155))
                                       .WithColor(kFR, IColor(180, 255,255,255));

    g->AttachControl(new IVKnobControl(b.SubRectHorizontal(2,0).GetCentredInside(90), (int)kParamMix,   "MIX",   style));
    g->AttachControl(new IVKnobControl(b.SubRectHorizontal(2,1).GetCentredInside(90), (int)kParamFocus, "FOCUS", style));
  };
#endif
}

// ======= Licencia & estado (alineado con tu .h) =======  :contentReference[oaicite:4]{index=4}
bool IPlugEffect::SerializeState(iplug::IByteChunk& chunk) const
{
  bool ok = Plugin::SerializeState(chunk);
  ok &= mLicense.Serialize(chunk);
  return ok;
}
int IPlugEffect::UnserializeState(const iplug::IByteChunk& chunk, int startPos)
{
  int pos = Plugin::UnserializeState(chunk, startPos);
  if (pos >= 0)
  {
    pos = mLicense.Unserialize(chunk, pos);
    mLicense.SetPendingSerial(mLicense.StoredSerial());
  }
  return pos;
}
bool IPlugEffect::ApplySerialFromUI(const std::string& serial, std::string& outMessage)
{
  std::string trimmed = TrimWhitespace(serial);
  mLicense.SetPendingSerial(trimmed);
  const bool ok = mLicense.TryActivate(trimmed, outMessage);
  if (auto* ui = GetUI()) ui->SetAllControlsDirty();
  return ok;
}
void IPlugEffect::UpdateLicenseForSampleRate(double sr) { mLicense.SetSampleRate(sr); }

// ======= AUTO: cálculo de objetivos, no aplica parámetros en audio =======
void IPlugEffect::AnalyzeAudioAndAdjustAuto(double rmsDB, double peakDB, double spectralCentroid)
{
  // Suavizado exponencial de métricas
  const double a = 0.85;
  mAudioRMS         = a*mAudioRMS        + (1.0-a)*rmsDB;
  mAudioPeak        = a*mAudioPeak       + (1.0-a)*peakDB;
  mSpectralCentroid = a*mSpectralCentroid+ (1.0-a)*spectralCentroid;
  mAnalysisFrames++;

  UpdateAutoParameters(); // solo calcula y guarda objetivos
}

// SOLO computa objetivos -> atomics
void IPlugEffect::UpdateAutoParameters()
{
  const int mask = GetParam((int)kParamProfile)->Int();
  const bool autoOn = (mask & 0x1) != 0;
  gAutoActive.store(autoOn, std::memory_order_relaxed);
  if (!autoOn) return;

  // Focus (más +dB si RMS bajo, menos si alto; corrige por “brillo”)
  double tFocus = 0.0;
  if      (mAudioRMS < -30.0) tFocus = +6.0;
  else if (mAudioRMS < -18.0) tFocus = +3.0;
  else if (mAudioRMS < -12.0) tFocus = +1.0;
  else                        tFocus = -2.0;

  if      (mSpectralCentroid < 1800.0) tFocus += 1.0;
  else if (mSpectralCentroid > 3500.0) tFocus -= 1.0;
  tFocus = std::clamp(tFocus, -24.0, 24.0);

  // Mix (más dry si el pico va caliente)
  double tMix = 100.0;
  if      (mAudioPeak > -1.0) tMix = 80.0;
  else if (mAudioPeak > -3.0) tMix = 85.0;
  else if (mAudioPeak > -6.0) tMix = 90.0;

  // EQ AUTO auxiliar
  double tHPF = 80.0;
  if (mSpectralCentroid < 1200.0) tHPF = 110.0;
  if (mSpectralCentroid < 700.0)  tHPF = 130.0;
  if (mSpectralCentroid < 400.0)  tHPF = 150.0;

  double tPeakF = std::clamp(mSpectralCentroid * 0.8, 800.0, 6000.0);
  double tPeakG = (mSpectralCentroid < 1800.0) ? 3.0 : 1.5;

  const double tShelfF = 8000.0;
  const double tShelfG = (mSpectralCentroid > 4000.0) ? +1.0 : +2.0;

  // Publica objetivos
  gTgtFocus .store(tFocus,  std::memory_order_relaxed);
  gTgtMix   .store(tMix,    std::memory_order_relaxed);
  gTgtHPF   .store(tHPF,    std::memory_order_relaxed);
  gTgtPeakF .store(tPeakF,  std::memory_order_relaxed);
  gTgtPeakG .store(tPeakG,  std::memory_order_relaxed);
  gTgtShelfF.store(tShelfF, std::memory_order_relaxed);
  gTgtShelfG.store(tShelfG, std::memory_order_relaxed);
}

void IPlugEffect::ApplyAutoPreset()
{
  // Reset de métricas para una convergencia limpia
  mAudioRMS = mAudioPeak = -60.0;
  mSpectralCentroid = 2000.0;
  mAnalysisFrames = 0;
  mAutoPresetApplied = true;
  UpdateAutoParameters();
}

void IPlugEffect::OnParamChange(int paramIdx)
{
  if (paramIdx == (int)kParamProfile)
  {
    const int mask = GetParam((int)kParamProfile)->Int();
    const bool autoOn = (mask & 0x1) != 0;
    if (autoOn && !mAutoPresetApplied) ApplyAutoPreset();
    if (!autoOn) mAutoPresetApplied = false;
  }
}

// ======= UI thread: aplicar objetivos y mover knobs =======
void IPlugEffect::OnIdle()
{
#if IPLUG_EDITOR
  // Si tienes un control de espectro con tag kTagPlot, lo repintas sin bloquear
  if (GetUI())
  {
    if (auto* c = GetUI()->GetControlWithTag(kTagPlot))
      c->SetDirty(false);
  }
#endif

  if (!gAutoActive.load(std::memory_order_relaxed))
    return;

  // Suavizado (20% hacia el objetivo por tick de OnIdle)
  constexpr double kA = 0.20;

  auto applyGesture = [&](int paramIdx, double target) {
    iplug::IParam* p = GetParam(paramIdx);
    const double cur = p->Value();
    const double val = cur*(1.0-kA) + target*kA;
    BeginInformHostOfParamChange(paramIdx);
    p->Set(val);
    EndInformHostOfParamChange(paramIdx);
  };

  // Estos dos quedan automatizables y mueven sus knobs
  applyGesture((int)kParamFocus, gTgtFocus.load(std::memory_order_relaxed));
  applyGesture((int)kParamMix,   gTgtMix.load(std::memory_order_relaxed));

  // Los de EQ interna se actualizan sin automatización (pero si pones knobs, también se mueven)
  auto applySilent = [&](int paramIdx, double target) {
    iplug::IParam* p = GetParam(paramIdx);
    p->Set(target);
  };
  applySilent((int)kParamHPFFreq,       gTgtHPF.load(std::memory_order_relaxed));
  applySilent((int)kParamPeakFreq,      gTgtPeakF.load(std::memory_order_relaxed));
  applySilent((int)kParamPeakGain,      gTgtPeakG.load(std::memory_order_relaxed));
  applySilent((int)kParamHighShelfFreq, gTgtShelfF.load(std::memory_order_relaxed));
  applySilent((int)kParamHighShelfGain, gTgtShelfG.load(std::memory_order_relaxed));
  
  // Forzar actualización de UI
  if (auto* ui = GetUI())
    ui->SetAllControlsDirty();
}

// ============================= DSP =============================
#if IPLUG_DSP
void IPlugEffect::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  const int nOut = NOutChansConnected();
  const int nIn  = NInChansConnected();
  const int chs  = std::min(nOut, nIn > 0 ? nIn : nOut);

  const double fs = GetSampleRate();
  const bool bypass = GetParam((int)kParamBypass)->Bool();
  const int  mask   = GetParam((int)kParamProfile)->Int();

  const double pMix   = clampf((float)GetParam((int)kParamMix)->Value(), 0.f, 100.f) * 0.01;
  const double pFocus = GetParam((int)kParamFocus)->Value();

  const double pHPF    = GetParam((int)kParamHPFFreq)->Value();
  const double pPeakF  = GetParam((int)kParamPeakFreq)->Value();
  const double pPeakG  = GetParam((int)kParamPeakGain)->Value();
  const double pShelfF = GetParam((int)kParamHighShelfFreq)->Value();
  const double pShelfG = GetParam((int)kParamHighShelfGain)->Value();

  // Preparar cadena
  gChain.update(fs, mask, pHPF, pPeakF, pPeakG, pShelfF, pShelfG);
  gTilt.update(fs, pFocus);

  // Métricas
  float peakAbs = 0.f;
  double sumSq = 0.0;
  bool clipped = false;

  // Estimador simple de “brillo”: 1-polo HP a 2 kHz
  const float hpCoef = std::exp(-2.f*(float)M_PI * 2000.f / (float)fs);
  float hpL = 0.f, hpR = 0.f;
  double hiE=0.0, allE=0.0;

  for (int s=0; s<nFrames; ++s)
  {
    float L = (chs>0)? (float)inputs[0][s] : 0.f;
    float R = (chs>1)? (float)inputs[1][s] : L;

    const float dryL=L, dryR=R;

    if (!bypass)
    {
      gChain.process(L,R);
      gTilt.process(L,R);
      gLim.process(L,R,(float)fs);
    }

    const float wetL = (float)(dryL*(1.0-pMix) + L*pMix);
    const float wetR = (float)(dryR*(1.0-pMix) + R*pMix);

    // salida
    for (int c=0; c<nOut; ++c)
      outputs[c][s] = (c==0)? wetL : (c==1? wetR : 0.f);

    // métricas
    const float aL = std::fabs(wetL), aR = std::fabs(wetR);
    peakAbs = std::max(peakAbs, std::max(aL,aR));
    sumSq  += 0.5*(wetL*wetL + wetR*wetR);
    clipped |= (aL >= 0.999f || aR >= 0.999f);

    // “brillo”
    hpL = (1.f-hpCoef)*wetL + hpCoef*hpL;
    hpR = (1.f-hpCoef)*wetR + hpCoef*hpR;
    hiE  += 0.5*(hpL*hpL + hpR*hpR);
    allE += 0.5*(wetL*wetL + wetR*wetR);
  }

  // Publicar meters
  const float rms   = (float) std::sqrt(std::max(0.0, sumSq / std::max(1, nFrames)));
  const float rmsDB = 20.f * std::log10(std::max(1e-12f, rms));
  const float pkDB  = 20.f * std::log10(std::max(1e-12f, peakAbs));
  gUIRMSDB.store(rmsDB, std::memory_order_relaxed);
  gUIPeakDB.store(pkDB, std::memory_order_relaxed);
  if (clipped) gUIClip.store(true, std::memory_order_relaxed);

  // Centroide aproximado desde la razón hi/total
  const double ratio = (allE > 0.0) ? (hiE / allE) : 0.0;
  const double centroidHz = 200.0 + 18000.0 * clampf((float)ratio, 0.f, 1.f);

  // Calcula objetivos (no toca parámetros aquí)
  AnalyzeAudioAndAdjustAuto((double)rmsDB, (double)pkDB, centroidHz);
}
#endif // IPLUG_DSP
