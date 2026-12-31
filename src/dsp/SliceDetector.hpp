#pragma once

#include "SampleData.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gridlet {

// Mutually exclusive slice strategies.
enum class SliceBy : int {
    Transient = 0,
    Regions = 1,   // Rhythmic grid ("Slice by Grid")
    Manual = 2
};

enum class SlicePlayback : int {
    Mono = 0,
    Poly = 1,
    Thru = 2
};

static constexpr int kMaxSlices = 16;

struct SliceResult {
    std::array<float, kMaxSlices> markers{}; // sorted normalized cut positions, markers[0] == 0.0f
    int numSlices = 1;
    float thresholdAmp = 0.0f;              // post-gain normalized amplitude for visual threshold lines
};

namespace SliceDetector {

// Clamps any value to the allowed power-of-two slice counts {2, 4, 8, 16}.
inline int clampPowerOfTwo(int n) noexcept {
    if (n < 4) return 2;
    if (n < 8) return 4;
    if (n < 16) return 8;
    return 16;
}

inline SliceResult singleSlice() noexcept {
    SliceResult r;
    r.markers.fill(0.0f);
    r.numSlices = 1;
    r.thresholdAmp = 0.25f;
    return r;
}

// Guarantees sorted, clamped markers in [0..1], anchored at 0.0 and at least 1 slice.
inline void sanitizeMarkers(std::array<float, kMaxSlices>& markers, int& numSlices) noexcept {
    numSlices = std::clamp(numSlices, 1, kMaxSlices);
    for (int i = 0; i < kMaxSlices; ++i) {
        markers[static_cast<size_t>(i)] = (i < numSlices)
            ? std::clamp(markers[static_cast<size_t>(i)], 0.0f, 1.0f)
            : 1.0f;
    }
    std::sort(markers.begin(), markers.end());
    markers[0] = 0.0f;
    // Enforce a minimal spacing to avoid zero-length slices
    constexpr float kMinGap = 0.002f;
    for (int i = 1; i < numSlices; ++i) {
        const float prev = markers[static_cast<size_t>(i - 1)];
        markers[static_cast<size_t>(i)] = std::clamp(
            std::max(markers[static_cast<size_t>(i)], prev + kMinGap), 0.0f, 1.0f);
    }
    // If clamping collapsed trailing markers, shrink the count
    while (numSlices > 1 && markers[static_cast<size_t>(numSlices - 1)] >= 0.9999f) {
        --numSlices;
    }
}

// Equal divisions (Slice by Grid / Regions).
inline SliceResult detectRegions(int numRegions) noexcept {
    SliceResult r;
    r.markers.fill(0.0f);
    r.numSlices = std::clamp(numRegions, 2, kMaxSlices);
    for (int i = 0; i < r.numSlices; ++i) {
        r.markers[static_cast<size_t>(i)] =
            static_cast<float>(i) / static_cast<float>(r.numSlices);
    }
    r.thresholdAmp = 0.0f;
    return r;
}

// Post-gain onset detection. The pad gainDb is applied to the samples BEFORE
// analysis (with visual clipping at +/-1.0), so boosting/normalizing a quiet
// sample actually changes where the cuts land. The returned thresholdAmp is an
// absolute post-gain amplitude that can be drawn directly on the post-gain waveform.
//
// sensitivity in [0..1]: higher = lower threshold = more cuts.
// maxSlicesPow2 is clamped to {2, 4, 8, 16}.
inline SliceResult detectTransients(const SampleData& sample,
                                    float sensitivity = 0.5f,
                                    int maxSlicesPow2 = 16,
                                    float gainDb = 0.0f) {
    SliceResult result = singleSlice();
    const int maxSlices = clampPowerOfTwo(maxSlicesPow2);
    if (!sample.isValid() || sample.sampleRate == 0) return result;

    const float sens = std::clamp(sensitivity, 0.0f, 1.0f);
    const float gainLinear = std::pow(10.0f, std::clamp(gainDb, -48.0f, 12.0f) / 20.0f);

    // ~6 ms RMS analysis window
    const uint32_t win = std::max(uint32_t{32}, static_cast<uint32_t>(sample.sampleRate / 166));
    const uint32_t numWins = sample.numFrames / win;
    if (numWins < 3) return result;

    // Absolute post-gain threshold on full-scale amplitude: independent of the
    // sample's own peak so gain/Norm directly controls detection.
    const float peakThreshold = 0.004f + 0.16f * (1.0f - sens) * (1.0f - sens);
    result.thresholdAmp = std::clamp(peakThreshold, 0.001f, 1.0f);
    const float floorRms = 0.0008f;

    std::vector<float> flux(numWins, 0.0f);
    std::vector<float> fastEnv(numWins, 0.0f);
    float envFast = 0.0f;
    float envSlow = 0.0f;
    const float fastCoef = 0.65f;
    const float slowCoef = 0.06f;

    for (uint32_t w = 0; w < numWins; ++w) {
        const uint32_t base = w * win;
        double acc = 0.0;
        for (uint32_t i = 0; i < win; ++i) {
            const float raw = 0.5f * (sample.left[base + i] + sample.right[base + i]);
            // Post-gain sample with visual clipping (matches displayed waveform)
            const float gained = std::clamp(raw * gainLinear, -1.0f, 1.0f);
            acc += static_cast<double>(gained) * static_cast<double>(gained);
        }
        const float rms = static_cast<float>(std::sqrt(acc / static_cast<double>(win)));
        envFast += fastCoef * (rms - envFast);
        envSlow += slowCoef * (rms - envSlow);
        fastEnv[w] = envFast;
        flux[w] = std::max(0.0f, envFast - envSlow);
    }

    // Refractory period: 40 ms between consecutive cuts
    const uint32_t minGapWins = std::max(
        uint32_t{1}, static_cast<uint32_t>((sample.sampleRate * 40) / (1000 * win)));

    uint32_t lastWin = 0;
    int count = 1; // markers[0] == 0.0f is always anchored
    result.markers[0] = 0.0f;

    for (uint32_t w = 1; w + 1 < numWins && count < maxSlices; ++w) {
        if (w < lastWin + minGapWins) continue;
        if (flux[w] > result.thresholdAmp &&
            flux[w] >= flux[w - 1] &&
            flux[w] >= flux[w + 1] &&
            fastEnv[w] > floorRms) {
            const float pos = static_cast<float>(w * win) / static_cast<float>(std::max(uint32_t{1}, sample.numFrames - 1));
            if (pos - result.markers[static_cast<size_t>(count - 1)] >= 0.004f) {
                result.markers[static_cast<size_t>(count)] = std::clamp(pos, 0.0f, 0.999f);
                ++count;
                lastWin = w;
            }
        }
    }

    result.numSlices = count;
    sanitizeMarkers(result.markers, result.numSlices);
    return result;
}

} // namespace SliceDetector

} // namespace gridlet
