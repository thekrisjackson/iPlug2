// ===================== IPlugEffect.cpp (SKIA build)
// Look “Studio-White” + pulidos Future One
// Desplazamientos:
// • Espectro+Medidor: subir 25 px
// • AUTO + KNOBS + ROOMS/BYPASS: subir 35 px
// • Modo (VOCAL/DRUM/INSTRUMENT/BASS): bajar 10 px extra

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
#include <sstream>
#include <iostream>

#ifdef OS_WIN
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "shell32.lib")
#else
#include <cstdlib>
#endif

using namespace iplug;

static inline float Clip01 (float x){ return std::max(0.f, std::min(1.f, x)); }
static constexpr float kPI = 3.14159265358979323846f;
static inline std::string Trim(const std::string& text)
{
  size_t start = 0;
  size_t end = text.size();
  while (start < end && std::isspace(static_cast<unsigned char>(text[start])))
    ++start;
  while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])))
    --end;
  return text.substr(start, end - start);
}

// --------- Design tokens ----------
namespace UX {
  // Colores
  static const igraphics::IColor AmberL (255, 0xFF,0xC5,0x3D); // #FFC53D
  static const igraphics::IColor AmberD (255, 0xE6,0xA8,0x00); // #E6A800
  static const igraphics::IColor Graphite   (255, 0x2B,0x2F,0x36); // #2B2F36
  static const igraphics::IColor VisorBG    (255, 0x1F,0x23,0x2A); // #1F232A
  static const igraphics::IColor GridDark   (255, 0x2E,0x34,0x40); // #2E3440
  static const igraphics::IColor GridDarker (255, 0x2A,0x2F,0x3A); // #2A2F3A
  static const igraphics::IColor GreyLight  (255, 0xEB,0xEE,0xF3); // #EBEEF3
  static const igraphics::IColor TextBlack  (255, 0x11,0x11,0x11); // #111
  static const igraphics::IColor TextDark   (255, 0x22,0x22,0x22); // #222
  static const igraphics::IColor TextLight  (255, 0xE6,0xE6,0xE6); // #E6E6E6
  static const igraphics::IColor HaloWhite12( 30, 255,255,255);     // 12% halo

  // Radios
  static constexpr float R_PANEL  = 18.f;
  static constexpr float R_PILL   = 16.f;
  static constexpr float R_METER  = 12.f;
  static constexpr float R_BAR    = 6.f;

  // Espaciado
  static constexpr float M_PANEL  = 16.f;
  static constexpr float GAP_AROUND_SPECT = 32.f;
  static constexpr float GAP_ROWS = 24.f;
  static constexpr float GAP_BETWEEN_CTRL = 16.f;
}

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

// ====== AUTO / debounce + sincronización UI/DSP ======
static std::atomic<float> gAutoRMS { 0.0f };
static int                gAutoIdleTick = 0;
static int   sAutoCooldownTicks = 0;
static const int kAutoCooldownTicks = 24;
static int   sStableProfile = -1, sStableProfileCount = 0;
static int   sStableRoom    = -1, sStableRoomCount    = 0;
static const int kStableNeeded = 3;

// ====== Visual meter shared vars
static std::atomic<float> gVisPeakLin { 0.0f };
static std::atomic<float> gVisRmsLin  { 0.0f };
static std::atomic<bool>  gVisClip    { false };
static constexpr int      kTagMeter   = 2001;

namespace ig = igraphics;

// -------------------- FlatPointerKnob --------------------
struct FlatKnobStyle {
  ig::IColor rim=ig::IColor(255,10,12,14),
             faceTop=ig::IColor(255,64,68,72),
             faceBot=ig::IColor(255,32,34,38),
             mark=UX::AmberL;
  float faceFrac=0.94f, markThk=4.0f, innerFrac=0.24f, outerFrac=0.965f;
};

class FlatPointerKnob final: public ig::IKnobControlBase
{
public:
  FlatPointerKnob(const ig::IRECT& b, int paramIdx,
                  float startDeg=-225.f, float endDeg=45.f,
                  const FlatKnobStyle& st={})
  : ig::IKnobControlBase(b, paramIdx), mStart(startDeg), mEnd(endDeg), mSt(st)
  {
    SetGearing(4.0);
    mDisablePrompt = true;
  }

  void Draw(ig::IGraphics& g) override
  {
    const float r=std::min(mRECT.W(),mRECT.H())*0.5f, cx=mRECT.MW(), cy=mRECT.MH();
    g.FillCircle(mSt.rim,cx,cy,r);

    ig::IPattern face=ig::IPattern::CreateLinearGradient(cx,cy-r*mSt.faceFrac,cx,cy+r*mSt.faceFrac);
    face.AddStop(mSt.faceTop,0.0f); face.AddStop(mSt.faceBot,1.0f);
    g.PathClear(); g.PathCircle(cx,cy,r*mSt.faceFrac); g.PathFill(face);

    const float ang = (mStart * kPI/180.f) + (float)GetValue()*((mEnd-mStart) * kPI/180.f);
    const float r1=r*mSt.innerFrac, r2=r*mSt.outerFrac;

    ig::IStrokeOptions so; so.mCapOption=ig::ELineCap::Round;
    // Halo
    g.PathClear(); g.PathMoveTo(cx+r1*std::cos(ang), cy+r1*std::sin(ang));
    g.PathLineTo(cx+r2*std::cos(ang), cy+r2*std::sin(ang));
    g.PathStroke(UX::HaloWhite12, mSt.markThk+1.0f, so, nullptr);
    // Track
    g.PathClear(); g.PathMoveTo(cx+r1*std::cos(ang), cy+r1*std::sin(ang));
    g.PathLineTo(cx+r2*std::cos(ang), cy+r2*std::sin(ang));
    g.PathStroke(mSt.mark, mSt.markThk, so, nullptr);
    // Punto final
    const float px = cx + r2*std::cos(ang);
    const float py = cy + r2*std::sin(ang);
    g.FillCircle(ig::IColor(255,255,255,255), px, py, 2.0f);

    g.PathClear(); g.PathCircle(cx,cy,r*mSt.faceFrac);
    g.PathStroke(ig::IColor(50,0,0,0), r*0.02f);
  }

private:
  float mStart, mEnd;
  FlatKnobStyle mSt;
};

// -------------------- Medidor 0…−60 dB --------------------
class PostMeterControl final: public ig::IControl
{
public:
  struct MeterStyle
  {
    float dBMin=-60.f, dBMax=0.f;
    ig::IColor body=ig::IColor(255,31,35,42), frame=ig::IColor(200,18,20,23), scale=ig::IColor(160,200,200,200);
    ig::IColor barFill=UX::AmberL, barLine=UX::AmberL, rmsLine=ig::IColor(190,220,220,230);
    ig::IColor badgeBG=ig::IColor(220,30,30,30), badgeOK=UX::AmberL, badgeOV=ig::IColor(255,230,64,64);
  };

  PostMeterControl(const ig::IRECT& r, const MeterStyle& st={}, float scaleGutter=34.f)
  : ig::IControl(r), mST(st), mGutter(scaleGutter) { Layout(); SetDirty(false); }

  void SetPeakRMS(float pkDB, float rmsDB, bool clip=false)
  {
    mDispPeak = ClampDB(pkDB);
    mDispRMS  = ClampDB(rmsDB);
    if(clip) mClipTimer = 1.f;
    SetDirty(false);
  }
  void DecayClip(float dt){ mClipTimer = std::max(0.f, mClipTimer-dt); }

  void Draw(ig::IGraphics& g) override
  {
    g.FillRoundRect(ig::IColor(255,23,25,28), mRECT, UX::R_METER);
    g.PathRoundRect(mRECT, UX::R_METER); g.PathStroke(ig::IColor(160,0,0,0), 1.2f);
    g.FillRoundRect(mST.body, mBody, UX::R_METER-2.f);

    for(float dB : mTicks){
      const float y=DBToY(dB);
      const bool heavy = (std::fmod(std::fabs(dB), 24.f) < 1e-3f);
      g.DrawLine(ig::IColor(heavy?160:110,210,210,210), mScale.L+6.f, y, mScale.R-6.f, y, nullptr, heavy?1.2f:0.9f);
      char buf[8]; std::snprintf(buf,sizeof(buf),  "%.0f", (double)dB);
      // Centradas en todo el gutter para evitar recortes
      g.DrawText(ig::IText(9, ig::IColor(200,205,205,205), "Roboto-Regular", ig::EAlign::Center, ig::EVAlign::Middle),
                 buf, ig::IRECT(mScale.L, y-8.f, mScale.R, y+8.f));
    }

    g.DrawText(
      ig::IText(9, ig::IColor(220,220,220,220), "Roboto-Regular", ig::EAlign::Near, ig::EVAlign::Top),
      "PK",
      ig::IRECT(mBody.L+4.f, mBody.T-1.f, mBody.L+24.f, mBody.T+13.f)
    );

    const float yPk = DBToY(mDispPeak);
    g.FillRoundRect(ig::IColor(40, mST.barFill.R, mST.barFill.G, mST.barFill.B), mBar, UX::R_BAR);
    g.FillRoundRect(mST.barFill, ig::IRECT(mBar.L, yPk, mBar.R, mBar.B), UX::R_BAR);
    g.PathRoundRect(mBar.GetPadded(-0.8f), UX::R_BAR-1.f);
    g.PathStroke(ig::IColor(110, 90, 95, 105), 0.9f);

    // Thumb/burbuja de nivel ELIMINADO
    /*
    const float thumbW = std::max(16.f, mBar.W() - 12.f);
    const float thumbH = 8.f;
    const float cx     = mBar.MW();
    ig::IRECT thumb(cx - thumbW*0.5f, yPk - thumbH*0.5f, cx + thumbW*0.5f, yPk + thumbH*0.5f);
    ig::IRECT sh = thumb; sh.T += 1.5f; sh.B += 1.5f;
    g.FillRoundRect(ig::IColor(120, 0, 0, 0), sh, 2.5f);
    g.FillRoundRect(UX::AmberL, thumb, 2.5f);
    g.PathRoundRect(thumb, 2.5f); g.PathStroke(ig::IColor(220,80,80,80), 1.0f);
    */

    const float yRMS=DBToY(mDispRMS);
    g.DrawLine(mST.rmsLine, mBar.L+2.f, yRMS, mBar.R-2.f, yRMS, nullptr, 1.0f);

    // Badge PK (burbuja con "-28.9 dB") ELIMINADO
    /*
    char nbuf[16]; std::snprintf(nbuf,sizeof(nbuf), "%.1f dB", mDispPeak);
    ig::IColor ncol = (mDispPeak>0.f) ? mST.badgeOV : mST.badgeOK;
    const float badgeCx = mBody.R - 44.f + 18.f;
    const float badgeW  = 112.f;
    ig::IRECT nb(badgeCx - badgeW*0.5f, mBody.T-4.f, badgeCx + badgeW*0.5f, mBody.T+14.f);
    g.FillRoundRect(mST.badgeBG, nb, 3.5f);
    g.DrawText(ig::IText(10, ncol, "Roboto-Regular", ig::EAlign::Center, ig::EVAlign::Middle), nbuf, nb);
    */

    // Puntito de clip encima del medidor ELIMINADO
    /*
    if(mClipTimer>0.f)
      g.FillCircle(ig::IColor(230,255,90,90), mBody.MW(), mBody.T-18.f, 4.0f);
    */
  }

