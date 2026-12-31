#pragma once

#include "SampleData.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gridlet {

struct PitchResult {
    bool valid = false;
    float midiNote = 0.0f; // fractional MIDI note (69 = A4 = 440 Hz)
    float cents = 0.0f;    // deviation from nearest semitone in [-50, 50]
    float frequency = 0.0f;
    float confidence = 0.0f;
};

// Off-audio-thread only. Estimates the fundamental pitch of the selected
// sample range using a YIN-style cumulative mean normalized difference.
inline PitchResult detectFundamental(const SampleData& sample,
                                     float startNorm = 0.0f, float endNorm = 1.0f) {
    PitchResult out;
    if (!sample.isValid() || sample.sampleRate < 100) return out;

    startNorm = std::clamp(startNorm, 0.0f, 1.0f);
    endNorm = std::clamp(endNorm, 0.0f, 1.0f);
    if (endNorm < startNorm + 0.002f) return out;

    const uint32_t first = static_cast<uint32_t>(startNorm * static_cast<float>(sample.numFrames - 1));
    const uint32_t last = static_cast<uint32_t>(endNorm * static_cast<float>(sample.numFrames - 1));
    if (last <= first) return out;

    // Pick the loudest ~93 ms window inside [start, end] (at least 1024 samples)
    const uint32_t win = std::clamp(static_cast<uint32_t>(sample.sampleRate * 0.093f),
                                    uint32_t{1024}, uint32_t{8192});
    const uint32_t span = last - first + 1;
    const uint32_t effectiveWin = std::min(win, span);
    if (effectiveWin < 512) return out;

    const uint32_t step = std::max(uint32_t{1}, effectiveWin / 8);
    uint32_t bestBase = first;
    double bestEnergy = 0.0;
    for (uint32_t base = first; base + effectiveWin <= last + 1; base += step) {
        double e = 0.0;
        for (uint32_t i = 0; i < effectiveWin; ++i) {
            const float m = 0.5f * (sample.left[base + i] + sample.right[base + i]);
            e += static_cast<double>(m) * static_cast<double>(m);
        }
        if (e > bestEnergy) {
            bestEnergy = e;
            bestBase = base;
        }
    }
    if (bestEnergy < 1e-7) return out; // effectively silent

    // Mono mix with DC removal and Hann window
    std::vector<float> buf(effectiveWin, 0.0f);
    double mean = 0.0;
    for (uint32_t i = 0; i < effectiveWin; ++i) {
        buf[i] = 0.5f * (sample.left[bestBase + i] + sample.right[bestBase + i]);
        mean += buf[i];
    }
    mean /= static_cast<double>(effectiveWin);
    for (uint32_t i = 0; i < effectiveWin; ++i) {
        const float w = 0.5f * (1.0f - std::cos(6.283185307179586f *
                    static_cast<float>(i) / static_cast<float>(effectiveWin - 1)));
        buf[i] = static_cast<float>(buf[i] - mean) * w;
    }

    // Fundamental search range: 40 Hz .. 1600 Hz
    const uint32_t minTau = std::max(uint32_t{2}, static_cast<uint32_t>(sample.sampleRate / 1600.0f));
    const uint32_t maxTau = std::min(effectiveWin / 2, static_cast<uint32_t>(sample.sampleRate / 40.0f));
    if (maxTau <= minTau + 2) return out;

    // YIN difference function d(tau) and cumulative mean normalized difference
    std::vector<float> cmnd(maxTau + 1, 1.0f);
    double running = 0.0;
    for (uint32_t tau = 1; tau <= maxTau; ++tau) {
        double sum = 0.0;
        const uint32_t count = effectiveWin - tau;
        for (uint32_t i = 0; i < count; ++i) {
            const float d = buf[i] - buf[i + tau];
            sum += static_cast<double>(d) * static_cast<double>(d);
        }
        running += sum;
        cmnd[tau] = (running > 1e-12) ? static_cast<float>(sum * static_cast<double>(tau) / running) : 1.0f;
    }

    // First local minimum below the YIN threshold, else global minimum
    constexpr float kThreshold = 0.18f;
    uint32_t bestTau = 0;
    for (uint32_t tau = minTau + 1; tau < maxTau; ++tau) {
        if (cmnd[tau] < kThreshold && cmnd[tau] <= cmnd[tau - 1] && cmnd[tau] <= cmnd[tau + 1]) {
            bestTau = tau;
            break;
        }
    }
    if (bestTau == 0) {
        float minVal = 1.0f;
        for (uint32_t tau = minTau; tau <= maxTau; ++tau) {
            if (cmnd[tau] < minVal) {
                minVal = cmnd[tau];
                bestTau = tau;
            }
        }
    }
    if (bestTau == 0 || cmnd[bestTau] > 0.35f) return out; // not pitch-like / noisy

    // Parabolic interpolation around bestTau for sub-sample precision
    float tauPrecise = static_cast<float>(bestTau);
    if (bestTau > 1 && bestTau < maxTau) {
        const float y0 = cmnd[bestTau - 1];
        const float y1 = cmnd[bestTau];
        const float y2 = cmnd[bestTau + 1];
        const float denom = 2.0f * (y0 - 2.0f * y1 + y2);
        if (std::abs(denom) > 1e-6f) {
            tauPrecise += std::clamp((y0 - y2) / denom, -0.5f, 0.5f);
        }
    }

    const float freq = static_cast<float>(sample.sampleRate) / std::max(1.0f, tauPrecise);
    const float midi = 69.0f + 12.0f * std::log2(freq / 440.0f);
    out.valid = true;
    out.frequency = freq;
    out.midiNote = midi;
    out.cents = (midi - std::round(midi)) * 100.0f;
    out.confidence = std::clamp(1.0f - cmnd[bestTau], 0.0f, 1.0f);
    return out;
}

} // namespace gridlet
