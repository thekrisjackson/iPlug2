#pragma once
#include <string>
#include <vector>
#include "IPlug_include_in_plug_hdr.h" // sin prefijo

namespace iplug {
namespace lic_hmac
{
  struct Module
  {
    bool   licensed = false;
    double nextMuteMs = 3000.0;
    double muteLenMs  = 600.0;
    double tAccumMs   = 0.0;
    std::string key;
  };

  inline bool ValidateKey(const std::string& s)
  {
    if (s.size() < 6) return false;
    return s.rfind("IP2-", 0) == 0;
  }

  inline void DemoSchedule(iplug::Plugin&, Module& lic, double dtMs)
  {
    if (lic.licensed) return;
    lic.tAccumMs += dtMs;
    if (lic.tAccumMs > lic.nextMuteMs)
      lic.nextMuteMs = lic.tAccumMs + 5000.0;
  }

  inline void DemoApplyMute(iplug::Plugin&, Module& lic, iplug::sample** outputs, int nChans, int nFrames, double sampleRate)
  {
    if (lic.licensed) return;
    const double msPerBlock = (1000.0 * nFrames) / sampleRate;
    const bool doMute = (lic.tAccumMs + msPerBlock >= lic.nextMuteMs) &&
                        (lic.tAccumMs <= lic.nextMuteMs + lic.muteLenMs);
    if (doMute)
    {
      for (int c = 0; c < nChans; ++c)
        for (int n = 0; n < nFrames; ++n)
          outputs[c][n] = 0.0f;
    }
  }

  struct Panel { std::vector<iplug::igraphics::IControl*> controls; };

  inline Panel CreateLicensePanel(iplug::igraphics::IGraphics* pG, Module& lic,
                                  const iplug::igraphics::IRECT& area, std::function<void()> onClose)
  {
    using namespace iplug::igraphics;
    Panel pnl;

    auto* bg = pG->AttachPanelBackground(IColor(220, 10, 10, 10));
    pnl.controls.push_back(bg);

    IRECT card = area.GetPadded(-area.W() * 0.15f, -area.H() * 0.20f, -area.W() * 0.15f, -area.H() * 0.20f);
    auto* frame = pG->AttachControl(new IPanelControl(card, IColor(255, 28, 28, 28)));
    pnl.controls.push_back(frame);

    auto* title = pG->AttachControl(new IVLabelControl(card.GetPadded(-20.f).FracRectHorizontal(0.f, 1.f).GetFromTLWH(0,0, card.W(), 40.f),
                                                       "License", IText(18.f, IColor(255, 230, 230, 230))));
    pnl.controls.push_back(title);

    const char* status = lic.licensed ? "Status: Licensed" : "Status: DEMO";
    auto* statusLbl = pG->AttachControl(new IVLabelControl(card.GetPadded(-20.f).GetFromTLHC(0, 50.f, card.W(), 20.f),
                                                           status, IText(14.f, IColor(255, 220, 220, 220))));
    pnl.controls.push_back(statusLbl);

    struct KeyButton final : public IVButtonControl
    {
      Module& mLic;
      iplug::igraphics::IControl* mStatus;
      KeyButton(const IRECT& r, Module& lic, IControl* status)
      : IVButtonControl(r, "Enter Key"), mLic(lic), mStatus(status) {}

      void OnAction() override
      {
        GetUI()->PromptUserInput(*this, GetRECT(), -1);
      }

      void OnTextEntryCompletion(const char* str) override
      {
        std::string key = str ? str : "";
        if (lic_hmac::ValidateKey(key))
        {
          mLic.licensed = true;
          mLic.key = key;
          if (auto* lbl = dynamic_cast<IVLabelControl*>(mStatus))
            lbl->SetStr("Status: Licensed");
        }
        else
        {
          if (auto* lbl = dynamic_cast<IVLabelControl*>(mStatus))
            lbl->SetStr("Status: DEMO (Invalid key)");
        }
        GetUI()->SetAllControlsDirty();
      }
    };

    IRECT row = card.GetPadded(-20.f).GetFromTLHC(0, 85.f, card.W(), 24.f);
    auto* enterBtn = pG->AttachControl(new KeyButton(row, lic, statusLbl));
    pnl.controls.push_back(enterBtn);

    auto* closeBtn = pG->AttachControl(new IVButtonControl(card.GetFromBRHC(100.f, 30.f), "Close",
                             [onClose](IControl*) { if (onClose) onClose(); }));
    pnl.controls.push_back(closeBtn);

    return pnl;
  }

  inline void DestroyPanel(iplug::igraphics::IGraphics* pG, Panel& pnl)
  {
    for (auto* c : pnl.controls)
      pG->RemoveControl(c);
    pnl.controls.clear();
  }

} // namespace lic_hmac
} // namespace iplug
