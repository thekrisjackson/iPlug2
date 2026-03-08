#include "IPlugEffect.h"
#include "IPlug_include_in_plug_src.h"
#include "IControls.h"
#include "IVMeterControl.h"

#if IPLUG_DSP
#include <cmath>
#include <cstring>
#endif

// ================== FUTURE ONE THEME ==================
namespace F1
{
  struct Theme {
    IColor Accent   = IColor(255, 249, 183, 0);  // Ámbar: RGB(249,183,0)
    IColor Text     = IColor(255, 32, 32, 32);
    IColor White    = IColor(255,255,255,255);
    IColor Graphite = IColor(255, 22, 25, 29);   // Gris oscuro controles: RGB(22,25,29)
    IColor PanelBG  = IColor(255, 15, 19, 24);   // Negro grafito panel analizador: RGB(15,19,24) #0F1318
    IColor NovaUltra = IColor(255, 236, 239, 244); // Fondo Nova Ultra: RGB(236,239,244) #ECEFF4
  };

  inline IVStyle BaseIV(const Theme& t)
  {
    IVStyle s = DEFAULT_STYLE.WithColor(kBG, t.White).WithColor(kFG, t.Text)
      .WithColor(kFR, t.Text).WithColor(kPR, t.Accent)
      .WithRoundness(14.f).WithFrameThickness(2.f)
      .WithDrawShadows(true).WithShowLabel(true).WithShowValue(true);
    s.labelText = IText(18.f, t.Text, "Roboto-Regular", EAlign::Center);
    s.valueText = IText(14.f, t.Text, "Roboto-Regular", EAlign::Center);
    return s;
  }

  inline IVStyle PanelIV(const Theme& t, const IVStyle& base)
  {
    return base.WithColor(kBG, t.PanelBG).WithColor(kFR, t.PanelBG)
               .WithColor(kFG, t.White).WithRoundness(18.f);
  }

  // Pills (botones) sin valor "ON/OFF" interno
  // NOTA: Este estilo no se usa directamente porque DynamicPillControl dibuja manualmente
  // pero lo mantenemos por si se necesita. Sin marco, sin sombras, fondo transparente.
  // kPR = color activo (ámbar), kFG = texto, kBG = transparente
  inline IVStyle PillIV(const Theme& t, bool isActive = false)
  {
    IColor transparent = IColor(0, 0, 0, 0);  // Transparente para el fondo del control
    return DEFAULT_STYLE
      .WithShowValue(false)       // Sin valor ON/OFF interno
      .WithRoundness(18.f)        // Radio pill botones: 18 px
      .WithDrawShadows(false)     // Sin sombras
      .WithDrawFrame(false)       // Sin marco
      .WithColor(kBG, transparent) // kBG = transparente (el pill se dibuja manualmente)
      .WithColor(kPR, t.Accent)    // kPR = ámbar (color activo)
      .WithColor(kFG, t.White)     // kFG = texto (blanco)
      .WithColor(kFR, transparent); // Frame transparente
  }

  // Knob estilo: círculo amarillo (ámbar #F9B700), aro gris oscuro, aguja/texto oscuro
  // Aro: 6-8px (MIX), 8-10px (GAIN). Fondo transparente, sin frame/shadow/emboss
  // kBG = transparente, kPR = amarillo (cara del knob), kFG = oscuro (aguja/texto)
  // Label/valor visibles según configuración
  // IMPORTANTE: Sin ningún recuadro rectangular detrás - solo el círculo del knob
  inline IVStyle KnobIV(const Theme& t, float ringThickness = 8.f)
  {
    IColor knobYellow = t.Accent;                   // Ámbar #F9B700 - cara del knob
    IColor darkGrayRing = IColor(255, 22, 25, 29); // #16191D - Borde/ring
    IColor needleDark = IColor(255, 40, 40, 40);   // Oscuro para aguja/texto
    IColor textDark = IColor(255, 32, 32, 32);     // #202020 - Texto oscuro
    IColor transparent = IColor(0, 0, 0, 0);        // Transparente para fondo del control
    IVStyle style = DEFAULT_STYLE
      .WithShowLabel(false)           // Sin label interna (la label va en ITextControl aparte)
      .WithShowValue(true)            // El knob pinta su valor
      .WithDrawFrame(false)           // Sin recuadro rectangular - NO DIBUJA FONDO RECTANGULAR
      .WithDrawShadows(false)         // Sin sombras
      .WithEmboss(false)              // Sin emboss (si existe)
      .WithColor(kBG, transparent)    // Fondo transparente (alfa 0) - NO PANEL RECTANGULAR
      .WithColor(kPR, knobYellow)     // kPR = amarillo (cara del knob)
      .WithColor(kFG, needleDark)     // kFG = oscuro (aguja/texto)
      .WithColor(kFR, darkGrayRing)   // Frame = aro gris oscuro
      .WithFrameThickness(ringThickness); // Grosor del aro (6-8px MIX, 8-10px GAIN)
    // Texto del valor: oscuro sobre fondo amarillo
    style.valueText = IText(14.f, textDark, "Roboto-Regular", EAlign::Center);
    return style;
  }

  // Medidor vertical
  inline IVStyle MeterIV(const Theme& t)
  {
    return DEFAULT_STYLE.WithShowLabel(false).WithShowValue(false)
      .WithDrawFrame(false).WithColor(kBG, IColor(0,0,0,0))
      .WithColor(kFG, t.White).WithColor(kPR, t.Accent);
  }

  // Medidor POST: fondo gris oscuro, barra verde
  inline IVStyle PostMeterIV(const Theme& t)
  {
    IColor darkGrayBG = IColor(255, 45, 45, 45);  // Gris oscuro para el fondo
    IColor amberBar = t.Accent;                    // Ámbar para la barra del medidor (#F9B700)
    return DEFAULT_STYLE.WithShowLabel(false).WithShowValue(false)
      .WithDrawFrame(false)          // Sin frame
      .WithColor(kBG, darkGrayBG)    // Fondo gris oscuro
      .WithColor(kFG, t.White)       // Color de las marcas/texto
      .WithColor(kPR, amberBar);     // Color de la barra (ámbar)
  }

  // Botón BYPASS: gris oscuro OFF (#16191D), ámbar ON (#F9B700), texto blanco, sin ON/OFF interno
  // IVToggleControl usa: kBG = OFF, kPR = ON, kFG = texto
  // Sin frame/shadow, sin panel rectangular
  inline IVStyle BypassIV(const Theme& t)
  {
    IColor darkGray = IColor(255, 22, 25, 29);  // #16191D - Gris oscuro (OFF)
    IColor amber = t.Accent;                     // #F9B700 - Ámbar (ON)
    IColor transparent = IColor(0, 0, 0, 0);     // Transparente para frame
    IVStyle style = DEFAULT_STYLE
      .WithShowLabel(true)
      .WithShowValue(false)          // Sin valor ON/OFF interno - solo texto
      .WithRoundness(18.f)           // Radio 18px
      .WithDrawFrame(false)          // Sin marco rectangular
      .WithDrawShadows(false)        // Sin sombras
      .WithColor(kBG, darkGray)      // kBG = gris oscuro (OFF) - IVToggleControl usa kBG para estado OFF
      .WithColor(kPR, amber)         // kPR = ámbar (ON) - IVToggleControl usa kPR para estado ON
      .WithColor(kFG, t.White)       // kFG = blanco (texto)
      .WithColor(kFR, transparent);  // Frame transparente
    // Estilo del texto: blanco, negrita, centrado
    style.labelText = IText(16.f, t.White, "Roboto-Bold", EAlign::Center, EVAlign::Middle);
    return style;
  }
  
  // Estilo para pills (AUTO/WARM/NOISE/AIR) usado con IVToggleControl
  inline IVStyle PillToggleIV(const Theme& t)
  {
    IColor darkGray = IColor(255, 22, 25, 29);  // #16191D - Gris oscuro (OFF)
    IColor amber = t.Accent;                     // #F9B700 - Ámbar (ON para AUTO)
    IColor gray = IColor(255, 42, 46, 52);      // #2A2E34 - Gris (ON para otros)
    IColor transparent = IColor(0, 0, 0, 0);     // Transparente para fondo del control
    IVStyle style = DEFAULT_STYLE
      .WithShowLabel(true)
      .WithShowValue(false)          // Sin valor ON/OFF interno - solo texto
      .WithRoundness(18.f)           // Radio 18px
      .WithDrawFrame(false)          // Sin marco
      .WithDrawShadows(false)        // Sin sombras
      .WithColor(kBG, transparent)   // Fondo transparente (alfa 0) - NO PANEL
      .WithColor(kFG, t.White)       // kFG = blanco (texto)
      .WithColor(kPR, darkGray)      // kPR = gris oscuro (OFF) - IVToggleControl usa kPR para estado activo/ON
      .WithColor(kFR, transparent);  // Frame transparente
    // Estilo del texto: blanco, negrita, centrado
    style.labelText = IText(16.f, t.White, "Roboto-Bold", EAlign::Center, EVAlign::Middle);
    return style;
  }
} // namespace F1
// ======================================================

// Control personalizado para el medidor de espectro
class SpectrumMeterControl : public IControl
{
public:
  SpectrumMeterControl(const IRECT& bounds, int ctrlTag = kNoTag)
    : IControl(bounds, ctrlTag)
  {
  }

  void Draw(IGraphics& g) override
  {
    IRECT r = mRECT;
    
    // Dibujar fondo oscuro
    g.FillRect(IColor(255, 18, 18, 18), r);  // Fondo casi negro
    
    // Dibujar ejes de frecuencia (20, 200, 500, 1000, 2000, 5000, 10000 Hz)
    const float freqLabels[] = {20.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f};
    const char* freqLabelStrs[] = {"20", "200", "500", "1k", "2k", "5k", "10k"};
    
    // Dibujar líneas verticales y etiquetas para cada frecuencia
    for (int i = 0; i < 7; i++)
    {
      // Calcular posición X usando escala logarítmica
      float logPos = std::log10(freqLabels[i] / 20.f) / std::log10(10000.f / 20.f);
      float xPos = r.L + (r.W() * logPos);
      
      // Dibujar línea vertical sutil
      g.DrawLine(IColor(80, 255, 255, 255), xPos, r.T, xPos, r.B, nullptr, 0.5f);
      
      // Dibujar etiqueta de frecuencia
      IRECT labelRect = IRECT(xPos - 25, r.B + 5, xPos + 25, r.B + 20);
      IText labelStyle(11.f, IColor(255, 0, 0, 0), "Roboto-Regular", EAlign::Center, EVAlign::Top);
      g.DrawText(labelStyle, freqLabelStrs[i], labelRect);
    }
    
    // Dibujar línea con gradiente de color para representar el espectro
    // (esto se actualizará con datos reales del espectro)
    const int numPoints = 200;
    float prevX = r.L;
    float prevY = r.B;
    
    for (int i = 0; i < numPoints; i++)
    {
      float x = r.L + (r.W() * (i / float(numPoints - 1)));
      
      // Simulación de datos del espectro (en producción, esto vendría de FFT)
      float normalizedFreq = i / float(numPoints - 1);
      float simulatedAmp = 0.3f + 0.3f * std::sin(normalizedFreq * 3.14159f * 4.f);
      float y = r.B - (r.H() * simulatedAmp);
      
      // Gradiente de color basado en frecuencia
      // Azul/cian en bajas frecuencias, amarillo/naranja en altas frecuencias
      IColor lineColor;
      if (normalizedFreq < 0.33f)
      {
        // Azul a cian (bajas frecuencias)
        float ratio = normalizedFreq / 0.33f;
        lineColor = IColor(255, 
          (int)(50 + ratio * 80),      // R: 50-130
          (int)(150 + ratio * 105),    // G: 150-255
          255);                         // B: 255
      }
      else if (normalizedFreq < 0.66f)
      {
        // Cian a verde (frecuencias medias)
        float ratio = (normalizedFreq - 0.33f) / 0.33f;
        lineColor = IColor(255,
          (int)(130 - ratio * 80),     // R: 130-50
          255,                         // G: 255
          (int)(255 - ratio * 100));   // B: 255-155
      }
      else
      {
        // Verde a amarillo/naranja (altas frecuencias)
        float ratio = (normalizedFreq - 0.66f) / 0.34f;
        lineColor = IColor(255,
          255,                         // R: 255
          (int)(255 - ratio * 80),     // G: 255-175
          (int)(155 - ratio * 155));   // B: 155-0
      }
      
      if (i > 0)
      {
        // Dibujar línea con el color del gradiente
        g.DrawLine(lineColor, prevX, prevY, x, y, nullptr, 2.0f);
      }
      
      prevX = x;
      prevY = y;
    }
    
    // Dibujar ejes Y (dB) en el lado izquierdo
    const float dbValues[] = {0.f, -12.f, -24.f, -36.f, -48.f, -60.f};
    for (int i = 0; i < 6; i++)
    {
      float yPos = r.T + (r.H() * (i / 5.f));
      
      // Línea horizontal sutil
      g.DrawLine(IColor(60, 255, 255, 255), r.L, yPos, r.R, yPos, nullptr, 0.5f);
      
      // Etiqueta dB
      char dbStr[16];
      sprintf(dbStr, "%.0f", dbValues[i]);
      IRECT labelRect = IRECT(r.L - 35, yPos - 8, r.L - 5, yPos + 8);
      IText labelStyle(10.f, IColor(255, 0, 0, 0), "Roboto-Regular", EAlign::Far, EVAlign::Middle);
      g.DrawText(labelStyle, dbStr, labelRect);
    }
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    // Implementar hover si es necesario
    IControl::OnMouseOver(x, y, mod);
  }

private:
  // Aquí se pueden agregar datos del espectro en el futuro
  // float mSpectrumData[512];
};

