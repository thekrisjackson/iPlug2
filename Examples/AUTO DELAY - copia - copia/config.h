// ===================== Identidad =====================
#define PLUG_MFR                "Future One Plugins"
#define PLUG_NAME               "Auto Delay Pro"
#define PLUG_CLASS_NAME         IPlugEffect

// Versión/IDs
#define PLUG_VERSION_HEX        0x00010000
#define PLUG_VERSION_STR        "1.0.0"
#define PLUG_UNIQUE_ID          'ADP1'   // Único 4 chars
#define PLUG_MFR_ID             'F1PL'   // Único 4 chars

// ===================== Tipo de plug-in / I/O =====================
#define PLUG_TYPE               0         // 0=Effect, 1=Instrument
#define PLUG_CHANNEL_IO         "2-2"     // estéreo in/out
#define PLUG_LATENCY            0
#define PLUG_DOES_STATE_CHUNKS  0
#define PLUG_DOES_MIDI_IN       0
#define PLUG_DOES_MIDI_OUT      0
#define PLUG_DOES_MPE           0

// ===================== UI =====================
#define PLUG_HAS_UI             1
#define PLUG_WIDTH              562
#define PLUG_HEIGHT             612
#define PLUG_FPS                60
#define PLUG_HOST_RESIZE        0
#define PLUG_SHARED_RESOURCES   0

// ===================== Info opcional =====================
#define PLUG_URL_STR            "https://futureoneplugins.example"
#define PLUG_EMAIL_STR          "support@futureoneplugins.example"
#define PLUG_COPYRIGHT_STR      "© Future One Plugins"

// ===================== Bundle =====================
#define BUNDLE_NAME             "AutoDelayPro"
#define BUNDLE_MFR              "Future One Plugins"
#define BUNDLE_DOMAIN           "com.futureoneplugins.autodelaypro"
#define SHARED_RESOURCES_SUBPATH "AutoDelayPro"

// ===================== Formatos específicos =====================
// VST3
#define VST3_SUBCATEGORY        "Fx|Delay"

// ===================== Recursos =====================
#define ROBOTO_FN               "Roboto-Regular.ttf"

// ===================== Miscelánea =====================
#ifndef OS_IOS
  #define PLUG_FTZ              1  // Flush-to-zero para evitar denormals
#endif
