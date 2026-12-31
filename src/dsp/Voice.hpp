#pragma once

#include "Envelope.hpp"
#include "Filter.hpp"
#include "SampleData.hpp"
#include "SliceDetector.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gridlet {

enum class PlayMode : int {
    Classic = 0,
    OneShot = 1,
    Slice   = 2
};

struct PadParams {
    PlayMode mode = PlayMode::OneShot;
    bool loopEnabled = false;
    bool reverse = false;
    bool mute = false;
    bool solo = false;
    bool mono = false;             // Monophonic per-pad retrigger
    bool pitchFollowsNote = true;  // In Poly/Keyboard mode, pitch tracks MIDI note

    float startNorm = 0.0f;        // [0.0, 1.0]
    float endNorm = 1.0f;          // [0.0, 1.0]
    float loopStartNorm = 0.0f;    // [0.0, 1.0]
    float loopEndNorm = 1.0f;      // [0.0, 1.0]

    float pitchCoarse = 0.0f;      // semitones [-24, +24]
    float pitchFine = 0.0f;        // cents [-100, +100]

    float attackSec = 0.002f;      // [0.0005, 5.0]
    float decaySec = 0.15f;        // [0.0005, 5.0]
    float sustain = 1.0f;          // [0.0, 1.0]
    float releaseSec = 0.08f;      // [0.001, 5.0]

    float fadeInMs = 0.0f;         // [0.0, 500.0] ms
    float fadeOutMs = 0.0f;        // [0.0, 500.0] ms

    FilterMode filterMode = FilterMode::Off;
    float filterCutoff = 18000.0f; // Hz [20, 20000]
    float filterRes = 0.0f;        // [0.0, 0.98]

    float pan = 0.0f;              // [-1.0, +1.0]
    float gainDb = 0.0f;           // [-48.0, +12.0]
    float velSensitivity = 1.0f;   // [0.0, 1.0] (ReaSamplOmatic5000 style)

    // Slice mode (Ableton Simpler style)
    SliceBy sliceBy = SliceBy::Transient;
    SlicePlayback slicePlayback = SlicePlayback::Mono;
    bool sliceGateMode = false;      // false = Trigger, true = Gate
    float sliceSensitivity = 0.5f;   // [0.0, 1.0]
    int sliceMaxSlices = 16;         // power of two: 2, 4, 8, 16 (Transient)
    int sliceRegions = 8;            // [2, 16] (Regions / Grid)
    float sliceThresholdAmp = 0.25f; // post-gain amplitude for visual threshold lines
    float sliceFadeInMs = 2.0f;      // [0.0, 100.0]
    float sliceFadeOutMs = 5.0f;     // [0.0, 100.0]
    std::array<float, kMaxSlices> sliceMarkers{}; // normalized [0.0..1.0], sorted
    int numSlices = 1;               // [1, 16]

    int chokeGroup = 0;            // 0 = Off, 1..8 = CHOKE1..CHOKE8
    int midiNote = 36;             // Default assigned by rack (C1 = 36)
    int rootNote = 60;             // Poly/Keyboard root note (C3 = 60)
    int outBus = 0;                // Stereo output bus 0..7 (default 0 = Main 1/2)
    int colorIndex = 0;            // Flat UI palette index 0..9
};

class Voice {
public:
    void setHostSampleRate(float sr) noexcept {
        fHostSampleRate = (sr > 1.0f) ? sr : 44100.0f;
        fEnv.setSampleRate(fHostSampleRate);
        fFilter.setSampleRate(fHostSampleRate);
    }

    void trigger(const SampleData* sample, const PadParams& params,
                 uint8_t midiNote, float velocity, float pitchOffsetSemitones,
                 uint64_t ageCounter,
                 float sliceStartNorm = -1.0f, float sliceEndNorm = -1.0f) noexcept {
        if (!sample || !sample->isValid()) {
            reset();
            return;
        }

        fOverrideStartNorm = sliceStartNorm;
        fOverrideEndNorm = sliceEndNorm;
        fSample = sample;
        fMidiNote = midiNote;
        const float vs = std::clamp(params.velSensitivity, 0.0f, 1.0f);
        fVelocity = (1.0f - vs) + vs * std::clamp(velocity, 0.0f, 1.0f);
        fPitchOffsetSemitones = params.pitchFollowsNote ? pitchOffsetSemitones : 0.0f;
        fAge = ageCounter;
        fActive = true;
        fLooping = (params.mode == PlayMode::Classic) && params.loopEnabled;
        fMode = params.mode;
        fReverse = params.reverse;
        fParamsAtTriggerGate = params.sliceGateMode;

        const double maxIdx = static_cast<double>(sample->numFrames - 1);
        double s = std::clamp(static_cast<double>(params.startNorm), 0.0, 1.0) * maxIdx;
        double e = std::clamp(static_cast<double>(params.endNorm), 0.0, 1.0) * maxIdx;
        if (e < s + 1.0) {
            e = std::min(maxIdx, s + 1.0);
        }
        fStartFrame = s;
        fEndFrame = e;
        fPosition = fReverse ? fEndFrame : fStartFrame;

        fFilter.reset();
        fFilter.setParams(params.filterMode, params.filterCutoff, params.filterRes);

        // ADSR applies to Classic, One-Shot and Slice alike (no fixed override).
        fEnv.setADSR(params.attackSec, params.decaySec, params.sustain, params.releaseSec);
        fEnv.noteOn();
    }