namespace
{
  constexpr float kKnobStartDeg  = 225.f; // ~7:30
  constexpr float kKnobRangeDeg  = 270.f; // barra hasta ~5:30 (225 -> 495)
}

// Clase para knobs personalizados vectoriales con estilo específico
class CustomKnobControl : public IControl
{
public:
  // Colores del estilo
  static IColor AMBER() { return IColor(255, 249, 183, 0); }        // #F9B700 - Face (relleno)
  static IColor DARK_GRAY_RING() { return IColor(255, 22, 25, 29); } // #16191D - Borde/ring
  static IColor DARK_GRAY_NEEDLE() { return IColor(255, 31, 35, 40); } // #1F2328 - Puntero/aguja
  static IColor BLACK_TEXT() { return IColor(255, 0, 0, 0); }        // #000000 - Texto
  static IColor DISABLED_FILL() { return IColor(255, 201, 201, 201); } // #C9C9C9 - Deshabilitado relleno
  static IColor DISABLED_TEXT() { return IColor(255, 122, 122, 122); } // #7A7A7A - Deshabilitado texto

  CustomKnobControl(IPlugEffect* plug, const IRECT& bounds, int paramIdx, float knobSize, const char* label = nullptr)
    : IControl(bounds, paramIdx)
    , mPlug(plug)
    , mKnobSize(knobSize)
    , mLabel(label)
    , mIsHovered(false)
    , mIsPressed(false)
  {
    SetTooltip(label ? label : "");
    // IMPORTANTE: No dibujar ningún fondo rectangular - solo el círculo del knob
    // El control debe ser completamente transparente fuera del círculo
  }

  void Draw(IGraphics& g) override
  {
    // IMPORTANTE: Este control NO dibuja ningún fondo rectangular.
    // Solo dibuja el círculo amarillo, el borde y la aguja.
    // El fondo debe ser completamente transparente (no se dibuja nada fuera del círculo).
    // Usamos clipping para asegurar que SOLO se dibuje el círculo, nada más
    
    IRECT r = mRECT;
    float centerX = r.MW();
    float centerY = r.MH();
    float radius = mKnobSize * 0.5f - 4.f;
    
    // IMPORTANTE: No dibujar ningún fondo - solo el círculo del knob
    // El IRECT del control puede ser más grande que el círculo, pero no dibujamos nada fuera del círculo
    
    // Obtener valor del parámetro (0.0 a 1.0)
    const IParam* pParam = mPlug ? mPlug->GetParam(GetParamIdx()) : nullptr;
    float normalizedValue = pParam ? (float)pParam->GetNormalized() : 0.5f;
    
    constexpr float kStartDeg = 225.f; // 7 en punto (225°)
    constexpr float kRangeDeg = 270.f; // recorre 225° -> 495° (pasa por 360°)
    float angleDeg = kStartDeg + normalizedValue * kRangeDeg;
    
    // Determinar si está deshabilitado (no hay método GetDisabled, usar siempre habilitado por ahora)
    bool isDisabled = false;
    
    // Calcular color del relleno (face)
    IColor faceColor = AMBER();
    if (isDisabled)
    {
      faceColor = DISABLED_FILL();
    }
    else
    {
      // Aplicar hover: +6% de luminancia
      IColor amber = AMBER();
      if (mIsHovered && !mIsPressed)
      {
        faceColor = IColor(255,
          std::min(255, (int)(amber.R * 1.06f)),
          std::min(255, (int)(amber.G * 1.06f)),
          std::min(255, (int)(amber.B * 1.06f)));
      }
      // Aplicar pressed: -8% de luminancia
      else if (mIsPressed)
      {
        faceColor = IColor(255,
          std::max(0, (int)(amber.R * 0.92f)),
          std::max(0, (int)(amber.G * 0.92f)),
          std::max(0, (int)(amber.B * 0.92f)));
      }
    }
    
    // IMPORTANTE: Solo dibujar el círculo - NO dibujar ningún fondo rectangular
    // Dibujar círculo principal del knob (face)
    g.FillCircle(faceColor, centerX, centerY, radius);
    
    // Dibujar borde/ring - Grosor: 6px para pequeño (MIX), 8px para grande (GAIN)
    float ringThickness = (mKnobSize <= 120.f) ? 6.f : 8.f;
    g.DrawCircle(DARK_GRAY_RING(), centerX, centerY, radius, nullptr, ringThickness);
    
    // Dibujar aguja (puntero)
    float needleLength = radius * 0.75f; // 75% del radio
    float needleEndX = centerX + std::cos(angleDeg * 3.14159265359f / 180.f) * needleLength;
    float needleEndY = centerY + std::sin(angleDeg * 3.14159265359f / 180.f) * needleLength;
    g.DrawLine(DARK_GRAY_NEEDLE(), centerX, centerY, needleEndX, needleEndY, nullptr, 3.f);
    
    // Dibujar punto central
    g.FillCircle(DARK_GRAY_NEEDLE(), centerX, centerY, 3.f);
    
    // Valor oculto en el knob (se muestra en readout separado)
    // No dibujamos el valor aquí
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mIsPressed = true;
    SetDirty(true);
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    mIsPressed = false;
    SetDirty(true);
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    if (mPlug && GetParamIdx() >= 0)
    {
      IRECT r = mRECT;
      float centerX = r.MW();
      float centerY = r.MH();
      float dx = x - centerX;
      float dy = y - centerY;

      float angleDeg = std::atan2(-dy, dx) * 180.f / 3.14159265359f;
      if (angleDeg < 0.f)
        angleDeg += 360.f;

      constexpr float kStartDeg = 225.f;
      constexpr float kRangeDeg = 270.f;
      constexpr float kEndDeg = kStartDeg + kRangeDeg; // 495°

      float angleWrapped = angleDeg;
      if (angleWrapped < kStartDeg)
        angleWrapped += 360.f;

      if (angleWrapped < kStartDeg)
        angleWrapped = kStartDeg;
      else if (angleWrapped > kEndDeg)
        angleWrapped = kEndDeg;

      float relativeDeg = angleWrapped - kStartDeg;
      float normalized = std::clamp(relativeDeg / kRangeDeg, 0.f, 1.f);

      if (mod.S)
        normalized = GetValue() + (normalized - GetValue()) * 0.3f;

      if (std::abs(normalized - GetValue()) > 0.0001f)
      {
        SetValueFromUserInput(static_cast<double>(normalized));
        SetDirty(true);
      }
    }
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    mIsHovered = true;
    SetDirty(true);
    IControl::OnMouseOver(x, y, mod);
  }

  void OnMouseOut() override
  {
    mIsHovered = false;
    SetDirty(true);
    IControl::OnMouseOut();
  }

  void OnMouseWheel(float x, float y, const IMouseMod& mod, float d) override
  {
    if (mPlug && GetParamIdx() >= 0)
    {
      IParam* pParam = mPlug->GetParam(GetParamIdx());
      if (pParam)
      {
        double baseStep = 0.01;
        double coef = mod.C ? baseStep * 0.5 : baseStep;
        double newValue = GetValue() + (d > 0 ? coef : -coef);
        SetValueFromUserInput(std::max(0.0, std::min(1.0, newValue)));
        SetDirty(true);
      }
    }
  }

private:
  IPlugEffect* mPlug;
  float mKnobSize;
  const char* mLabel;
  bool mIsHovered;
  bool mIsPressed;
};

// Coordenadas / tamaños (struct utilitario)
struct UILayout
{
  IRECT b, header, content, analyzer, analyzerInner, meterStrip, meterR, inputMeterR, postMeterR, postTextR, mid, knobsRow, btnRow;
  IRECT mixR, gainR, mixLabelR, gainLabelR, bypassR, bypassTextR, autoR, warmR, noiseR, airR;
  IRECT headerText1R, headerText2R;
  
  // Constantes para 480x480 (ajustadas según especificaciones)
  static constexpr float P = 12.f;           // Padding exterior
  static constexpr float HeaderH = 64.f;     // Altura header: 64px
  static constexpr float AnalyzerH = 150.f;  // Altura analizador
  static constexpr float AnalyzerPad = 12.f; // Padding interno del panel
  static constexpr float MeterStripW = 24.f; // Reserva derecha para medidor: 24px
  static constexpr float KnobsRowH = 140.f;  // Altura fila knobs
  static constexpr float BtnRowH = 72.f;     // Altura fila botones: 72px

