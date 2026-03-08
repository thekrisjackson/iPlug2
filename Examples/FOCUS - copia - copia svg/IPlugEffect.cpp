#include "config.h"                // asegura tus macros (PLUG_NAME, etc.)
#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include <cmath>

using namespace iplug;
using namespace igraphics;

// ---- RUTAS (por si no están en config.h) ----
#ifndef ROBOTO_PATH
  #define ROBOTO_PATH "resources/fonts/Roboto-Regular.ttf"
#endif
#ifndef KNOB_TERMES_PATH
  #define KNOB_TERMES_PATH "resources/svg/knob-termes.svg"
#endif
#ifndef KNOB_TERMES_FN
  #define KNOB_TERMES_FN "KNOB_TERMES_FN"
#endif
#ifndef KNOB_TERMES_PNG_PATH
  #define KNOB_TERMES_PNG_PATH "resources/png/knob-termes.png"
#endif
#ifndef PANEL_METAL_PATH
  #define PANEL_METAL_PATH "resources/img/panel_metal.png"
#endif
#ifndef PANEL_METAL_FN
  #define PANEL_METAL_FN "PANEL_METAL_FN"
#endif
#ifndef ROBOTO_FN
  #define ROBOTO_FN "ROBOTO_FN"
#endif

// ----------------- Plugin -----------------
IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 0)) // numParams, numPresets (rama clásica)
{
  GetParam(kParamMix)->InitDouble("Mix", 50.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamTune)->InitDouble("Tune", 0.50, 0.0, 1.0, 0.01, "");
  GetParam(kParamBypass)->InitBool("Bypass", false, "");

  MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS);
}

