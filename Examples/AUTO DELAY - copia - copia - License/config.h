// ===================== Identidad =====================
#define PLUG_MFR                "FutureOne Plugins"
#define PLUG_NAME               "AUTO DELAY v1"
#define PLUG_CLASS_NAME         IPlugEffect

// Versión/IDs
#define PLUG_VERSION_HEX        0x00010000
#define PLUG_VERSION_STR        "1.0.0"
#define PLUG_UNIQUE_ID          'FADL'   // Único 4 chars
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
#define BUNDLE_NAME             "FutureOne_AutoDelay"
#define BUNDLE_MFR              "Future One Plugins"
#define BUNDLE_DOMAIN           "com"
#define SHARED_RESOURCES_SUBPATH "AutoDelay"

// ===================== Formatos específicos =====================
// VST3
#define VST3_SUBCATEGORY        "Fx|Delay"

// ===================== Recursos =====================
#define ROBOTO_FN               "Roboto-Regular.ttf"

// ===================== License server (online activation) ======
// URL: https://future-one-apps.web.app/api/activate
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

// ===================== Miscelánea =====================
#ifndef OS_IOS
  #define PLUG_FTZ              1  // Flush-to-zero para evitar denormals
#endif
