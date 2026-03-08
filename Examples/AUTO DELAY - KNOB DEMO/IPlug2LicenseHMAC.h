#pragma once
#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"
#include <cstring>

namespace iplug {
namespace lic_hmac {

using namespace iplug;
using namespace iplug::igraphics;

struct Tags
{
  int TagDimBG     = 43000;
  int TagPanel     = 43001;
  int TagTitle     = 43002;
  int TagSerialBox = 43003;
  int TagPaste     = 43004;
  int TagActivate  = 43005;
  int TagDemo      = 43006;
  int TagChip      = 43007;
  int TagHiddenTE  = 43008;
};

class Module
{
public:
  void SetSampleRate(double sr) { mSR = (sr > 0 ? sr : 44100.); }
  bool IsLicensed() const { return mLicensed; }

  void SetPendingSerial(const char* s)
  {
    if (!s) { mPending[0] = 0; return; }
    std::strncpy(mPending, s, sizeof(mPending)-1);
    mPending[sizeof(mPending)-1] = 0;
  }
  const char* PendingSerial() const { return mPending; }

  bool TryActivate(const char* serial)
  {
    if (!serial) return false;
    const size_t n = std::strlen(serial);
    if (n >= 12) // criterio simple para demo
    {
      mLicensed = true;
      std::strncpy(mSerial, serial, sizeof(mSerial)-1);
      mSerial[sizeof(mSerial)-1] = 0;
      return true;
    }
    return false;
  }

  void ScheduleDemo(int nFrames, double sr)
  {
    if (sr > 0.) mSR = sr;
    if (mLicensed) return;
    const int period = (int)(12.0 * mSR);
    const int mute   = (int)( 2.0 * mSR);
    mDemoCursor += nFrames;
    mMuteNow = ((mDemoCursor % period) < mute);
  }

  template<typename T>
  void ApplyDemoMute(T** outs, int nFrames, int nOut)
  {
    if (mLicensed || !mMuteNow || !outs) return;
    for (int c = 0; c < nOut; ++c)
      if (outs[c])
        for (int i = 0; i < nFrames; ++i)
          outs[c][i] = (T)0;
  }

  struct LicBlob
  {
    uint32_t magic;
    uint8_t  lic;
    char     serial[128];
  };

  bool Serialize(IByteChunk& chunk) const
  {
    LicBlob b{};
    b.magic = 0x4C49434B; // 'LICK'
    b.lic   = mLicensed ? 1 : 0;
    std::strncpy(b.serial, mSerial, sizeof(b.serial)-1);
    b.serial[sizeof(b.serial)-1] = 0;
    chunk.Put(&b); // templado: un solo argumento
    return true;
  }

  int Unserialize(const IByteChunk& chunk, int pos)
  {
    LicBlob b{};
    pos = chunk.Get(&b, pos); // 2 args: ptr + pos
    if (pos >= 0 && b.magic == 0x4C49434B)
    {
      mLicensed = (b.lic != 0);
      std::strncpy(mSerial, b.serial, sizeof(mSerial)-1);
      mSerial[sizeof(mSerial)-1] = 0;
    }
    return pos;
  }

private:
  bool   mLicensed   = false;
  bool   mMuteNow    = false;
  int    mDemoCursor = 0;
  double mSR         = 44100.0;
  char   mSerial[128]{};
  char   mPending[128]{};
};

// Muestra/oculta todos los controles del overlay
inline void ShowLicenseOverlay(IGraphics* g, const Tags& t, bool show)
{
  if (!g) return;
  const int ids[] = { t.TagDimBG, t.TagPanel, t.TagTitle, t.TagSerialBox, t.TagPaste, t.TagActivate, t.TagDemo };
  for (int id : ids)
    if (auto* c = g->GetControlWithTag(id))
    {
      c->Hide(!show);
      c->SetDirty(false);
    }

  // El chip (botón LICENSE) siempre visible
  if (auto* chip = g->GetControlWithTag(t.TagChip))
  {
    chip->Hide(false);
    chip->SetDirty(false);
  }

  g->SetAllControlsDirty();
}

// Cierra overlay (para demo o activado)
inline void EnterDemoModeUI(IGraphics* g, const Tags& t)
{
  ShowLicenseOverlay(g, t, /*show=*/false);
}

// Text entry “dummy” compatible con ramas antiguas
class SerialEntryControl : public ITextControl
{
public:
  SerialEntryControl(const IRECT& r, Module& lic)
  : ITextControl(r, "", IText(1)), mLic(lic)
  {
    Hide(true); // no visible; sirve para lanzar Prompt
  }

  void Prompt(IGraphics* g, const IRECT& where)
  {
    if (g) g->PromptUserInput(this, where, mLic.PendingSerial()); // 3 args
  }

  // Firmas comunes SIN override para no romper con tu base
  void OnTextEntryCompletion(const char* str)
  {
    mLic.SetPendingSerial(str ? str : "");
    SetStr(mLic.PendingSerial());
  }

