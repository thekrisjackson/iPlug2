#pragma once

// -------- Identidad del plugin --------
#define PLUG_NAME               "IPlugEffect"
#define PLUG_MFR                "YourName"
#define PLUG_VERSION_HEX        0x00010000
#define PLUG_VERSION_STR        "1.0.0"
#define PLUG_UNIQUE_ID          'Ftun'   // 4 chars únicos
#define PLUG_MFR_ID             'YoNM'   // 4 chars únicos
#define PLUG_URL                "https://example.com"
#define PLUG_EMAIL              "support@example.com"

// 0 = Effect, 1 = Instrument, 2 = MIDI Effect
#define PLUG_TYPE               0

// -------- Audio I/O --------
// Formato "numIns numOuts", se pueden encadenar con comas
#define PLUG_CHANNEL_IO         "2-2"

// -------- Estado/Presets --------
#define PLUG_DOES_MIDI          0
#define PLUG_DOES_MPE           0
#define PLUG_DOES_STATE_CHUNKS  0
#define PLUG_HAS_UI             1

// -------- UI --------
#define PLUG_WIDTH              512
#define PLUG_HEIGHT             512
#define PLUG_FPS                60
#define PLUG_HOST_RESIZE        0

// -------- IGraphics (Windows con Skia) --------
#define IGRAPHICS_WIN           1
#define IGRAPHICS_SKIA          1
// Si usas NanoVG/GL, ajusta estas dos:
#define IGRAPHICS_GL2           0
#define IGRAPHICS_GL3           0

// -------- VST3 --------
#define VST3_SUBCATEGORY        "Fx"

// -------- Recursos (asegúrate de que está en resources/main.rc) --------
#define ROBOTO_FN               "Roboto-Regular.ttf"
#define ROBOTO_NAME             "Roboto-Regular"

// -------- Misc --------
#define BUNDLE_NAME             "IPlugEffect"
#define SHARED_RESOURCES_SUBPATH PLUG_NAME