  void OnResize() override  { Layout(); }
  void OnRescale() override { Layout(); }

private:
  MeterStyle mST;
  float mGutter=34.f;
  ig::IRECT mBody, mScale, mBar;
  std::array<float,6> mTicks{ {0,-12,-24,-36,-48,-60} };
  float mDispPeak=-60.f, mDispRMS=-60.f, mClipTimer=0.f;

  void Layout()
  {
    mBody = mRECT.GetPadded(-8.f);
    mScale = ig::IRECT(std::min(mBody.R + mGutter, mRECT.R - 6.f), mBody.T, mRECT.R-6.f, mBody.B);
    const float barW = 20.f;
    mBar = ig::IRECT(mBody.L + 10.f, mBody.T + 8.f, mBody.L + 10.f + barW, mBody.B - 8.f);
  }

  inline float ClampDB(float dB) const { return std::max(mST.dBMin, std::min(mST.dBMax, dB)); }
  inline float DBToY(float dB) const
  {
    dB = ClampDB(dB);
    const float t=(dB - mST.dBMin)/(mST.dBMax - mST.dBMin);
    return mBody.B - (mBody.B - mBody.T)*t;
  }
};

// -------------------- Botones ON/OFF --------------------
static void DrawPillON(ig::IGraphics& g, const ig::IRECT& b, const char* label, float fontSize)
{
  ig::IPattern base = ig::IPattern::CreateLinearGradient(b.MW(), b.T, b.MW(), b.B);
  base.AddStop(UX::AmberL, 0.0f); base.AddStop(UX::AmberD, 1.0f);
  g.PathClear(); g.PathRoundRect(b, UX::R_PILL); g.PathFill(base);
  g.PathClear(); g.PathRoundRect(b, UX::R_PILL); g.PathStroke(ig::IColor(80,0,0,0), 1.0f);
  g.DrawText(ig::IText((int)fontSize, UX::TextBlack, nullptr, ig::EAlign::Center, ig::EVAlign::Middle), label, b);
}
static void DrawPillOFF(ig::IGraphics& g, const ig::IRECT& b, const char* label, float fontSize, bool greyGraphite=false)
{
  const ig::IColor bg = greyGraphite ? UX::Graphite : UX::GreyLight;
  const ig::IColor tx = greyGraphite ? UX::TextLight : UX::TextDark;

  g.FillRoundRect(bg, b, UX::R_PILL);
  if(!greyGraphite){
    g.PathClear(); g.PathRoundRect(b, UX::R_PILL); g.PathStroke(UX::AmberL, 2.0f);
  } else {
    g.PathClear(); g.PathRoundRect(b, UX::R_PILL); g.PathStroke(ig::IColor(70,255,255,255), 1.0f);
  }
  g.DrawText(ig::IText((int)fontSize, tx, nullptr, ig::EAlign::Center, ig::EVAlign::Middle), label, b);
}

class AutoTabPill final : public ig::IControl
{
public:
  AutoTabPill(const ig::IRECT& r, int paramIdx) : ig::IControl(r, paramIdx) {}
  void Draw(ig::IGraphics& g) override
  {
    const bool autoOn = GetDelegate()->GetParam(GetParamIdx())->Bool();
    if(autoOn) DrawPillON(g, mRECT, "AUTO", 32.f);
    else       DrawPillOFF(g, mRECT, "AUTO", 32.f, /*graphite?*/ false);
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
  RoomsTabPill(const ig::IRECT& r, int paramIdx) : ig::IControl(r, paramIdx) {}
  void Draw(ig::IGraphics& g) override
  {
    static const char* kNames[6] = {"SMALL ROOM","STUDIO","CHAMBER","PLATE","HALL","CATHEDRAL"};
    const int idx = std::clamp(GetDelegate()->GetParam(GetParamIdx())->Int(), 0, 5);
    DrawPillOFF(g, mRECT, kNames[idx], 16.f, /*graphite*/ true);
  }
  void OnMouseDown(float, float, const ig::IMouseMod&) override
  {
    ig::IPopupMenu menu; menu.AddItem("Small Room"); menu.AddItem("Studio"); menu.AddItem("Chamber");
    menu.AddItem("Plate"); menu.AddItem("Hall"); menu.AddItem("Cathedral");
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
  BypassTabPill(const ig::IRECT& r, int paramIdx) : ig::IControl(r, paramIdx) {}
  void Draw(ig::IGraphics& g) override
  {
    const bool bypassOn = GetDelegate()->GetParam(GetParamIdx())->Bool();
    if(bypassOn) DrawPillON (g, mRECT, "BYPASS", 16.f);       // ámbar cuando EN bypass
    else         DrawPillOFF(g, mRECT, "BYPASS", 16.f, true); // grafito cuando OFF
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

    const float gap = UX::GAP_BETWEEN_CTRL;
    const float w   = (mRECT.W() - gap*(n-1)) / (float)n;
    const float h   = mRECT.H();
    float x = mRECT.L;

    for (int i=0;i<n;i++)
    {
      ig::IRECT b(x, mRECT.T, x+w, mRECT.T+h);
      if(i==sel) DrawPillON (g, b, mLabels.begin()[i], 16.f);
      else       DrawPillOFF(g, b, mLabels.begin()[i], 16.f, /*graphite*/ true);
      x += w + gap;
    }
  }

  void OnMouseDown(float x, float y, const ig::IMouseMod&) override { Hit(x,y); }
  void OnMouseDrag (float x, float y, float, float, const ig::IMouseMod&) override { Hit(x,y); }

private:
  void Hit(float x, float y)
  {
    const int n = (int)mLabels.size();
    const float gap = UX::GAP_BETWEEN_CTRL, w = (mRECT.W()-gap*(n-1))/ (float)n, h = mRECT.H();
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

// -------------------- Spectrum (visor) --------------------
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

    IRECT panel = mRECT;
    IRECT inner = panel.GetPadded(-14.f);

    g.FillRoundRect(UX::VisorBG, panel, UX::R_PANEL);
    g.PathRoundRect(panel, UX::R_PANEL); g.PathStroke(IColor(255, 30,30,30), 1.2f);
    g.PathClear(); g.PathRoundRect(panel.GetPadded(-2.f), UX::R_PANEL-2.f); g.PathStroke(IColor(120, 15,17,20), 1.0f);

    const float kLabelW  = 52.f;
    const float kXLabelH = 16.f;
    IRECT bars = inner.GetReducedFromLeft(kLabelW).GetReducedFromBottom(kXLabelH);
    IRECT xlab = inner.GetFromBottom(kXLabelH);

    static const float kDbLines[] = {0,-12,-24,-36,-48,-60};
    for (int i=0;i<6;i++)
    {
      const float db = kDbLines[i];
      const float t = ::Clip01((db + 60.f) / 60.f);
      const float y = bars.B - t * bars.H();
      const IColor gc = (i%2==0) ? UX::GridDark : UX::GridDarker;
      g.DrawLine(gc, bars.L, y, bars.R, y, nullptr, (db==0)?1.5f:1.0f);

      char txt[16]; std::snprintf(txt, sizeof(txt), "%-2.0f", db);
      g.DrawText(IText(11, IColor(210,190,196,202), nullptr, EAlign::Near, EVAlign::Middle),
                 txt, IRECT(inner.L, y-8.f, inner.L+kLabelW-6.f, y+8.f));
    }

    static const float kFreqs[] = {20,50,100,200,500,1000,2000,5000,10000};
    for (float f : kFreqs)
    {
      const float x = XForFreq(f, bars);
      g.DrawLine(UX::GridDarker, x, bars.T, x, bars.B);
    }

    const float gap = 3.f;
    const float w   = (bars.W() - gap*(kBands-1)) / (float)kBands;
    float x = bars.L;

    for (int i=0; i<kBands; ++i)
    {
      const float hIn   = mIn [i] * bars.H();
      const float hOut  = mOut[i] * bars.H();
      const float hHold = mHold[i] * bars.H();

      g.FillRoundRect(IColor(160, 90,140,200), IRECT(x, bars.B - hIn,  x + w, bars.B), 2.5f);
      IRECT rOut(x, bars.B - hOut, x + w, bars.B);
      g.FillRoundRect(UX::HaloWhite12, rOut.GetPadded(1.0f), 3.0f);
      g.FillRoundRect(UX::AmberL, rOut, 2.5f);
      g.DrawLine(UX::AmberL, x, bars.B - hHold, x + w, bars.B - hHold, nullptr, 1.2f);

      x += w + gap;
    }

    for (float f : kFreqs)
    {
      const float x = XForFreq(f, bars);
      char buf[16];
      if (f >= 1000.f) std::snprintf(buf, sizeof(buf), "%.0fk", f/1000.f);
      else             std::snprintf(buf, sizeof(buf), "%.0f",  f);

      g.DrawText(IText(11, IColor(210,190,196,202), nullptr, EAlign::Center, EVAlign::Middle),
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
    const float fLo = 20.f, fHi = 16000.f;
    const float t = (std::log(f) - std::log(fLo)) / (std::log(fHi) - std::log(fLo));
    return r.L + t * r.W();
  }
};

/*=============================  Open URL helper  =============================*/
namespace
{
#ifdef OS_WIN
static void FO_OpenUrlInBrowser(const std::string& url)
{
  if (url.empty())
    return;

  int wlen = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
  if (wlen <= 0)
    return;

  std::wstring wurl;
  wurl.resize((size_t) wlen);
  MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, &wurl[0], wlen);

  ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
#else
static void FO_OpenUrlInBrowser(const std::string& url)
{
  if (url.empty())
    return;
  std::string cmd = "open \"";
  cmd += url;
  cmd += "\"";
  std::system(cmd.c_str());
}
#endif
} // namespace

/*=============================  License HTTP helpers  =============================*/
namespace
{
#ifdef OS_WIN
struct WinHttpScopedHandle
{
  HINTERNET handle = nullptr;
  explicit WinHttpScopedHandle(HINTERNET h = nullptr) : handle(h) {}
  ~WinHttpScopedHandle()
  {
    if (handle)
      WinHttpCloseHandle(handle);
  }
  WinHttpScopedHandle(const WinHttpScopedHandle&) = delete;
  WinHttpScopedHandle& operator=(const WinHttpScopedHandle&) = delete;
};

static bool FO_HttpPostJson_WinHttp(const wchar_t* host,
                                    const wchar_t* path,
                                    const std::string& jsonBody,
                                    std::string& outResponse,
                                    DWORD& outStatusCode)
{
  outResponse.clear();
  outStatusCode = 0;

  WinHttpScopedHandle session(WinHttpOpen(L"FutureOne AutoReverb/1.0",
                                         WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                         WINHTTP_NO_PROXY_NAME,
                                         WINHTTP_NO_PROXY_BYPASS,
                                         0));
  if (!session.handle)
    return false;

  WinHttpSetTimeouts(session.handle, 3000, 3000, 10000, 10000);

  WinHttpScopedHandle connect(WinHttpConnect(session.handle,
                                             host,
                                             INTERNET_DEFAULT_HTTPS_PORT,
                                             0));
  if (!connect.handle)
    return false;

  WinHttpScopedHandle request(WinHttpOpenRequest(connect.handle,
                                                 L"POST",
                                                 path,
                                                 nullptr,
                                                 WINHTTP_NO_REFERER,
                                                 WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                 WINHTTP_FLAG_SECURE));
  if (!request.handle)
    return false;

  const DWORD bodySize = static_cast<DWORD>(jsonBody.size());
  BOOL ok = WinHttpSendRequest(request.handle,
                               L"Content-Type: application/json\r\n",
                               0,
                               (LPVOID) jsonBody.data(),
                               bodySize,
                               bodySize,
                               0);
  if (!ok)
    return false;

  ok = WinHttpReceiveResponse(request.handle, nullptr);
  if (!ok)
    return false;

  DWORD statusCode = 0;
  DWORD statusSize = sizeof(statusCode);
  if (WinHttpQueryHeaders(request.handle,
                          WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX,
                          &statusCode,
                          &statusSize,
                          WINHTTP_NO_HEADER_INDEX))
  {
    outStatusCode = statusCode;
  }

  for (;;)
  {
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.handle, &available))
      return false;

    if (available == 0)
      break;

    std::string chunk;
    chunk.resize(available);

    DWORD bytesRead = 0;
    if (!WinHttpReadData(request.handle, chunk.data(), available, &bytesRead))
      return false;

    chunk.resize(bytesRead);
    outResponse.append(chunk);
  }

  return true;
}
#endif // OS_WIN
} // namespace

/*=============================  JSON Parsing helpers  =============================*/
static inline std::string FO_Trim(const std::string& text)
{
  const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
  size_t start = 0;
  size_t end = text.size();
  while (start < end && isSpace(text[start]))
    ++start;
  while (end > start && isSpace(text[end - 1]))
    --end;
  return text.substr(start, end - start);
}

static bool FO_FindJsonToken(const std::string& json,
                             const char* key,
                             std::string& outToken,
                             bool& isStringValue)
{
  const std::string needle = std::string("\"") + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos)
    return false;

  pos = json.find(':', pos);
  if (pos == std::string::npos)
    return false;

  ++pos;
  while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])))
    ++pos;

  if (pos >= json.size())
    return false;

  if (json[pos] == '"')
  {
    isStringValue = true;
    std::string value;
    ++pos;
    bool escape = false;
    for (; pos < json.size(); ++pos)
    {
      const char ch = json[pos];
      if (escape)
      {
        value.push_back(ch);
        escape = false;
        continue;
      }

      if (ch == '\\')
      {
        escape = true;
        continue;
      }

      if (ch == '"')
      {
        outToken = value;
        return true;
      }

      value.push_back(ch);
    }
    return false;
  }

  isStringValue = false;
  size_t end = pos;
  while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != ']')
    ++end;

  outToken = FO_Trim(json.substr(pos, end - pos));
  return true;
}

