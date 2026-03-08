// IPlugEffect.cpp — FUTURE ONE – AUTO BINAURAL (binaural placement + 3D radar)
#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"
#include <cstring>
#include <algorithm>
#include <cmath>

using namespace iplug;
using namespace igraphics;

// ================= Helpers DSP =================

static inline float F1Clamp(float v, float lo, float hi)
{
  return (v < lo ? lo : (v > hi ? hi : v));
}

static inline float F1DbToAmp(float db)
{
  return std::pow(10.0f, db / 20.0f);
}

// Evita denormales (valores subnormales que causan "fritura")
inline float ZapDenormals(float x)
{
  return (std::fabs(x) < 1e-18f ? 0.0f : x);
}

// Soft-limiter continuo y suave: nunca supera ±1, lineal cerca de 0
inline float SoftLimit(float x)
{
  constexpr float drive = 2.0f;          // más drive = más compresión suave
  const float t = std::tanh(drive * x);
  const float norm = std::tanh(drive);   // normaliza para que ±1 -> ±1
  return t / norm;
}

// Helpers UI
static inline double Lerp(double a, double b, double t) { return a + (b - a) * t; }
static inline double Clamp01(double v) { return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); }

// ================= Auto Binaural DSP core (implementación) =================

void F1AutoBinaural::Reset(double sampleRate)
{
  mSampleRate = (sampleRate > 0.0 ? sampleRate : 44100.0);

  mEnvIn  = 0.0f;
  mEnvRef = 0.0f;

  mPan        = 0.0f;
  mWidth      = 1.0f;
  mDepth      = 0.2f;
  mPanTarget  = 0.0f;
  mWidthTarget= 1.0f;
  mDepthTarget= 0.2f;

  mLowL_z1 = mLowR_z1 = 0.0f;

  const float cutoff = 4000.0f;
  const float x = std::exp(-2.0f * 3.14159265359f * cutoff / (float) mSampleRate);
  mDepthLPAlpha = F1Clamp(1.0f - x, 0.0f, 1.0f);

  // Reset DC blocker
  mDC_x1L = mDC_y1L = 0.0f;
  mDC_x1R = mDC_y1R = 0.0f;

  // Polo del HPF de DC ≈ 20 Hz
  const double fc = 20.0;
  mDC_R = (float) std::exp(-2.0 * 3.14159265359 * fc / sampleRate);
}

void F1AutoBinaural::SetMode(int mode)
{
  mMode = (mode < 0 ? 0 : (mode > 3 ? 3 : mode));
}

void F1AutoBinaural::SetAutoState(int autoState)
{
  if (autoState < 0) autoState = 0;
  if (autoState > 2) autoState = 2;
  mAutoState = (EAutoState) autoState;
}

void F1AutoBinaural::SetReferenceSource(int refSrc)
{
  if (refSrc < 0) refSrc = 0;
  if (refSrc > 2) refSrc = 2;
  mRefSource = (EReferenceSource) refSrc;
}

void F1AutoBinaural::SetFocus(float focusNorm)
{
  mFocus = F1Clamp(focusNorm, 0.0f, 1.0f);
}

void F1AutoBinaural::SetMix(float mixNorm)
{
  mMix = F1Clamp(mixNorm, 0.0f, 1.0f);
}

void F1AutoBinaural::SetBasePan(float pan)
{
  mBasePan = F1Clamp(pan, -1.0f, 1.0f);
}

void F1AutoBinaural::SetOutputTrimDb(float db)
{
  mOutputTrimAmp = F1DbToAmp(db);
}

float F1AutoBinaural::GetPan() const   { return mPan; }
float F1AutoBinaural::GetWidth() const { return mWidth; }
float F1AutoBinaural::GetDepth() const { return mDepth; }