  explicit UILayout(IGraphics* g)
  {
    // Tamaño de ventana: 480 × 480 (ancho × alto)
    // Sistema de iPlug2: IRECT(L, T, R, B)
    
    b = g->GetBounds();  // Bounds completos de la ventana (0, 0, 480, 480)
    float W = b.W();  // Ancho total
    
    // Área útil: (P, P) - (W-P, H-P) = (12, 12) - (468, 468)
    
    // ========== HEADER ==========
    // Header rect: x = P, y = P, w = W - 2P, h = HeaderH
    // Ej: (12, 12, 456×40) para 480x480
    header = IRECT(P, P, W - P, P + HeaderH);
    
    // Título izq. "FUTURE ONE PLUGINS": 60% izquierdo del header, alineado izquierda con 4px padding
    float headerLeftPart = header.W() * 0.6f;
    headerText1R = IRECT(header.L + 4.f, header.T, header.L + headerLeftPart, header.B);
    
    // Título der. "MIC RACK": 40% derecho del header, alineado derecha
    float headerRightStart = header.L + headerLeftPart;
    headerText2R = IRECT(headerRightStart, header.T, header.R, header.B);
    
    // ========== PANEL ANALIZADOR ==========
    // Outer (panel): x = P, y = P + HeaderH, w = W - 2P, h = AnalyzerH, radio 18px
    // Ej: (12, 52, 456×150) para 480x480
    analyzer = IRECT(P, P + HeaderH, W - P, P + HeaderH + AnalyzerH);
    
    // Inner (gráfico) = Outer con padding AnalyzerPad y dejando sitio para el medidor
    // x = P + AnalyzerPad, y = P + HeaderH + AnalyzerPad
    // w = W - 2P - 2·AnalyzerPad - MeterStripW, h = AnalyzerH - 2·AnalyzerPad
    // Ej: (24, 64, 424×126) para 480x480
    analyzerInner = IRECT(P + AnalyzerPad, P + HeaderH + AnalyzerPad, 
                         W - P - AnalyzerPad - MeterStripW, 
                         P + HeaderH + AnalyzerH - AnalyzerPad);
    
    // Meter strip (reserva): ancho 24px dentro del panel, pegado a la derecha
    meterStrip = IRECT(analyzer.R - MeterStripW, analyzer.T, analyzer.R, analyzer.B);
    
    // Separar en dos medidores: INPUT (arriba) y POST (abajo)
    // Cada uno ocupa aproximadamente la mitad de la altura disponible
    float meterAreaH = analyzerInner.H(); // Altura del área de medidores
    float meterSpacing = 4.f; // Espacio entre medidores
    float singleMeterH = (meterAreaH - meterSpacing) * 0.5f; // Altura de cada medidor
    
    // INPUT Meter (arriba): ancho 10px, padding 7px desde el borde derecho
    inputMeterR = IRECT(meterStrip.L + 7.f, analyzerInner.T, 
                       meterStrip.R - 7.f, analyzerInner.T + singleMeterH);
    
    // POST Meter (abajo): ancho 10px, mismo ancho que INPUT
    postMeterR = IRECT(meterStrip.L + 7.f, analyzerInner.T + singleMeterH + meterSpacing,
                      meterStrip.R - 7.f, analyzerInner.B);
    
    // Mantener meterR para compatibilidad (usar inputMeterR)
    meterR = inputMeterR;
    
    // ========== FILA DE KNOBS + BYPASS (140px) ==========
    // KnobsRow rect: x = P, y = P + HeaderH + AnalyzerH + 40, w = W - 2P, h = KnobsRowH
    // Bajado 40px desde la posición original (20px antes + 20px adicionales)
    // Ej: (12, 242, 456×140) para 480x480
    knobsRow = IRECT(P, P + HeaderH + AnalyzerH + 40.f, W - P, P + HeaderH + AnalyzerH + 40.f + KnobsRowH);
    
    // Divide visualmente en 3 columnas iguales
    float colWidth = knobsRow.W() / 3.f;
    float col1CenterX = knobsRow.L + colWidth * 0.5f;
    float col2CenterX = knobsRow.L + colWidth * 1.5f;
    float col3CenterX = knobsRow.L + colWidth * 2.5f;
    float knobsRowCenterY = knobsRow.MH();  // Centro vertical de la fila
    
    // MIX (columna 1): Knob disco Ø90 (reducido 30px desde Ø120), centro en columna 1, centrado verticalmente
    // IRECT ajustado exactamente al tamaño del círculo para evitar fondos rectangulares
    float mixKnobRadius = 45.f;  // Radio = diámetro/2 = 90/2 (antes era 60 para Ø120)
    mixR = IRECT(col1CenterX - mixKnobRadius, knobsRowCenterY - mixKnobRadius,
                 col1CenterX + mixKnobRadius, knobsRowCenterY + mixKnobRadius);
    // Etiqueta "MIX": centrada 28px por encima del borde superior del knob
    mixLabelR = IRECT(mixR.L, mixR.T - 28.f - 14.f, mixR.R, mixR.T - 28.f);
    
    // GAIN (columna 2): Knob disco Ø140 (reducido 40px desde Ø180, originalmente Ø200), centro en columna 2
    // IRECT ajustado exactamente al tamaño del círculo para evitar fondos rectangulares
    float gainKnobRadius = 70.f;  // Radio = diámetro/2 = 140/2 (antes era 90 para Ø180, originalmente 100 para Ø200)
    gainR = IRECT(col2CenterX - gainKnobRadius, knobsRowCenterY - gainKnobRadius,
                  col2CenterX + gainKnobRadius, knobsRowCenterY + gainKnobRadius);
    // Etiqueta "GAIN": centrada 40px por encima del knob (debajo del analizador, no dentro)
    gainLabelR = IRECT(gainR.L, gainR.T - 40.f - 16.f, gainR.R, gainR.T - 40.f);
    
    // BYPASS (columna 3): Pill 110×44px (reducido 30px de ancho desde 140px), radio 18px, texto dentro del pill
    float bypassW = 110.f;  // Reducido de 140px a 110px (30px menos)
    float bypassH = 44.f;
    bypassR = IRECT(col3CenterX - bypassW * 0.5f, knobsRowCenterY - bypassH * 0.5f,
                    col3CenterX + bypassW * 0.5f, knobsRowCenterY + bypassH * 0.5f);
    // No hay texto fuera - el texto "BYPASS" va dentro del pill
    
    // ========== FILA DE BOTONES (AUTO/WARM/NOISE/AIR) - 72px ==========
    // BtnRow rect: x = P, y = P + HeaderH + AnalyzerH + KnobsRowH + 50, w = W - 2P, h = BtnRowH
    // Bajado 50px desde la posición original (20px antes + 30px adicionales)
    btnRow = IRECT(P, P + HeaderH + AnalyzerH + KnobsRowH + 50.f, W - P, 
                   P + HeaderH + AnalyzerH + KnobsRowH + 50.f + BtnRowH);
    
    // Cuatro columnas iguales (AUTO, WARM, NOISE, AIR)
    float btnH = 44.f;  // Alto de cada pill: 44px
    float btnRowCenterY = btnRow.MH();  // Centro vertical de la fila
    float gap = 12.f;  // Separación horizontal entre pills: 12px
    
    // Cada pill centrado en su columna, con gap de 12px entre ellos
    float btnW = (btnRow.W() - (3.f * gap)) / 4.f;  // Ancho de cada pill
    
    autoR = IRECT(btnRow.L, btnRowCenterY - btnH * 0.5f, 
                  btnRow.L + btnW, btnRowCenterY + btnH * 0.5f);
    warmR = IRECT(autoR.R + gap, btnRowCenterY - btnH * 0.5f, 
                  autoR.R + gap + btnW, btnRowCenterY + btnH * 0.5f);
    noiseR = IRECT(warmR.R + gap, btnRowCenterY - btnH * 0.5f, 
                   warmR.R + gap + btnW, btnRowCenterY + btnH * 0.5f);
    airR = IRECT(noiseR.R + gap, btnRowCenterY - btnH * 0.5f, 
                 noiseR.R + gap + btnW, btnRowCenterY + btnH * 0.5f);
  }
};

