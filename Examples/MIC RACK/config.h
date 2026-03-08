#pragma once

//====================== Identidad del plug-in ======================

#define PLUG_MFR               "Future One Plugins"
#define PLUG_NAME              "MICK RACK by FOCUS"

#define PLUG_CLASS_NAME        IPlugEffect        // Debe coincidir con tu .h/.cpp

// ⬇⬇⬇ SUBIMOS VERSIÓN PARA FORZAR RE-SCAN DEL HOST
#define PLUG_VERSION_HEX       0x00010002         // 1.0.2
#define PLUG_VERSION_STR       "1.0.2"

// ⬇⬇⬇ CAMBIA TEMPORALMENTE EL UNIQUE_ID (4 chars) PARA QUE EL DAW LO VEA COMO NUEVO
// Luego, cuando todo esté correcto, puedes volver a tu ID original si quieres.
#define PLUG_UNIQUE_ID         'F1MR'             // antes: 'Fcus'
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
#define PLUG_HOST_RESIZE       0            // manejas el resize con CornerResizer
#define PLUG_WIDTH             562
#define PLUG_HEIGHT            612
#define PLUG_FPS               60

//====================== Formatos específicos =======================

// VST3
#define VST3_SUBCATEGORY       "Fx"         // "Fx", "Eq", "Analyzer", etc.

// AAX
#define AAX_PLUG_CATEGORY_STR  "AAX_ePlugInCategory_Dynamics" // o "AAX_ePlugInCategory_EQ"

//====================== Recursos / fuentes =========================

// Nombre del recurso de la fuente (debe existir en /resources/fonts)
#define ROBOTO_FN              "Roboto-Regular.ttf"

//====================== Notas ===============================
// - Tras cambiar versión/ID: Clean → Rebuild, borra el .vst3 viejo y re-escanea en el DAW.
// - Si prefieres solo estéreo: #define PLUG_CHANNEL_IO "2-2"