  void OnTextEntryCompletion(const WDL_String& s)
  {
    mLic.SetPendingSerial(s.Get());
    SetStr(mLic.PendingSerial());
  }

private:
  Module& mLic;
};

// Crea el overlay y el chip "LICENSE"
inline void AttachLicenseUI(IGraphics* g, Plugin& /*plug*/, Module& lic, const Tags& tags,
                            int chipW=72, int chipH=22)
{
  if (!g) return;

  const IRECT bounds = g->GetBounds();

  // Botón chip LICENSE arriba-dcha
  {
    const float pad = 10.f;
    const IRECT r(bounds.R - pad - (float)chipW, bounds.T + pad,
                  bounds.R - pad,                 bounds.T + pad + (float)chipH);

    auto openPanel = [=](IControl*){ ShowLicenseOverlay(g, tags, true); };
    auto* chip = new IVButtonControl(r, openPanel, "LICENSE");
    chip->SetTooltip("Open license panel");
    g->AttachControl(chip, tags.TagChip);
  }

  // Fondo oscurecido
  {
    auto* dim = new IPanelControl(bounds, IColor(160, 0,0,0));
    dim->Hide(lic.IsLicensed());
    g->AttachControl(dim, tags.TagDimBG);
  }

  // Panel central
  const IRECT panelR = bounds.GetCentredInside(bounds.W() * 0.78f, bounds.H() * 0.62f);
  {
    auto* p = new IPanelControl(panelR, IColor(255, 30,32,36));
    p->Hide(lic.IsLicensed());
    g->AttachControl(p, tags.TagPanel);
  }

  // Título
  {
    const IRECT r = panelR.GetFromTop(40.f).GetPadded(-12.f);
    auto* t = new ITextControl(r, "ENTER A LICENSE OR USE DEMO MODE",
                               IText(20, IColor(255,240,240,240), nullptr, EAlign::Center, EVAlign::Middle));
    t->Hide(lic.IsLicensed());
    g->AttachControl(t, tags.TagTitle);
  }

  // Caja del serial (visual)
  const IRECT serialR = panelR.GetCentredInside(panelR.W()*0.70f, 34.f).GetTranslated(0.f, -16.f);
  {
    auto* sbox = new IPanelControl(serialR, IColor(255, 245,245,245));
    sbox->Hide(lic.IsLicensed());
    g->AttachControl(sbox, tags.TagSerialBox);
  }

  // Entrada oculta (para Prompt)
  SerialEntryControl* sEntry = new SerialEntryControl(serialR, lic);
  g->AttachControl(sEntry, tags.TagHiddenTE);

  // Botón PASTE
  {
    const IRECT r = serialR.GetFromLeft(90.f).GetTranslated(0.f, 46.f);
    auto onPaste = [=](IControl*){ sEntry->Prompt(g, serialR.GetPadded(-6.f)); };
    auto* b = new IVButtonControl(r, onPaste, "PASTE");
    b->Hide(lic.IsLicensed());
    g->AttachControl(b, tags.TagPaste);
  }

  // Botón ACTIVATE
  {
    const IRECT r = serialR.GetFromRight(120.f).GetTranslated(0.f, 46.f);
    auto onActivate = [=, &lic](IControl*)
    {
      const char* s = sEntry->GetStr();
      if (!s || !*s) s = lic.PendingSerial();
      if (lic.TryActivate(s))
        EnterDemoModeUI(g, tags);
    };
    auto* b = new IVButtonControl(r, onActivate, "ACTIVATE");
    b->Hide(lic.IsLicensed());
    g->AttachControl(b, tags.TagActivate);
  }

  // Botón DEMO MODE
  {
    const IRECT r = panelR.GetFromBottom(48.f).GetCentredInside(160.f, 32.f).GetTranslated(0.f, -8.f);
    auto onDemo = [=](IControl*){ EnterDemoModeUI(g, tags); };
    auto* b = new IVButtonControl(r, onDemo, "DEMO MODE");
    b->Hide(lic.IsLicensed());
    g->AttachControl(b, tags.TagDemo);
  }

  if (lic.IsLicensed())
    ShowLicenseOverlay(g, tags, false);
}

// Atajos para usar desde el plug-in
inline void SerializeInto(Module& lic, IByteChunk& chunk, bool& ok){ ok &= lic.Serialize(chunk); }
inline int  UnserializeFrom(Module& lic, const IByteChunk& chunk, int startPos){ return lic.Unserialize(chunk,startPos); }
inline void DemoSchedule(Module& lic, int nFrames, double sr){ lic.ScheduleDemo(nFrames, sr); }
template<typename T> inline void DemoApplyMute(Module& lic, T** outs, int nFrames, int nOut){ lic.ApplyDemoMute(outs,nFrames,nOut); }

}} // namespace iplug::lic_hmac