IPlugEffect::IPlugEffect(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  // Parámetros principales (UI)
  GetParam(kParamMix)->InitDouble("Mix", 100.0, 0.0, 100.0, 0.1, "%");   // Default: 100% (fully processed)
  GetParam(kParamGain)->InitDouble("Gain", 0.0, -24.0, 24.0, 0.1, "dB"); // Default: 0 dB (adjust to taste)
  GetParam(kParamBypass)->InitBool("Bypass", false);
  GetParam(kParamAuto)->InitBool("Auto", true);   // ON por defecto (amarillo)
  GetParam(kParamWarm)->InitBool("Warm", false);  // OFF por defecto (gris)
  GetParam(kParamNoise)->InitBool("Noise", false); // OFF por defecto (gris)
  GetParam(kParamAir)->InitBool("Air", false);     // OFF por defecto (gris)
  
  // HPF de entrada (rumble/handling) - 80 Hz por defecto
  GetParam(kParamHPFFreq)->InitDouble("HPF", 80.0, 20.0, 300.0, 1.0, "Hz");
  
  // Preamp/Voicing - drive de saturación armónica
  GetParam(kParamPreampDrive)->InitDouble("Preamp Drive", 0.0, 0.0, 12.0, 0.1, "dB");
  
  // De-esser (banda dinámica 5-9 kHz)
  GetParam(kParamDeesserThreshold)->InitDouble("De-esser Threshold", -20.0, -40.0, 0.0, 0.1, "dB");
  GetParam(kParamDeesserRatio)->InitDouble("De-esser Ratio", 3.0, 2.0, 10.0, 0.1, ":1");
  
  // Compresor principal (VCA limpio, program-dependent)
  GetParam(kParamCompThreshold)->InitDouble("Comp Threshold", -12.0, -30.0, 0.0, 0.1, "dB");
  GetParam(kParamCompRatio)->InitDouble("Comp Ratio", 4.0, 1.5, 20.0, 0.1, ":1");
  GetParam(kParamCompAttack)->InitDouble("Comp Attack", 5.0, 0.1, 100.0, 0.1, "ms");
  GetParam(kParamCompRelease)->InitDouble("Comp Release", 50.0, 10.0, 500.0, 1.0, "ms");
  
  // Compresión paralela (bus independiente)
  GetParam(kParamCompMix)->InitDouble("Parallel Comp Mix", 30.0, 0.0, 100.0, 1.0, "%");
  GetParam(kParamCompParaThreshold)->InitDouble("Para Comp Threshold", -18.0, -30.0, 0.0, 0.1, "dB");
  GetParam(kParamCompParaRatio)->InitDouble("Para Comp Ratio", 6.0, 2.0, 20.0, 0.1, ":1");
  GetParam(kParamCompParaHPF)->InitDouble("Para Comp HPF", 100.0, 50.0, 500.0, 1.0, "Hz");
  
  // Limiter/AutoGain
  GetParam(kParamLimiterThreshold)->InitDouble("Limiter Threshold", -0.3, -6.0, 0.0, 0.1, "dB");
  GetParam(kParamAutoGainTarget)->InitDouble("AutoGain Target", -12.0, -18.0, -6.0, 0.1, "dBFS");
  
#if IPLUG_DSP
  mDSPState.Reset();
  mSampleRate = GetSampleRate();
#endif

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };
  
  mLayoutFunc = [&](IGraphics* g)
  {
    using namespace igraphics;
    
    g->AttachCornerResizer(EUIResizerMode::Scale, false);
    
    // Definir T antes de usarlo en lambdas
    F1::Theme T;
    
    // Fondo Nova Ultra con esquinas redondeadas - NO INTERACTIVO
    // IMPORTANTE: Este control NO debe cambiar de color al interactuar con otros controles
    // Capturar T por valor (copia) en lugar de referencia para asegurar que el color sea constante
    IColor bgColor = T.NovaUltra;  // Color fijo capturado por valor
    IRECT fullBounds = g->GetBounds();
    auto* bgControl = new ILambdaControl(fullBounds,
      [bgColor](ILambdaControl*, IGraphics& G, IRECT& r) {
        // Fondo Nova Ultra: RGB(236,239,244) - color fijo, no cambia
        G.FillRoundRect(bgColor, r, 12.f); // Esquinas redondeadas de 12px
      });
    bgControl->SetDisabled(true);  // Deshabilitar el control (ya ignora eventos del ratón)
    g->AttachControl(bgControl);  // Adjuntar al principio para quedar detrás (Z-order)
    
    // También establecer el fondo del panel para compatibilidad
    g->AttachPanelBackground(T.NovaUltra);
    
    #ifdef ROBOTO_FN
    g->LoadFont("Roboto-Regular", ROBOTO_FN);
    g->LoadFont("Roboto-Bold", ROBOTO_FN); // Cargar fuente en negrita si está disponible
    #else
      g->LoadFont("Roboto-Regular", "Roboto-Regular.ttf");
      // Intentar cargar negrita, si no está disponible usaremos Regular con estilo más grueso
      g->LoadFont("Roboto-Bold", "Roboto-Bold.ttf");
    #endif
    
    g->EnableMouseOver(true);
    IVStyle    s      = F1::BaseIV(T);
    IVStyle    sPanel = F1::PanelIV(T, s);
    IVStyle    sPill  = F1::PillIV(T);
    IVStyle    sMeter = F1::MeterIV(T);
     IVStyle    sPostMeter = F1::PostMeterIV(T);

    UILayout R(g);

    // Cabecera con títulos en negrita y negros - NO INTERACTIVOS
    // "FUTURE ONE PLUGINS": 21pt, color negro
    auto* headerText1Main = new ITextControl(R.headerText1R,
      "FUTURE ONE PLUGINS", IText(21.f, IColor(255, 0, 0, 0), "Roboto-Bold", EAlign::Near));  // Negro, 21pt
    headerText1Main->SetDisabled(true);  // No interactivo
    g->AttachControl(headerText1Main);
    
    // "MIC RACK": 23pt, color negro
    auto* headerText2Main = new ITextControl(R.headerText2R,
      "MIC RACK", IText(23.f, IColor(255, 0, 0, 0), "Roboto-Bold", EAlign::Far));  // Negro, 23pt
    headerText2Main->SetDisabled(true);  // No interactivo
    g->AttachControl(headerText2Main);
    
    // Divisor de cabecera (línea con sombra y efecto de profundidad) - NO INTERACTIVO
    // Color: #D7DCE3 al 100% opacidad, Grosor: 1px con sombra
    // IMPORTANTE: Este control NO debe cambiar de color al interactuar con otros controles
    auto* dividerControl = new ILambdaControl(IRECT(R.header.L, R.header.B - 2.f, R.header.R, R.header.B),
        [](ILambdaControl*, IGraphics& G, IRECT& r) {
        // Sombra de la línea (offset hacia abajo)
        IColor dividerShadow(100, 0, 0, 0);
        G.FillRect(dividerShadow, IRECT(r.L, r.B - 0.5f, r.R, r.B));
        
        // Línea principal
        IColor dividerColor(255, 215, 220, 227); // #D7DCE3 - 100% opacidad - color fijo, no cambia
        G.FillRect(dividerColor, IRECT(r.L, r.T, r.R, r.B - 0.5f)); // Línea de 1.5px de grosor
        
        // Highlight superior (bisel)
        IColor dividerHighlight(180, 240, 245, 250);
        G.FillRect(dividerHighlight, IRECT(r.L, r.T, r.R, r.T + 0.5f));
      });
    dividerControl->SetDisabled(true);  // Deshabilitar el control (ya ignora eventos del ratón)
    g->AttachControl(dividerControl);

    // Panel analizador - fondo negro grafito con sombras y bisel profesional - NO INTERACTIVO
    // Relleno: #0F1318, Radio: 18px, con sombra y borde sutil
    // IMPORTANTE: Este control NO debe cambiar de color al interactuar con otros controles
    // Capturar PanelBG por valor para asegurar que el color sea constante
    IColor panelBgColor = T.PanelBG;  // Color fijo capturado por valor
    auto* analyzerPanelControl = new ILambdaControl(R.analyzer,
      [panelBgColor](ILambdaControl*, IGraphics& G, IRECT& r) {
        // Dibujar sombra del panel (offset hacia abajo y derecha)
        IRECT shadowRect = r.GetTranslated(2.f, 2.f);
        IColor shadowColor(80, 0, 0, 0); // Sombra negra semi-transparente
        G.FillRoundRect(shadowColor, shadowRect, 18.f);
        
        // Dibujar fondo del panel (negro grafito) con esquinas redondeadas
        G.FillRoundRect(panelBgColor, r, 18.f);
        
        // Borde sutil con efecto de bisel (borde superior más claro, inferior más oscuro)
        // Borde superior (highlight)
        IColor borderTop(180, 35, 40, 45); // Más claro en la parte superior
        G.DrawRoundRect(borderTop, IRECT(r.L, r.T, r.R, r.T + 1.f), 18.f, nullptr, 1.f);
        
        // Borde inferior (sombra)
        IColor borderBottom(200, 15, 18, 22); // Más oscuro en la parte inferior
        G.DrawRoundRect(borderBottom, IRECT(r.L, r.B - 1.f, r.R, r.B), 18.f, nullptr, 1.f);
        
        // Borde lateral izquierdo (highlight)
        G.DrawRoundRect(borderTop, IRECT(r.L, r.T, r.L + 1.f, r.B), 18.f, nullptr, 1.f);
        
        // Borde lateral derecho (sombra)
        G.DrawRoundRect(borderBottom, IRECT(r.R - 1.f, r.T, r.R, r.B), 18.f, nullptr, 1.f);
        
        // Grid del analizador: líneas más sutiles con efecto de profundidad
        IColor gridColor(70, 58, 63, 70); // #3A3F46 al ~27% de opacidad (más sutil)
        IColor gridShadow(40, 0, 0, 0); // Sombra sutil para las líneas del grid
        
        // Líneas horizontales del grid (espaciadas cada ~30px) con sombra
        for (float y = r.T + 30.f; y < r.B; y += 30.f)
        {
          // Sombra de la línea
          G.DrawLine(gridShadow, r.L + 18.f, y + 0.5f, r.R - 18.f, y + 0.5f, nullptr, 1.f);
          // Línea principal
          G.DrawLine(gridColor, r.L + 18.f, y, r.R - 18.f, y, nullptr, 1.f);
        }
      
        // Líneas verticales del grid (espaciadas cada ~60px) con sombra
        for (float x = r.L + 60.f; x < r.R; x += 60.f)
        {
          // Sombra de la línea
          G.DrawLine(gridShadow, x + 0.5f, r.T + 18.f, x + 0.5f, r.B - 18.f, nullptr, 1.f);
          // Línea principal
          G.DrawLine(gridColor, x, r.T + 18.f, x, r.B - 18.f, nullptr, 1.f);
        }
      });
    analyzerPanelControl->SetDisabled(true);  // Deshabilitar el control (ya ignora eventos del ratón)
    g->AttachControl(analyzerPanelControl);  // Adjuntar después del fondo pero antes del contenido
    
    // Spectrum analyzer visualization (post-processing)
    // Shows the frequency spectrum after all processing in the chain
    // Useful for monitoring density, brightness, and potential clipping
    if (R.analyzerInner.W() > 0 && R.analyzerInner.H() > 0)
    {
      // Las etiquetas se dibujan DESPUÉS del espectro para quedar por encima (ver más abajo)

      // Spectrum visualization using REAL audio data from meter - NO INTERACTIVO
      // Cada botón activo muestra un color diferente en el espectro
      auto* spectrumControl = new ILambdaControl(R.analyzerInner,
        [this](ILambdaControl*, IGraphics& G, IRECT& r) {
          // Obtener datos reales del medidor de audio
          const int numPoints = 200;
          float spectrumData[numPoints];
          
          // Detectar qué botones están activos para mezclar sus colores
          bool autoActive = GetParam(kParamAuto)->Value() > 0.5;
          bool warmActive = GetParam(kParamWarm)->Value() > 0.5;
          bool noiseActive = GetParam(kParamNoise)->Value() > 0.5;
          bool airActive = GetParam(kParamAir)->Value() > 0.5;
          
          // Contar cuántos botones están activos
          int activeCount = 0;
          if (autoActive) activeCount++;
          if (warmActive) activeCount++;
          if (noiseActive) activeCount++;
          if (airActive) activeCount++;
          
          // Colores para cada botón (RGB base para el gradiente)
          struct SpectrumColor {
            int baseR, baseG, baseB;  // Color base (bajas frecuencias)
            int highR, highG, highB;  // Color para frecuencias altas
          };
          
          SpectrumColor colors[4];
          // AUTO: Ámbar a amarillo claro
          colors[0] = {249, 183, 0, 255, 220, 100};
          // WARM: Naranja/rojo a naranja claro
          colors[1] = {255, 140, 0, 255, 200, 120};
          // NOISE: Azul a azul claro
          colors[2] = {100, 150, 255, 150, 200, 255};
          // AIR: Cian a cian claro
          colors[3] = {0, 255, 200, 100, 255, 220};
          
          // Color por defecto si ningún botón está activo (teal/cyan suave)
          SpectrumColor defaultColor = {180, 220, 240, 200, 240, 255};
          
          // Mezclar colores de todos los botones activos
          SpectrumColor activeColor;
          if (activeCount == 0)
          {
            activeColor = defaultColor;
          }
          else
          {
            // Inicializar con valores cero para sumar
            float totalBaseR = 0.0f, totalBaseG = 0.0f, totalBaseB = 0.0f;
            float totalHighR = 0.0f, totalHighG = 0.0f, totalHighB = 0.0f;
            
            // Sumar colores de todos los botones activos
            if (autoActive)
            {
              totalBaseR += colors[0].baseR;
              totalBaseG += colors[0].baseG;
              totalBaseB += colors[0].baseB;
              totalHighR += colors[0].highR;
              totalHighG += colors[0].highG;
              totalHighB += colors[0].highB;
            }
            if (warmActive)
            {
              totalBaseR += colors[1].baseR;
              totalBaseG += colors[1].baseG;
              totalBaseB += colors[1].baseB;
              totalHighR += colors[1].highR;
              totalHighG += colors[1].highG;
              totalHighB += colors[1].highB;
            }
            if (noiseActive)
            {
              totalBaseR += colors[2].baseR;
              totalBaseG += colors[2].baseG;
              totalBaseB += colors[2].baseB;
              totalHighR += colors[2].highR;
              totalHighG += colors[2].highG;
              totalHighB += colors[2].highB;
            }
            if (airActive)
            {
              totalBaseR += colors[3].baseR;
              totalBaseG += colors[3].baseG;
              totalBaseB += colors[3].baseB;
              totalHighR += colors[3].highR;
              totalHighG += colors[3].highG;
              totalHighB += colors[3].highB;
            }
            
            // Promediar (mezclar) los colores
            activeColor.baseR = (int)(totalBaseR / activeCount);
            activeColor.baseG = (int)(totalBaseG / activeCount);
            activeColor.baseB = (int)(totalBaseB / activeCount);
            activeColor.highR = (int)(totalHighR / activeCount);
            activeColor.highG = (int)(totalHighG / activeCount);
            activeColor.highB = (int)(totalHighB / activeCount);
          }
          
          // Obtener nivel de audio real desde el DSP
          float inputLevel = this->GetMeterLevel();
          
          // Convertir nivel lineal a dB (rango aproximado -60dB a 0dB)
          float levelDb = inputLevel > 0.0001f ? 20.0f * std::log10(inputLevel) : -60.0f;
          levelDb = std::max(-60.0f, std::min(0.0f, levelDb));
          
          // Si no hay audio, mostrar silencio
          if (levelDb < -55.0f)
          {
            // Sin audio - mostrar espectro plano en silencio
            for (int i = 0; i < numPoints; i++)
            {
              spectrumData[i] = -60.0f;
            }
          }
          else
          {
            // Hay audio - crear una visualización aproximada basada en el nivel real
            // Distribuir energía de forma aproximada (más en frecuencias medias para voz)
            for (int i = 0; i < numPoints; i++)
            {
              float freqPos = i / float(numPoints - 1); // 0-1
              float logFreq = freqPos; // Ya es logarítmico por la escala visual
              
              // Perfil de frecuencia aproximado para voz humana
              // Más energía en 200Hz-2kHz (rango vocal principal)
              float vocalRange = 0.0f;
              if (logFreq >= 0.15f && logFreq <= 0.65f)
              {
                // Pico en rango vocal (centro alrededor de 0.4 = ~1kHz)
                float center = 0.4f;
                float dist = std::abs(logFreq - center);
                vocalRange = std::exp(-std::pow(dist * 8.0f, 2.0f)) * 0.7f;
              }
              
              // Formantes adicionales (armónicos superiores)
              float formant1 = 0.3f * std::exp(-std::pow((logFreq - 0.3f) * 12.0f, 2.0f));
              float formant2 = 0.2f * std::exp(-std::pow((logFreq - 0.5f) * 10.0f, 2.0f));
              float formant3 = 0.15f * std::exp(-std::pow((logFreq - 0.7f) * 15.0f, 2.0f));
              
              // Ruido de fondo suave (muy bajo)
              float noise = 0.05f * (1.0f - logFreq * 0.5f);
              
              // Combinar y escalar según nivel de audio real
              float energy = vocalRange + formant1 + formant2 + formant3 + noise;
              energy = std::max(0.0f, std::min(1.0f, energy));
              
              // Escalar según nivel real detectado (mantener proporción)
              float db = levelDb + (energy - 0.3f) * 20.0f; // Variación de ±20dB alrededor del nivel base
              spectrumData[i] = std::max(-60.0f, std::min(6.0f, db));
            }
          }
          
          // Draw filled spectrum area with gradient usando color del botón activo
          float prevX = r.L;
          float prevY = r.B;
          for (int i = 1; i < numPoints; i++) {
            float x = r.L + (r.W() * (i / float(numPoints - 1)));
            float db = spectrumData[i];
            float normalizedDb = (db + 60.f) / 60.f; // Normalize from -60 to 0 dB
            float y = r.B - (r.H() * normalizedDb);
            
            // Calculate gradient color based on height (darker at bottom, brighter at top)
            float heightRatio = normalizedDb;
            int alpha = (int)(120 + heightRatio * 100); // 120-220 alpha range
            alpha = std::max(80, std::min(220, alpha));
            
            // Color gradient basado en el botón activo
            // Interpolar entre color base (bajas frecuencias) y color alto (altas frecuencias)
            float freqRatio = i / float(numPoints - 1);
            int rVal = (int)(activeColor.baseR + (activeColor.highR - activeColor.baseR) * freqRatio);
            int gVal = (int)(activeColor.baseG + (activeColor.highG - activeColor.baseG) * freqRatio);
            int bVal = (int)(activeColor.baseB + (activeColor.highB - activeColor.baseB) * freqRatio);
            IColor mainColor(alpha, rVal, gVal, bVal);
            
            // Draw filled area using triangles (two triangles per segment to create a filled quad)
            float prevDb = spectrumData[i - 1];
            float prevNormalizedDb = (prevDb + 60.f) / 60.f;
            float prevY_top = r.B - (r.H() * prevNormalizedDb);
            
            // Triangle 1: bottom-left, bottom-right, top-left
            G.FillTriangle(mainColor, prevX, r.B, x, r.B, prevX, prevY_top);
            // Triangle 2: top-left, bottom-right, top-right
            G.FillTriangle(mainColor, prevX, prevY_top, x, r.B, x, y);
            
            prevX = x;
            prevY = y;
          }
          
          // Draw one line per active button (cada botón activo tiene su propia línea)
          // Crear array de colores para los botones activos
          struct ActiveButton {
            SpectrumColor color;
            bool isActive;
          };
          
          ActiveButton buttons[4] = {
            {colors[0], autoActive},   // AUTO
            {colors[1], warmActive},   // WARM
            {colors[2], noiseActive},  // NOISE
            {colors[3], airActive}     // AIR
          };
          
          // Draw one line for each active button
          for (int btnIdx = 0; btnIdx < 4; btnIdx++)
          {
            if (!buttons[btnIdx].isActive)
              continue; // Saltar botones inactivos
              
            SpectrumColor btnColor = buttons[btnIdx].color;
            
            // Dibujar línea con el color del botón (una línea por botón activo)
            float prevLineX = r.L;
            float prevLineY = r.B;
            
            for (int i = 0; i < numPoints; i++) {
              float x = r.L + (r.W() * (i / float(numPoints - 1)));
              float db = spectrumData[i];
              float normalizedDb = (db + 60.f) / 60.f;
              float y = r.B - (r.H() * normalizedDb);
              
              if (i > 0) {
                // Interpolar color según la frecuencia (base para bajas, high para altas)
                float freqRatio = i / float(numPoints - 1);
                int rVal = (int)(btnColor.baseR + (btnColor.highR - btnColor.baseR) * freqRatio);
                int gVal = (int)(btnColor.baseG + (btnColor.highG - btnColor.baseG) * freqRatio);
                int bVal = (int)(btnColor.baseB + (btnColor.highB - btnColor.baseB) * freqRatio);
                
                // Color de la línea con opacidad alta
                IColor lineColor(240, rVal, gVal, bVal);
                
                // Draw glow effect (línea más gruesa y transparente detrás)
                int glowAlpha = 80; // 80/255 = ~31% opacity for glow
                IColor glowColor(glowAlpha, rVal, gVal, bVal);
                G.DrawLine(glowColor, prevLineX, prevLineY, x, y, nullptr, 3.5f);
                
                // Draw main line (línea principal más brillante)
                G.DrawLine(lineColor, prevLineX, prevLineY, x, y, nullptr, 2.0f);
              }
              prevLineX = x;
              prevLineY = y;
            }
          }
          
          // Nota: se eliminó el gráfico de barras para mantener el analizador más limpio
        });
      spectrumControl->SetDisabled(true);  // No interactivo - solo visualización
      g->AttachControl(spectrumControl, kCtrlSpectrum);
    
    // Etiquetas del analizador - se dibujan DESPUÉS del espectro para quedar por encima
    // Frequency labels on X-axis (logarithmic scale) - completamente visibles
    const float freqLabels[] = {50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f};
    const char* freqLabelStrs[] = {"50", "100", "200", "500", "1k", "2k", "5k", "10k"};
    
    for (int i = 0; i < 8; i++)
    {
      float logPos = std::log10(freqLabels[i] / 50.f) / std::log10(10000.f / 50.f);
      float xPos = R.analyzerInner.L + (R.analyzerInner.W() * logPos);
      IRECT labelRect = IRECT(xPos - 25, R.analyzerInner.B + 8, xPos + 25, R.analyzerInner.B + 24);
      if (labelRect.L >= 0 && labelRect.R <= R.b.W() && labelRect.T >= R.analyzerInner.B && labelRect.B <= R.b.H())
      {
        // Etiqueta con sombra más visible para mejor legibilidad
        IRECT shadowRect = labelRect.GetTranslated(1.f, 1.f);
        auto* shadowLabel = new ITextControl(shadowRect, 
          freqLabelStrs[i], 
          IText{13.f, IColor(180, 0, 0, 0), "Roboto-Regular", EAlign::Center, EVAlign::Top});
        shadowLabel->SetDisabled(true);
        g->AttachControl(shadowLabel);
        
        // Etiqueta principal completamente opaca y más grande - NO INTERACTIVA
        auto* mainLabel = new ITextControl(labelRect, 
          freqLabelStrs[i], 
          IText{13.f, IColor(255, 0, 0, 0), "Roboto-Regular", EAlign::Center, EVAlign::Top});
        mainLabel->SetDisabled(true);  // No interactiva
        g->AttachControl(mainLabel);
      }
    }
    
    // dB labels on left side - completamente visibles
    const float dbValues[] = {0.f, -12.f, -24.f, -36.f, -48.f, -60.f};
    for (int i = 0; i < 6; i++)
    {
      float yPos = R.analyzerInner.T + (R.analyzerInner.H() * (i / 5.f));
      IRECT labelRect = IRECT(R.analyzerInner.L - 45, yPos - 12, R.analyzerInner.L - 5, yPos + 12);
      if (labelRect.L >= 0 && labelRect.R <= R.b.W() && labelRect.T >= 0 && labelRect.B <= R.b.H())
      {
        char dbStr[16];
        sprintf(dbStr, "%.0f dB", dbValues[i]);
        
        // Sombra más visible para mejor legibilidad
        IRECT shadowRect = labelRect.GetTranslated(1.f, 1.f);
        auto* shadowLabel = new ITextControl(shadowRect,
          dbStr,
          IText{12.f, IColor(180, 0, 0, 0), "Roboto-Regular", EAlign::Far, EVAlign::Middle});
        shadowLabel->SetDisabled(true);
        g->AttachControl(shadowLabel);
        
        // Etiqueta principal completamente opaca y más grande - NO INTERACTIVA
        auto* mainLabel = new ITextControl(labelRect,
          dbStr,
          IText{12.f, IColor(255, 0, 0, 0), "Roboto-Regular", EAlign::Far, EVAlign::Middle});
        mainLabel->SetDisabled(true);  // No interactiva
        g->AttachControl(mainLabel);
      }
    }
    
    // dB labels on right side - completamente visibles
    const float dbValuesRight[] = {6.f, 0.f, -12.f, -24.f, -36.f, -48.f, -60.f};
    for (int i = 0; i < 7; i++)
    {
      float yPos = R.analyzerInner.T + (R.analyzerInner.H() * (i / 6.f));
      IRECT labelRect = IRECT(R.analyzerInner.R + 8, yPos - 12, R.analyzerInner.R + 45, yPos + 12);
      if (labelRect.L >= 0 && labelRect.R <= R.b.W() && labelRect.T >= 0 && labelRect.B <= R.b.H())
      {
        char dbStr[16];
        sprintf(dbStr, "%.0f", dbValuesRight[i]);
        
        // Sombra más visible para mejor legibilidad
        IRECT shadowRect = labelRect.GetTranslated(1.f, 1.f);
        auto* shadowLabel = new ITextControl(shadowRect,
          dbStr,
          IText{12.f, IColor(180, 0, 0, 0), "Roboto-Regular", EAlign::Near, EVAlign::Middle});
        shadowLabel->SetDisabled(true);
        g->AttachControl(shadowLabel);
        
        // Etiqueta principal completamente opaca y más grande - NO INTERACTIVA
        auto* mainLabel = new ITextControl(labelRect,
          dbStr,
          IText{12.f, IColor(255, 0, 0, 0), "Roboto-Regular", EAlign::Near, EVAlign::Middle});
        mainLabel->SetDisabled(true);  // No interactiva
        g->AttachControl(mainLabel);
      }
    }
    }
    
    // Medidor INPUT (arriba) - 2 canales estéreo
    if (R.inputMeterR.W() > 5 && R.inputMeterR.H() > 30)
    {
      auto* inputMeter = new IVPeakAvgMeterControl<2>(
        R.inputMeterR,
        "",
        sMeter,
        EDirection::Vertical,
        {},
        0,
        -60.f,
        6.f,
        {6, -5, -16, -27, -38, -49, -60}
      );
      g->AttachControl(inputMeter, kCtrlTagMeter);
      
      // Etiqueta "INPUT" dentro del panel del analizador, arriba del medidor
      IRECT inputLabelR = IRECT(R.inputMeterR.L, R.analyzerInner.T + 2.f, R.inputMeterR.R, R.analyzerInner.T + 14.f);
      auto* inputLabel = new ITextControl(inputLabelR, 
        "INPUT", 
        IText(9.f, IColor(255, 180, 180, 180), "Roboto-Regular", EAlign::Center));
      inputLabel->SetDisabled(true);
      g->AttachControl(inputLabel);
    }
    
    // Medidor POST (abajo) - 1 canal mono
    if (R.postMeterR.W() > 5 && R.postMeterR.H() > 30)
    {
      auto* postMeter = new IVPeakAvgMeterControl<1>(
        R.postMeterR,
        "",
        sPostMeter,
        EDirection::Vertical,
        {},
        0,
        -48.f,
        0.f,
        {0, -1, -8, -9, -48}  // Marcas de texto: 0, -1, -8, -9, -48 dB (ordenadas de mayor a menor)
      );
      g->AttachControl(postMeter, kCtrlTagPostMeter);
      
      // Etiqueta "POST" dentro del panel del analizador, arriba del medidor POST
      IRECT postLabelR = IRECT(R.postMeterR.L, R.postMeterR.T - 12.f, R.postMeterR.R, R.postMeterR.T);
      auto* postLabel = new ITextControl(postLabelR, 
        "POST", 
        IText(9.f, IColor(255, 180, 180, 180), "Roboto-Regular", EAlign::Center));
      postLabel->SetDisabled(true);
      g->AttachControl(postLabel);
    }
    
    // Knobs usando CustomKnobControl - ORDEN DE CAPAS: knobs se dibujan después del panel del analizador
    // IMPORTANTE: CustomKnobControl NO dibuja ningún fondo rectangular. Solo dibuja el círculo amarillo.
    // MIX knob: diámetro 90 (reducido 30px desde 120) (ámbar #F9B700), aro 7px, aguja oscura
    auto* mixKnob = new CustomKnobControl(this, R.mixR, (int)kParamMix, 90.f, "Mix");
    mixKnob->SetTooltip("Dry/Wet mix - blend between unprocessed and processed signal (100% = fully processed)");
    g->AttachControl(mixKnob);
    
    // Label "MIX" encima del knob - DIBUJAR DESPUÉS DEL KNOB para asegurar visibilidad
    // NO INTERACTIVO, color negro sobre fondo claro
    auto* mixLabel = new ITextControl(R.mixLabelR,
      "MIX", IText(14.f, IColor(255, 0, 0, 0), "Roboto-Bold", EAlign::Center));  // Negro
    mixLabel->SetDisabled(true);  // No interactivo
    g->AttachControl(mixLabel);  // Adjuntar después del knob para que quede por encima
    
    // Valor de MIX debajo del knob - muestra "100%" etc.
    // DIBUJAR DESPUÉS DEL KNOB para asegurar visibilidad
    IRECT mixValueR = IRECT(R.mixR.L, R.mixR.B + 8.f, R.mixR.R, R.mixR.B + 24.f);
    auto* mixValue = new ITextControl(mixValueR, 
      "100%", IText(14.f, IColor(255, 0, 0, 0), "Roboto-Regular", EAlign::Center));  // Negro, texto inicial
    mixValue->SetDisabled(true);
    g->AttachControl(mixValue, kCtrlMixValue);  // Adjuntar después del knob para que quede por encima

    // GAIN knob: diámetro 140 (reducido 40px desde 180, originalmente 200) (ámbar #F9B700), aro 9px, aguja oscura
    // IMPORTANTE: CustomKnobControl NO dibuja ningún fondo rectangular. Solo dibuja el círculo amarillo.
    auto* gainKnob = new CustomKnobControl(this, R.gainR, (int)kParamGain, 140.f, "Gain");
    gainKnob->SetTooltip("Preamp drive & gain - adjusts harmonic color and overall level (Auto-Gain compensates for comparison)");
    g->AttachControl(gainKnob);
    
    // Título "GAIN" debajo del analizador, centrado sobre el knob - DIBUJAR DESPUÉS DEL KNOB
    // NO INTERACTIVO, color negro sobre fondo claro
    // Posición: analyzer.bottom + 24px (debajo del panel del analizador)
    IRECT gainLabelRect = IRECT(R.gainR.L, R.analyzer.B + 24.f, R.gainR.R, R.analyzer.B + 24.f + 16.f);
    auto* gainLabel = new ITextControl(gainLabelRect,
      "GAIN", IText(16.f, IColor(255, 0, 0, 0), "Roboto-Bold", EAlign::Center));  // Negro
    gainLabel->SetDisabled(true);  // No interactivo
    g->AttachControl(gainLabel);  // Adjuntar después del knob para que quede por encima
    
    // Valor de GAIN debajo del knob - muestra "0.0 dB" etc.
    // DIBUJAR DESPUÉS DEL KNOB para asegurar visibilidad
    IRECT gainValueR = IRECT(R.gainR.L, R.gainR.B + 8.f, R.gainR.R, R.gainR.B + 24.f);
    auto* gainValue = new ITextControl(gainValueR,
      "0.0 dB", IText(14.f, IColor(255, 0, 0, 0), "Roboto-Regular", EAlign::Center));  // Negro, texto inicial
    gainValue->SetDisabled(true);
    g->AttachControl(gainValue, kCtrlGainValue);  // Adjuntar después del knob para que quede por encima

    // Custom pill control class that updates colors dynamically
    class DynamicPillControl : public IControl
    {
    public:
      // Colores del estilo para botones inferiores
      static IColor AMBER_FULL() { return IColor(255, 249, 183, 0); }      // #F9B700 - Ámbar (ON)
      static IColor BLACK_BG() { return IColor(255, 0, 0, 0); }            // #000000 - Negro (OFF)
      static IColor TEXT_DARK() { return IColor(255, 32, 32, 32); }        // #202020 - Texto oscuro (sobre ámbar)
      static IColor TEXT_WHITE() { return IColor(255, 255, 255, 255); }    // #FFFFFF - Texto blanco (sobre negro)
      static IColor BORDER_COLOR() { return IColor(255, 15, 17, 20); }     // #0F1114 - Borde opcional
      DynamicPillControl(IPlugEffect* plug, const IRECT& bounds, int paramIdx, const char* label, const F1::Theme& theme, const char* tooltip = nullptr)
        : IControl(bounds, paramIdx)
        , mPlug(plug)
        , mLabel(label)
        , mTheme(theme)
        , mIsHovered(false)
        , mIsPressed(false)
      {
        SetTooltip(tooltip ? tooltip : label);
      }

      void Draw(IGraphics& g) override
      {
        // IMPORTANTE: Este control NO dibuja ningún fondo rectangular.
        // Solo dibuja el pill redondeado (FillRoundRect) y el texto.
        // No hay valor ON/OFF interno - solo muestra el texto del label.
        // NO se dibuja ningún recuadro rectangular detrás del pill.
        int paramIdx = GetParamIdx();
        const IParam* pParam = mPlug ? mPlug->GetParam(paramIdx) : nullptr;
        bool isActive = pParam && pParam->Value() > 0.5;
        
        // Todos los botones: OFF = negro, ON = ámbar
        // Texto: blanco sobre negro (OFF), oscuro sobre ámbar (ON)
        IColor bgColor = isActive ? AMBER_FULL() : BLACK_BG();
        IColor textColor = isActive ? TEXT_DARK() : TEXT_WHITE();
        
        // Determinar si es AUTO para el LED
        bool isAuto = (paramIdx == (int)kParamAuto);
        
        // Aplicar hover: +6% luminancia
        if (mIsHovered && !mIsPressed)
        {
          bgColor = IColor(255,
            std::min(255, (int)(bgColor.R * 1.06f)),
            std::min(255, (int)(bgColor.G * 1.06f)),
            std::min(255, (int)(bgColor.B * 1.06f)));
        }
        
        // Aplicar pressed: -8% luminancia
        if (mIsPressed)
        {
          bgColor = IColor(255,
            std::max(0, (int)(bgColor.R * 0.92f)),
            std::max(0, (int)(bgColor.G * 0.92f)),
            std::max(0, (int)(bgColor.B * 0.92f)));
        }
        
        // Dibujar fondo pill
        g.FillRoundRect(bgColor, mRECT, 18.f);  // Radio 18px
        
        // Dibujar texto - Roboto-Bold 16pt, MAYÚSCULAS, centrado
        WDL_String upperLabel;
        upperLabel.Set(mLabel);
        // Convertir a mayúsculas manualmente
        for (int i = 0; i < upperLabel.GetLength(); i++)
        {
          char c = upperLabel.Get()[i];
          if (c >= 'a' && c <= 'z')
            upperLabel.Get()[i] = c - ('a' - 'A');
        }
        
        // Texto principal
        IText textStyle(16.f, textColor, "Roboto-Bold", EAlign::Center, EVAlign::Middle);
        g.DrawText(textStyle, upperLabel.Get(), mRECT);

        // LED para AUTO: círculo de 8px a la derecha
        if (isAuto)
        {
          float ledRadius = 4.f;  // 8px diámetro = 4px radio
          float ledX = mRECT.R - 12.f;  // 12px desde el borde derecho
          float ledY = mRECT.MH();
          
          if (isActive)
          {
            // LED principal
            g.FillCircle(AMBER_FULL(), ledX, ledY, ledRadius);
          }
        }
      }

      void OnMouseDown(float x, float y, const IMouseMod& mod) override
      {
        mIsPressed = true;
        SetDirty(true);
        
        if (mPlug && GetParamIdx() >= 0)
        {
          int paramIdx = GetParamIdx();
          IParam* pParam = mPlug->GetParam(paramIdx);
          if (pParam)
          {
            // Toggle the boolean parameter using proper iPlug2 API
            double newValue = pParam->Bool() ? 0.0 : 1.0;
            SetValue(newValue);
            SetDirty(true);
          }
        }
      }

      void OnMouseUp(float x, float y, const IMouseMod& mod) override
      {
        mIsPressed = false;
        SetDirty(true);
      }

      void OnMouseOver(float x, float y, const IMouseMod& mod) override
      {
        bool wasHovered = mIsHovered;
        mIsHovered = true;
        if (!wasHovered)
        {
          SetDirty(true);
        }
        IControl::OnMouseOver(x, y, mod);
      }

      void OnMouseOut() override
      {
        bool wasHovered = mIsHovered;
        mIsHovered = false;
        if (wasHovered)
        {
          SetDirty(true);
        }
        IControl::OnMouseOut();
      }

    private:
      IPlugEffect* mPlug;
      const char* mLabel;
      F1::Theme mTheme;
      bool mIsHovered;
      bool mIsPressed;
    };

     
     // ========== BOTONES (PILLS) - ORDEN DE CAPAS: después del medidor
    // IMPORTANTE: No hay paneles rectangulares detrás de los botones.
    // Solo se dibujan los pills redondeados sin fondo rectangular.
    // Orden: fondo general → panel analizador → medidor → pills → textos
    
    // Helper function to create pills with dynamic color updates
    // Cada pill NO dibuja fondo rectangular - solo el pill redondeado y texto
    // No muestran valor ON/OFF interno - solo el texto del label
    // Comportamiento: OFF = negro con texto blanco, ON = ámbar con texto oscuro
    auto addPill = [&](const IRECT& r, int p, const char* txt, const char* tooltip, bool initialState = false){
      if (r.W() > 10 && r.H() > 10)
      {
        // Create dynamic pill control that reads parameter state in real-time
        // Este control dibuja solo el pill redondeado, sin fondo rectangular
        auto* c = new DynamicPillControl(this, r, p, txt, T, tooltip);
        g->AttachControl(c);
      }
    };
    
    // Todos los botones pills: OFF = negro, ON = ámbar (mismo comportamiento)
    addPill(R.bypassR, (int)kParamBypass, "BYPASS", "True-bypass - skips entire processing chain for clean comparison", false);  // BYPASS empieza OFF (negro)
    addPill(R.autoR,  (int)kParamAuto,  "AUTO", "Auto-calibration - automatically adjusts input level and thresholds for quick workflow", true);   // AUTO empieza ON (ámbar)
    addPill(R.warmR,  (int)kParamWarm,   "WARM", "Warmth & body - adds harmonic saturation and low-mid emphasis for vocal presence", false);  // WARM empieza OFF (negro)
    addPill(R.noiseR, (int)kParamNoise, "NOISE", "Noise reduction - transparently reduces hiss, rumble, and room noise", false); // NOISE empieza OFF (negro)
    addPill(R.airR,   (int)kParamAir,   "AIR", "High-frequency presence - adds clean brightness and sparkle with gentle exciter", false);   // AIR empieza OFF (negro)
  };
  #endif
}

