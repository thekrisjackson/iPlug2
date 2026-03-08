#pragma once

// --- Identidad ---
#define PLUG_NAME               "FOCUS"
#define PLUG_MFR                "YourName"
#define PLUG_VERSION_HEX        0x00010000
#define PLUG_VERSION_STR        "1.0.0"
#define PLUG_UNIQUE_ID          'FOCS'   // cámbialo a algo único
#define PLUG_MFR_ID             'YouR'

#define PLUG_URL_STR            "https://example.com"
#define PLUG_EMAIL_STR          "dev@example.com"
#define PLUG_COPYRIGHT_STR      "Copyright 2025 YourName"
#define PLUG_CLASS_NAME         IPlugEffect   // <<< IMPORTANTE: debe coincidir con la clase de abajo

// --- IO/Tipo ---
#define PLUG_CHANNEL_IO         "2-2"
#define PLUG_LATENCY            0
#define PLUG_TYPE               0          // 0 = Effect
#define PLUG_DOES_MIDI_IN       0
#define PLUG_DOES_MIDI_OUT      0
#define PLUG_DOES_MPE           0
#define PLUG_DOES_STATE_CHUNKS  0

// --- UI ---
#define PLUG_HAS_UI             1
#define PLUG_WIDTH              760
#define PLUG_HEIGHT             460
#define PLUG_FPS                60
#define PLUG_SHARED_RESOURCES   0
#define PLUG_HOST_RESIZE        1
// (opcional) define explícito para quitar el warning
#define SHARED_RESOURCES_SUBPATH PLUG_NAME

// --- Standalone ---
#define APP_NUM_CHANNELS        2
#define APP_N_VECTOR_WAIT       0
#define APP_MULT                1
#define APP_COPY_AUV3           0
#define APP_SIGNAL_VECTOR_SIZE  64

// --- Bundle macOS/iOS (mínimo necesario) ---
#define BUNDLE_NAME             "FOCUS"
#define BUNDLE_MFR              "YourName"
#define BUNDLE_DOMAIN           "com"

// (Opcional) fuente para el caption si la empaquetas como recurso
#define ROBOTO_CONDENSED_FN     "RobotoCondensed-Regular.ttf"

// AUV2/AAX/VST3 boilerplate (puedes dejarlo así)
#define AUV2_ENTRY              IPlugEffect_Entry
#define AUV2_ENTRY_STR          "IPlugEffect_Entry"
#define AUV2_FACTORY            IPlugEffect_Factory
#define AUV2_VIEW_CLASS         IPlugEffect_View
#define AUV2_VIEW_CLASS_STR     "IPlugEffect_View"

#define AAX_TYPE_IDS            'FCS1', 'FCS2'
#define AAX_PLUG_MFR_STR        "YouR"
#define AAX_PLUG_NAME_STR       "FOCUS\nFOCS"
#define AAX_PLUG_CATEGORY_STR   "Effect"
#define AAX_DOES_AUDIOSUITE     1

#define VST3_SUBCATEGORY        "Fx"