void F1AutoBinaural::AnalyzeEnergy(const sample* inL,
                                   const sample* inR,
                                   const sample* refL,
                                   const sample* refR,
                                   int nFrames)
{
  double accIn = 0.0;
  for (int i = 0; i < nFrames; ++i)
  {
    const float l = (float) inL[i];
    const float r = (float) inR[i];
    const float m = 0.5f * (l + r);
    accIn += (double) m * (double) m;
  }

  const float rmsIn = (nFrames > 0)
    ? std::sqrt((float) (accIn / (double) nFrames))
    : 0.0f;

  double accRef = 0.0;
  if (refL && refR)
  {
    for (int i = 0; i < nFrames; ++i)
    {
      const float l = (float) refL[i];
      const float r = (float) refR[i];
      const float m = 0.5f * (l + r);
      accRef += (double) m * (double) m;
    }
  }

  const float rmsRef = (refL && refR && nFrames > 0)
    ? std::sqrt((float) (accRef / (double) nFrames))
    : 0.0f;

  const float aFast  = 0.1f;
  const float aSlow  = 0.01f;
  const float aIn  = (rmsIn  > mEnvIn  ? aFast : aSlow);
  const float aRef = (rmsRef > mEnvRef ? aFast : aSlow);

  mEnvIn  = (1.0f - aIn)  * mEnvIn  + aIn  * rmsIn;
  mEnvRef = (1.0f - aRef) * mEnvRef + aRef * rmsRef;
}

void F1AutoBinaural::UpdateAutoTargets()
{
  float baseWidth = 1.0f;
  float baseDepth = 0.2f;

  switch (mMode)
  {
    case kModeVocal:
      baseWidth = 0.9f;
      baseDepth = 0.2f;
      break;
    case kModeDrum:
      baseWidth = 1.2f;
      baseDepth = 0.35f;
      break;
    case kModeInstrument:
      baseWidth = 1.4f;
      baseDepth = 0.45f;
      break;
    case kModeBass:
      baseWidth = 0.5f;
      baseDepth = 0.18f;
      break;
  }

  // Macro FOCUS: controla base de width/depth para cada modo
  const float widthFocus = 0.4f + 1.4f * mFocus;   // 0.4..1.8
  const float depthFocus = 0.10f + 0.60f * mFocus; // 0.10..0.70

  float width = baseWidth * widthFocus;
  float depth = baseDepth * 0.5f + depthFocus * 0.5f;

  // Dinámica AUTO (solo con la propia señal, sin referencia externa):
  // a más nivel de entrada, algo menos de profundidad y anchura;
  // cuando la señal cae, se abre un poco el campo y gana profundidad.
  const float level = F1Clamp(mEnvIn * 4.0f, 0.0f, 1.0f); // ~0..1 para -18..0 dB aprox

  const float widenAtLowLevel   = (1.0f - level) * 0.25f;  // hasta +25% de ancho cuando hay poco nivel
  const float narrowAtHighLevel = level * 0.15f;           // hasta -15% cuando está muy fuerte
  width *= (1.0f + widenAtLowLevel - narrowAtHighLevel);

  const float moreDepthWhenQuiet = (1.0f - level) * 0.25f; // cola más profunda en pasajes suaves
  const float lessDepthWhenLoud  = level * 0.20f;          // algo menos profundo cuando está fuerte
  depth += moreDepthWhenQuiet - lessDepthWhenLoud;

  float pan = mBasePan;

  mPanTarget   = F1Clamp(pan,   -1.0f,  1.0f);
  // width solo puede reducir el estéreo (no lo expande por encima de 1.0)
  mWidthTarget = F1Clamp(width,  0.2f,  1.0f);
  mDepthTarget = F1Clamp(depth,  0.0f,  1.0f);
}

void F1AutoBinaural::SmoothTargets(float s)
{
  s = F1Clamp(s, 0.0f, 1.0f);

  mPan   += s * (mPanTarget   - mPan);
  mWidth += s * (mWidthTarget - mWidth);
  mDepth += s * (mDepthTarget - mDepth);
}