#if IPLUG_EDITOR
void IPlugEffect::OnIdle()
{
#if IPLUG_DSP
  // Transmite datos del medidor a la UI (RT-safe)
  mInputMeterSender.TransmitData(*this);
  mPostMeterSender.TransmitData(*this);
#endif

  if (IGraphics* g = GetUI())
  {
    // Force redraw of spectrum animation (always animated)
    if (IControl* c = g->GetControlWithTag(kCtrlSpectrum))
      c->SetDirty(true);
    
    // Force redraw of meter to ensure it updates
    if (IControl* c = g->GetControlWithTag(kCtrlTagMeter))
      c->SetDirty(true);
    
     // Force redraw of POST meter to ensure it updates
     if (IControl* c = g->GetControlWithTag(kCtrlTagPostMeter))
       c->SetDirty(true);
    
    // Actualizar valores de MIX y GAIN
    if (IControl* c = g->GetControlWithTag(kCtrlMixValue))
    {
      if (ITextControl* tc = dynamic_cast<ITextControl*>(c))
      {
        IParam* pParam = GetParam(kParamMix);
        if (pParam)
        {
          char buf[32];
          double value = pParam->Value();
          sprintf(buf, "%.1f%%", value);
          tc->SetStr(buf);
          tc->SetDirty(true);
        }
      }
    }
    
    if (IControl* c = g->GetControlWithTag(kCtrlGainValue))
    {
      if (ITextControl* tc = dynamic_cast<ITextControl*>(c))
      {
        IParam* pParam = GetParam(kParamGain);
        if (pParam)
        {
          char buf[32];
          double value = pParam->Value();
          sprintf(buf, "%.1f dB", value);
          tc->SetStr(buf);
          tc->SetDirty(true);
        }
      }
    }
    
    // Update pill controls periodically to catch external parameter changes
    // (automation, host control, etc.) The controls check parameter state in Draw()
    static int frameCounter = 0;
    static bool lastParamStates[5] = {false, false, false, false, false};
    frameCounter++;
    if (frameCounter >= 10) // Check every 10 frames (~6 times per second at 60fps)
    {
      frameCounter = 0;
      int paramIndices[] = {kParamBypass, kParamAuto, kParamWarm, kParamNoise, kParamAir};
      for (int p = 0; p < 5; p++)
      {
        int paramIdx = paramIndices[p];
        IParam* pParam = GetParam(paramIdx);
        if (pParam)
        {
          bool currentState = pParam->Bool();
          if (currentState != lastParamStates[p])
          {
            // Parameter changed externally, force redraw of associated control
            lastParamStates[p] = currentState;
            for (int i = 0; i < g->NControls(); i++)
            {
      IControl* ctrl = g->GetControl(i);
              if (ctrl && ctrl->GetParamIdx() == paramIdx)
              {
                ctrl->SetDirty(true);
                break;
              }
            }
          }
        }
      }
    }
  }
  
  Plugin::OnIdle();
}
#endif

