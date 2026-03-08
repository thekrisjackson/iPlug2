// IPlugEffect.cpp — Mic Rack (AUTO solo en pestañas; sin botón AUTO junto a BYPASS)
#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <string>

using namespace iplug;
using namespace igraphics;

//================ helpers ================
static inline double Lerp(double a, double b, double t) { return a + (b - a) * t; }

// Bits del profile (coincide con tu .h): [AIR NOISE WARM AUTO] -> 0..15
static constexpr int BIT_AIR  = 1 << 0;
static constexpr int BIT_NOI  = 1 << 1;
static constexpr int BIT_WARM = 1 << 2;
static constexpr int BIT_AUTO = 1 << 3;

// -----------------------------------------------------------------------------
// OVERLAY OSCURO DETRÁS DEL DIÁLOGO
// -----------------------------------------------------------------------------
class LicenseDialogOverlay final : public IControl
{
public:
  LicenseDialogOverlay(const IRECT& bounds)
  : IControl(bounds)
  {
    SetIgnoreMouse(true); // no captura ratón
  }

  bool IsHit(float, float) const override { return false; }

  void Draw(IGraphics& g) override
  {
    if (mVisible)
      g.FillRect(IColor(180, 0, 0, 0), mRECT);
  }

  void SetVisible(bool visible)
  {
    mVisible = visible;
    SetDirty(true);
  }

private:
  bool mVisible = false;
};

// -----------------------------------------------------------------------------
// LICENSE DIALOG
// -----------------------------------------------------------------------------
class LicenseDialogControl final : public IControl
{
public:
  LicenseDialogControl(const IRECT& bounds, int /*tag*/)
  : IControl(bounds, kNoParameter)
  {
    mMessage[0] = '\0';
    mVisible = false;
    mActivateClicked = false;
    SetIgnoreMouse(false);
  }

  // ----------------------------------------------------------
  // DIBUJO
  // ----------------------------------------------------------
  void Draw(IGraphics& g) override
  {
    if (!mVisible)
      return;

    const float R = 12.f;
    const IColor bgCol(240, 20, 22, 26);
    const IColor borderCol(200, 100, 105, 110);

    g.FillRoundRect(bgCol, mRECT, R);
    g.PathRoundRect(mRECT, R);
    g.PathStroke(borderCol, 2.f, IStrokeOptions(), nullptr);

    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);

    // Título
    g.DrawText(IText(24, IColor(255, 245, 194, 26), "Roboto-Regular",
                     EAlign::Center, EVAlign::Top),
               "License Activation",
               IRECT(content.L, content.T, content.R, content.T + 40.f));

    float y = content.T + 50.f;

    // Mensaje (ok / error)
    if (mMessage[0] != '\0')
    {
      IColor msgCol = mIsValid
                      ? IColor(255, 100, 200, 100)
                      : IColor(255, 240, 100, 100);

      g.DrawText(IText(14, msgCol, "Roboto-Regular",
                       EAlign::Center, EVAlign::Top),
                 mMessage,
                 IRECT(content.L, y, content.R, y + 30.f));
      y += 35.f;
    }