void F1AutoBinaural::ApplyBinaural(const sample* inL,
                                   const sample* inR,
                                   sample* outL,
                                   sample* outR,
                                   int nFrames)
{
  const float mix = mMix;
  const float dry = 1.0f - mix;

  for (int i = 0; i < nFrames; ++i)
  {
    float L = (float) inL[i];
    float R = (float) inR[i];

    // --- Mid/Side con width ---
    const float mid0  = 0.5f * (L + R);
    float side0 = 0.5f * (L - R);

    // width nunca por encima de 1.0 para no subir el nivel
    const float width = std::min(mWidth, 1.0f);
    side0 *= width;

    L = mid0 + side0;
    R = mid0 - side0;

    // --- Pan binaural ---
    const float pan = mPan;
    const float angle = (pan + 1.0f) * 0.25f * 3.14159265359f;

    const float gL_pan = std::cos(angle);
    const float gR_pan = std::sin(angle);

    L *= gL_pan;
    R *= gR_pan;

    // --- Profundidad (filtro + atenuación) ---
    const float depthGain = 1.0f - 0.4f * mDepth;

    // LP de alta frecuencia con guarda-denormales
    mLowL_z1 += mDepthLPAlpha * (L - mLowL_z1);
    mLowR_z1 += mDepthLPAlpha * (R - mLowR_z1);
    mLowL_z1 = ZapDenormals(mLowL_z1);
    mLowR_z1 = ZapDenormals(mLowR_z1);

    const float hfMix = 1.0f - 0.7f * mDepth;

    L = hfMix * L + (1.0f - hfMix) * mLowL_z1;
    R = hfMix * R + (1.0f - hfMix) * mLowR_z1;

    L *= depthGain;
    R *= depthGain;

    const float wetL = L * mOutputTrimAmp;
    const float wetR = R * mOutputTrimAmp;

    // --- Mezcla Dry/Wet (lineal, sin saturador) ---
    float xL = (float) (dry * inL[i] + mix * wetL);
    float xR = (float) (dry * inR[i] + mix * wetR);

    // --- DC blocker (HPF 1er orden) ---
    const float yL = (xL - mDC_x1L) + mDC_R * mDC_y1L;
    const float yR = (xR - mDC_x1R) + mDC_R * mDC_y1R;

    mDC_x1L = xL;  mDC_y1L = ZapDenormals(yL);
    mDC_x1R = xR;  mDC_y1R = ZapDenormals(yR);

    // Seguridad final
    const sample outLs = (sample) F1Clamp(mDC_y1L, -1.0f, 1.0f);
    const sample outRs = (sample) F1Clamp(mDC_y1R, -1.0f, 1.0f);

    outL[i] = outLs;
    outR[i] = outRs;
  }
}

void F1AutoBinaural::ProcessBlock(const sample* inL,
                                  const sample* inR,
                                  const sample* refL,
                                  const sample* refR,
                                  sample* outL,
                                  sample* outR,
                                  int nFrames)
{
  if (!inL || !outL || !outR || nFrames <= 0)
    return;

  const bool monoIn = (inR == nullptr);

  AnalyzeEnergy(inL, (monoIn ? inL : inR), refL, refR, nFrames);

  if (mAutoState == kAutoOn)
    UpdateAutoTargets();

  SmoothTargets(0.05f); // smoothing de bloque

  ApplyBinaural(inL, (monoIn ? inL : inR), outL, outR, nFrames);
}

// ================== Bridge DSP -> UI (Auto Binaural) ================== //
std::atomic<float> gUIBinPan   { 0.0f };  // -1..1
std::atomic<float> gUIBinDepth { 0.2f };  // 0..1
std::atomic<float> gUIBinWidth { 1.0f };  // ~0.2..2.0

// ================== Control: F1BinauralRadarControl ================== //
//  Radar 3D detallado para FUTURE ONE – AUTO BINAURAL
//  Usa gUIBinPan / gUIBinDepth / gUIBinWidth (publicados por el DSP)
class F1BinauralRadarControl : public IControl
{
public:
  F1BinauralRadarControl(const IRECT& bounds)
  : IControl(bounds)
  {
    SetIgnoreMouse(true); // solo display, no clics
  }