static bool FO_ParseJsonString(const std::string& json, const char* key, std::string& outValue)
{
  std::string token;
  bool isString = false;
  if (!FO_FindJsonToken(json, key, token, isString))
    return false;

  if (!isString)
  {
    outValue = token;
    return true;
  }

  outValue = token;
  return true;
}

static bool FO_ParseJsonBool(const std::string& json, const char* key, bool& outValue)
{
  std::string token;
  bool isString = false;
  if (!FO_FindJsonToken(json, key, token, isString))
    return false;

  std::string lowered = token;
  std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

  if (lowered == "true" || lowered == "1")
  {
    outValue = true;
    return true;
  }
  if (lowered == "false" || lowered == "0")
  {
    outValue = false;
    return true;
  }

  if (isString)
  {
    if (lowered == "yes")
    {
      outValue = true;
      return true;
    }
    if (lowered == "no")
    {
      outValue = false;
      return true;
    }
  }

  return false;
}

/*=============================  License API Response  =============================*/
struct AutoReverbLicenseResponse
{
  bool requestSucceeded = false;
  bool ok = false;
  std::string status;
  std::string serial;
  std::string email;
  std::string product = "AUTO_REVERB";
  DWORD httpStatus = 0;
  std::string rawResponse;
  std::string error;

  bool loginRequired = false;
  std::string loginUrl;
};

static AutoReverbLicenseResponse AUTO_REVERB_CheckLicense(const std::string& serial, const std::string& email)
{
  AutoReverbLicenseResponse result;
  result.serial = serial;
  result.email = email;

#ifdef OS_WIN
  static const wchar_t* kHost = L"futureoneaudio.com";
  static const wchar_t* kPath = L"/api/validate";

  std::ostringstream bodyStream;
  bodyStream << "{\"product\":\"" << result.product << "\"," 
             << "\"serial\":\"" << serial << "\"";
  if (!email.empty())
  {
    bodyStream << ",\"email\":\"" << email << "\"";
  }
  bodyStream << "}";

  std::string response;
  DWORD statusCode = 0;
  if (!FO_HttpPostJson_WinHttp(kHost, kPath, bodyStream.str(), response, statusCode))
  {
    result.error = "WinHTTP request failed";
    result.httpStatus = statusCode;
    return result;
  }

  result.requestSucceeded = true;
  result.httpStatus = statusCode;
  result.rawResponse = response;

  bool okValue = false;
  bool validValue = false;
  FO_ParseJsonBool(response, "ok", okValue);
  FO_ParseJsonBool(response, "valid", validValue);
  result.ok = okValue || validValue;

  std::string parsedStatus;
  if (FO_ParseJsonString(response, "status", parsedStatus))
    result.status = parsedStatus;

  std::string parsedSerial;
  if (FO_ParseJsonString(response, "serial", parsedSerial) && !parsedSerial.empty())
    result.serial = parsedSerial;

  std::string parsedEmail;
  if (FO_ParseJsonString(response, "email", parsedEmail) && !parsedEmail.empty())
    result.email = parsedEmail;

  std::string parsedProduct;
  if (FO_ParseJsonString(response, "product", parsedProduct) && !parsedProduct.empty())
    result.product = parsedProduct;

  bool lr = false;
  if (FO_ParseJsonBool(response, "loginRequired", lr) ||
      FO_ParseJsonBool(response, "login_required", lr))
  {
    result.loginRequired = lr;
  }

  std::string loginUrl;
  if (FO_ParseJsonString(response, "loginUrl", loginUrl) ||
      FO_ParseJsonString(response, "login_url", loginUrl))
  {
    result.loginUrl = loginUrl;
  }

  if (!result.ok && result.error.empty())
  {
    result.error = "License API responded with ok:false";
  }
#else
  (void) serial;
  (void) email;
  result.error = "Online activation is only available on Windows builds right now";
#endif

  return result;
}

static void FO_DebugLog(const std::string& text)
{
  std::string line = "[AUTO_REVERB] " + text + "\n";
#ifdef OS_WIN
  OutputDebugStringA(line.c_str());
#endif
  std::fputs(line.c_str(), stdout);
}

/*=============================  License Dialog Overlay (non-interactive)  =============================*/
class LicenseDialogOverlay final : public ig::IControl
{
public:
  LicenseDialogOverlay(const ig::IRECT& bounds) : ig::IControl(bounds)
  {
    SetIgnoreMouse(true);  // Overlay doesn't capture mouse events
  }
  
  bool IsHit(float, float) const override { return false; }  // Never hit
  