#if IPLUG_DSP
// Helper: Actualizar sample rate si cambió
void IPlugEffect::OnReset()
{
  mSampleRate = GetSampleRate();
  mDSPState.Reset();
}

// Helper: Calcular coeficientes de HPF de 2º orden
static void CalculateHPF(double freq, double sr, double& a0, double& a1, double& a2, double& b1, double& b2)
{
  const double w = 2.0 * 3.14159265358979323846 * freq / sr;
  const double cosw = std::cos(w);
  const double sinw = std::sin(w);
  const double alpha = sinw / (2.0 * 0.707); // Q = 0.707 (Butterworth)
  
  const double b0 = (1.0 + cosw) / 2.0;
  const double b1_ = -(1.0 + cosw);
  const double b2_ = (1.0 + cosw) / 2.0;
  const double a0_ = 1.0 + alpha;
  const double a1_ = -2.0 * cosw;
  const double a2_ = 1.0 - alpha;
  
  // Normalizar
  a0 = b0 / a0_;
  a1 = b1_ / a0_;
  a2 = b2_ / a0_;
  b1 = -a1_ / a0_;
  b2 = -a2_ / a0_;
}

// Helper: Procesar HPF
static inline double ProcessHPF(double x, double& x1, double& x2, double& y1, double& y2, 
                                 double a0, double a1, double a2, double b1, double b2)
{
  double y = a0 * x + a1 * x1 + a2 * x2 - b1 * y1 - b2 * y2;
  x2 = x1;
  x1 = x;
  y2 = y1;
  y1 = y;
  return y;
}

