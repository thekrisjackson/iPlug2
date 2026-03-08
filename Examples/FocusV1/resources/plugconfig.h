// ---------- Plugin config (FOCUS) ----------
#define PLUG_CLASS_NAME IPlugEffect

#define PLUG_NAME "FOCUS"
#define PLUG_MFR "Future One Plugins"

#define PLUG_VERSION_HEX 0x00010000
#define PLUG_VERSION_STR "1.0.0"

#define PLUG_UNIQUE_ID 'Foc1' // 4 chars únicos
#define PLUG_MFR_ID    'FOne' // 4 chars únicos

#define PLUG_CHANNEL_IO "2-2" // estéreo in/out
#define PLUG_LATENCY 0
#define PLUG_TYPE 0           // Effect

#define PLUG_DOES_MIDI_IN  0
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE      0

#define PLUG_DOES_STATE_CHUNKS 0
#define PLUG_HAS_UI 1

#define PLUG_WIDTH  820
#define PLUG_HEIGHT 420
#define PLUG_FPS    60

// (valores “de cortesía” para targets que lo esperan)
#define PLUG_URL_STR "https://futureoneplugins.example"
#define PLUG_EMAIL_STR "info@futureoneplugins.example"
#define PLUG_COPYRIGHT_STR "© Future One Plugins"

// Dominio/bundle
#define BUNDLE_NAME  "FOCUS"
#define BUNDLE_MFR   "Future One Plugins"
#define BUNDLE_DOMAIN "com.futureoneplugins"

#define VST3_SUBCATEGORY "Fx"

// No declarar PLUG_HOST_RESIZE (según especificación)