    // Info DEMO
    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      auto& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
      {
        double t = lm.GetDemoTimeRemaining();
        if (t > 0.0)
        {
          char demoMsg[128];
          if (lm.IsMuted())
            std::snprintf(demoMsg, sizeof(demoMsg),
                          "DEMO MODE - Muted for %.1f seconds", t);
          else
            std::snprintf(demoMsg, sizeof(demoMsg),
                          "DEMO MODE - %.1f seconds remaining", t);

          g.DrawText(IText(12, IColor(200, 240, 200, 100), "Roboto-Regular",
                           EAlign::Center, EVAlign::Top),
                     demoMsg,
                     IRECT(content.L, y, content.R, y + 25.f));
          y += 30.f;
        }
      }
    }

    // Label serial
    y += 10.f;
    g.DrawText(IText(14, IColor(220, 220, 220, 220), "Roboto-Regular",
                     EAlign::Near, EVAlign::Top),
               "Enter Serial Number:",
               IRECT(content.L, y, content.R, y + 20.f));
    y += 25.f;

    // Caja de texto
    IRECT inputRect(content.L, y, content.R, y + 36.f);
    g.FillRoundRect(IColor(255, 40, 42, 46), inputRect, 6.f);
    g.PathRoundRect(inputRect, 6.f);
    g.PathStroke(IColor(180, 120, 125, 130), 1.5f, IStrokeOptions(), nullptr);

    std::string displayText = mSerialInput;
    if (displayText.empty())
      displayText = "FOCUS-YYYY-XXXX-####-XXXX";

    IColor textCol = (displayText == "FOCUS-YYYY-XXXX-####-XXXX")
                     ? IColor(150, 150, 150, 150)
                     : IColor(255, 255, 255, 255);

    g.DrawText(IText(13, textCol, "Roboto-Regular",
                     EAlign::Near, EVAlign::Middle),
               displayText.c_str(),
               inputRect.GetPadded(-8.f, -8.f, -8.f, -8.f));

    y += 50.f;

    // Botones
    const float btnH = 36.f;

    IRECT activateRect(content.L, y, content.R, y + btnH);
    DrawButton(g, activateRect, "Activate", mActivateHover);

    y += btnH + 20.f;

    IRECT closeRect(content.L + content.W()*0.25f, y,
                    content.R - content.W()*0.25f, y + 32.f);
    DrawButton(g, closeRect, "Close", mCloseHover);
  }

  void DrawButton(IGraphics& g, const IRECT& r,
                  const char* label, bool hover)
  {
    const float R = 6.f;
    IColor bgCol = hover ? IColor(255, 60, 64, 70)
                         : IColor(255, 50, 52, 56);
    IColor borderCol = hover ? IColor(255, 150, 155, 160)
                             : IColor(200, 100, 105, 110);

    g.FillRoundRect(bgCol, r, R);
    g.PathRoundRect(r, R);
    g.PathStroke(borderCol, 1.5f, IStrokeOptions(), nullptr);

    g.DrawText(IText(14, IColor(255, 255, 255, 255), "Roboto-Regular",
                     EAlign::Center, EVAlign::Middle),
               label, r);
  }

  // ----------------------------------------------------------
  // RATÓN
  // ----------------------------------------------------------
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mVisible)
      return;

    // Click fuera -> cerrar
    if (!mRECT.Contains(x, y))
    {
      HideDialog();
      return;
    }

    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);

    float inputY = content.T + 150.f;
    IRECT inputRect(content.L, inputY, content.R, inputY + 36.f);

    float btnY = content.T + 200.f;
    const float btnH = 36.f;

    // 1) caja de texto
    if (inputRect.Contains(x, y))
    {
      if (GetUI())
        GetUI()->CreateTextEntry(*this, IText(13), inputRect,
                                 mSerialInput.c_str(), 0);
      SetDirty(true);
      return;
    }

    // 2) botón Close
    float closeBtnY = btnY + btnH + 20.f;
    IRECT closeRect(content.L + content.W()*0.25f, closeBtnY,
                    content.R - content.W()*0.25f, closeBtnY + 32.f);
    if (closeRect.Contains(x, y))
    {
      HideDialog();
      return;
    }

    // 3) botón Activate
    IRECT activateRect(content.L, btnY, content.R, btnY + btnH);
    if (activateRect.Contains(x, y))
    {
      mActivateClicked = true;

      if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
      {
        std::string serial = mSerialInput;

        if (serial == "FOCUS-YYYY-XXXX-####-XXXX" || serial.empty())
        {
          SetMessage("Please enter a serial number", false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        // Solo alfanumérico + guion
        std::string cleaned;
        cleaned.reserve(serial.size());
        for (char c : serial)
        {
          unsigned char uc = static_cast<unsigned char>(c);
          if ((uc >= 'A' && uc <= 'Z') ||
              (uc >= 'a' && uc <= 'z') ||
              (uc >= '0' && uc <= '9') ||
              c == '-')
          {
            cleaned.push_back(c);
          }
        }
        serial = cleaned;

        // MAYÚSCULAS
        std::transform(serial.begin(), serial.end(), serial.begin(),
                       [](unsigned char c){ return (char)std::toupper(c); });

        // Debe tener 25 caracteres (incluyendo guiones), p.ej. FOCUS-2025-CDEF-7890-GHIJ
        if (serial.empty() || serial.length() != 25)
        {
          char msg[128];
          std::snprintf(msg, sizeof(msg),
                        "Serial must be 25 chars (got %zu)", serial.length());
          SetMessage(msg, false);
          SetDirty(true);
          mActivateClicked = false;
          return;
        }

        // Guardamos normalizado, limpiamos mensaje y mandamos al plugin
        mSerialInput = serial;
        ClearMessage();
        plug->OnLicenseEntered(serial);
      }

      SetDirty(true);
      mActivateClicked = false;
      return;
    }
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    mActivateClicked = false;
    IControl::OnMouseUp(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    if (!mVisible)
      return;

    const float pad = 20.f;
    IRECT content = mRECT.GetPadded(-pad);
    float btnY = content.T + 200.f;
    const float btnH = 36.f;

    IRECT activateRect(content.L, btnY, content.R, btnY + btnH);
    btnY += btnH + 20.f;
    IRECT closeRect(content.L + content.W()*0.25f, btnY,
                    content.R - content.W()*0.25f, btnY + 32.f);

    bool newAct = activateRect.Contains(x, y);
    bool newClose = closeRect.Contains(x, y);

    if (newAct != mActivateHover || newClose != mCloseHover)
    {
      mActivateHover = newAct;
      mCloseHover    = newClose;
      SetDirty(true);
    }
  }

  // ----------------------------------------------------------
  // TEXTO
  // ----------------------------------------------------------
  void OnTextEntryCompletion(const char* str, int) override
  {
    if (mActivateClicked)
      return;

    if (str && std::strlen(str) > 0)
    {
      std::string cleaned = str;
      cleaned.erase(std::remove_if(cleaned.begin(), cleaned.end(),
                                   [](char c)
                                   {
                                     unsigned char uc = (unsigned char)c;
                                     return (uc < 32 && c != '-') ||
                                            std::isspace(uc);
                                   }),
                    cleaned.end());

      while (!cleaned.empty() && (unsigned char)cleaned.front() < 32)
        cleaned.erase(0, 1);
      while (!cleaned.empty() && (unsigned char)cleaned.back() < 32)
        cleaned.pop_back();

      mSerialInput = cleaned;
      ClearMessage();
    }

    SetDirty(true);
  }

  // ----------------------------------------------------------
  // MENSAJES Y VISIBILIDAD
  // ----------------------------------------------------------
  void SetMessage(const char* msg, bool isValid)
  {
    if (msg)
    {
      std::strncpy(mMessage, msg, sizeof(mMessage) - 1);
      mMessage[sizeof(mMessage) - 1] = '\0';
    }
    else
      mMessage[0] = '\0';

    mIsValid = isValid;
    SetDirty(true);
  }

  void ClearMessage()
  {
    mMessage[0] = '\0';
    mIsValid = false;
    SetDirty(true);
  }

  void Show()
  {
    mVisible = true;
    SetDirty(true);

    if (GetUI())
    {
      if (auto* overlay = GetUI()->GetControlWithTag(kTagLicenseDialog + 1))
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

    if (GetUI())
    {
      if (auto* overlay = GetUI()->GetControlWithTag(kTagLicenseDialog + 1))
      {
        if (auto* ov = dynamic_cast<LicenseDialogOverlay*>(overlay))
          ov->SetVisible(false);
      }
      GetUI()->SetAllControlsDirty();
    }
  }

private:
  std::string mSerialInput;
  char  mMessage[256]{};
  bool  mIsValid = false;
  bool  mActivateHover = false;
  bool  mCloseHover = false;
  bool  mVisible = false;
  bool  mActivateClicked = false;
};

// -----------------------------------------------------------------------------
// BOTÓN DE LICENSE (abre el diálogo)
// -----------------------------------------------------------------------------
class LicenseButtonControl final : public IControl
{
public:
  LicenseButtonControl(const IRECT& r)
  : IControl(r, kNoParameter) {}

  void Draw(IGraphics& g) override
  {
    const float R = 8.f;
    IPattern p = IPattern::CreateLinearGradient(mRECT.L, mRECT.T,
                                                mRECT.L, mRECT.B);
    p.AddStop(IColor(255, 64, 64, 64), 0.f);
    p.AddStop(IColor(255, 44, 44, 44), 1.f);

    g.PathClear(); g.PathRoundRect(mRECT, R); g.PathFill(p);
    g.PathClear(); g.PathRoundRect(mRECT, R);
    g.PathStroke(IColor(140, 255, 255, 255), 1.f, IStrokeOptions(), nullptr);

    const char* label = "License";
    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
    {
      auto& lm = plug->GetLicenseManager();
      if (lm.GetStatus() == LicenseManager::LicenseStatus::Licensed)
        label = "Licensed";
      else if (lm.GetStatus() == LicenseManager::LicenseStatus::Demo)
        label = "Demo";
    }

    g.DrawText(IText(13, IColor(255,255,255,255), "Roboto-Regular",
                     EAlign::Center, EVAlign::Middle),
               label, mRECT);
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    if (!mRECT.Contains(x, y))
      return;

    if (auto* plug = dynamic_cast<IPlugEffect*>(GetDelegate()))
      plug->ShowLicenseDialog();
  }
};

//============= Control de pestaña (bit individual) =============
class ModeBitTab final : public IControl
{
public:
  ModeBitTab(const IRECT& bounds, IPlugEffect& plug, const char* label, int bit)
  : IControl(bounds), mPlug(plug), mBit(bit)
  {
    mLabel.Set(label);
    SetTooltip(label);
  }

  void Draw(IGraphics& g) override
  {
    const int mask = mPlug.GetParam(kParamProfile)->Int();
    const bool on  = (mask & mBit) != 0;

    const IColor bg = on ? IColor(255, 44,48,56) : IColor(255, 30,33,38);
    const IColor fr = on ? IColor(255, 246,196,92) : IColor(120, 255,255,255);

    g.FillRoundRect(bg, mRECT, 8.f);
    g.DrawRoundRect(fr, mRECT, 8.f, nullptr, 2.f); // (color, rect, radius, blend*, thickness)

    const IText t(14.f, IColor(235,235,235,235), nullptr, EAlign::Center, EVAlign::Middle);
    g.DrawText(t, mLabel.Get(), mRECT);            // const char* con mLabel.Get()
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    IParam* p = mPlug.GetParam(kParamProfile);
    int mask = p->Int();
    mask ^= mBit; // toggle
    mPlug.SendParameterValueFromUI(kParamProfile, p->ToNormalized((double)mask));
    SetDirty(false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    OnMouseDown(x, y, mod);
  }

private:
  IPlugEffect& mPlug;
  WDL_String   mLabel;
  int          mBit = 0;
};

//================ plugin =================
IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, 1))
{
  // Principales
  GetParam(kParamMix)     ->InitDouble("Mix",     100.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamGain)    ->InitDouble("Focus",    50.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamOutput)  ->InitDouble("Output",    0.0, -24.0, 12.0, 0.1, "dB");
  GetParam(kParamBypass)  ->InitBool  ("Bypass", false);

  // Bitmask tabs + flags espejo (no añadimos botones individuales en UI)
  GetParam(kParamProfile) ->InitInt("ProfileBits", 0, 0, 15);
  GetParam(kParamAuto)    ->InitBool("AUTO",  false);
  GetParam(kParamWarm)    ->InitBool("WARM",  false);
  GetParam(kParamNoise)   ->InitBool("NOISE", false);
  GetParam(kParamAir)     ->InitBool("AIR",   false);

  // Otros (defaults razonables)
  GetParam(kParamHPFFreq) ->InitDouble("HPF", 80.0, 20.0, 200.0, 1.0, "Hz");
  GetParam(kParamPreampDrive)->InitDouble("PreampDrive", 0.0, 0.0, 12.0, 0.1, "dB");

  GetParam(kParamDeesserAmount)->InitDouble("DeesserAmt", 0.0, 0.0, 100.0, 1.0, "%");
  GetParam(kParamDeesserFreq)->InitDouble("DeesserFreq", 7000.0, 5000.0, 9000.0, 1.0, "Hz");
  GetParam(kParamDeesserThreshold)->InitDouble("DeesserTh", -24.0, -60.0, 0.0, 0.1, "dB");
  GetParam(kParamDeesserRatio)->InitDouble("DeesserRatio", 2.0, 1.0, 10.0, 0.1, ":1");

  GetParam(kParamCompThreshold)->InitDouble("CompTh", -18.0, -40.0, 0.0, 0.1, "dB");
  GetParam(kParamCompRatio)->InitDouble("CompRatio", 2.0, 1.0, 10.0, 0.1, ":1");
  GetParam(kParamCompAttack)->InitDouble("CompAtt", 10.0, 0.1, 100.0, 0.1, "ms");
  GetParam(kParamCompRelease)->InitDouble("CompRel", 120.0, 10.0, 500.0, 0.1, "ms");

  GetParam(kParamCompMix)->InitDouble("CompMix", 0.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamCompParaThreshold)->InitDouble("ParaTh", -24.0, -60.0, 0.0, 0.1, "dB");
  GetParam(kParamCompParaRatio)->InitDouble("ParaRatio", 4.0, 2.0, 8.0, 0.1, ":1");
  GetParam(kParamCompParaHPF)->InitDouble("ParaHPF", 90.0, 60.0, 180.0, 1.0, "Hz");

  GetParam(kParamWarmAmount)->InitDouble("WarmTilt", 0.0, -3.0, 3.0, 0.1, "dB");
  GetParam(kParamAirAmount)->InitDouble("AirHF", 0.0, 0.0, 6.0, 0.1, "dB");

  GetParam(kParamBinauralWidth)->InitDouble("Width", 100.0, 0.0, 150.0, 0.1, "%");
  GetParam(kParamAzimuth)->InitDouble("Azimuth", 0.0, -60.0, 60.0, 0.1, "deg");
  GetParam(kParamCrossfeed)->InitDouble("Crossfeed", 0.0, 0.0, 30.0, 0.1, "%");

  GetParam(kParamLimiterThreshold)->InitDouble("LimTh", -6.0, -24.0, 0.0, 0.1, "dB");
  GetParam(kParamLimiterOn)->InitBool("Limiter", false);
  GetParam(kParamAutoGainTarget)->InitDouble("AutoTarget", -16.0, -24.0, -12.0, 0.1, "dBFS");
  GetParam(kParamAutoGainOn)->InitBool("AutoGain", true);

  GetParam(kParamOS)->InitInt("OS", 1, 1, 4);

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    // Escala fija 1.0 (robusta en hosts)
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, 1.0);
  };

  mLayoutFunc = [&](IGraphics* g) {
    g->AttachCornerResizer(EUIResizerMode::Scale, false);
    g->AttachPanelBackground(IColor(255, 22,24,27));
    // g->LoadFont("Roboto-Regular", ROBOTO_FN); // si la tienes en resources

    const IRECT b     = g->GetBounds().GetPadded(-20.f);
    const float tabW  = (b.W() - 30.f) / 4.f;
    const float tabH  = 28.f;

    // Pestañas AIR / NOISE / WARM / AUTO → togglean bits de kParamProfile
    g->AttachControl(new ModeBitTab(IRECT(b.L,                b.T, b.L + tabW,          b.T + tabH), *this, "AIR",   BIT_AIR));
    g->AttachControl(new ModeBitTab(IRECT(b.L + 1*tabW + 10,  b.T, b.L + 2*tabW + 10,   b.T + tabH), *this, "NOISE", BIT_NOI));
    g->AttachControl(new ModeBitTab(IRECT(b.L + 2*tabW + 20,  b.T, b.L + 3*tabW + 20,   b.T + tabH), *this, "WARM",  BIT_WARM));
    g->AttachControl(new ModeBitTab(IRECT(b.L + 3*tabW + 30,  b.T, b.R,                 b.T + tabH), *this, "AUTO",  BIT_AUTO));

    // Knobs principales
    IRECT row = IRECT(b.L, b.T + tabH + 20.f, b.R, b.T + tabH + 20.f + 180.f).GetPadded(-10.f);
    g->AttachControl(new IVKnobControl(row.SubRectHorizontal(3,0).GetCentredInside(110.f), kParamGain,   "FOCUS"));
    g->AttachControl(new IVKnobControl(row.SubRectHorizontal(3,1).GetCentredInside(110.f), kParamMix,    "MIX"));
    g->AttachControl(new IVKnobControl(row.SubRectHorizontal(3,2).GetCentredInside(110.f), kParamOutput, "OUTPUT"));

    // BYPASS (SIN botón AUTO al lado)
    IRECT bot = b.GetFromBottom(44.f).GetPadded(-10.f).GetFromLeft(140.f);
    g->AttachControl(new IVToggleControl(bot, kParamBypass, "BYPASS"));

    // Botón de License
    IRECT licRect = b.GetMidHPadded(120).GetVShifted(120);
    auto* licenseBtn = new LicenseButtonControl(licRect);
    g->AttachControl(licenseBtn);

    // Overlay
    auto* overlay = new LicenseDialogOverlay(g->GetBounds());
    overlay->SetVisible(false);
    g->AttachControl(overlay, kTagLicenseDialog + 1);

    // Diálogo
    IRECT dlgRect = g->GetBounds().GetCentredInside(260);
    auto* dlg = new LicenseDialogControl(dlgRect, kTagLicenseDialog);
    g->AttachControl(dlg, kTagLicenseDialog);
  };
