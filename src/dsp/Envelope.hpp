#pragma once

#include <algorithm>
#include <cmath>

namespace gridlet {

class Envelope {
public:
    enum class Stage {
        Idle,
        Attack,
        Decay,
        Sustain,
        Release,
        Choke
    };

    void setSampleRate(float sr) noexcept {
        fSampleRate = (sr > 1.0f) ? sr : 44100.0f;
        updateRates();
    }

    void setADSR(float attackSec, float decaySec, float sustainLevel, float releaseSec) noexcept {
        fAttackSec = std::clamp(attackSec, 0.0005f, 10.0f);
        fDecaySec = std::clamp(decaySec, 0.0005f, 10.0f);
        fSustain = std::clamp(sustainLevel, 0.0f, 1.0f);
        fReleaseSec = std::clamp(releaseSec, 0.001f, 10.0f);
        updateRates();
    }

    void noteOn() noexcept {
        fStage = Stage::Attack;
        // Start from current level if retriggered to avoid clicks
        if (fLevel < 0.0f) fLevel = 0.0f;
    }

    void noteOff() noexcept {
        if (fStage != Stage::Idle && fStage != Stage::Choke) {
            fStage = Stage::Release;
        }
    }

    // Fast anti-click fade out (~4 ms)
    void choke() noexcept {
        if (fStage != Stage::Idle) {
            fStage = Stage::Choke;
        }
    }

    void reset() noexcept {
        fStage = Stage::Idle;
        fLevel = 0.0f;
    }

    bool isActive() const noexcept {
        return fStage != Stage::Idle;
    }

    Stage getStage() const noexcept {
        return fStage;
    }

    float getLevel() const noexcept {
        return fLevel;
    }

    float process() noexcept {
        switch (fStage) {
        case Stage::Idle:
            fLevel = 0.0f;
            break;
        case Stage::Attack:
            fLevel += fAttackInc;
            if (fLevel >= 1.0f) {
                fLevel = 1.0f;
                fStage = Stage::Decay;
            }
            break;
        case Stage::Decay:
            fLevel -= fDecayDec;
            if (fLevel <= fSustain) {
                fLevel = fSustain;
                fStage = Stage::Sustain;
            }
            break;
        case Stage::Sustain:
            fLevel = fSustain;
            break;
        case Stage::Release:
            fLevel -= fReleaseDec;
            if (fLevel <= 0.00001f) {
                fLevel = 0.0f;
                fStage = Stage::Idle;
            }
            break;
        case Stage::Choke:
            fLevel -= fChokeDec;
            if (fLevel <= 0.00001f) {
                fLevel = 0.0f;
                fStage = Stage::Idle;
            }
            break;
        }
        return fLevel;
    }

private:
    void updateRates() noexcept {
        fAttackInc = 1.0f / std::max(1.0f, fAttackSec * fSampleRate);
        fDecayDec = 1.0f / std::max(1.0f, fDecaySec * fSampleRate);
        fReleaseDec = 1.0f / std::max(1.0f, fReleaseSec * fSampleRate);
        fChokeDec = 1.0f / std::max(1.0f, 0.004f * fSampleRate);
    }

    Stage fStage = Stage::Idle;
    float fSampleRate = 44100.0f;
    float fAttackSec = 0.002f;
    float fDecaySec = 0.15f;
    float fSustain = 1.0f;
    float fReleaseSec = 0.08f;

    float fAttackInc = 0.01f;
    float fDecayDec = 0.001f;
    float fReleaseDec = 0.001f;
    float fChokeDec = 0.01f;
    float fLevel = 0.0f;
};

} // namespace gridlet