  void Draw(ig::IGraphics& g) override
  {
    if (mVisible)
    {
      g.FillRect(ig::IColor(180, 0, 0, 0), mRECT);
    }
  }
  
  void SetVisible(bool visible) { mVisible = visible; SetDirty(true); }
  
private:
  bool mVisible = false;
};

/*=============================  License Dialog Control  =============================*/
class LicenseDialogControl final : public ig::IControl
{
public:
  LicenseDialogControl(const ig::IRECT& bounds, int tag) : ig::IControl(bounds, kNoParameter)
  {
    // Permitir hasta 64 caracteres en la caja de texto del serial (por defecto iPlug2 limita a 7)
    SetTextEntryLength(64);
    
    mEmailInput.clear();
    mSerialInput.clear();  // Start with empty string, not null-filled
    mSerialInput.reserve(64);  // Reserve space but don't fill with nulls
    mMessage[0] = '\0';
    mVisible = false;  // Internal visibility flag
    mActivateClicked = false;  // Flag to prevent text entry when clicking Activate
    mTextEditing = false;  // Flag to track if we're in text editing mode
    SetIgnoreMouse(false);  // Make sure dialog receives mouse events
  }
  
  // Only capture mouse events when visible
  bool IsHit(float x, float y) const override
  {
    return mVisible && mRECT.Contains(x, y);
  }

