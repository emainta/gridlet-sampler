#pragma once

#include "SampleData.hpp"
#include "Voice.hpp"

#include <array>
#include <atomic>
#include <cstdint>

namespace gridlet {

static constexpr int kVoicesPerPad = 8;

template <size_t Capacity>
class RetiredSampleQueue {
public:
    bool push(const SampleData* ptr) noexcept {
        if (!ptr) return true;
        const size_t w = fWrite.load(std::memory_order_relaxed);
        const size_t next = (w + 1) % Capacity;
        if (next == fRead.load(std::memory_order_acquire)) {
            return false;
        }
        fBuffer[w] = ptr;
        fWrite.store(next, std::memory_order_release);
        return true;
    }

    const SampleData* pop() noexcept {
        const size_t r = fRead.load(std::memory_order_relaxed);
        if (r == fWrite.load(std::memory_order_acquire)) {
            return nullptr;
        }
        const SampleData* ptr = fBuffer[r];
        fRead.store((r + 1) % Capacity, std::memory_order_release);
        return ptr;
    }

private:
    std::array<const SampleData*, Capacity> fBuffer{};
    std::atomic<size_t> fWrite{0};
    std::atomic<size_t> fRead{0};
};

class PadEngine {
public:
    PadEngine() {
        for (auto& ph : fPlayheads) {
            ph.store(-1.0f, std::memory_order_relaxed);
        }
    }

    ~PadEngine() {
        drainRetiredSamples();
        delete fPendingSample.exchange(nullptr, std::memory_order_relaxed);
        delete fAudioSample.exchange(nullptr, std::memory_order_relaxed);
    }

    PadEngine(const PadEngine&) = delete;
    PadEngine& operator=(const PadEngine&) = delete;

    void setSampleRate(float sr) noexcept {
        fSampleRate = (sr > 1.0f) ? sr : 44100.0f;
        for (auto& v : fVoices) {
            v.setHostSampleRate(fSampleRate);
        }
    }

    PadParams& getParams() noexcept { return fParams; }
    const PadParams& getParams() const noexcept { return fParams; }

    void publishSample(SampleData* newSample) noexcept {
        drainRetiredSamples();
        const SampleData* prevPending = fPendingSample.exchange(newSample, std::memory_order_release);
        delete prevPending;
        fHasPending.store(true, std::memory_order_release);
    }

    void drainRetiredSamples() noexcept {
        while (const SampleData* old = fRetired.pop()) {
            delete old;
        }
    }

    void syncPendingSample() noexcept {
        if (!fHasPending.load(std::memory_order_acquire)) {
            return;
        }
        fHasPending.store(false, std::memory_order_release);
        const SampleData* incoming = fPendingSample.exchange(nullptr, std::memory_order_acquire);
        const SampleData* old = fAudioSample.exchange(incoming, std::memory_order_acq_rel);

        if (old != nullptr) {
            for (auto& v : fVoices) {
                if (v.usesSample(old)) {
                    v.reset();
                }
            }
            fRetired.push(old);
        }
    }

    const SampleData* getAudioSample() const noexcept {
        return fAudioSample.load(std::memory_order_acquire);
    }

    void trigger(uint8_t midiNote, float velocity, float pitchOffsetSemitones = 0.0f) noexcept {
        syncPendingSample();
        const SampleData* sample = fAudioSample.load(std::memory_order_acquire);
        if (!sample || !sample->isValid()) {
            return;
        }

        if (fParams.mono) {
            // Monophonic mode: choke all currently active voices on this pad
            for (auto& v : fVoices) {
                if (v.isActive()) v.choke();
            }
        }

        Voice* chosen = &fVoices[0];
        uint64_t oldestAge = fVoices[0].getAge();
        for (auto& v : fVoices) {
            if (!v.isActive()) {
                chosen = &v;
                break;
            }
            if (v.getAge() < oldestAge) {
                oldestAge = v.getAge();
                chosen = &v;
            }
        }

        chosen->trigger(sample, fParams, midiNote, velocity, pitchOffsetSemitones, ++fAgeCounter);
        fTriggerLevel.store(std::max(fTriggerLevel.load(std::memory_order_relaxed), std::clamp(velocity, 0.2f, 1.0f)),
                            std::memory_order_relaxed);
    }

    void noteOff(uint8_t midiNote) noexcept {
        for (auto& v : fVoices) {
            v.noteOff(midiNote);
        }
    }

    void chokeAll() noexcept {
        for (auto& v : fVoices) {
            v.choke();
        }
    }

    void panicStop() noexcept {
        for (auto& v : fVoices) {
            v.reset();
        }
        for (auto& ph : fPlayheads) {
            ph.store(-1.0f, std::memory_order_relaxed);
        }
    }

    bool renderFrame(float& outL, float& outR, bool audible) noexcept {
        bool anyActive = false;
        float padL = 0.0f;
        float padR = 0.0f;

        for (size_t i = 0; i < static_cast<size_t>(kVoicesPerPad); ++i) {
            Voice& v = fVoices[i];
            if (v.isActive()) {
                anyActive = true;
                v.renderFrame(fParams, padL, padR);
                fPlayheads[i].store(v.isActive() ? v.getNormalizedPosition() : -1.0f,
                                    std::memory_order_relaxed);
            } else {
                fPlayheads[i].store(-1.0f, std::memory_order_relaxed);
            }
        }

        if (anyActive && audible) {
            outL += padL;
            outR += padR;
        }
        return anyActive;
    }

    void decayLed(uint32_t frames) noexcept {
        const float cur = fTriggerLevel.load(std::memory_order_relaxed);
        if (cur > 0.001f) {
            const float decay = std::exp(-static_cast<float>(frames) / (0.12f * fSampleRate));
            fTriggerLevel.store(cur * decay, std::memory_order_relaxed);
        } else if (cur != 0.0f) {
            fTriggerLevel.store(0.0f, std::memory_order_relaxed);
        }
    }

    float getTriggerLevel() const noexcept {
        return fTriggerLevel.load(std::memory_order_relaxed);
    }

    float getVoicePlayheadNorm(int voiceIdx) const noexcept {
        if (voiceIdx < 0 || voiceIdx >= kVoicesPerPad) return -1.0f;
        return fPlayheads[static_cast<size_t>(voiceIdx)].load(std::memory_order_relaxed);
    }

    int getActiveVoiceCount() const noexcept {
        int count = 0;
        for (const auto& v : fVoices) {
            if (v.isActive()) ++count;
        }
        return count;
    }

private:
    float fSampleRate = 44100.0f;
    PadParams fParams;
    std::array<Voice, kVoicesPerPad> fVoices{};
    uint64_t fAgeCounter = 0;

    std::atomic<bool> fHasPending{false};
    std::atomic<const SampleData*> fPendingSample{nullptr};
    std::atomic<const SampleData*> fAudioSample{nullptr};
    RetiredSampleQueue<16> fRetired;

    std::atomic<float> fTriggerLevel{0.0f};
    std::array<std::atomic<float>, kVoicesPerPad> fPlayheads{};
};

} // namespace gridlet
