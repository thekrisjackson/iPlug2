#pragma once

// ── Identidad básica ─────────────────────────────────────────────
#define PLUG_CLASS_NAME   IPlugEffect
#define PLUG_NAME         "FUTURE_TUNE"    // ← sin espacios
#define PLUG_MFR          "FutureOnePlugins"
#define PLUG_VERSION_HEX  0x00010000
#define PLUG_VERSION_STR  "1.0.0"
#define PLUG_UNIQUE_ID    'Ft01'
#define PLUG_MFR_ID       'FOne'

// ── Tipo / IO ────────────────────────────────────────────────────
#define PLUG_TYPE 0                       // 0 Effect
#define PLUG_CHANNEL_IO "1-1 2-2"
#define VST3_SUBCATEGORY "Fx"

// ── UI ───────────────────────────────────────────────────────────
#define PLUG_WIDTH  938
#define PLUG_HEIGHT 612
#define PLUG_FPS     60
#define PLUG_HAS_UI  1
#define PLUG_HOST_RESIZE 0
#define PLUG_SHARED_RESOURCES 0

// ── Info opcional ────────────────────────────────────────────────
#define PLUG_URL_STR        "https://futureoneplugins.com"
#define PLUG_EMAIL_STR      "support@futureoneplugins.com"
#define PLUG_COPYRIGHT_STR  "©2025 Future One Plugins"
#ifndef SHARED_RESOURCES_SUBPATH
  #define SHARED_RESOURCES_SUBPATH PLUG_NAME
#endif

// ── Bundle (no definas BUNDLE_ID tú) ────────────────────────────
#define BUNDLE_NAME   "FUTURE_TUNE"
#define BUNDLE_MFR    "FutureOnePlugins"
#define BUNDLE_DOMAIN "com.futureone"

// ── Backend gráfico (SVG) ────────────────────────────────────────
#ifndef IGRAPHICS_SKIA
  #define IGRAPHICS_SKIA 1
#endif
// #define IGRAPHICS_NANOVG 1  // (alternativa, no ambas)

// ── Rutas assets (coinciden con tu .cpp) ─────────────────────────
#define ROBOTO_PATH          "resources/fonts/Roboto-Regular.ttf"
#define KNOB_TERMES_PATH     "resources/svg/knob-termes.svg"
#define KNOB_TERMES_PNG_PATH "resources/png/knob-termes.png"
#define PANEL_METAL_PATH     "resources/img/panel_metal.png"

// (opcionales si además cargas por nombre desde .rc)
#define ROBOTO_FN        "ROBOTO_FN"
#define KNOB_TERMES_FN   "KNOB_TERMES_FN"
#define PANEL_METAL_FN   "PANEL_METAL_FN"

// ── Comprobación dura para detectar el config.h equivocado ──────
#ifndef PLUG_NAME
  #error "config.h cargado pero PLUG_NAME no está definido. Asegura include order y rutas."
#endif