  void Draw(ig::IGraphics& g) override
  {
    // Only draw if visible flag is set
    // We use mVisible flag to control visibility, not Hide()
    if (!mVisible)
      return;
    
    // Note: Overlay is drawn by separate control, not here
    
    const float R = 12.f;
    const ig::IColor bgCol(240, 20, 22, 26);
    const ig::IColor borderCol(200, 100, 105, 110);
    
    // Dialog background
    g.FillRoundRect(bgCol, mRECT, R);
    g.PathRoundRect(mRECT, R);
    g.PathStroke(borderCol, 2.f, ig::IStrokeOptions(), nullptr);
    
    const float pad = 20.f;
    ig::IRECT content = mRECT.GetPadded(-pad);
    
    // Title
    g.DrawText(ig::IText(24, ig::IColor(255, 245, 194, 26), "Roboto-Regular", ig::EAlign::Center, ig::EVAlign::Top),
               "License Activation", ig::IRECT(content.L, content.T, content.R, content.T + 40.f));
    
    float y = content.T + 50.f;
    
    // Status message
    if (mMessage[0] != '\0')
    {
      ig::IColor msgCol = (mIsValid ? ig::IColor(255, 100, 200, 100) : ig::IColor(255, 240, 100, 100));
      g.DrawText(ig::IText(14, msgCol, "Roboto-Regular", ig::EAlign::Center, ig::EVAlign::Top),
                 mMessage, ig::IRECT(content.L, y, content.R, y + 30.f));
      y += 35.f;
    }
    
    // Demo info
    auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
    if (plug)
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        double timeLeft = lm.GetDemoTimeRemaining();
        if (timeLeft > 0.0)
        {
          char demoMsg[128];
          bool isMuted = lm.IsMuted();
          if (isMuted)
            std::snprintf(demoMsg, sizeof(demoMsg), "DEMO MODE - Muted for %.1f seconds", timeLeft);
          else
            std::snprintf(demoMsg, sizeof(demoMsg), "DEMO MODE - %.1f seconds remaining", timeLeft);
          
          g.DrawText(ig::IText(12, ig::IColor(200, 240, 200, 100), "Roboto-Regular", ig::EAlign::Center, ig::EVAlign::Top),
                     demoMsg, ig::IRECT(content.L, y, content.R, y + 25.f));
          y += 30.f;
        }
      }
    }
    
    // Serial input label
    y += 10.f;
    g.DrawText(ig::IText(14, ig::IColor(220, 220, 220, 220), "Roboto-Regular", ig::EAlign::Near, ig::EVAlign::Top),
               "Serial:", ig::IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;
    
    // Serial input box
    ig::IRECT inputRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(ig::IColor(255, 40, 42, 46), inputRect, 6.f);
    g.PathRoundRect(inputRect, 6.f);
    g.PathStroke(ig::IColor(180, 120, 125, 130), 1.5f, ig::IStrokeOptions(), nullptr);
    
    std::string displayText = mSerialInput;
    if (displayText.empty())
      displayText = "AUTORVB-2025-XXXX-XXXX-XXX";
    
    // Truncate display text if too long to fit in box (but keep full text in mSerialInput)
    std::string displayTextTruncated = displayText;
    if (displayTextTruncated.length() > 30)
    {
      displayTextTruncated = displayTextTruncated.substr(0, 27) + "...";
    }
    
    ig::IColor textCol = (displayText == "AUTORVB-2025-XXXX-XXXX-XXX" ? 
                      ig::IColor(150, 150, 150, 150) : ig::IColor(255, 255, 255, 255));
    g.DrawText(ig::IText(13, textCol, "Roboto-Regular", ig::EAlign::Near, ig::EVAlign::Middle),
               displayTextTruncated.c_str(), inputRect.GetPadded(-8.f, -8.f, -8.f, -8.f));
    
    y += 50.f;

    // Email input label
    g.DrawText(ig::IText(14, ig::IColor(220, 220, 220, 220), "Roboto-Regular", ig::EAlign::Near, ig::EVAlign::Top),
               "Email (optional):", ig::IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;
    
    // Email input box
    ig::IRECT emailRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(ig::IColor(255, 30, 30, 30), emailRect, 8.f);
    g.PathRoundRect(emailRect, 8.f);
    g.PathStroke(ig::IColor(255, 80, 80, 80), 1.0f, ig::IStrokeOptions(), nullptr);
    
    std::string emailDisplay = mEmailInput.empty() ? std::string("user@email.com") : mEmailInput;
    ig::IColor emailCol = mEmailInput.empty() ? ig::IColor(150, 150, 150, 150) : ig::IColor(255, 220, 220, 220);
    g.DrawText(ig::IText(14, emailCol, "Roboto-Regular", ig::EAlign::Near, ig::EVAlign::Middle),
               emailDisplay.c_str(), emailRect.GetPadded(-8.f, -8.f, -8.f, -8.f));
    
    y += 50.f;
    
    // Buttons
    const float btnH = 36.f;
    bool isLicensed = false;
    if (plug)
    {
      LicenseManager& lm = plug->GetLicenseManager();
      isLicensed = (lm.GetStatus() == LicenseManager::LicenseStatus::Licensed);
    }

    // Check/Re-check button
    ig::IRECT activateRect(content.L, y, content.R, y + btnH);
    const char* checkLabel = mLoginRequired ? "Re-check" : "Check";
    DrawButton(g, activateRect, checkLabel, mActivateHover);
    
    y += btnH + 12.f;

    ig::IRECT deactivateRect(content.L, y, content.R, y + btnH);
    if (isLicensed)
    {
      DrawButton(g, deactivateRect, "Deactivate", mDeactivateHover);
      y += btnH + 12.f;
    }

    if (mLoginRequired && !mLoginUrl.empty())
    {
      ig::IRECT loginRect(content.L, y, content.R, y + btnH);
      DrawButton(g, loginRect, "Open Login Page", mLoginHover);
      y += btnH + 12.f;
    }
    
    // Close button
    ig::IRECT closeRect(content.L + content.W() * 0.25f, y, content.R - content.W() * 0.25f, y + 32.f);
    DrawButton(g, closeRect, "Close", mCloseHover);
  }
  
  void DrawButton(ig::IGraphics& g, const ig::IRECT& r, const char* label, bool hover)
  {
    const float R = 6.f;
    ig::IColor bgCol = hover ? ig::IColor(255, 60, 64, 70) : ig::IColor(255, 50, 52, 56);
    ig::IColor borderCol = hover ? ig::IColor(255, 150, 155, 160) : ig::IColor(200, 100, 105, 110);
    
    g.FillRoundRect(bgCol, r, R);
    g.PathRoundRect(r, R);
    g.PathStroke(borderCol, 1.5f, ig::IStrokeOptions(), nullptr);
    
    g.DrawText(ig::IText(14, ig::IColor(255, 255, 255, 255), "Roboto-Regular", ig::EAlign::Center, ig::EVAlign::Middle),
               label, r);
  }
  
  void OnMouseDown(float x, float y, const ig::IMouseMod& mod) override
  {
    // Only process mouse events if visible
    if (!mVisible)
      return;
    
    // If click is outside dialog bounds, close it
    if (!mRECT.Contains(x, y))
    {
      HideDialog();
      return;
    }
    
    const float pad = 20.f;
    ig::IRECT content = mRECT.GetPadded(-pad);
    
    // Calculate positions the same way as Draw() to ensure they match
    float yPos = content.T + 50.f;
    
    // Account for status message
    if (mMessage[0] != '\0')
    {
      yPos += 35.f;
    }
    
    // Account for demo info
    auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
    if (plug)
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        double timeLeft = lm.GetDemoTimeRemaining();
        if (timeLeft > 0.0)
        {
          yPos += 30.f;
        }
      }
    }
    
    // Serial input label and box
    yPos += 10.f;
    yPos += 25.f;
    ig::IRECT inputRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;

    // Email input label and box
    yPos += 25.f;
    ig::IRECT emailRect(content.L, yPos, content.R, yPos + 36.f);
    yPos += 50.f;
    
    // Buttons
    const float btnH = 36.f;
    ig::IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 12.f;

    bool isLicensed = false;
    if (plug)
      isLicensed = (plug->GetLicenseManager().GetStatus() == LicenseManager::LicenseStatus::Licensed);
    ig::IRECT deactivateRect(content.L, yPos, content.R, yPos + btnH);
    if (isLicensed)
      yPos += btnH + 12.f;

    bool hasLoginButton = mLoginRequired && !mLoginUrl.empty();
    ig::IRECT loginRect(content.L, yPos, content.R, yPos + btnH);
    if (hasLoginButton)
      yPos += btnH + 12.f;
    ig::IRECT closeRect(content.L + content.W() * 0.25f, yPos, content.R - content.W() * 0.25f, yPos + 32.f);
    
    // Check buttons first (they're on top visually)
    if (activateRect.Contains(x, y))
    {
      mActivateClicked = true;  // Set flag to prevent text entry
      
      auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
      if (plug)
      {
        std::string email = Trim(mEmailInput);
        std::string serial = mSerialInput;
        
        if (serial.empty())
        {
          SetMessage("Please enter a serial number", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }
        
        // Clean and normalize serial
        std::string cleaned;
        for (char c : serial)
        {
          unsigned char uc = static_cast<unsigned char>(c);
          if ((uc >= 'A' && uc <= 'Z') || (uc >= 'a' && uc <= 'z') || 
              (uc >= '0' && uc <= '9') || c == '-')
          {
            cleaned += c;
          }
        }
        serial = cleaned;
        std::transform(serial.begin(), serial.end(), serial.begin(), 
                       [](unsigned char c) { return std::toupper(c); });
        
        if (serial.empty())
        {
          SetMessage("Invalid serial format", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }
        
        // Clear any previous message
        ClearMessage();
        mLoginRequired = false;
        mLoginUrl.clear();
        
        // Activate the license with serial + email (email optional)
        plug->OnLicenseEntered(serial, email);
      }
      SetDirty(true);
      mActivateClicked = false;  // Reset flag after processing
      return;
    }

    if (isLicensed && deactivateRect.Contains(x, y))
    {
      mActivateClicked = true;
      if (plug)
        plug->OnDeactivateRequested();
      SetDirty(true);
      mActivateClicked = false;
      return;
    }
    
    if (hasLoginButton && loginRect.Contains(x, y))
    {
      if (GetUI() && !mLoginUrl.empty())
      {
        if (!GetUI()->OpenURL(mLoginUrl.c_str()))
          SetMessage("Unable to open browser", false);
      }
      return;
    }

    // Close button
    if (closeRect.Contains(x, y))
    {
      HideDialog();
      return;
    }
    
    // Email input box click
    if (emailRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, ig::IText(13), emailRect, mEmailInput.c_str(), 1);
      SetDirty(true);
      return;
    }
    
    // Serial input box click - check after buttons
    if (inputRect.Contains(x, y))
    {
      // Enable text editing mode - we'll capture keyboard input directly
      mTextEditing = true;
      SetDirty(true);
      
      // Give this control keyboard focus so it can receive OnKeyDown events
      if (GetUI())
      {
        // Also try CreateTextEntry as fallback for paste functionality
        // Create a buffer large enough for the full serial (26 chars + null terminator)
        char textBuffer[64] = {0};
        if (!mSerialInput.empty())
        {
          std::strncpy(textBuffer, mSerialInput.c_str(), sizeof(textBuffer) - 1);
          textBuffer[sizeof(textBuffer) - 1] = '\0';
        }
        // Try CreateTextEntry for paste, but we'll handle direct keyboard input via OnKeyDown
        GetUI()->CreateTextEntry(*this, ig::IText(13), inputRect, textBuffer, 0);
      }
      return;
    }
    else
    {
      // Click outside input box - disable text editing
      mTextEditing = false;
      SetDirty(true);
    }
  }
  
  void OnMouseUp(float x, float y, const ig::IMouseMod& mod) override
  {
    // Reset the flag when mouse is released
    mActivateClicked = false;
    ig::IControl::OnMouseUp(x, y, mod);
  }
  
  void OnMouseOver(float x, float y, const ig::IMouseMod& mod) override
  {
    // Only process hover if visible
    if (!mVisible)
      return;
    
    const float pad = 20.f;
    ig::IRECT content = mRECT.GetPadded(-pad);
    
    // Calculate positions the same way as Draw() to ensure they match
    float yPos = content.T + 50.f;
    
    // Account for status message
    if (mMessage[0] != '\0')
    {
      yPos += 35.f;
    }
    
    // Account for demo info
    auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
    if (plug)
    {
      LicenseManager& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        double timeLeft = lm.GetDemoTimeRemaining();
        if (timeLeft > 0.0)
        {
          yPos += 30.f;
        }
      }
    }
    
    // Serial input label and box
    yPos += 10.f;
    yPos += 25.f;
    yPos += 50.f;

    // Email input label and box
    yPos += 25.f;
    yPos += 50.f;
    
    // Buttons
    const float btnH = 36.f;
    ig::IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
    yPos += btnH + 12.f;

    bool isLicensed = false;
    if (plug)
      isLicensed = (plug->GetLicenseManager().GetStatus() == LicenseManager::LicenseStatus::Licensed);
    ig::IRECT deactivateRect(content.L, yPos, content.R, yPos + btnH);
    if (isLicensed)
      yPos += btnH + 12.f;

    bool hasLoginButton = mLoginRequired && !mLoginUrl.empty();
    ig::IRECT loginRect(content.L, yPos, content.R, yPos + btnH);
    if (hasLoginButton)
      yPos += btnH + 12.f;
    ig::IRECT closeRect(content.L + content.W() * 0.25f, yPos, content.R - content.W() * 0.25f, yPos + 32.f);
    
    bool newActivateHover = activateRect.Contains(x, y);
    bool newDeactivateHover = isLicensed && deactivateRect.Contains(x, y);
    bool newLoginHover = hasLoginButton && loginRect.Contains(x, y);
    bool newCloseHover = closeRect.Contains(x, y);
    
    // Only set dirty if hover state changed
    if (newActivateHover != mActivateHover || newDeactivateHover != mDeactivateHover ||
        newLoginHover != mLoginHover || newCloseHover != mCloseHover)
    {
      mActivateHover = newActivateHover;
      mDeactivateHover = newDeactivateHover;
      mLoginHover = newLoginHover;
      mCloseHover = newCloseHover;
      SetDirty(true);
    }
  }
  
  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    // Don't process if Activate was just clicked
    if (mActivateClicked)
      return;
      
    if (!str)
    {
      if (valIdx == 0)
        mSerialInput.clear();
      else
        mEmailInput.clear();
      SetDirty(true);
      ClearMessage();
      return;
    }
    
    std::string input = str;
    input.erase(std::remove_if(input.begin(), input.end(),
                               [](unsigned char c) {
                                 return c < 32 && c != '\t';
                               }),
                input.end());
    
    if (valIdx == 0)
    {
      // SERIAL
      input.erase(std::remove_if(input.begin(), input.end(),
                                 [](unsigned char c) {
                                   return std::isspace((unsigned char)c);
                                 }),
                  input.end());
      std::string cleaned;
      cleaned.reserve(input.size());
      for (char c : input)
      {
        unsigned char uc = (unsigned char) c;
        if ((uc >= 'A' && uc <= 'Z') ||
            (uc >= 'a' && uc <= 'z') ||
            (uc >= '0' && uc <= '9') ||
            c == '-')
        {
          cleaned.push_back(c);
        }
      }
      mSerialInput = cleaned;
    }
    else
    {
      // EMAIL
      auto trim = [](std::string& s)
      {
        while (!s.empty() && std::isspace((unsigned char) s.front()))
          s.erase(s.begin());
        while (!s.empty() && std::isspace((unsigned char) s.back()))
          s.pop_back();
      };
      trim(input);
      mEmailInput = input;
    }
    
    ClearMessage();
    SetDirty(true);
  }
  
  void SetMessage(const char* msg, bool isValid)
  {
    if (msg)
    {
      std::strncpy(mMessage, msg, sizeof(mMessage) - 1);
      mMessage[sizeof(mMessage) - 1] = '\0';
    }
    else
    {
      mMessage[0] = '\0';
    }
    mIsValid = isValid;
    SetDirty(true);  // Changed to true to force redraw
  }

  void SetLoginState(bool required, const std::string& url)
  {
    mLoginRequired = required;
    mLoginUrl = url;
    SetDirty(true);
  }
  
  void ClearMessage()
  {
    mMessage[0] = '\0';
    SetDirty(false);
  }
  
  void Show()
  {
    // Set visibility flag - this controls whether Draw() is called
    mVisible = true;
    mLoginRequired = false;
    mLoginUrl.clear();
    mLoginHover = false;
    mDeactivateHover = false;
    // Mark as dirty to force redraw
    SetDirty(true);
    
    // Show overlay
    if (GetUI())
    {
      // Use tag value directly (2003 + 1 = 2004)
      if (auto* overlay = GetUI()->GetControlWithTag(2004))
      {
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(true);
      }
      GetUI()->SetAllControlsDirty();
    }
  }
  
  void HideDialog()
  {
    mVisible = false;
    SetDirty(true);
    
    // Hide overlay
    if (GetUI())
    {
      // Use tag value directly (2003 + 1 = 2004)
      if (auto* overlay = GetUI()->GetControlWithTag(2004))
      {
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(false);
      }
      
      // Ensure demo mode is active if no valid license
      // When dialog is closed without entering a valid serial, reset to demo mode
      if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
      {
        auto& lm = plug->GetLicenseManager();
        // If not licensed, ensure demo mode is active
        if (lm.GetStatus() != LicenseManager::LicenseStatus::Licensed)
        {
          // Clear any invalid input
          mEmailInput.clear();
          mSerialInput.clear();
        // Keep demo active when not licensed
        }
      }
      
      GetUI()->SetAllControlsDirty();
    }
  }
  
  bool OnKeyDown(float x, float y, const iplug::IKeyPress& key) override
  {
    if (!mVisible || !mTextEditing)
      return false;
    
    // Handle keyboard input directly to avoid CreateTextEntry 7-char limit
    if (key.VK == 8)  // Backspace (VK_BACK)
    {
      if (!mSerialInput.empty())
      {
        mSerialInput.pop_back();
        SetDirty(true);
        ClearMessage();
      }
      return true;
    }
    else if (key.VK == 13 || key.VK == 10)  // Enter/Return (VK_RETURN)
    {
      // Treat Enter as Activate
      mTextEditing = false;
      // Trigger activate by simulating button click
      const float pad = 20.f;
      ig::IRECT content = mRECT.GetPadded(-pad);
      float yPos = content.T + 50.f;
      if (mMessage[0] != '\0') yPos += 35.f;
      auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
      if (plug)
      {
        LicenseManager& lm = plug->GetLicenseManager();
        if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
        {
          double timeLeft = lm.GetDemoTimeRemaining();
          if (timeLeft > 0.0) yPos += 30.f;
        }
      }
      yPos += 10.f + 25.f + 50.f;
      const float btnH = 36.f;
      ig::IRECT activateRect(content.L, yPos, content.R, yPos + btnH);
      OnMouseDown(activateRect.MW(), activateRect.MH(), ig::IMouseMod());
      return true;
    }
    else if (key.utf8[0] != '\0')  // Check UTF8 character
    {
      // Get the first UTF8 character
      char c = key.utf8[0];
      // Only allow alphanumeric and hyphens
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || 
          (c >= '0' && c <= '9') || c == '-')
      {
        // Convert to uppercase
        if (c >= 'a' && c <= 'z')
          c = c - 'a' + 'A';
        
        // Limit to 64 chars
        if (mSerialInput.length() < 64)
        {
          mSerialInput += c;
          SetDirty(true);
          ClearMessage();
        }
        return true;
      }
    }
    
    return false;
  }