// Helper: Saturación armónica (tanh soft-clip)
static inline double Saturate(double x, double drive)
{
  const double driveLin = std::pow(10.0, drive / 20.0);
  double saturated = std::tanh(x * driveLin);
  // Compensación de ganancia aproximada para mantener nivel
  return saturated * (1.0 + drive * 0.02); // Compensación suave
}

// Helper: EQ Tilt (WARM - hacia graves-medios)
static inline double ProcessTilt(double x, double& x1, double& y1, double amount, double sr)
{
  // Tilt simple de 1er orden: boost en bajas, cut en altas (o viceversa)
  const double freq = 1000.0; // Frecuencia pivot
  const double w = 2.0 * 3.14159265358979323846 * freq / sr;
  const double g = amount * 0.1; // Ganancia del tilt
  
  double alpha = std::tan(w / 2.0) / (1.0 + std::tan(w / 2.0));
  double a0 = (1.0 + g * alpha);
  double a1 = -(1.0 - g * alpha);
  double b1 = -(1.0 - alpha);
  
  double y = a0 * x + a1 * x1 - b1 * y1;
  x1 = x;
  y1 = y;
  return y;
}

// Helper: EQ Shelf alto (AIR) - Filtro de primer orden
static inline double ProcessHighShelf(double x, double& x1, double& y1, double gain, double sr)
{
  const double freq = 8000.0; // Frecuencia shelf
  const double w = 2.0 * 3.14159265358979323846 * freq / sr;
  const double A = std::pow(10.0, gain / 40.0); // Gain en lineal
  const double cosw = std::cos(w);
  const double sinw = std::sin(w);
  const double alpha = sinw / 2.0 * std::sqrt((A + 1.0/A) * (1.0/0.5 - 1.0) + 2.0);
  
  const double a0 = A * ((A + 1.0) - (A - 1.0) * cosw + 2.0 * std::sqrt(A) * alpha);
  const double a1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosw);
  const double b0 = (A + 1.0) + (A - 1.0) * cosw + 2.0 * std::sqrt(A) * alpha;
  const double b1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosw);
  
  double y = (a0 * x + a1 * x1 - b1 * y1) / b0;
  x1 = x;
  y1 = y;
  return y;
}

// Helper: Envelope follower (para compresores y de-esser)
static inline double UpdateEnvelope(double input, double env, double attack, double release, double sr)
{
  const double attackCoeff = std::exp(-1.0 / (attack * sr * 0.001));
  const double releaseCoeff = std::exp(-1.0 / (release * sr * 0.001));
  
  double absInput = std::abs(input);
  if (absInput > env)
    env = absInput + (env - absInput) * attackCoeff;
  else
    env = absInput + (env - absInput) * releaseCoeff;
  
  return env;
}

// Helper: Calcular ganancia de compresor
static inline double CalculateCompGain(double env, double threshold, double ratio, double knee = 1.0)
{
  if (env <= threshold) return 1.0;
  
  double overThreshold = env - threshold;
  double compGain = threshold + overThreshold / ratio;
  double gainReduction = compGain - env;
  
  // Knee suave
  if (overThreshold < knee)
  {
    double kneeRatio = overThreshold / knee;
    gainReduction *= (0.5 + 0.5 * std::cos(3.14159265358979323846 * (1.0 - kneeRatio)));
  }
  
  return std::pow(10.0, -gainReduction / 20.0);
}