  void Draw(IGraphics& g) override
  {
    IRECT r = GetRECT().GetPadded(-6.0f);
    const float cx  = r.MW();
    const float cy  = r.MH();
    const float rad = std::min(r.W(), r.H()) * 0.5f - 4.0f;

    // Colores estilo Future One
    const IColor gridLine   (255, 210, 210, 210);   // círculos + ejes
    const IColor stageLine  (255, 215, 215, 215);   // elipse escenario
    const IColor fieldFill  (60,  255, 193,  72);   // nube amarilla suave
    const IColor fieldEdge  (90,  255, 193,  72);
    const IColor srcFill    (255, 255, 191,  76);   // punto fuente
    const IColor srcOutline (255, 200, 140,  60);
    const IColor textCol    (255, 120,120,120);

    const float kPI = 3.14159265359f;

    // ---------- RADAR BASE (círculos + ejes) ----------

    // círculos concéntricos (near/mid/far)
    g.DrawCircle(gridLine, cx, cy, rad,          nullptr, 1.0f);
    g.DrawCircle(gridLine, cx, cy, rad * 0.66f,  nullptr, 1.0f);
    g.DrawCircle(gridLine, cx, cy, rad * 0.36f,  nullptr, 1.0f);

    // ejes vertical / horizontal
    g.DrawLine(gridLine, cx - rad, cy, cx + rad, cy, nullptr, 1.0f);
    g.DrawLine(gridLine, cx, cy - rad, cx, cy + rad, nullptr, 1.0f);

    // ---------- ESCENARIO (elipse horizontal) ----------

    const float stageHalfW = rad * 0.90f;   // ancho del escenario
    const float stageHalfH = rad * 0.22f;   // altura del escenario

    IRECT stageRect(cx - stageHalfW, cy - stageHalfH,
                    cx + stageHalfW, cy + stageHalfH);

    g.DrawEllipse(stageLine, stageRect, nullptr, 1.0f);

    // ---------- LEER ESTADO DEL DSP ----------

    float pan   = gUIBinPan.load(std::memory_order_relaxed);   // -1..1
    float depth = gUIBinDepth.load(std::memory_order_relaxed); // 0..1
    float width = gUIBinWidth.load(std::memory_order_relaxed); // ~0.2..2.0

    pan   = F1Clamp(pan,   -1.0f,  1.0f);
    depth = F1Clamp(depth,  0.0f,  1.0f);
    width = F1Clamp(width,  0.2f,  2.0f);

    // ---------- POSICIÓN 3D (radio + ángulo) ----------

    const float innerR = rad * 0.30f;   // “near”
    const float outerR = rad * 0.95f;   // “far”
    const float rr     = innerR + depth * (outerR - innerR);

    const float maxDeg = 60.0f;                     // -60..+60 º
    const float angRad = (pan * maxDeg) * (kPI/180.0f);

    const float sx = cx + std::cos(angRad) * rr;    // punto fuente
    const float sy = cy - std::sin(angRad) * rr;

    // ---------- NUBE DE ANCHURA (campo estéreo) ----------

    // width normalizado 0..1
    float wNorm = (width - 0.2f) / 1.8f;
    wNorm = F1Clamp(wNorm, 0.0f, 1.0f);

    // elipse “nube” centrada
    const float energyHalfW = stageHalfW * (0.10f + 0.90f * wNorm);
    const float energyHalfH = stageHalfH * 0.65f;

    IRECT energyRect(cx - energyHalfW, cy - energyHalfH,
                     cx + energyHalfW, cy + energyHalfH);

    g.FillEllipse(fieldFill, energyRect);
    g.DrawEllipse(fieldEdge, energyRect, nullptr, 1.0f);

    // “haz” desde el centro hacia la fuente en el plano horizontal
    float beamLeft  = cx - energyHalfW * 0.35f;
    float beamRight = sx;
    if (beamRight < beamLeft)
      std::swap(beamRight, beamLeft);

    IRECT beamRect(beamLeft,
                   cy - energyHalfH * 0.80f,
                   beamRight,
                   cy + energyHalfH * 0.80f);

    g.FillEllipse(fieldFill, beamRect);

    // ---------- PUNTO FUENTE ----------

    const float dotR = 9.0f;
    g.FillCircle(srcFill,    sx, sy, dotR);
    g.DrawCircle(srcOutline, sx, sy, dotR, nullptr, 1.5f);

    // ---------- ETIQUETA ----------

    IText t(10.0f, textCol, "Roboto-Regular", EAlign::Center);
    g.DrawText(t, "3D FIELD", r.GetVShifted(r.H() * 0.30f));
  }
};