private:
  void SetSerialInput(const char* text)
  {
    if (!text)
    {
      mSerialInput.clear();
      SetDirty(true);
      return;
    }
    mSerialInput = text;
    
    // Remove ALL control characters, null terminators, and whitespace (keep only printable chars and hyphens)
    mSerialInput.erase(std::remove_if(mSerialInput.begin(), mSerialInput.end(),
                                      [](char c) {
                                        unsigned char uc = static_cast<unsigned char>(c);
                                        return (uc < 32 && c != '-') || // Control chars except hyphen
                                               std::isspace(uc); // All whitespace
                                      }),
                       mSerialInput.end());
    
    // Trim any remaining non-printable characters from start/end
    while (!mSerialInput.empty() && static_cast<unsigned char>(mSerialInput.front()) < 32)
      mSerialInput.erase(0, 1);
    while (!mSerialInput.empty() && static_cast<unsigned char>(mSerialInput.back()) < 32)
      mSerialInput.pop_back();

    if (mSerialInput.length() > 64)
      mSerialInput.resize(64);
    
    SetDirty(true);
  }

  std::string mEmailInput;
  std::string mSerialInput;
  char mMessage[256];
  bool mIsValid = false;
  bool mActivateHover = false;
  bool mDeactivateHover = false;
  bool mLoginHover = false;
  bool mCloseHover = false;
  bool mVisible = false;  // Internal visibility flag - controls when dialog is shown
  bool mActivateClicked = false;  // Flag to prevent text entry when clicking Activate
  bool mTextEditing = false;  // Flag to track if we're in text editing mode
  bool mLoginRequired = false;
  std::string mLoginUrl;
  
  // Helper to check if dialog should be drawn
  bool ShouldDraw() const { return mVisible && !IsHidden(); }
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
    g->AttachPanelBackground(ig::IColor(255,255,255,255));
    g->AttachCornerResizer(ig::EUIResizerMode::Scale, false);
    g->EnableMouseOver(true);
    g->EnableTooltips(true);
#ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
#else
    g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
#endif

    ig::IRECT card = g->GetBounds().GetPadded(-UX::M_PANEL);

    // Header
    ig::IRECT brandR = card.GetFromTop(28);
    g->AttachControl(new ig::ITextControl(brandR,
      "FUTURE ONE  PLUGINS",
      ig::IText(18, UX::TextBlack, nullptr, ig::EAlign::Center, ig::EVAlign::Middle)));

    ig::IRECT titleR = card.GetReducedFromTop(28).GetFromTop(48);
    g->AttachControl(new ig::ITextControl(titleR,
      "AUTO REVERB",
      ig::IText(36, UX::TextBlack, nullptr, ig::EAlign::Center, ig::EVAlign::Middle)));
    
    // License status button (small button below "FUTURE ONE PLUGINS" on the left) - clickable
    const float licenseBtnW = 70.f;
    const float licenseBtnH = 28.f;
    const float licenseBtnTop = brandR.B + 4.f;  // Below "FUTURE ONE PLUGINS" text
    ig::IRECT licenseBtnRect(card.L + UX::M_PANEL,
                             licenseBtnTop,
                             card.L + UX::M_PANEL + licenseBtnW,
                             licenseBtnTop + licenseBtnH);
    class LicenseButtonControl final : public ig::IControl
    {
    public:
      LicenseButtonControl(const ig::IRECT& r) : ig::IControl(r) 
      {
        SetIgnoreMouse(false);  // Make sure button receives mouse events
      }
      void Draw(ig::IGraphics& g) override
      {
        const float R = 6.f;
        ig::IColor bgCol = mHover ? ig::IColor(255, 60, 64, 70) : ig::IColor(200, 50, 52, 56);
        ig::IColor borderCol = ig::IColor(200, 245, 194, 26);
        
        g.FillRoundRect(bgCol, mRECT, R);
        g.PathRoundRect(mRECT, R);
        g.PathStroke(borderCol, 1.5f, ig::IStrokeOptions(), nullptr);
        
        auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
        const char* label = "License";
        if (plug)
        {
          LicenseManager& lm = plug->GetLicenseManager();
          if (lm.GetStatus() == LicenseManager::LicenseStatus::Licensed)
            label = "Licensed";
          else if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
            label = "Demo";
          else
            label = "Invalid";
        }
        
        g.DrawText(ig::IText(12, ig::IColor(255, 245, 194, 26), "Roboto-Regular", 
                          ig::EAlign::Center, ig::EVAlign::Middle), label, mRECT);
      }
      void OnMouseDown(float x, float y, const ig::IMouseMod& mod) override
      {
        if (mRECT.Contains(x, y))
        {
          auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate());
          if (plug)
          {
            plug->ShowLicenseDialog();
            // Force immediate UI update
            if (GetUI())
            {
              GetUI()->SetAllControlsDirty();
            }
          }
          SetDirty(true);
        }
      }
      void OnMouseOver(float, float, const ig::IMouseMod&) override
      {
        mHover = true;
        SetDirty(false);
      }
      void OnMouseOut() override
      {
        mHover = false;
        SetDirty(false);
      }
    private:
      bool mHover = false;
    };
    g->AttachControl(new LicenseButtonControl(licenseBtnRect));

    // ===== Desplazamientos =====
    const float kShiftSpec = -25.f;   // subir espectro+medidor 25 px
    const float kShiftLower = -35.f;  // subir auto/knobs/rooms-bypass 35 px

    // Espectro + medidor
    const float specTopBlock = 28 + 48 +  UX::GAP_ROWS/2.f;
    const float specH        = 224.f;
    const float meterGap     = 22.f;
    const float meterW       = 56.f;

    ig::IRECT specArea = card.GetReducedFromTop(specTopBlock).GetFromTop(specH).GetPadded(-UX::GAP_AROUND_SPECT);
    ig::IRECT specR    = specArea.GetReducedFromRight(meterW + meterGap);
    ig::IRECT meterR   = ig::IRECT(specR.R + meterGap, specR.T, specR.R + meterGap + meterW, specR.B);

    specR.Translate(0.f, kShiftSpec);
    meterR.Translate(0.f, kShiftSpec);

    g->AttachControl(new SpectrumControl(specR), kTagSpectrum);
    mSpecUI = g->GetControlWithTag(kTagSpectrum);

    auto* pm = new PostMeterControl(meterR, PostMeterControl::MeterStyle{}, 34.f);
    g->AttachControl(pm, kTagMeter);

    // AUTO
    ig::IRECT autoRow  = card.GetReducedFromTop(specTopBlock + specH + UX::GAP_ROWS).GetFromTop(60);
    autoRow.Translate(0.f, kShiftLower);
    ig::IRECT autoBtnR = autoRow.GetCentredInside(160.f, 50.f).GetTranslated(0.f, -6.f);
    g->AttachControl(new AutoTabPill(autoBtnR, (int)kParamAuto), kTagAutoBtn);

    // Knobs
    const float kKnobSize  = 104.f;
    const float rowTop = autoRow.B + UX::GAP_ROWS;

    ig::IRECT rMix(card.L + 70.f, rowTop, card.L + 70.f + kKnobSize, rowTop + kKnobSize);
    g->AttachControl(new FlatPointerKnob(rMix, (int)kParamMix, -240.f, 30.f));

    auto drawLabel = [&](const ig::IRECT& knobR, const char* txt)
    {
      ig::IRECT lab(knobR.L, knobR.T - 22.f, knobR.R, knobR.T - 2.f);
      g->AttachControl(new ig::ITextControl(lab, txt,
        ig::IText(18, ig::IColor(200, UX::TextBlack.R, UX::TextBlack.G, UX::TextBlack.B), nullptr, ig::EAlign::Center)));
    };
    drawLabel(rMix,  "MIX");

    auto attachValueBelow = [&](const ig::IRECT& knobR, int param)
    {
      ig::IRECT valR(knobR.L, knobR.B + 8.f, knobR.R, knobR.B + 30.f);
      g->AttachControl(new ig::ILambdaControl(valR,
        [=](ig::ILambdaControl* pC, ig::IGraphics& gg, ig::IRECT& rr)
      {
        const bool autoOn = pC->GetDelegate()->GetParam((int)kParamAuto)->Bool();
        const ig::IColor vcol(153, UX::TextBlack.R, UX::TextBlack.G, UX::TextBlack.B);
        if(param == kParamFocus && autoOn)
        {
          const double norm = pC->GetDelegate()->GetParam((int)kParamFocus)->GetNormalized();
          const int idx = QDivIndexFromNorm(norm);
          char buf[32]; std::snprintf(buf, sizeof(buf), "%s  SYNC", kQDIVS[idx].name);
          gg.DrawText(ig::IText(13, vcol, nullptr, ig::EAlign::Center), buf, rr);
        }
        else
        {
          const double v = pC->GetDelegate()->GetParam(param)->Value();
          char buf[48];
          if(param == kParamMix) std::snprintf(buf, sizeof(buf), "%.1f %%", v);
          else                   std::snprintf(buf, sizeof(buf), "%.1f ms", v);
          gg.DrawText(ig::IText(13, vcol, nullptr, ig::EAlign::Center), buf, rr);
        }
      }));
    };
    attachValueBelow(rMix,  (int)kParamMix);

    ig::IRECT rTime(autoRow.MW() - kKnobSize*0.5f, rowTop,
                    autoRow.MW() + kKnobSize*0.5f, rowTop + kKnobSize);
    g->AttachControl(new FlatPointerKnob(rTime, (int)kParamFocus, -225.f, 45.f));
    drawLabel(rTime, "REVERB GAIN");
    attachValueBelow(rTime, (int)kParamFocus);

    // ROOMS & BYPASS
    const float rightPad = 30.f;
    const float roomsW   = 120.f; // acortados
    const float roomsH   = 32.f;
    const float bypX     = card.R - roomsW - rightPad - 10.f; // ← mover 10 px a la izquierda
    const float margin   = 16.f;
    const float bypY     = (rTime.MH() - roomsH * 0.5f) + 26.f;
    const float roomsY   = bypY - margin - roomsH;

    ig::IRECT roomsBtn(bypX, roomsY, bypX + roomsW, roomsY + roomsH);
    roomsBtn = roomsBtn.Intersect(card);
    g->AttachControl(new RoomsTabPill(roomsBtn, (int)kParamRoom));

    ig::IRECT bypBtn(bypX, bypY, bypX + roomsW, bypY + roomsH);
    g->AttachControl(new BypassTabPill(bypBtn, (int)kParamBypass), kTagBypass);

    // Tabs de perfil (↓ bajamos 10 px extra)
    {
      ig::IRECT tabsR = card.GetFromBottom(104.f).GetCentredInside(520.f, 32.f);
      tabsR.Translate(0.f, 17.f); // antes 7.f
      g->AttachControl(new ModeTabsControl(tabsR, (int)kParamProfile,
                        {"VOCAL","DRUM","INSTRUMENT","BASS"}));
    }
    
    // License dialog overlay (non-interactive background) - attach first so it's behind
    auto* overlay = new LicenseDialogOverlay(g->GetBounds());
    overlay->SetVisible(false);
    overlay->SetIgnoreMouse(true);  // Overlay never captures mouse
    g->AttachControl(overlay, 2004);  // Use next tag for overlay (2003 + 1)
    
    // License dialog (initially hidden via mVisible flag) - attach LAST so it's on top of everything
    const float dialogW = 480.f;
    const float dialogH = 320.f;
    ig::IRECT dialogRect(card.MW() - dialogW * 0.5f, card.MH() - dialogH * 0.5f,
                        card.MW() + dialogW * 0.5f, card.MH() + dialogH * 0.5f);
    auto* licenseDialog = new LicenseDialogControl(dialogRect, kTagLicenseDialog);
    licenseDialog->SetIgnoreMouse(false);  // Make sure it can receive mouse events
    // Attach at the very end so dialog appears on top of all other controls
    // This ensures dialog captures all mouse events within its bounds
    g->AttachControl(licenseDialog, kTagLicenseDialog);

    if (GetParam((int)kParamAuto)->Bool())
      ApplyAutoTargetsUI();
  };