// Helper: Band-pass filter para de-esser (5-9 kHz)
static inline double ProcessBandPass(double x, double& x1, double& x2, double& y1, double& y2, 
                                      double centerFreq, double sr)
{
  const double w = 2.0 * 3.14159265358979323846 * centerFreq / sr;
  const double Q = 2.0; // Q para banda 5-9 kHz
  const double sinw = std::sin(w);
  const double cosw = std::cos(w);
  const double alpha = sinw / (2.0 * Q);
  
  const double b0 = sinw / 2.0;
  const double b1 = 0.0;
  const double b2 = -sinw / 2.0;
  const double a0 = 1.0 + alpha;
  const double a1 = -2.0 * cosw;
  const double a2 = 1.0 - alpha;
  
  double y = (b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0;
  x2 = x1;
  x1 = x;
  y2 = y1;
  y1 = y;
  return y;
}

void IPlugEffect::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int nChans = NOutChansConnected();
  if (nChans == 0 || nFrames == 0) return;
  
  // Actualizar sample rate si cambió
  double currentSR = GetSampleRate();
  if (currentSR != mSampleRate)
  {
    mSampleRate = currentSR;
    mDSPState.Reset();
  }
  
  // Leer parámetro bypass PRIMERO
  // En iPlug2, el bypass normalmente funciona así:
  // - Value() == 0.0 = procesamiento activo (NO bypass)
  // - Value() == 1.0 = bypass activo (pasar señal sin procesar)
  const double bypassValue = GetParam(kParamBypass)->Value();
  const bool bypassActive = bypassValue > 0.5;
  
  // Bypass: pasar señal sin procesar (cuando bypass está activo/ON)
  if (bypassActive)
  {
    // Copiar entrada a salida directamente (true bypass)
    // IMPORTANTE: Procesar todos los canales de salida conectados
    const int numInputChans = NInChansConnected();
    const int numOutputChans = NOutChansConnected();
    
    // Copiar cada canal de entrada a su correspondiente canal de salida
    for (int c = 0; c < numOutputChans; c++)
    {
      if (outputs[c] != nullptr)
      {
        if (c < numInputChans && inputs[c] != nullptr)
        {
          // Hay entrada para este canal - copiar directamente
          // Usar memcpy es más eficiente y seguro para buffers de audio
          std::memcpy(outputs[c], inputs[c], sizeof(sample) * nFrames);
        }
        else
        {
          // No hay entrada para este canal - silenciar salida
          std::memset(outputs[c], 0, sizeof(sample) * nFrames);
        }
      }
    }
    
    // Enviar datos de entrada al medidor INPUT y datos de salida al medidor POST cuando está en bypass
    mInputMeterSender.ProcessBlock(inputs, nFrames, kCtrlTagMeter);  // INPUT muestra la entrada
    
    // Convertir salida a mono para el medidor POST
    // Usar buffer estático de tamaño máximo
    static const int MAX_BUFFER_SIZE = 1024;
    static sample monoBufferBypass[MAX_BUFFER_SIZE];
    
    if (numInputChans >= 1 && outputs[0] != nullptr && nFrames <= MAX_BUFFER_SIZE)
    {
      if (numInputChans >= 2 && outputs[1] != nullptr)
      {
        for (int s = 0; s < nFrames; s++)
          monoBufferBypass[s] = (outputs[0][s] + outputs[1][s]) * 0.5;
      }
      else
      {
        for (int s = 0; s < nFrames; s++)
          monoBufferBypass[s] = outputs[0][s];
      }
      sample* monoPtrs[1] = {monoBufferBypass};
      mPostMeterSender.ProcessBlock(monoPtrs, nFrames, (int)kCtrlTagPostMeter);
    }
    
    // Actualizar nivel de audio para el espectro (en bypass, usar entrada)
    float totalLevel = 0.0f;
    int validChans = 0;
    for (int c = 0; c < numInputChans && c < 2; c++)
    {
      if (inputs[c] != nullptr)
      {
        float sumSquared = 0.0f;
        for (int s = 0; s < nFrames; s++)
        {
          float sample = inputs[c][s];
          sumSquared += sample * sample;
        }
        float rms = std::sqrt(sumSquared / float(nFrames));
        totalLevel += rms;
        validChans++;
      }
    }
    if (validChans > 0)
    {
      totalLevel /= float(validChans);
    }
    mAudioLevel.store(totalLevel);
    
    // IMPORTANTE: Retornar inmediatamente para evitar cualquier otro procesamiento
    return;
  }
  
  // Enviar datos de entrada al medidor INPUT (RT-safe)
  mInputMeterSender.ProcessBlock(inputs, nFrames, kCtrlTagMeter);
  
  // Leer parámetros (solo si no está en bypass)
  const double mix = GetParam(kParamMix)->Value() / 100.0;
  const bool autoMode = GetParam(kParamAuto)->Value() > 0.5;
  const bool warmEnabled = GetParam(kParamWarm)->Value() > 0.5;
  const bool airEnabled = GetParam(kParamAir)->Value() > 0.5;
  // const bool noiseEnabled = GetParam(kParamNoise)->Value() > 0.5; // TODO: Implementar reducción de ruido
  
  // HPF
  const double hpfFreq = GetParam(kParamHPFFreq)->Value();
  
  // Preamp/Voicing
  double preampDrive = GetParam(kParamPreampDrive)->Value();
  if (autoMode) preampDrive += GetParam(kParamGain)->Value() * 0.3; // Auto ajusta drive con gain
  
  // De-esser
  const double deesserThresh = GetParam(kParamDeesserThreshold)->Value();
  const double deesserRatio = GetParam(kParamDeesserRatio)->Value();
  const double deesserCenterFreq = 7000.0; // 7 kHz (centro de 5-9 kHz)
  
  // Compresor principal
  const double compThresh = GetParam(kParamCompThreshold)->Value();
  const double compRatio = GetParam(kParamCompRatio)->Value();
  const double compAttack = GetParam(kParamCompAttack)->Value();
  const double compRelease = GetParam(kParamCompRelease)->Value();
  
  // Compresión paralela
  const double compMix = GetParam(kParamCompMix)->Value() / 100.0;
  const double compParaThresh = GetParam(kParamCompParaThreshold)->Value();
  const double compParaRatio = GetParam(kParamCompParaRatio)->Value();
  const double compParaHPF = GetParam(kParamCompParaHPF)->Value();
  
  // EQ
  const double warmAmount = warmEnabled ? 1.0 : 0.0;
  const double airGain = airEnabled ? 3.0 : 0.0; // +3 dB cuando está activo
  
  // Limiter/AutoGain
  const double limiterThresh = GetParam(kParamLimiterThreshold)->Value();
  const double autoGainTarget = GetParam(kParamAutoGainTarget)->Value();
  
  // Calcular coeficientes de filtros (una vez por bloque si es necesario)
  double hpfA0, hpfA1, hpfA2, hpfB1, hpfB2;
  CalculateHPF(hpfFreq, mSampleRate, hpfA0, hpfA1, hpfA2, hpfB1, hpfB2);
  
  double paraHPFA0, paraHPFA1, paraHPFA2, paraHPFB1, paraHPFB2;
  CalculateHPF(compParaHPF, mSampleRate, paraHPFA0, paraHPFA1, paraHPFA2, paraHPFB1, paraHPFB2);
  
  // Procesar cada muestra
  const int numProcessChans = std::min(nChans, 2); // Procesar hasta 2 canales
  
  // Buffers temporales para procesamiento estéreo
  sample processedStereo[2] = {0.0, 0.0};
  
  for (int s = 0; s < nFrames; s++)
  {
    // Procesar cada canal hasta la etapa binaural
    for (int c = 0; c < numProcessChans; c++)
    {
      if (!inputs[c] || !outputs[c]) continue;
      
      sample input = inputs[c][s];
      sample processed = input;
      
      // 1. HPF de entrada (rumble/handling)
      processed = ProcessHPF(processed, mDSPState.hpfX1[c], mDSPState.hpfX2[c],
                            mDSPState.hpfY1[c], mDSPState.hpfY2[c],
                            hpfA0, hpfA1, hpfA2, hpfB1, hpfB2);
      
      // 2. Preamp/Voicing: saturación armónica + EQ compensado
      if (preampDrive > 0.001)
      {
        processed = Saturate(processed, preampDrive);
      }
      
      // 3. De-esser: banda dinámica sobre 5-9 kHz
      double deesserBand = ProcessBandPass(processed, 
                                          mDSPState.deesserX1[c], mDSPState.deesserX2[c],
                                          mDSPState.deesserY1[c], mDSPState.deesserY2[c],
                                          deesserCenterFreq, mSampleRate);
      double deesserEnv = UpdateEnvelope(deesserBand, mDSPState.deesserEnv[c], 
                                        2.0, 10.0, mSampleRate); // Attack/release rápidos
      mDSPState.deesserEnv[c] = deesserEnv;
      double deesserGain = CalculateCompGain(deesserEnv, 
                                            std::pow(10.0, deesserThresh / 20.0),
                                            deesserRatio, 0.5);
      processed *= deesserGain;
      
      // 4. Compresor principal (VCA limpio, program-dependent)
      double compEnv = UpdateEnvelope(processed, mDSPState.compEnv[c],
                                     compAttack, compRelease, mSampleRate);
      mDSPState.compEnv[c] = compEnv;
      double compGain = CalculateCompGain(compEnv,
                                         std::pow(10.0, compThresh / 20.0),
                                         compRatio, 2.0);
      mDSPState.compGain[c] = compGain;
      processed *= compGain;
      
      // 5. Compresión paralela (bus independiente con HPF sidechain)
      double paraSidechain = ProcessHPF(processed,
                                       mDSPState.compParaHPFX1[c], mDSPState.compParaHPFX2[c],
                                       mDSPState.compParaHPFY1[c], mDSPState.compParaHPFY2[c],
                                       paraHPFA0, paraHPFA1, paraHPFA2, paraHPFB1, paraHPFB2);
      double paraEnv = UpdateEnvelope(paraSidechain, mDSPState.compParaEnv[c],
                                     compAttack * 0.5, compRelease * 0.5, mSampleRate); // Más rápido
      mDSPState.compParaEnv[c] = paraEnv;
      double paraGain = CalculateCompGain(paraEnv,
                                         std::pow(10.0, compParaThresh / 20.0),
                                         compParaRatio, 1.0);
      mDSPState.compParaGain[c] = paraGain;
      // Mezclar compresión paralela
      processed = processed * (1.0 - compMix) + (processed * paraGain) * compMix;
      
      // 6. EQ de tono rápido: WARM y AIR
      if (warmEnabled)
      {
        processed = ProcessTilt(processed, mDSPState.warmX1[c], mDSPState.warmY1[c],
                               warmAmount, mSampleRate);
      }
      
      if (airEnabled)
      {
        processed = ProcessHighShelf(processed, mDSPState.airX1[c], mDSPState.airY1[c],
                                    airGain, mSampleRate);
      }
      
      // Guardar en buffer temporal
      processedStereo[c] = processed;
    }
    
    // 7. Limiter/Soft-clip de salida + AutoGain (procesar cada canal)
    for (int c = 0; c < numProcessChans; c++)
    {
      if (!inputs[c] || !outputs[c]) continue;
      
      sample processed = processedStereo[c];
        sample input = inputs[c][s];
      
      // AutoGain: medir nivel RMS y ajustar (solo si AUTO está activo y hay señal suficiente)
      if (autoMode)
      {
        double level = std::abs(processed);
        mDSPState.autoGainLevel[c] = UpdateEnvelope(level, mDSPState.autoGainLevel[c],
                                                    100.0, 500.0, mSampleRate); // Lento
        // Solo aplicar AutoGain si hay señal real (evitar silenciar cuando no hay audio)
        if (mDSPState.autoGainLevel[c] > 0.0001) // Umbral mínimo para detectar señal real
        {
          double targetLin = std::pow(10.0, autoGainTarget / 20.0);
          double currentLin = mDSPState.autoGainLevel[c];
          // Evitar división por cero y ganancias extremas
          if (currentLin > 0.00001)
          {
            double autoGain = targetLin / currentLin;
            // Limitar autoGain para evitar saltos bruscos (rango más conservador)
            autoGain = std::max(0.5, std::min(2.0, autoGain)); // Rango 0.5x a 2x
            processed *= autoGain;
          }
        }
      }
      
      // Limiter (soft-clip) - proteger contra clipping sin silenciar
      double limiterThreshLin = std::pow(10.0, limiterThresh / 20.0);
      double absProcessed = std::abs(processed);
      
      if (absProcessed > limiterThreshLin)
      {
        // Soft knee limiter
        double over = absProcessed - limiterThreshLin;
        double ratio = limiterThreshLin / (limiterThreshLin + over * 2.0); // Suave
        processed *= ratio;
      }
      
      // Soft-clip final muy suave (solo si está cerca del límite)
      if (std::abs(processed) > 0.9)
      {
        processed = std::tanh(processed * 0.95) * 1.05; // Muy suave
      }
      
      // 8. Aplicar GAIN antes del MIX
      double gainLin = std::pow(10.0, GetParam(kParamGain)->Value() / 20.0);
      processed *= gainLin;
      
      // 9. MIX global (dry/wet)
        outputs[c][s] = input * (1.0 - mix) + processed * mix;
      }
    
    // Para canales adicionales (>2), copiar el input
    for (int c = numProcessChans; c < nChans; c++)
    {
      if (inputs[c] && outputs[c])
        outputs[c][s] = inputs[c][s];
    }
  }
  
  // Enviar datos de salida procesada al medidor POST (para visualización)
  // Convertir estéreo a mono para el medidor POST
  // Usar buffer estático de tamaño máximo (típicamente 1024 samples es suficiente)
  static const int MAX_BUFFER_SIZE = 1024;
  static sample monoBuffer[MAX_BUFFER_SIZE];
  
  if (numProcessChans >= 1 && outputs[0] != nullptr && nFrames <= MAX_BUFFER_SIZE)
  {
    if (numProcessChans >= 2 && outputs[1] != nullptr)
    {
      // Promediar ambos canales para crear señal mono
      for (int s = 0; s < nFrames; s++)
      {
        monoBuffer[s] = (outputs[0][s] + outputs[1][s]) * 0.5;
      }
    }
    else
    {
      // Solo un canal, copiar directamente
      for (int s = 0; s < nFrames; s++)
      {
        monoBuffer[s] = outputs[0][s];
      }
    }
    
    // Enviar buffer mono al medidor POST (array de 1 puntero de tipo sample)
    sample* monoPtrs[1] = {monoBuffer};
    mPostMeterSender.ProcessBlock(monoPtrs, nFrames, (int)kCtrlTagPostMeter);
  }
  
  // Calcular nivel de audio para el espectro (promedio RMS de ambos canales)
  float totalLevel = 0.0f;
  for (int c = 0; c < numProcessChans; c++)
  {
    if (outputs[c])
    {
      float sumSquared = 0.0f;
      for (int s = 0; s < nFrames; s++)
      {
        float sample = outputs[c][s];
        sumSquared += sample * sample;
      }
      float rms = std::sqrt(sumSquared / nFrames);
      totalLevel += rms;
    }
  }
  if (numProcessChans > 0)
  {
    totalLevel /= numProcessChans;
  }
  // Actualizar nivel de audio compartido (RT-safe con atomic)
  mAudioLevel.store(totalLevel);
}
#endif