// ----------------- UI -----------------
void IPlugEffect::OnUIOpen()
{
  IGraphics* g = GetUI();
  if (!g) return;

  // Fuente: primero por ruta, luego por nombre de recurso
  if (!g->LoadFont("Roboto-Regular", ROBOTO_PATH))
    g->LoadFont("Roboto-Regular", ROBOTO_FN);

  const IRECT b = g->GetBounds();

  // Fondo opcional
  {
    IBitmap bg = g->LoadBitmap(PANEL_METAL_PATH, 1);
    if (!bg.GetAPIBitmap())
      bg = g->LoadBitmap(PANEL_METAL_FN, 1);

    if (bg.GetAPIBitmap())
    {
      struct BG : public IControl {
        IBitmap mBmp; BG(const IRECT& r, const IBitmap& bmp) : IControl(r), mBmp(bmp) {}
        void Draw(IGraphics& gg) override { gg.DrawBitmap(mBmp, mRECT); }
      };
      g->AttachControl(new BG(b, bg));
    }
    else
    {
      g->FillRect(IColor(255, 18,20,24), b);
    }
  }

  // Layout (MIX, TUNE, zona derecha para BYPASS)
  const float kSize = (float) std::min(b.W(), b.H()) * 0.28f;
  IRECT rTune = b.GetCentredInside((int)kSize).GetTranslated(0, 40);
  IRECT rMix  = rTune.GetTranslated(-(int)(kSize * 1.20f), 0);
  IRECT rRight= rTune.GetTranslated( (int)(kSize * 1.20f), 0);

  // Fallback PNG cacheado (estático con ctor por defecto disponible)
  static bool sTriedPng = false;
  static IBitmap sKnobPNG;
  if (!sTriedPng)
  {
    sKnobPNG = g->LoadBitmap(KNOB_TERMES_PNG_PATH, 1);
    sTriedPng = true;
  }

  // Control de knob por PNG (sin clipping)
  struct PngKnob final : IKnobControlBase
  {
    IBitmap mBmp;
    PngKnob(const IRECT& b, int p, const IBitmap& bmp) : IKnobControlBase(b,p), mBmp(bmp) {}

    void Draw(IGraphics& gg) override
    {
      const float side = std::min(mRECT.W(), mRECT.H());
      IRECT box = mRECT.GetCentredInside((int)side).GetPadded(-6.f);

      gg.DrawBitmap(mBmp, box);

      // Corona para “contener” el glow (sin PathClip)
      gg.PathClear();
      gg.PathEllipse(box.MW(), box.MH(), box.W()*0.5f-1.f, box.H()*0.5f-1.f);
      gg.PathStroke(IColor(200, 10,10,10), 2.0f);

      // Aguja (firma antigua: 6º IBlend*, 7º grosor)
      const float ang = (-135.f * 0.01745329252f) + (float)GetValue() * (270.f * 0.01745329252f);
      const float cx = mRECT.MW(), cy = mRECT.MH();
      const float r1 = mRECT.W() * 0.18f, r2 = mRECT.W() * 0.40f;
      gg.DrawLine(IColor(255, 234,177, 38),
                  cx + r1*std::cos(ang), cy + r1*std::sin(ang),
                  cx + r2*std::cos(ang), cy + r2*std::sin(ang),
                  nullptr, 2.0f);
    }
  };

  // Helper: intenta SVG “al vuelo” (inicialización inmediata) y si no, PNG
  auto attachKnob = [&](const IRECT& r, int paramIdx)
  {
#if defined(IGRAPHICS_SKIA) || defined(IGRAPHICS_NANOVG)
    {
      // Cargar e inicializar de inmediato (sin declarar ISVG sin valor)
      ISVG svgLoaded = g->LoadSVG(KNOB_TERMES_PATH);
      if (!svgLoaded.IsValid())
        svgLoaded = g->LoadSVG(KNOB_TERMES_FN);

      if (svgLoaded.IsValid())
      {
        g->AttachControl(new ISVGKnobControl(r, svgLoaded, paramIdx));
        return;
      }
    }
#endif
    // PNG fallback
    if (sKnobPNG.GetAPIBitmap())
    {
      g->AttachControl(new PngKnob(r, paramIdx, sKnobPNG));
    }
    else
    {
      g->AttachControl(new ITextControl(r, "KNOB ASSET NOT FOUND",
                        IText(14.f, IColor(255,255,80,80), "Roboto-Regular",
                              EAlign::Center, EVAlign::Middle)));
    }
  };

  // Adjuntar knobs
  attachKnob(rMix,  (int)kParamMix);
  attachKnob(rTune, (int)kParamTune);

  // Labels
  const IText labelTxt{14.f, IColor(255, 230, 230, 230), "Roboto-Regular",
                       EAlign::Center, EVAlign::Top};
  g->AttachControl(new ITextControl(rMix.GetTranslated(0,(int)(kSize*0.60f)),  "MIX",  labelTxt));
  g->AttachControl(new ITextControl(rTune.GetTranslated(0,(int)(kSize*0.60f)), "TUNE", labelTxt));

  // BYPASS
  IRECT rByp = rRight.GetTranslated(0, (int)(kSize*0.35f)).GetMidHPadded((int)(kSize*0.45f)).GetTranslated(0, 8);
  g->AttachControl(new IVSwitchControl(rByp, kParamBypass, "BYPASS"));

  // Título
  IRECT rTitle = b.GetFromTop(28).GetPadded(0, 6, 0, 0);
  const IText titleTxt{18.f, IColor(255, 240, 240, 240), "Roboto-Regular",
                       EAlign::Center, EVAlign::Middle};
  g->AttachControl(new ITextControl(rTitle, "FUTURE TUNE — Knob SVG/PNG", titleTxt));
}

// ----------------- DSP -----------------
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const bool bypass = GetParam(kParamBypass)->Bool();
  const double mix = GetParam(kParamMix)->Value() / 100.0;

  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();
  const int nCh  = std::min(nIn, nOut);

  for (int ch = 0; ch < nCh; ++ch)
  {
    const sample* in = inputs[ch];
    sample* out = outputs[ch];

    for (int i = 0; i < nFrames; ++i)
    {
      sample dry = in[i];
      sample wet = dry; // TODO: tu DSP real aquí
      sample y = (sample)((1.0 - mix) * dry + mix * wet);
      out[i] = bypass ? dry : y;
    }
  }
}