#endif
}

// ====== DSP Mejorado: combs modulados + TPT LPF + retardo fraccional ======
namespace {

inline float zapDenorm(float x){ return (std::fabs(x) < 1e-20f ? 0.f : x); }

struct LFO {
  float sr = 44100.f, ph = 0.f, inc = 0.f;
  void setup(float sampleRate, float freq){ sr = sampleRate; inc = (float)(2.0*kPI*freq/sr); }
  inline float process(){ ph += inc; if(ph > (float)(2.0*kPI)) ph -= (float)(2.0*kPI); return std::sinf(ph); }
};

struct FractionalDelay {
  std::vector<float> buf;
  int w = 0;
  void setLen(int n){ buf.assign(std::max(4,n), 0.f); w = 0; }
  inline float readFrac(float dSamples) const
  {
    const int size = (int)buf.size();
    float r = (float)w - dSamples;
    while(r < 0.f) r += (float)size;
    int i0 = (int) r;
    int i1 = (i0 + 1) % size;
    float t = r - (float)i0;
    float y = buf[i0] + (buf[i1] - buf[i0]) * t;
    return y;
  }
  inline void write(float x)
  {
    buf[w] = x;
    if(++w >= (int)buf.size()) w = 0;
  }
};

struct OnePoleLPF_TPT {
  float g = 0.0f;
  float s = 0.0f;
  void setup(float sr, float fc){
    fc = std::max(20.f, std::min(fc, sr*0.45f));
    g = std::tan(kPI * fc / sr);
  }
  inline float process(float x){
    float v = (x - s) / (1.0f + g);
    float y = v + s;
    s = y + v*g;
    return y;
  }
  void reset(){ s = 0.f; }
};

struct Allpass {
  std::vector<float> buf; int idx=0; float g=0.7f;
  void setLen(int n){ buf.assign(std::max(2,n),0.f); idx=0; }
  inline float process(float x){
    float y=-x+buf[idx];
    buf[idx]=x+y*g;
    if(++idx>=(int)buf.size()) idx=0;
    return zapDenorm(y);
  }
};

struct ModComb {
  FractionalDelay dL;
  OnePoleLPF_TPT  lpf;
  LFO             lfo;
  float fb = 0.7f;
  float baseDelay = 0.f;   // samples
  float modDepth  = 8.f;   // ± samples

  void setLenSamples(float lenSamples, float sr)
  {
    baseDelay = std::max(2.f, lenSamples);
    dL.setLen((int)std::ceil(baseDelay + modDepth + 4.f));
    lpf.setup(sr, 6000.f);
    lfo.setup(sr, 0.18f);
  }
  void setDampByTone(float sr, float tone) // 0..1
  {
    float fc = 2000.f + (1.f - tone) * 10000.f;
    lpf.setup(sr, fc);
  }
  inline float process(float x)
  {
    float m = lfo.process();
    float d = baseDelay + m * modDepth;
    float y = dL.readFrac(d);
    float z = lpf.process(y);
    dL.write(zapDenorm(x + fb * z));
    return zapDenorm(y);
  }
  void reset(){ lpf.reset(); }
};

struct AutoReverbDSP
{
  static constexpr int kNCombs=4, kNAll=2;
  ModComb combL[kNCombs], combR[kNCombs];
  Allpass apL[kNAll], apR[kNAll];
  std::vector<float> preL, preR; int w=0; int readDist=0; float sr=44100.f;

  void Reset(double sampleRate)
  {
    sr=(float)sampleRate;
    const float combMs[kNCombs]={29.7f,37.1f,41.1f,43.7f};
    for(int i=0;i<kNCombs;i++){
      float lenSampL = combMs[i]*0.001f*sr;
      float lenSampR = (combMs[i]*0.001f + 0.023f)*sr;
      combL[i].modDepth = 7.f + i*1.5f;
      combR[i].modDepth = 8.f + i*1.5f;
      combL[i].setLenSamples(lenSampL, sr);
      combR[i].setLenSamples(lenSampR, sr);
    }
    const float apMs[kNAll]={5.0f,7.7f};
    for(int i=0;i<kNAll;i++){
      int nL=(int)std::round(apMs[i]*0.001f*sr);
      int nR=(int)std::round((apMs[i]*0.001f+0.011f)*sr);
      apL[i].setLen(nL); apR[i].setLen(nR);
    }
    const int preMax=std::max(2,(int)std::round(0.120f*sr)); preL.assign(preMax,0.f); preR.assign(preMax,0.f); w=0; readDist=0;
  }

  void UpdateParams(float rt60Ms,float dampTone,float preDelayMs)
  {
    rt60Ms=std::max(1.f,rt60Ms); const float rt60=rt60Ms*0.001f;
    for(int i=0;i<kNCombs;i++){
      float tL = combL[i].baseDelay / sr;
      float tR = combR[i].baseDelay / sr;
      combL[i].fb = std::min(0.999f, std::pow(10.f,(-3.f*tL)/rt60));
      combR[i].fb = std::min(0.999f, std::pow(10.f,(-3.f*tR)/rt60));
      combL[i].setDampByTone(sr, dampTone);
      combR[i].setDampByTone(sr, dampTone);
    }
    readDist=std::clamp((int)std::round(preDelayMs*0.001f*sr),0,(int)preL.size()-1);
  }

  inline void Process(float inL,float inR,float& outL,float& outR)
  {
    const int size=(int)preL.size(); int r=w-readDist; if(r<0) r+=size;
    float xL=preL[r], xR=preR[r]; preL[w]=inL; preR[w]=inR; if(++w>=size) w=0;

    float sumL=0.f,sumR=0.f;
    for(int i=0;i<kNCombs;i++){ sumL+=combL[i].process(xL); sumR+=combR[i].process(xR); }
    sumL*=1.f/(float)kNCombs; sumR*=1.f/(float)kNCombs;

    for(int i=0;i<kNAll;i++){ sumL=apL[i].process(sumL); sumR=apR[i].process(sumR); }

    outL=zapDenorm(sumL); outR=zapDenorm(sumR);
  }
};

static AutoReverbDSP sRev;

} // namespace