#endif
}

//================ cambios de parámetro ================
void IPlugEffect::OnParamChange(int paramIdx)
{
  if (paramIdx == (int)kParamProfile)
  {
    const int m = GetParam(kParamProfile)->Int();
    GetParam(kParamAir)  ->Set((m & BIT_AIR ) != 0);
    GetParam(kParamNoise)->Set((m & BIT_NOI ) != 0);
    GetParam(kParamWarm) ->Set((m & BIT_WARM) != 0);
    GetParam(kParamAuto) ->Set((m & BIT_AUTO) != 0);
  }
  else if (paramIdx == (int)kParamAuto ||
           paramIdx == (int)kParamWarm ||
           paramIdx == (int)kParamNoise ||
           paramIdx == (int)kParamAir)
  {
    int m = GetParam(kParamProfile)->Int();
    if (paramIdx == (int)kParamAuto)  m = GetParam(kParamAuto )->Bool() ? (m | BIT_AUTO) : (m & ~BIT_AUTO);
    if (paramIdx == (int)kParamWarm)  m = GetParam(kParamWarm )->Bool() ? (m | BIT_WARM) : (m & ~BIT_WARM);
    if (paramIdx == (int)kParamNoise) m = GetParam(kParamNoise)->Bool() ? (m | BIT_NOI ) : (m & ~BIT_NOI );
    if (paramIdx == (int)kParamAir)   m = GetParam(kParamAir  )->Bool() ? (m | BIT_AIR ) : (m & ~BIT_AIR );
    GetParam(kParamProfile)->Set((double)m);
  }

  Plugin::OnParamChange(paramIdx);
}