// ================= AUTO pill control (OFF / ON / LOCKED) ================== //

class F1AutoButtonControl : public IControl
{
public:
  F1AutoButtonControl(const IRECT& bounds, int paramIdx, const IText& text)
  : IControl(bounds, paramIdx), mText(text)
  {
  }

  void Draw(IGraphics& g) override
  {
    IRECT r = GetRECT().GetPadded(-1.5f);
    const float radius = r.H() * 0.5f;

    int state = 0;
    if (GetParam())
      state = GetParam()->Int(); // 0=Off, 1=On, 2=Locked

    IColor fill   (255, 245,245,245);
    IColor border (255, 215,215,215);
    IColor txtCol (255, 100,100,100);

    if (state == 1 || state == 2) // ON o LOCKED
    {
      fill   = IColor(255, 255,196, 90);
      border = IColor(255, 230,165, 70);
      txtCol = IColor(255,  60, 50, 30);
    }

    g.FillRoundRect(fill,   r, radius);
    g.DrawRoundRect(border, r, radius, nullptr, 1.5f);

    IRECT tr = r.GetPadded(-4.f);
    IText t = mText;
    t.mFGColor = txtCol;
    g.DrawText(t, "AUTO", tr);

    // Candado cuando está LOCKED
    if (state == 2)
    {
      const float lockW = r.W() * 0.13f;
      const float lockH = r.H() * 0.32f;
      IRECT lockR(r.R - lockW - 10.f,
                  r.MH() - lockH * 0.5f,
                  r.R - 10.f,
                  r.MH() + lockH * 0.5f);

      IColor lockCol(255, 120, 90, 50);
      g.FillRoundRect(lockCol, lockR, 3.f);

      float cx = lockR.MW();
      float cy = lockR.T - 3.f + lockH * 0.2f;
      float rad = lockH * 0.4f;

      // Arco simple para simular la parte superior del candado
      g.DrawArc(lockCol, cx, cy, rad,
                210.f, 330.f, nullptr, 1.4f);
    }
  }

  void OnMouseDown(float, float, const IMouseMod&) override
  {
    if (IParam* p = GetDelegate()->GetParam(GetParamIdx()))
    {
      int state = p->Int();
      state = (state + 1) % 3; // Off → On → Locked → Off

      GetDelegate()->SendParameterValueFromUI(GetParamIdx(), p->ToNormalized((double) state));
      SetDirty(false);
    }
  }

private:
  IText mText;
};

// ============================ Plugin ============================
IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  // ================== PARÁMETROS ================== //
  GetParam(kParamFocus)->InitDouble("Focus", 50.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamMix)->InitDouble("Mix", 100.0, 0.0, 100.0, 0.1, "%");

  // Pan se guarda 0..100 pero se remapea internamente a -1..1
  GetParam(kParamPan)->InitDouble("Pan", 50.0, 0.0, 100.0, 0.1, "%");

  GetParam(kParamMode)->InitEnum("Mode", 0,
    { "Vocal", "Drum", "Instrument", "Bass" });

  GetParam(kParamAutoState)->InitEnum("Auto", 1,
    { "Off", "On", "Locked" });

  // Trim de salida por defecto a -3 dB para evitar clipping al insertar el plugin
  GetParam(kParamOutputTrim)->InitDouble("Output Trim", -3.0, -12.0, 12.0, 0.1, "dB");

  // Bypass global del efecto (control propio del plugin)
  GetParam(kParamBypass)->InitBool("Bypass", false);

