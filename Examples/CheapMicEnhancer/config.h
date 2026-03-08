#pragma once

#define PLUG_NAME "Cheap Mic Enhancer"
#define PLUG_MFR "Future One Plugins"
#define PLUG_VERSION_HEX 0x00010000
#define PLUG_VERSION_STR "1.0.0"
#define PLUG_UNIQUE_ID 'FOCM'
#define PLUG_MFR_ID 'F1PL'
#define PLUG_URL_STR "https://futureoneaudio.com"
#define PLUG_EMAIL_STR "support@futureoneaudio.com"
#define PLUG_COPYRIGHT_STR "Copyright 2025 Future One Audio"
#define PLUG_CLASS_NAME CheapMicEnhancer

#define BUNDLE_NAME "Cheap Mic Enhancer"
#define BUNDLE_MFR "Future One Plugins"
#define BUNDLE_DOMAIN "com.futureone"

#define SHARED_RESOURCES_SUBPATH "CheapMicEnhancer"

#define PLUG_CHANNEL_IO "1-1 2-2"

#define PLUG_LATENCY 0
#define PLUG_TYPE 0
#define PLUG_DOES_MIDI_IN 0
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 0
#define PLUG_HAS_UI 1
#define PLUG_WIDTH 760
#define PLUG_HEIGHT 430
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 1

#define AUV2_ENTRY CheapMicEnhancer_Entry
#define AUV2_ENTRY_STR "CheapMicEnhancer_Entry"
#define AUV2_FACTORY CheapMicEnhancer_Factory
#define AUV2_VIEW_CLASS CheapMicEnhancer_View
#define AUV2_VIEW_CLASS_STR "CheapMicEnhancer_View"

#define AAX_TYPE_IDS 'FOC1', 'FOC2'
#define AAX_TYPE_IDS_AUDIOSUITE 'FOA1', 'FOA2'
#define AAX_PLUG_MFR_STR "Future One"
#define AAX_PLUG_NAME_STR "Cheap Mic Enhancer\nFOCM"
#define AAX_PLUG_CATEGORY_STR "Effect"
#define AAX_DOES_AUDIOSUITE 1

#define VST3_SUBCATEGORY "Fx"

#define CLAP_MANUAL_URL "https://futureoneaudio.com"
#define CLAP_SUPPORT_URL "https://futureoneaudio.com"
#define CLAP_DESCRIPTION "AUTO pre-processor for cheap mics. Use before Auto Mic Rack."
#define CLAP_FEATURES "audio-effect"

#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64

#define ROBOTO_FN "Roboto-Regular.ttf"
