#pragma once

#include <algorithm>
#include <cmath>

namespace gridlet {

enum class FilterMode : int {
    Off = 0,
    LowPass = 1,
    HighPass = 2,
    BandPass = 3
};

// Zero-Delay Feedback (Cytomic/Andy Simper) State Variable Filter
// Stereo, lock-free, allocation-free, stable up to Nyquist*0.49.
class Filter {
public:
    void setSampleRate(float sr) noexcept {
        fSampleRate = (sr > 1.0f) ? sr : 44100.0f;
        updateCoefficients();
    }

    void setParams(FilterMode mode, float cutoffHz, float resonance) noexcept {
        const float clampedCutoff = std::clamp(cutoffHz, 20.0f, fSampleRate * 0.49f);
        const float clampedRes = std::clamp(resonance, 0.0f, 0.98f);
        if (mode != fMode || clampedCutoff != fCutoff || clampedRes != fResonance) {
            fMode = mode;
            fCutoff = clampedCutoff;
            fResonance = clampedRes;
            updateCoefficients();
        }
    }

    void reset() noexcept {
        fIc1L = fIc2L = 0.0f;
        fIc1R = fIc2R = 0.0f;
    }

    void processStereo(float& left, float& right) noexcept {
        if (fMode == FilterMode::Off) {
            return;
        }
        left = processChannel(left, fIc1L, fIc2L);
        right = processChannel(right, fIc1R, fIc2R);
    }

private:
    static constexpr float kPi = 3.14159265358979323846f;

    void updateCoefficients() noexcept {
        const float maxCut = fSampleRate * 0.49f;
        const float fc = std::clamp(fCutoff, 20.0f, maxCut);
        fG = std::tan(kPi * fc / fSampleRate);
        // Map resonance [0, 0.98] -> damping k [2.0, 0.08]
        fK = 2.0f - 1.92f * fResonance;
        fA1 = 1.0f / (1.0f + fG * (fG + fK));
        fA2 = fG * fA1;
        fA3 = fG * fA2;
    }

    float processChannel(float v0, float& ic1eq, float& ic2eq) noexcept {
        const float v3 = v0 - ic2eq;
        const float v1 = fA1 * ic1eq + fA2 * v3;
        const float v2 = ic2eq + fA2 * ic1eq + fA3 * v3;
        ic1eq = 2.0f * v1 - ic1eq;
        ic2eq = 2.0f * v2 - ic2eq;

        // Denormal flush
        if (std::abs(ic1eq) < 1e-20f) ic1eq = 0.0f;
        if (std::abs(ic2eq) < 1e-20f) ic2eq = 0.0f;

        switch (fMode) {
        case FilterMode::LowPass:
            return v2;
        case FilterMode::BandPass:
            return v1;
        case FilterMode::HighPass:
            return v0 - fK * v1 - v2;
        case FilterMode::Off:
        default:
            return v0;
        }
    }

    FilterMode fMode = FilterMode::Off;
    float fSampleRate = 44100.0f;
    float fCutoff = 18000.0f;
    float fResonance = 0.0f;

    float fG = 0.0f;
    float fK = 2.0f;
    float fA1 = 1.0f;
    float fA2 = 0.0f;
    float fA3 = 0.0f;

    float fIc1L = 0.0f, fIc2L = 0.0f;
    float fIc1R = 0.0f, fIc2R = 0.0f;
};

} // namespace gridlet