#if IPLUG_EDITOR
  // ================== GRAFICOS ================== //
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* g) {
    using namespace igraphics;

    // Cargar la fuente Roboto una sola vez para toda la UI
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
    g->LoadFont("Roboto-Bold",     ROBOTO_FN);
    g->LoadFont("Roboto-Medium",   ROBOTO_FN);

    const IRECT b = g->GetBounds();

    // ---------------- FONDO GENERAL ----------------
    // Base crema cálida + barra superior clara + viñeteado lateral suave
    g->AttachPanelBackground(IColor(255, 245, 240, 235)); // base
    IRECT topBar = b.GetFromTop(b.H() * 0.42f);
    g->AttachControl(new IPanelControl(topBar,
      IColor(40, 255, 255, 255))); // luz superior sutil

    // Viñeta lateral muy suave para centrar la vista en el radar/knobs
    IRECT vignetteL = b.GetFromLeft(36.f);
    IRECT vignetteR = b.GetFromRight(36.f);
    g->AttachControl(new IPanelControl(vignetteL, IColor(18, 0, 0, 0)));
    g->AttachControl(new IPanelControl(vignetteR, IColor(18, 0, 0, 0)));

    g->EnableMouseOver(true);
    g->EnableTooltips(true);
    const float margin = 26.f;

    // Tipos de texto (cabecera ajustada para no cortarse)
    IText headerText(20.f, IColor(255, 35,35,35),  "Roboto-Bold",    EAlign::Center);
    IText subText   (11.f, IColor(255,110,110,110),"Roboto-Regular", EAlign::Center);
    IText labelText (33.f, IColor(255, 90,90,90),  "Roboto-Regular", EAlign::Center);
    IText modeText  (36.f, IColor(255,100,100,100),"Roboto-Medium",  EAlign::Center);

    // Estilo knobs (disco gris + aro ámbar, con centro ligeramente hundido)
    IVStyle knobStyle = DEFAULT_STYLE
      .WithRoundness(0.6f)
      .WithDrawShadows(true)
      .WithShowLabel(true)
      .WithShowValue(false)
      .WithLabelText(labelText)
      .WithColor(EVColor::kBG, IColor(0, 0, 0, 0))                 // sin panel propio
      .WithColor(EVColor::kFR, IColor(255, 32, 32, 32))            // borde del knob
      .WithColor(EVColor::kX1, IColor(255, 255, 196, 96))          // aro ámbar
      .WithColor(EVColor::kX2, IColor(255, 230, 230, 230))         // cara del knob
      .WithColor(EVColor::kPR, IColor(255, 255, 218,145));         // highlight un poco más cálido

    // Estilo para pills (AUTO / MODE) con look "chip" moderno
    IVStyle pillStyle = DEFAULT_STYLE
      .WithRoundness(1.0f)
      .WithDrawShadows(true)
      .WithShowLabel(false)
      .WithShowValue(true)
      .WithValueText(labelText)
      .WithColor(EVColor::kBG, IColor(255, 248,248,248))           // pill gris muy claro
      .WithColor(EVColor::kFR, IColor(0,0,0,0))
      .WithColor(EVColor::kSH, IColor(35,0,0,0))                   // sombra suave
      .WithColor(EVColor::kPR, IColor(255, 255,188, 88))           // relleno activo algo más intenso
      .WithColor(EVColor::kHL, IColor(0,0,0,0));

    // Estilo modos (pills inferiores, un poco más "flat" y compactos)
    IVStyle modeStyle = pillStyle
      .WithShowLabel(true)              // usamos label
      .WithShowValue(false)             // ignoramos el value
      .WithLabelText(modeText)          // estilo específico para modos
      .WithColor(EVColor::kBG, IColor(255, 236,236,236))
      .WithColor(EVColor::kPR, IColor(255, 255,190, 92));

    // Estilo para pill BYPASS (mismo look que modos, pero usando labelText)
    IVStyle bypassStyle = modeStyle
      .WithShowLabel(true)
      .WithShowValue(false)
      .WithLabelText(labelText);

    // ---------------- CABECERA ----------------
    IRECT headerRect(b.L + margin + 10.f,
                     b.T + margin,
                     b.R - margin - 10.f,
                     b.T + margin + 28.f);

    g->AttachControl(new ITextControl(headerRect,
      "FUTURE ONE – AUTO BINAURAL",
      headerText));

    IRECT subRect(headerRect.L,
                  headerRect.B + 4.f,
                  headerRect.R,
                  headerRect.B + 24.f);

    g->AttachControl(new ITextControl(subRect,
      "Auto 3D placement with binaural depth and smart width.",
      subText));

    // ---------------- RADAR 3D ----------------
    const float radarTop    = subRect.B + 6.f;
    const float radarHeight = 140.f; // más alto = espectro más grande

    IRECT radarRect(b.L + margin + 50.f,
                    radarTop,
                    b.R - margin - 50.f,
                    radarTop + radarHeight);

    g->AttachControl(new F1BinauralRadarControl(radarRect));

    // ---------------- AUTO pill centrado ----------------
    const float pillRowTop    = radarRect.B + 18.f;
    const float pillRowHeight = 34.f;
    const float pillWidth     = 150.f;

    IRECT autoRect(b.MW() - pillWidth * 0.5f,
                   pillRowTop,
                   b.MW() + pillWidth * 0.5f,
                   pillRowTop + pillRowHeight);

    IText autoText(33.f, IColor(255, 90, 90, 90), "Roboto-Regular", EAlign::Center); // 3x tamaño
    g->AttachControl(new F1AutoButtonControl(autoRect, kParamAutoState, autoText));

    // ---------------- TARJETA DE KNOBS ----------------
    const float knobsTop    = pillRowTop + pillRowHeight + 26.f;
    const float knobsHeight = 180.f;

    IRECT cardRect(b.L + margin,
                   knobsTop,
                   b.R - margin,
                   knobsTop + knobsHeight);

    // sombra + tarjeta blanca con bordes ligeramente redondeados
    IRECT cardShadow = cardRect.GetPadded(-3.f);
    g->AttachControl(new IPanelControl(cardShadow,
      IColor(32, 0, 0, 0)));
    g->AttachControl(new IPanelControl(cardRect,
      IColor(255, 253,253,253)));

    const float cx = cardRect.MW();

    IRECT focusRect(cx - 80.f,
                    cardRect.T + 24.f,
                    cx + 80.f,
                    cardRect.B - 26.f);

    IRECT mixRect(cardRect.L + 40.f,
                  cardRect.T + 36.f,
                  cardRect.L + 40.f + 120.f,
                  cardRect.B - 40.f);

    IRECT outRect(cardRect.R - 40.f - 120.f,
                  cardRect.T + 36.f,
                  cardRect.R - 40.f,
                  cardRect.B - 40.f);

    // MIX
    g->AttachControl(new IVKnobControl(mixRect, kParamMix, "MIX",
                                       knobStyle));

    // FOCUS (central grande)
    g->AttachControl(new IVKnobControl(focusRect, kParamFocus, "FOCUS",
                                       knobStyle));

    // OUTPUT
    g->AttachControl(new IVKnobControl(outRect, kParamOutputTrim, "OUTPUT",
                                       knobStyle));

    // ---------------- MODO (VOCAL / DRUM / INSTR / BASS) ----------------
    const float modesTop    = cardRect.B + 26.f;
    const float modesHeight = 38.f;

    IRECT modesRect(b.L + margin,
                    modesTop,
                    b.R - margin,
                    modesTop + modesHeight);

    // Etiquetas EXACTAS del mockup
    std::vector<const char*> modeLabels = { "VOCAL", "DRUM", "INSTR", "BASS" };

    g->AttachControl(new IVTabSwitchControl(modesRect,
                                            kParamMode,
                                            modeLabels,
                                            "",
                                            modeStyle));

    IRECT modeLabelRect(modesRect.L,
                        modesRect.B + 6.f,
                        modesRect.R,
                        modesRect.B + 22.f);

    g->AttachControl(new ITextControl(modeLabelRect, "MODE", labelText));

    // ---------------- BYPASS pill en esquina inferior derecha ----------------
    const float bypassW = 90.f;
    const float bypassH = 26.f;

    IRECT bypassRect(b.R - margin - bypassW,
                     modesRect.B + 10.f,
                     b.R - margin,
                     modesRect.B + 10.f + bypassH);

    g->AttachControl(new IVSwitchControl(bypassRect,
                                         kParamBypass,
                                         "BYPASS",
                                         bypassStyle));
  };
