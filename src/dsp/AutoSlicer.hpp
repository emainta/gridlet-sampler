#pragma once

#include "SampleData.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gridlet {

struct SliceRegion {
    float startNorm = 0.0f;
    float endNorm = 1.0f;
};

namespace AutoSlicer {

// Equal-division rhythmic grid slicer (Ableton "Slice by Beat/Grid" style)
inline std::vector<SliceRegion> sliceByGrid(int numSlices,
                                            float rangeStart = 0.0f,
                                            float rangeEnd = 1.0f) {
    std::vector<SliceRegion> out;
    if (numSlices <= 0) return out;
    const float rs = std::clamp(rangeStart, 0.0f, 1.0f);
    const float re = std::clamp(rangeEnd, rs + 0.001f, 1.0f);
    const float span = re - rs;
    out.reserve(static_cast<size_t>(numSlices));
    for (int i = 0; i < numSlices; ++i) {
        const float s = rs + (static_cast<float>(i) / static_cast<float>(numSlices)) * span;
        const float e = rs + (static_cast<float>(i + 1) / static_cast<float>(numSlices)) * span;
        out.push_back({s, e});
    }
    return out;
}

// Energy-derivative transient onset detector (Ableton "Slice by Transients" style)
// sensitivity in [0.0, 1.0]: higher = more sensitive (more slices).
inline std::vector<SliceRegion> sliceByTransients(const SampleData& sample,
                                                  float sensitivity = 0.5f,
                                                  int maxSlices = 16,
                                                  float rangeStart = 0.0f,
                                                  float rangeEnd = 1.0f) {
    std::vector<SliceRegion> out;
    if (!sample.isValid() || maxSlices <= 0) return out;

    const float sens = std::clamp(sensitivity, 0.0f, 1.0f);
    const uint32_t maxIdx = sample.numFrames - 1;
    const uint32_t startF = static_cast<uint32_t>(std::clamp(rangeStart, 0.0f, 1.0f) * static_cast<float>(maxIdx));
    const uint32_t endF = std::min(sample.numFrames, static_cast<uint32_t>(std::clamp(rangeEnd, rangeStart, 1.0f) * static_cast<float>(maxIdx)) + 1);
    if (endF <= startF + 16) return out;

    // 5 ms RMS analysis window
    const uint32_t win = std::max(uint32_t{32}, sample.sampleRate / 200);
    const uint32_t numWins = (endF - startF) / win;
    if (numWins < 3) {
        out.push_back({rangeStart, rangeEnd});
        return out;
    }

    std::vector<float> rms(numWins, 0.0f);
    float maxRms = 0.0f;
    for (uint32_t w = 0; w < numWins; ++w) {
        const uint32_t base = startF + w * win;
        double acc = 0.0;
        const uint32_t count = std::min(win, endF - base);
        for (uint32_t i = 0; i < count; ++i) {
            const float m = 0.5f * (sample.left[base + i] + sample.right[base + i]);
            acc += static_cast<double>(m) * static_cast<double>(m);
        }
        rms[w] = static_cast<float>(std::sqrt(acc / std::max(uint32_t{1}, count)));
        maxRms = std::max(maxRms, rms[w]);
    }

    if (maxRms < 1e-5f) {
        out.push_back({rangeStart, rangeEnd});
        return out;
    }

    // Positive energy flux (onset strength)
    std::vector<float> flux(numWins, 0.0f);
    float maxFlux = 0.0f;
    for (uint32_t w = 1; w < numWins; ++w) {
        const float diff = rms[w] - rms[w - 1];
        if (diff > 0.0f) {
            flux[w] = diff;
            maxFlux = std::max(maxFlux, diff);
        }
    }

    // Map sensitivity [0..1] -> threshold ratio [0.60 .. 0.08]
    const float threshRatio = 0.60f - sens * 0.52f;
    const float threshold = maxFlux * threshRatio;
    const float floorRms = maxRms * 0.05f;
    // Minimum gap ~45 ms between consecutive slices
    const uint32_t minGapWins = std::max(uint32_t{2}, (sample.sampleRate * 45) / (1000 * win));

    std::vector<uint32_t> onsets;
    onsets.push_back(startF);
    uint32_t lastWin = 0;

    for (uint32_t w = 1; w + 1 < numWins; ++w) {
        if (static_cast<int>(onsets.size()) >= maxSlices) break;
        if (w < lastWin + minGapWins) continue;
        if (flux[w] > threshold && rms[w] > floorRms && flux[w] >= flux[w - 1] && flux[w] >= flux[w + 1]) {
            onsets.push_back(startF + w * win);
            lastWin = w;
        }
    }

    const float denom = static_cast<float>(std::max(uint32_t{1}, maxIdx));
    out.reserve(onsets.size());
    for (size_t i = 0; i < onsets.size(); ++i) {
        const uint32_t s = onsets[i];
        const uint32_t e = (i + 1 < onsets.size()) ? onsets[i + 1] : (endF - 1);
        out.push_back({
            std::clamp(static_cast<float>(s) / denom, 0.0f, 1.0f),
            std::clamp(static_cast<float>(e) / denom, 0.0f, 1.0f)
        });
    }
    return out;
}

} // namespace AutoSlicer

} // namespace gridlet
