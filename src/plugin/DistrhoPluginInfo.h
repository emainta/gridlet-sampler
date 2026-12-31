#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND   "Gridlet"
#define DISTRHO_PLUGIN_NAME    "Gridlet Sampler"
#define DISTRHO_PLUGIN_URI     "https://github.com/gridlet-sampler/gridlet-sampler"
#define DISTRHO_PLUGIN_CLAP_ID "org.gridlet.sampler"

#define DISTRHO_PLUGIN_HAS_UI             1
#define DISTRHO_UI_USER_RESIZABLE         1
#define DISTRHO_UI_DEFAULT_WIDTH          960
#define DISTRHO_UI_DEFAULT_HEIGHT         600
#define DISTRHO_UI_FILE_BROWSER           1

#define DISTRHO_PLUGIN_IS_RT_SAFE         1
#define DISTRHO_PLUGIN_IS_SYNTH           1
#define DISTRHO_PLUGIN_NUM_INPUTS         0
#define DISTRHO_PLUGIN_NUM_OUTPUTS        16
#define DISTRHO_PLUGIN_WANT_MIDI_INPUT    1
#define DISTRHO_PLUGIN_WANT_STATE         1
#define DISTRHO_PLUGIN_WANT_FULL_STATE    1
#define DISTRHO_PLUGIN_WANT_TIMEPOS       0

#define DISTRHO_PLUGIN_LV2_CATEGORY       "lv2:InstrumentPlugin"
#define DISTRHO_PLUGIN_VST3_CATEGORIES    "Instrument|Sampler|Drum"
#define DISTRHO_PLUGIN_CLAP_FEATURES      "instrument", "sampler", "drum", "stereo"

// Avoid DPF splash/watermark (none exist, explicitly clean)
#define DISTRHO_UI_URI DISTRHO_PLUGIN_URI "#UI"

#endif // DISTRHO_PLUGIN_INFO_H_INCLUDED