#endif
}

void IPlugEffect::OnReset()
{
  mBinaural.Reset(GetSampleRate());
}

void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int nInChans  = NInChansConnected();
  const int nOutChans = NOutChansConnected();

  if (nInChans <= 0 || nOutChans <= 0)
    return;

  // BYPASS duro: copia directa in->out y salimos
  // Responde tanto al bypass interno (pill) como al bypass del host
  const bool bypass = GetBypassed() || GetParam(kParamBypass)->Bool();
  if (bypass)
  {
    const int nChans = nOutChans;
    for (int c = 0; c < nChans; ++c)
    {
      if (inputs[c] && outputs[c])
        std::memcpy(outputs[c], inputs[c], sizeof(sample) * nFrames);
    }
    // Radar neutro en bypass (ligeramente "near")
    gUIBinPan.store(0.0f,  std::memory_order_relaxed);
    gUIBinDepth.store(0.2f, std::memory_order_relaxed);
    gUIBinWidth.store(1.0f, std::memory_order_relaxed);
    return;
  }

  sample* inL  = inputs[0];
  sample* inR  = (nInChans > 1 ? inputs[1] : nullptr);
  sample* outL = outputs[0];
  sample* outR = (nOutChans > 1 ? outputs[1] : outL);

  // ----- Leer parámetros -----
  const float focusNorm = (float) (GetParam(kParamFocus)->Value() / 100.0); // 0..1
  const float mixNorm   = (float) (GetParam(kParamMix)->Value()   / 100.0); // 0..1

  const float panNorm   = (float) (GetParam(kParamPan)->Value() / 100.0);   // 0..1
  const float basePan   = panNorm * 2.0f - 1.0f;                            // -1..1

  const int   mode      = GetParam(kParamMode)->Int();
  const int   autoState = GetParam(kParamAutoState)->Int();
  const float trimDb    = (float) GetParam(kParamOutputTrim)->Value();

  mBinaural.SetFocus(focusNorm);
  mBinaural.SetMix(mixNorm);
  mBinaural.SetBasePan(basePan);
  mBinaural.SetMode(mode);
  mBinaural.SetAutoState(autoState);
  mBinaural.SetOutputTrimDb(trimDb);

  // Reference siempre OFF (no hay parámetro en la UI)
  mBinaural.SetReferenceSource(F1AutoBinaural::kRefOff);

  // No usamos sidechain ni mezcla de referencia
  const sample* refL = nullptr;
  const sample* refR = nullptr;

  // Procesar audio
  mBinaural.ProcessBlock(inL, inR, refL, refR, outL, outR, nFrames);

  // Actualizar radar de la UI
  gUIBinPan.store(mBinaural.GetPan(),     std::memory_order_relaxed);
  gUIBinDepth.store(mBinaural.GetDepth(), std::memory_order_relaxed);
  gUIBinWidth.store(mBinaural.GetWidth(), std::memory_order_relaxed);
}

