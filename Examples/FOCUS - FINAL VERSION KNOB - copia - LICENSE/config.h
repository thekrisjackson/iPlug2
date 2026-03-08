/* =======================
   config.h (iPlug2) - Fx VST3 + UI Skia
   ======================= */

#define PLUG_NAME             "Focus v1"
#define PLUG_MFR              "FutureOne Plugins"
#define PLUG_VERSION_HEX      0x00010000
#define PLUG_VERSION_STR      "1.0.0"
#define PLUG_COPYRIGHT_STR    "© 2025 Future One"

#define PLUG_CLASS_NAME       IPlugEffect

#define PLUG_UNIQUE_ID        'Fcus'
#define PLUG_MFR_ID           'FOne'

#define PLUG_URL_STR          "https://example.com"
#define PLUG_EMAIL_STR        "support@example.com"

#define PLUG_TYPE             0                 /* 0=Effect, 1=Instrument, 2=MIDI */
#define PLUG_CHANNEL_IO       "1-1 2-2"
#define PLUG_LATENCY          0

#define PLUG_DOES_MIDI_IN     0
#define PLUG_DOES_MIDI_OUT    0
#define PLUG_DOES_MPE         0
#define PLUG_DOES_STATE_CHUNKS 1

#define PLUG_HAS_UI           1
#define PLUG_WIDTH            560
#define PLUG_HEIGHT           610
#define PLUG_FPS              60
#define PLUG_HOST_RESIZE      1
#define PLUG_MIN_WIDTH        320
#define PLUG_MAX_WIDTH        2000
#define PLUG_MIN_HEIGHT       240
#define PLUG_MAX_HEIGHT       2000

#define VST3_SUBCATEGORY      "Fx"
#define VST3_NUM_MIDI_INS     0
#define VST3_NUM_MIDI_OUTS    0

/* macOS/iOS: el header construye BUNDLE_ID con esto, no lo definas tú */
#define BUNDLE_NAME           "IPlugEffect"
#define BUNDLE_MFR            "FutureOne"
#define BUNDLE_DOMAIN         "com"

/* Recursos (RC) */
#define ROBOTO_FN             "Roboto-Regular.ttf"

/* Otros */
#define PLUG_SHARED_RESOURCES 0

/* ======================= License server (online activation) ======
 * Servidor configurado: el plugin hace POST a la API de activación (Firebase).
 * URL: https://future-one-apps.web.app/api/activate
 * Cuando tengas futureoneaudio.com en Firebase Hosting, cambia HOST a L"futureoneaudio.com".
 */
#define LICENSE_SERVER_HOST L"future-one-plugins.web.app"
#define LICENSE_SERVER_PATH L"/api/activate"

/* Public key to verify license tokens signed by the server (must match LICENSE_RSA_PRIVATE_KEY in Firebase). */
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
