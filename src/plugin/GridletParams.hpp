#ifndef GRIDLET_PARAMS_HPP_INCLUDED
#define GRIDLET_PARAMS_HPP_INCLUDED

#include "ChokeManager.hpp"
#include "PadEngine.hpp"
#include <cstdint>

namespace gridlet {

enum GlobalParams : uint32_t {
    kParamSelectedPad = 0,     // 0..63
    kParamSelectedBank,        // 0..3
    kParamPolyMode,            // 0 = Drum Rack, 1 = Poly Keyboard
    kParamAutoplay,            // 0/1 global autoplay on pad click/load
    kParamMasterGainDb,        // -48..+12 dB
    kParamPreviewTrigger,      // incrementing trigger pulse
    kParamShowEnvOverlay,      // 0/1 show transparent ADSR overlay on waveform
    kNumGlobalParams
};

static constexpr uint32_t kLedParamsBase = kNumGlobalParams;
static constexpr uint32_t kPlayheadParamsBase = kLedParamsBase + kPadsPerBank;
static constexpr uint32_t kParamSliceMode = kPlayheadParamsBase + kVoicesPerPad; // 0/1, exclusive with kParamPolyMode
static constexpr uint32_t kTotalParams = kParamSliceMode + 1;

static inline uint32_t bankLedParamIndex(int slotInBank) noexcept {
    return kLedParamsBase + static_cast<uint32_t>(slotInBank);
}

static inline uint32_t playheadParamIndex(int voiceIdx) noexcept {
    return kPlayheadParamsBase + static_cast<uint32_t>(voiceIdx);
}

// State keys
static inline const char* kStateKitJson = "kit_state";
static inline const char* kStatePadPatch = "pad_patch"; // "padIdx|<single pad json>"
static inline const char* kStateLoadSample = "load_sample"; // "padIdx|<file path>"
static constexpr uint32_t kTotalStates = 3;

} // namespace gridlet

#endif // GRIDLET_PARAMS_HPP_INCLUDED