void IPlugEffect::OnIdle()
{
  Plugin::OnIdle();

  const int autoState = GetParam(kParamAutoState)->Int(); // Off/On/Locked
  if (autoState != F1AutoBinaural::kAutoOn)
    return; // solo mover knobs cuando AUTO=On

  // --------- PAN: objetivo a partir del core (-1..+1 -> 0..1) ----------
  const double panTargetNorm = Clamp01(0.5 * (double(gUIBinPan.load(std::memory_order_relaxed)) + 1.0));
  const double panNow = GetParam(kParamPan)->GetNormalized();
  const double panNext = Lerp(panNow, panTargetNorm, 0.20); // suavizado UI

  if (std::abs(panNext - panNow) > 1e-4)
  {
    // panNext está normalizado 0..1
    SendParameterValueFromDelegate(kParamPan, panNext, true);
  }

  // --------- FOCUS: aproximado a partir de width ----------
  const double w = std::clamp(double(gUIBinWidth.load(std::memory_order_relaxed)), 0.2, 1.4);
  const double focusTarget = Clamp01((w - 0.2) / (1.4 - 0.2)); // 0..1
  const double focusNow = GetParam(kParamFocus)->GetNormalized();
  const double focusNext = Lerp(focusNow, focusTarget, 0.15);   // un pelín más suave

  if (std::abs(focusNext - focusNow) > 1e-4)
  {
    // focusNext está normalizado 0..1
    SendParameterValueFromDelegate(kParamFocus, focusNext, true);
  }
}