    void noteOff(uint8_t midiNote) noexcept {
        if (!fActive || fMidiNote != midiNote) return;
        if (fMode == PlayMode::Classic ||
            (fMode == PlayMode::Slice && fParamsAtTriggerGate)) {
            fEnv.noteOff();
        }
    }

    void choke() noexcept {
        if (fActive) {
            fEnv.choke();
        }
    }

    void reset() noexcept {
        fActive = false;
        fSample = nullptr;
        fPosition = 0.0;
        fEnv.reset();
        fFilter.reset();
    }

    bool isActive() const noexcept {
        return fActive && fEnv.isActive() && fSample != nullptr;
    }

    bool usesSample(const SampleData* s) const noexcept {
        return fActive && fSample == s;
    }

    uint64_t getAge() const noexcept {
        return fAge;
    }

    uint8_t getMidiNote() const noexcept {
        return fMidiNote;
    }

    float getNormalizedPosition() const noexcept {
        if (!fActive || !fSample || fSample->numFrames <= 1) return -1.0f;
        return static_cast<float>(std::clamp(fPosition / static_cast<double>(fSample->numFrames - 1), 0.0, 1.0));
    }

    // Renders a single stereo frame, accumulating into outL/outR. Zero allocations, zero locks.
    void renderFrame(const PadParams& params, float& outL, float& outR) noexcept {
        if (!fActive || !fSample || !fSample->isValid()) {
            fActive = false;
            return;
        }

        fMode = params.mode;
        fReverse = params.reverse;
        fLooping = (params.mode == PlayMode::Classic) && params.loopEnabled;
        fEnv.setADSR(params.attackSec, params.decaySec, params.sustain, params.releaseSec);
        fFilter.setParams(params.filterMode, params.filterCutoff, params.filterRes);

        const double maxIdx = static_cast<double>(fSample->numFrames - 1);
        double startNorm = params.startNorm;
        double endNorm = params.endNorm;
        if (fMode == PlayMode::Slice && fOverrideStartNorm >= 0.0f && fOverrideEndNorm >= 0.0f) {
            startNorm = fOverrideStartNorm;
            endNorm = fOverrideEndNorm;
        }
        double startF = std::clamp(startNorm, 0.0, 1.0) * maxIdx;
        double endF = std::clamp(endNorm, 0.0, 1.0) * maxIdx;
        if (endF < startF + 1.0) {
            endF = std::min(maxIdx, startF + 1.0);
        }

        double loopS = std::clamp(static_cast<double>(params.loopStartNorm), 0.0, 1.0) * maxIdx;
        double loopE = std::clamp(static_cast<double>(params.loopEndNorm), 0.0, 1.0) * maxIdx;
        if (loopE < loopS + 1.0) {
            loopE = std::min(maxIdx, loopS + 1.0);
        }

        if (fPosition < 0.0) fPosition = 0.0;
        if (fPosition > maxIdx) fPosition = maxIdx;

        float sL = sampleCubic(fSample->left.data(), fSample->numFrames, fPosition);
        float sR = sampleCubic(fSample->right.data(), fSample->numFrames, fPosition);

        fFilter.processStereo(sL, sR);

        const float env = fEnv.process();
        if (!fEnv.isActive()) {
            fActive = false;
            return;
        }

        // Dedicated anti-click fades in Slice mode, regular fades otherwise
        const bool isSlice = (fMode == PlayMode::Slice);
        const float fadeInMs = isSlice ? params.sliceFadeInMs : params.fadeInMs;
        const float fadeOutMs = isSlice ? params.sliceFadeOutMs : params.fadeOutMs;

        float boundaryFade = 1.0f;
        const double rangeLen = std::max(1.0, endF - startF);
        const double distFromStart = fReverse ? (endF - fPosition) : (fPosition - startF);
        const double distFromEnd   = fReverse ? (fPosition - startF) : (endF - fPosition);

        if (fadeInMs > 0.0f) {
            const double fadeInFrames = std::min(rangeLen * 0.5, static_cast<double>(fadeInMs) * 0.001 * fSample->sampleRate);
            if (fadeInFrames > 1.0 && distFromStart >= 0.0 && distFromStart < fadeInFrames) {
                boundaryFade *= static_cast<float>(distFromStart / fadeInFrames);
            }
        }
        const double autoFadeOut = isSlice ? 0.0 : std::min(128.0, rangeLen * 0.25);
        const double userFadeOut = (fadeOutMs > 0.0f)
            ? std::min(rangeLen * 0.5, static_cast<double>(fadeOutMs) * 0.001 * fSample->sampleRate)
            : 0.0;
        const double effFadeOut = std::max(fLooping ? 0.0 : autoFadeOut,
                                          std::max(userFadeOut, isSlice ? 8.0 : 0.0));
        if (!fLooping && effFadeOut > 1.0 && distFromEnd >= 0.0 && distFromEnd < effFadeOut) {
            boundaryFade *= static_cast<float>(distFromEnd / effFadeOut);
        }

        const float linearGain = std::pow(10.0f, std::clamp(params.gainDb, -48.0f, 12.0f) * 0.05f);
        const float panAngle = (std::clamp(params.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * 3.14159265358979323846f;
        const float panL = std::cos(panAngle) * 1.41421356f;
        const float panR = std::sin(panAngle) * 1.41421356f;
        const float amp = env * boundaryFade * fVelocity * linearGain;

        outL += sL * amp * panL;
        outR += sR * amp * panR;

        const double totalSemitones = static_cast<double>(params.pitchCoarse)
                                    + static_cast<double>(params.pitchFine) * 0.01
                                    + static_cast<double>(fPitchOffsetSemitones);
        const double pitchRatio = std::pow(2.0, totalSemitones / 12.0);
        const double rateRatio = static_cast<double>(fSample->sampleRate) / static_cast<double>(fHostSampleRate);
        const double step = rateRatio * pitchRatio;

        if (!fReverse) {
            fPosition += step;
            if (fLooping && fPosition >= loopE) {
                const double loopLen = std::max(1.0, loopE - loopS);
                fPosition = loopS + std::fmod(fPosition - loopS, loopLen);
            } else if (fPosition >= endF) {
                fActive = false;
                fEnv.reset();
            }
        } else {
            fPosition -= step;
            if (fLooping && fPosition <= loopS) {
                const double loopLen = std::max(1.0, loopE - loopS);
                fPosition = loopE - std::fmod(loopS - fPosition, loopLen);
            } else if (fPosition <= startF) {
                fActive = false;
                fEnv.reset();
            }
        }
    }

private:
    static float sampleCubic(const float* buf, uint32_t numFrames, double pos) noexcept {
        if (numFrames == 0) return 0.0f;
        if (numFrames == 1) return buf[0];

        const int64_t i1 = std::clamp(static_cast<int64_t>(std::floor(pos)), int64_t{0}, static_cast<int64_t>(numFrames - 1));
        const float t = static_cast<float>(pos - static_cast<double>(i1));

        const int64_t last = static_cast<int64_t>(numFrames - 1);
        const float y0 = buf[std::clamp(i1 - 1, int64_t{0}, last)];
        const float y1 = buf[i1];
        const float y2 = buf[std::clamp(i1 + 1, int64_t{0}, last)];
        const float y3 = buf[std::clamp(i1 + 2, int64_t{0}, last)];

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    const SampleData* fSample = nullptr;
    float fHostSampleRate = 44100.0f;
    double fPosition = 0.0;
    double fStartFrame = 0.0;
    double fEndFrame = 0.0;
    float fOverrideStartNorm = -1.0f;
    float fOverrideEndNorm = -1.0f;
    float fVelocity = 1.0f;
    float fPitchOffsetSemitones = 0.0f;
    uint64_t fAge = 0;
    uint8_t fMidiNote = 36;
    bool fActive = false;
    bool fLooping = false;
    bool fReverse = false;
    bool fParamsAtTriggerGate = false;
    PlayMode fMode = PlayMode::OneShot;

    Envelope fEnv;
    Filter fFilter;
};

} // namespace gridlet
