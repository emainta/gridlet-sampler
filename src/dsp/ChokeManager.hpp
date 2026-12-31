#pragma once

#include <array>
#include <cstdint>

namespace gridlet {

static constexpr int kPadsPerBank = 16;
static constexpr int kNumBanks = 4;
static constexpr int kNumPads = kPadsPerBank * kNumBanks; // 64 pads (4 pages of 16)
static constexpr int kMaxChokeGroups = 8; // 0 = Off, 1..8 = CHOKE1..CHOKE8
static constexpr int kNumOutputBuses = 8; // 8 stereo buses = 16 channels (default bus 0 = LR 1/2)

class ChokeManager {
public:
    void reset() noexcept {
        fGroups.fill(0);
    }

    void setPadGroup(int padIndex, int group) noexcept {
        if (padIndex < 0 || padIndex >= kNumPads) return;
        if (group < 0) group = 0;
        if (group > kMaxChokeGroups) group = kMaxChokeGroups;
        fGroups[static_cast<size_t>(padIndex)] = group;
    }

    int getPadGroup(int padIndex) const noexcept {
        if (padIndex < 0 || padIndex >= kNumPads) return 0;
        return fGroups[static_cast<size_t>(padIndex)];
    }

    // Returns true if triggering triggerPad should choke targetPad.
    // A pad never chokes itself here (retrigger/voice-steal handles same-pad voices).
    bool shouldChoke(int triggerPad, int targetPad) const noexcept {
        if (triggerPad == targetPad) return false;
        const int g = getPadGroup(triggerPad);
        if (g == 0) return false;
        return g == getPadGroup(targetPad);
    }

private:
    std::array<int, kNumPads> fGroups{};
};

} // namespace gridlet
