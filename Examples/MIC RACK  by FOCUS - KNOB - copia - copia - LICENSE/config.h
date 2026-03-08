#pragma once

//====================== Identidad del plug-in ======================

#define PLUG_MFR               "Future One Plugins"
#define PLUG_NAME              "MIC RACK Knob Auto LICENSE"

#define PLUG_CLASS_NAME        IPlugEffect        // Debe coincidir con tu .h/.cpp

#define PLUG_VERSION_HEX       0x00010000         // 1.0.0
#define PLUG_VERSION_STR       "1.0.0"

#define PLUG_UNIQUE_ID         'Fcus'             // 4 chars únicos
#define PLUG_MFR_ID            'F1PL'             // 4 chars fabricante (AAX)

// Branding / info
#define PLUG_URL_STR           "https://future-one-plugins.example"
#define PLUG_EMAIL_STR         "support@future-one-plugins.example"
#define PLUG_COPYRIGHT_STR     "© 2025 Future One Plugins"

//====================== Bundle / empaquetado =======================

#define BUNDLE_NAME            PLUG_NAME
#define BUNDLE_MFR             PLUG_MFR
#define BUNDLE_DOMAIN          "com.futureone"    // dominio inverso macOS
#define PLUG_SHARED_RESOURCES  0                  // 1 si compartes recursos entre plugs del mismo fabricante

//====================== Audio I/O y tipo ===========================

// 0 = Effect, 1 = Instrument, 2 = MIDI Effect
#define PLUG_TYPE              0

// I/O: soporta mono y estéreo (host elige)
#define PLUG_CHANNEL_IO        "1-1 2-2"

#define PLUG_LATENCY           0
#define PLUG_DOES_MIDI_IN      0
#define PLUG_DOES_MIDI_OUT     0
#define PLUG_DOES_MPE          0
#define PLUG_DOES_STATE_CHUNKS 0

//====================== UI ========================================

#define PLUG_HAS_UI            1
#define PLUG_HOST_RESIZE       0            // manejas el resize con tu código (CornerResizer)
#define PLUG_WIDTH             560          // Ancho del plugin
#define PLUG_HEIGHT            610          // Alto del plugin
#define PLUG_FPS               60

// ---------- Backend gráfico de IGraphics (NECESARIO) ----------
#define IGRAPHICS_LICE 1                // Backend CPU seguro en Windows
// Asegúrate de NO tener otros backends activos:
#undef IGRAPHICS_NANOVG
#undef IGRAPHICS_GL
#undef IGRAPHICS_GL2
#undef IGRAPHICS_GL3
#undef IGRAPHICS_METAL
#undef IGRAPHICS_SKIA
#undef IGRAPHICS_CPU

// Si prefieres Skia CPU (requiere Dependencies de Skia), usa en su lugar:
// #define IGRAPHICS_SKIA 1
// #define IGRAPHICS_CPU  1

//====================== Formatos específicos =======================

// VST3
#define VST3_SUBCATEGORY       "Fx"         // "Fx", "Eq", "Analyzer", etc.

// AAX (elige una categoría razonable)
#define AAX_PLUG_CATEGORY_STR  "AAX_ePlugInCategory_Dynamics" // o "AAX_ePlugInCategory_EQ"

//====================== Recursos / fuentes =========================

// Nombre del recurso de la fuente (debe coincidir con tu .rc / bundle)
#define ROBOTO_FN              "Roboto-Regular.ttf"

// Evita la warning: define explícitamente la subcarpeta de recursos compartidos
#define SHARED_RESOURCES_SUBPATH PLUG_NAME

//====================== Consejos ===============================
// - Si el host cachea el binario/UI y no ves cambios, sube PLUG_VERSION_HEX/STR
//   o cambia temporalmente PLUG_UNIQUE_ID durante pruebas.
// - Si prefieres solo estéreo, puedes usar: #define PLUG_CHANNEL_IO "2-2"