//================ DSP ================
#if IPLUG_DSP
void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const float fs = (float) GetSampleRate();
  mLicenseManager.UpdateDemoTimer(fs, nFrames);
  const bool isMuted = mLicenseManager.IsMuted();

  const int nIn  = NInChansConnected();
  const int nOut = NOutChansConnected();
  const bool bypass = GetParam(kParamBypass)->Bool();

  const double mix01   = GetParam(kParamMix)->Value()  * 0.01;
  const double focus01 = GetParam(kParamGain)->Value() * 0.01;
  const double outAmp  = iplug::DBToAmp(GetParam(kParamOutput)->Value());

  if (bypass)
  {
    for (int c = 0; c < nOut; ++c)
      std::memcpy(outputs[c], inputs[c], sizeof(sample) * nFrames);
    return;
  }

  const double a = std::exp(-2.0 * M_PI * GetParam(kParamHPFFreq)->Value() / GetSampleRate());
  double hpfZ[2] = {0.0, 0.0};

  for (int c = 0; c < nOut; ++c)
  {
    for (int s = 0; s < nFrames; ++s)
    {
      const double x = (nIn > c ? inputs[c][s] : 0.0);

      if (isMuted)
      {
        outputs[c][s] = 0.0;
        continue;
      }

      // HPF simple
      const double yHP = x - hpfZ[c];
      hpfZ[c] = x + a * yHP;

      // FOCUS: drive suave 1..10x + tanh
      const double drive = 1.0 + 9.0 * focus01;
      const double wet = std::tanh(yHP * drive);

      outputs[c][s] = (sample) (Lerp(x, wet, mix01) * outAmp);
    }
  }

  // RMS para UI/AUTO
  double acc = 0.0;
  if (nOut > 0)
  {
    for (int s = 0; s < nFrames; ++s)
      acc += (double)outputs[0][s] * (double)outputs[0][s];
  }
  const float rms = (float) std::sqrt(acc / std::max(1, nFrames));
  mAudioLevel.store(rms, std::memory_order_relaxed);
}

