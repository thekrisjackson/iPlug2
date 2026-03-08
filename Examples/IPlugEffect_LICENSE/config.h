#pragma once

// ===== Identidad =====
#define PLUG_NAME              "LICENSE"
#define PLUG_MFR               "AcmeInc"
#define PLUG_CLASS_NAME        IPlugEffect   // sin comillas
#define PLUG_TYPE              0             // 0=Effect, 1=Instrument, 2=MIDI Effect

// Versión: 0xVVVVRRMM  -> 0.0.1 = 0x00000001
#define PLUG_VERSION_HEX       0x00000001
#define PLUG_VERSION_STR       "0.0.1"

// IDs 4-char
#define PLUG_UNIQUE_ID         'Ipef'
#define PLUG_MFR_ID            'Acme'

// Audio / State
#define PLUG_CHANNEL_IO        "1-1 2-2"
#define PLUG_LATENCY           0
#define PLUG_DOES_MIDI         0
#define PLUG_DOES_MPE          0
#define PLUG_DOES_STATE_CHUNKS 1

// UI
#define PLUG_HAS_UI            1
#define PLUG_WIDTH             600
#define PLUG_HEIGHT            400
#define PLUG_FPS               60
#define PLUG_HOST_RESIZE       1
#define PLUG_SHARED_RESOURCES  0

// VST3
#define VST3_SUBCATEGORY       "Fx"

// Info
#define PLUG_URL_STR           "https://example.com"
#define PLUG_EMAIL_STR         "support@example.com"
#define PLUG_COPYRIGHT_STR     "Copyright 2025 Acme Inc"

// ===== Bundle (NO definir BUNDLE_ID manualmente) =====
#define BUNDLE_DOMAIN          "com"
#define BUNDLE_MFR             "acme"
#define BUNDLE_NAME            "iplugeffect"   // parte final del bundle id

// Recursos (para el .rc)
#define ROBOTO_FN              "resources/fonts/Roboto-Regular.ttf"

// Compat
#ifndef PLUG_VER
  #define PLUG_VER PLUG_VERSION_HEX
#endif
