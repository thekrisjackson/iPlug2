#pragma once
#include "IControl.h"
#include <vector>
#include <algorithm>

using namespace iplug;
using namespace igraphics;

class SpectrumControl : public IControl
{
public:
  SpectrumControl(const IRECT& bounds, int nBins = 96)
  : IControl(bounds)
  , mBins(nBins, 0.f)
  {
    mIgnoreMouse = true;
    SetWantsLayer(true);
  }

  void Draw(IGraphics& g) override
  {
    // Fondo oscuro
    g.FillRect(IColor(255, 10,10,10), mRECT);

    // Grid (12 x 6)
    g.PathClear();
    const int cols = 12, rows = 6;
    for (int i = 0; i <= cols; ++i) {
      const float x = mRECT.L + (mRECT.W() * (float)i / (float)cols);
      g.PathMoveTo(x, mRECT.T); g.PathLineTo(x, mRECT.B);
    }
    for (int j = 0; j <= rows; ++j) {
      const float y = mRECT.T + (mRECT.H() * (float)j / (float)rows);
      g.PathMoveTo(mRECT.L, y); g.PathLineTo(mRECT.R, y);
    }
    g.PathStroke(IColor(28, 255,255,255), 1.0f);

    // Barras
    const int N = (int) mBins.size();
    if (!N) return;
    const float gap = 2.f;
    const float bw = std::max(2.f, (mRECT.W() / (float)N) - gap);

    for (int i = 0; i < N; ++i)
    {
      const float v = Clip(mBins[i], 0.f, 1.f);
      const float h = v * (mRECT.H() * 0.85f);
      const float x = mRECT.L + i * (mRECT.W() / (float)N) + gap * 0.5f;
      const IRECT bar = IRECT::MakeLTRB(x, mRECT.B - h, x + bw, mRECT.B);

      g.FillRect(IColor(72, 255,255,255), bar.GetPadded(0, -6, 0, 6)); // glow
      g.FillRect(IColor(180,255,255,255), bar);                        // barra
    }
  }

  void OnMsgFromDelegate(int msgTag, int dataSize, const void* pData) override
  {
    if (msgTag == kMsgTag && pData && dataSize >= (int)mBins.size() * (int)sizeof(float))
    {
      const float* f = (const float*) pData;
      std::copy(f, f + mBins.size(), mBins.begin());
      SetDirty(false);
    }
  }

  static constexpr int kMsgTag = 0x53504543; // 'SPEC'

private:
  std::vector<float> mBins;
};