void IPlugEffect::OnReset()
{
  // Reset de estado DSP si lo necesitas
}
#endif // IPLUG_DSP

//================ UI lifecycle ================
#if IPLUG_EDITOR
void IPlugEffect::OnUIOpen()
{
  Plugin::OnUIOpen();
  RefreshLicenseUI();
}

void IPlugEffect::OnIdle()
{
  Plugin::OnIdle();

  // Enviar datos a controles (si usas ISender/Tags)
  mInputMeterSender.TransmitData(*this);
  mPostMeterSender.TransmitData(*this);

  // AUTO sólo si pestaña AUTO y NO bypass
  const bool bypass = GetParam(kParamBypass)->Bool();
  const int  prof   = GetParam(kParamProfile)->Int();
  const bool autoOn = ((prof & BIT_AUTO) != 0) && !bypass;

  if (autoOn)
  {
    const float rmsLin  = mAudioLevel.load(std::memory_order_relaxed);
    const double rmsDB  = (rmsLin > 0.f ? 20.0 * std::log10((double)rmsLin) : -90.0);
    const double target = GetParam(kParamAutoGainTarget)->Value(); // dBFS
    const double err    = target - rmsDB;

    IParam* pF = GetParam(kParamGain);
    IParam* pM = GetParam(kParamMix);

    double fN  = pF->GetNormalized();
    double mN  = pM->GetNormalized();
    fN = std::clamp(fN + err * 0.0025, 0.0, 1.0);
    mN = std::clamp(mN + err * 0.0015, 0.0, 1.0);

    SendParameterValueFromUI(kParamGain, fN);
    SendParameterValueFromUI(kParamMix,  mN);
  }
}