void IPlugEffect::OnReset()
{
  mSampleRate = GetSampleRate();

  for (int n = 0; n < kSpecFFTSize; ++n)
    mHann[n] = 0.5f * (1.f - std::cos(2.f * kPI * (float)n / (float)(kSpecFFTSize-1)));

  const float fLo = 50.f, fHi = 16000.f;
  for (int i = 0; i < (int)mBandFreq.size(); ++i)
  {
    const float t = (float)i / (float)(mBandFreq.size()-1);
    mBandFreq[i] = fLo * std::pow(fHi/fLo, t);
  }
  for (int b = 0; b < (int)mBandFreq.size(); ++b)
  {
    const float kbin = std::round((float)kSpecFFTSize * mBandFreq[b] / (float)mSampleRate);
    const float w    = 2.f * kPI * kbin / (float)kSpecFFTSize;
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

  if (sAutoCooldownTicks > 0)
    --sAutoCooldownTicks;

  if (autoOn && sAutoCooldownTicks == 0)
  {
    const double bpm = std::max(1.0, (double)GetTempo());
    const bool bpmChanged = (std::abs(bpm - mLastAutoBPM) > 0.01);
    if (bpmChanged || (++gAutoIdleTick % 6 == 0))
      ApplyAutoTargetsUI();
  }
  
#if IPLUG_EDITOR
  // Update license dialog if visible
  if (GetUI())
  {
    if (auto* dlg = GetUI()->GetControlWithTag(kTagLicenseDialog))
    {
      if (auto* licenseDlg = dynamic_cast<LicenseDialogControl*>(dlg))
      {
        if (!licenseDlg->IsHidden())
          dlg->SetDirty(false);
      }
      else
      {
        dlg->SetDirty(false);
      }
    }
  }

  mLicenseManager.TickAutoRenew();
  if (auto* ui = GetUI())
  {
    std::string msg;
    bool ok = false;
    bool loginRequired = false;
    std::string loginUrl;
    if (mLicenseManager.ConsumeActivationMessage(msg, ok, loginRequired, loginUrl))
    {
      if (auto* dlg = dynamic_cast<LicenseDialogControl*>(ui->GetControlWithTag(kTagLicenseDialog)))
      {
        dlg->SetMessage(msg.c_str(), ok);
        dlg->SetLoginState(loginRequired, loginUrl);
        if (ok)
          dlg->HideDialog();
      }
      if (loginRequired && !loginUrl.empty())
        FO_OpenUrlInBrowser(loginUrl);
      ui->SetAllControlsDirty();
    }
  }
#endif
}

#if IPLUG_EDITOR
void IPlugEffect::OnUIOpen()
{
  Plugin::OnUIOpen();
  
  // Don't auto-show license dialog, let user click license button
}

void IPlugEffect::OnLicenseEntered(const std::string& serial, const std::string& email)
{
  if (GetUI())
  {
    if (auto* dlg = dynamic_cast<LicenseDialogControl*>(GetUI()->GetControlWithTag(kTagLicenseDialog)))
      dlg->SetMessage("Validating with futureoneaudio.com", true);
  }

  mLicenseManager.StartActivation(serial, email);
}

void IPlugEffect::OnDeactivateRequested()
{
  if (GetUI())
  {
    if (auto* dlg = dynamic_cast<LicenseDialogControl*>(GetUI()->GetControlWithTag(kTagLicenseDialog)))
      dlg->SetMessage("Deactivating...", true);
  }

  mLicenseManager.StartDeactivation();
}
#endif

void IPlugEffect::ShowLicenseDialog()
{
#if IPLUG_EDITOR
  if (!GetUI())
    return;
    
  // Find the dialog control by tag - the tag is set in the constructor
  ig::IControl* dlg = GetUI()->GetControlWithTag(kTagLicenseDialog);
  if (!dlg)
  {
    // Dialog not found - this means it wasn't created or tag is wrong
    return;
  }
  
  // Cast to LicenseDialogControl and show it
  LicenseDialogControl* licenseDlg = dynamic_cast<LicenseDialogControl*>(dlg);
  if (licenseDlg)
  {
    licenseDlg->ClearMessage();
    licenseDlg->Show();  // This sets mVisible=true, Hide(false), and forces redraw
  }
  else
  {
    // Fallback if cast fails - try to show it anyway
    dlg->Hide(false);
    dlg->SetDirty(true);
    GetUI()->SetAllControlsDirty();
  }
#endif
}
#if defined(IPLUG_DSP)
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const double fs = GetSampleRate();
  
  // Update license demo timer
  const double blockSeconds = (fs > 0.0 ? (double) nFrames / fs : 0.0);
  mLicenseManager.UpdateDemoTimer(blockSeconds);
  
  // Check if muted (demo mode)
  const bool isMuted = mLicenseManager.IsMuted();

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

  // --- medición para meter + AUTO ---
  double accIn  = 0.0;
  double accOut = 0.0;
  int    cnt    = 0;
  float  framePeak = 0.f;
  bool   frameClip = false;

  for (int s = 0; s < nFrames; ++s)
  {
    const float inL = (nIn > 0 ? (float)inputs[0][s] : 0.f);
    const float inR = (nIn > 1 ? (float)inputs[1][s] : inL);
    const float monoIn  = 0.5f * (inL + inR);

    float outL = inL, outR = inR;

    // Demo/invalid mute applied here.
    if (isMuted)
    {
      // Demo mode mute period - silence output
      outL = 0.f;
      outR = 0.f;
    }
    else if(!bypass)
    {
      float wetL=0.f, wetR=0.f;
      sRev.Process(inL, inR, wetL, wetR);
      outL = (1.f - mix)*inL + mix*wetL;
      outR = (1.f - mix)*inR + mix*wetR;
    }

    const float monoOut = 0.5f * (outL + outR);

    accIn  += (double)monoIn  * (double)monoIn;
    accOut += (double)monoOut * (double)monoOut;
    ++cnt;

    framePeak = std::max(framePeak, std::fabs(monoOut));
    if (std::fabs(outL) > 0.999f || std::fabs(outR) > 0.999f)
      frameClip = true;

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
    float rmsIn  = (float) std::sqrt(accIn  / (double)cnt);
    float rmsOut = (float) std::sqrt(accOut / (double)cnt);

    // para el medidor
    gVisRmsLin.store(std::clamp(rmsOut, 1e-6f, 1.0f), std::memory_order_relaxed);
    gVisPeakLin.store(std::clamp(framePeak, 1e-6f, 1.0f), std::memory_order_relaxed);
    if (frameClip) gVisClip.store(true, std::memory_order_relaxed);

    // para AUTO
    const float prev = gAutoRMS.load(std::memory_order_relaxed);
    gAutoRMS.store(prev*0.95f + std::clamp(rmsIn*2.0f, 0.f, 1.f)*0.05f, std::memory_order_relaxed);

    if(mSpecWritePos >= kSpecFFTSize)
    {
      const int   N = kSpecFFTSize;
      const float hannCoherentGain = 0.5f;
      const float norm = (float)N * hannCoherentGain;

      double accWin = 0.0;
      for (int n = 0; n < N; ++n)
        accWin += (double)mSpecBufOut[n] * (double)mSpecBufOut[n];
      const float rmsOutWin = std::sqrt((float)(accWin / (double)N));

      auto goertzelMagLin = [&](const float* buf, int b)->float
      {
        const float coeff = 2.f * mGoertCos[b];
        float s1=0.f, s2=0.f;
        for (int n=0; n<N; ++n)
        {
          const float x = buf[n] * mHann[n];
          const float s0 = x + coeff*s1 - s2; s2 = s1; s1 = s0;
        }
        const float real = s1 - s2 * mGoertCos[b];
        const float imag = s2 * mGoertSin[b];
        float mag = std::sqrt(real*real + imag*imag) / std::max(1e-9f, norm);
        return std::clamp(mag, 1e-9f, 1.0f);
      };

      std::array<float, SpectrumControl::kBands> linIn{}, linOut{};
      double bandsEnergyIn = 0.0, bandsEnergyOut = 0.0;

      for(int b=0;b<(int)linIn.size();++b)
      {
        linIn [b] = goertzelMagLin(mSpecBuf.data(),    b);
        linOut[b] = goertzelMagLin(mSpecBufOut.data(), b);
        bandsEnergyIn  += (double)linIn [b] * (double)linIn [b];
        bandsEnergyOut += (double)linOut[b] * (double)linOut[b];
      }

      const int B = (int)linOut.size();
      const float rmsBandsIn  = std::sqrt((float)(bandsEnergyIn  / std::max(1, B)));
      const float rmsBandsOut = std::sqrt((float)(bandsEnergyOut / std::max(1, B)));

      const float dbRMS_Out   = 20.f * std::log10(std::max(rmsOutWin, 1e-9f));
      const float dbRMS_B_Out = 20.f * std::log10(std::max(rmsBandsOut, 1e-9f));
      const float dbRMS_In    = 20.f * std::log10(std::max(rmsOutWin, 1e-9f));
      const float dbRMS_B_In  = 20.f * std::log10(std::max(rmsBandsIn,  1e-9f));

      const float offsetOutDB = dbRMS_Out - dbRMS_B_Out;
      const float offsetInDB  = dbRMS_In  - dbRMS_B_In;

      for(int b=0;b<(int)linIn.size();++b)
      {
        const float dbIn  = 20.f * std::log10(linIn [b]) + offsetInDB;
        const float dbOut = 20.f * std::log10(linOut[b]) + offsetOutDB;

        const float vi = Clip01((dbIn  + 60.f)/60.f);
        const float vo = Clip01((dbOut + 60.f)/60.f);

        mSpecInSmooth[b] = 0.80f * mSpecInSmooth[b] + 0.20f * vi;
        mSpecSmooth  [b] = 0.80f * mSpecSmooth  [b] + 0.20f * vo;
      }

      // mantener coherencia con el medidor
      gVisRmsLin.store(std::clamp(rmsOutWin, 1e-6f, 1.0f), std::memory_order_relaxed);

      mSpecWritePos = 0;
      mSpecDirty.store(true, std::memory_order_relaxed);
    }
  }
}
#endif

#include "LicenseManager.cpp"
