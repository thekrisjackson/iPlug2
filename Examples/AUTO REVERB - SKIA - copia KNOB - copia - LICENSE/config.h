#pragma once

//====================== Identidad del plug-in ======================

#define PLUG_MFR               "FutureOne Plugins"
#define PLUG_NAME              "Auto Reverb v1"

#define PLUG_CLASS_NAME        IPlugEffect        // Debe coincidir con tu .h/.cpp

#define PLUG_VERSION_HEX       0x00010000         // 1.0.0
#define PLUG_VERSION_STR       "1.0.0"

#define PLUG_UNIQUE_ID         'Arvb'             // 4 chars únicos
#define PLUG_MFR_ID            'F1PL'             // 4 chars fabricante (AAX)

// Branding / info
#define PLUG_URL_STR           "https://futureoneaudio.com"
#define PLUG_EMAIL_STR         "support@futureoneaudio.com"
#define PLUG_COPYRIGHT_STR     "© 2025 Future One Audio"

//====================== Bundle / empaquetado =======================

#define BUNDLE_NAME            PLUG_NAME
#define BUNDLE_MFR             PLUG_MFR
#define BUNDLE_DOMAIN          "com.futureone"    // dominio inverso macOS
#define PLUG_SHARED_RESOURCES  0                  // 1 si compartes recursos entre plugs del mismo fabricante

//====================== Audio I/O y tipo ===========================

// 0 = Effect, 1 = Instrument, 2 = MIDI Effect  (requerido por tu iPlug2)
#define PLUG_TYPE              0

// I/O: soporta mono y estÃ©reo (host elige)
#define PLUG_CHANNEL_IO        "1-1 2-2"

#define PLUG_LATENCY           0
#define PLUG_DOES_MIDI_IN      0
#define PLUG_DOES_MIDI_OUT     0
#define PLUG_DOES_MPE          0
#define PLUG_DOES_STATE_CHUNKS 0

//====================== UI ========================================

#define PLUG_HAS_UI            1
#define PLUG_HOST_RESIZE       0            // manejas el resize con tu cÃ³digo (CornerResizer)
#define PLUG_WIDTH             562
#define PLUG_HEIGHT            612
#define PLUG_FPS               60

//====================== Formatos especÃ­ficos =======================

// VST3
#define VST3_SUBCATEGORY       "Fx"         // "Fx", "Eq", "Analyzer", etc.

// AAX (elige una categorÃ­a razonable)
#define AAX_PLUG_CATEGORY_STR  "AAX_ePlugInCategory_Dynamics" // o "AAX_ePlugInCategory_EQ"

//====================== Recursos / fuentes =========================

// Nombre del recurso de la fuente (debe coincidir con tu .rc / bundle)
#define ROBOTO_FN              "Roboto-Regular.ttf"

// ===================== License server (online activation) ======
// Servidor configurado: el plugin hace POST a la API de activación (Firebase).
// URL llamada: https://future-one-plugins.web.app/api/activate
// Body JSON: { serial, product "AUTO_REVERB", email?, machineId, machineName }
#define LICENSE_SERVER_HOST L"future-one-plugins.web.app"
#define LICENSE_SERVER_PATH L"/api/activate"

// Public key to verify license tokens signed by the server (must match LICENSE_RSA_PRIVATE_KEY in Firebase).
#define LICENSE_PUBLIC_KEY_PEM \
  "-----BEGIN PUBLIC KEY-----\n" \
  "MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEA4dV8N8bZTj0z6/bK8L5f\n" \
  "VM+hhYbKgazTlmP8ue/cYqv5rnT2/p2BUGFg4/yKDj00W9k8h9nJrI1lOiwaBBrh\n" \
  "kJ85x8HaREhZfGbt0FkdtGMhnU+vzGqZhgt3EGjE845m5o8ozjl4WYc9p1abvMPN\n" \
  "pDaGeQOnkoKayY3eLxPhWltAFQGpx419DbvO6ePp4JfajC3LvSlmEAinTjmDbPXN\n" \
  "qxnADvbapYuoHFdqruWm0lwxrJ3S2JXIWA1dhXLcxAxTGCyff6k5pR5idw4P5HuF\n" \
  "C2muPgrsU2Fwx03DeOWyLhXie1PYykG2K13f7GxUq7mJFiCekgk6Gh7US+zQ6Kg/\n" \
  "gQIDAQAB\n" \
  "-----END PUBLIC KEY-----"

// LICENSE_DEBUG desactivado: no mostrar logs de debug (ni en Debug ni en Release)
// #define LICENSE_DEBUG           1

//====================== Consejos ===============================
// - Si el host cachea el binario/UI y no ves cambios, sube PLUG_VERSION_HEX/STR
//   o cambia temporalmente PLUG_UNIQUE_ID durante pruebas.
// - Si prefieres solo estÃ©reo, puedes usar: #define PLUG_CHANNEL_IO "2-2"

// ================= Amber knob resources (aÃ±adir al final de config.h) =================
#pragma once

// Rutas de ejemplo; ajusta las carpetas/nombres a tus PNG reales.
// Si aÃºn NO tienes los PNG, dÃ©jalas asÃ­ para que compile: el .cpp hace fallback a vectorial.
#ifndef AMBER_KNOB_STRIP_FN
  #define AMBER_KNOB_STRIP_FN       "resources/img/knob_amber_strip.png"
#endif

#ifndef AMBER_KNOB_STRIP_FRAMES
  // NÂº de frames del sprite strip del knob MIX (64/96/128 son habituales)
  #define AMBER_KNOB_STRIP_FRAMES   128
#endif

#ifndef AMBER_ROT_KNOB_FN
  // Imagen Ãºnica para REVERB GAIN (rotada por el control)
  #define AMBER_ROT_KNOB_FN         "resources/img/knob_amber_rot.png"
#endif

// Si usas recursos compartidos, asegÃºrate de que esta subcarpeta coincide con tu estructura.
// (Si ya la defines en otro sitio, ignora esto)
#ifndef SHARED_RESOURCES_SUBPATH
  #define SHARED_RESOURCES_SUBPATH  PLUG_NAME
#endif
// =====================================================================