void IPlugEffect::RefreshLicenseUI() {}
void IPlugEffect::OnKnobDrag(int /*paramIdx*/, bool /*dragging*/) {}

void IPlugEffect::OnLicenseEntered(const std::string& serial)
{
  // Normalizamos por si acaso
  std::string normalized = serial;
  normalized.erase(std::remove_if(normalized.begin(), normalized.end(),
                                  [](char c)
                                  {
                                    return std::isspace(
                                      static_cast<unsigned char>(c));
                                  }),
                   normalized.end());

  std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                 [](unsigned char c){ return (char)std::toupper(c); });

  const bool isValid = mLicenseManager.ValidateSerial(normalized);

#if IPLUG_EDITOR
  if (GetUI())
  {
    if (auto* dlgBase = GetUI()->GetControlWithTag(kTagLicenseDialog))
    {
      if (auto* dlg = dynamic_cast<LicenseDialogControl*>(dlgBase))
      {
        if (isValid &&
            mLicenseManager.GetStatus() ==
              LicenseManager::LicenseStatus::Licensed)
        {
          dlg->SetMessage("License activated successfully!", true);
        }
        else
        {
          char msg[256];
          std::snprintf(msg, sizeof(msg),
                        "Invalid: %s (len:%zu)",
                        normalized.c_str(), normalized.length());
          dlg->SetMessage(msg, false);
        }
      }
    }
    GetUI()->SetAllControlsDirty();
  }
#endif
}

void IPlugEffect::ShowLicenseDialog()
{
#if IPLUG_EDITOR
  if (!GetUI())
    return;

  if (auto* dlgBase = GetUI()->GetControlWithTag(kTagLicenseDialog))
  {
    if (auto* dlg = dynamic_cast<LicenseDialogControl*>(dlgBase))
    {
      dlg->ClearMessage();
      dlg->Show();
    }
  }
#endif
}
#endif // IPLUG_EDITOR
