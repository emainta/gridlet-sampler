#include "DistrhoPlugin.hpp"

#include "ChokeManager.hpp"
#include "GridletParams.hpp"
#include "PadEngine.hpp"
#include "SampleData.hpp"
#include "StateSerializer.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

START_NAMESPACE_DISTRHO

class GridletPlugin : public Plugin {
public:
    GridletPlugin()
        : Plugin(gridlet::kTotalParams, 0, gridlet::kTotalStates) {
        const float sr = static_cast<float>(getSampleRate());
        fChoke.reset();
        for (int i = 0; i < gridlet::kNumPads; ++i) {
            fPads[static_cast<size_t>(i)].setSampleRate(sr > 1.0f ? sr : 44100.0f);
            fPads[static_cast<size_t>(i)].getParams().midiNote = 36 + i;
            fPads[static_cast<size_t>(i)].getParams().rootNote = 60;
            fPads[static_cast<size_t>(i)].getParams().outBus = 0;
        }
        startLoaderThread();
    }

    ~GridletPlugin() override {
        stopLoaderThread();
    }

protected:
    const char* getLabel() const override { return DISTRHO_PLUGIN_NAME; }
    const char* getDescription() const override {
        return "Minimalist 64-pad (4-bank) Drum Rack, Auto-Slicer and Simpler plugin.";
    }
    const char* getMaker() const override { return DISTRHO_PLUGIN_BRAND; }
    const char* getHomePage() const override { return DISTRHO_PLUGIN_URI; }
    const char* getLicense() const override { return "ISC"; }
    uint32_t getVersion() const override { return d_version(0, 5, 0); }
    int64_t getUniqueId() const override { return d_cconst('G', 'r', 'd', 'S'); }

    void initAudioPort(bool input, uint32_t index, AudioPort& port) override {
        if (input) return;
        const uint32_t bus = index / 2;
        const bool isRight = (index % 2) == 1;
        char nameBuf[40], symBuf[32];
        if (bus == 0) {
            std::snprintf(nameBuf, sizeof(nameBuf), "Main Out %s", isRight ? "R" : "L");
        } else {
            std::snprintf(nameBuf, sizeof(nameBuf), "Aux %u/%u %s",
                          bus * 2 + 1, bus * 2 + 2, isRight ? "R" : "L");
        }
        std::snprintf(symBuf, sizeof(symBuf), "out_%u_%s", bus + 1, isRight ? "r" : "l");
        port.name = nameBuf;
        port.symbol = symBuf;
        port.groupId = (bus == 0) ? kPortGroupStereo : static_cast<uint32_t>(bus + 1); // Pair L/R into stereo bus
    }

    void initParameter(uint32_t index, Parameter& param) override {
        using namespace gridlet;

        if (index == kParamSelectedPad) {
            param.name = "Selected Pad";
            param.symbol = "selected_pad";
            param.hints = kParameterIsInteger;
            param.ranges = {0.0f, 0.0f, static_cast<float>(kNumPads - 1)};
            return;
        }
        if (index == kParamSelectedBank) {
            param.name = "Selected Bank";
            param.symbol = "selected_bank";
            param.hints = kParameterIsInteger;
            param.ranges = {0.0f, 0.0f, static_cast<float>(kNumBanks - 1)};
            return;
        }
        if (index == kParamPolyMode) {
            param.name = "Poly Keyboard Mode";
            param.symbol = "poly_mode";
            param.hints = kParameterIsBoolean | kParameterIsAutomatable;
            param.ranges = {0.0f, 0.0f, 1.0f};
            return;
        }
        if (index == kParamAutoplay) {
            param.name = "Autoplay";
            param.symbol = "autoplay";
            param.hints = kParameterIsBoolean;
            param.ranges = {1.0f, 0.0f, 1.0f};
            return;
        }
        if (index == kParamMasterGainDb) {
            param.name = "Master Gain";
            param.symbol = "master_gain_db";
            param.hints = kParameterIsAutomatable;
            param.unit = "dB";
            param.ranges = {0.0f, -48.0f, 12.0f};
            return;
        }
        if (index == kParamPreviewTrigger) {
            param.name = "Preview Trigger";
            param.symbol = "preview_trigger";
            param.hints = kParameterIsInteger;
            param.ranges = {0.0f, 0.0f, 1000000.0f};
            return;
        }
        if (index == kParamShowEnvOverlay) {
            param.name = "Show Envelope Overlay";
            param.symbol = "show_env_overlay";
            param.hints = kParameterIsBoolean;
            param.ranges = {1.0f, 0.0f, 1.0f};
            return;
        }

        if (index >= kLedParamsBase && index < kPlayheadParamsBase) {
            const uint32_t slot = index - kLedParamsBase;
            char nameBuf[32], symBuf[32];
            std::snprintf(nameBuf, sizeof(nameBuf), "Bank Pad %u LED", slot + 1);
            std::snprintf(symBuf, sizeof(symBuf), "bank_pad_%u_led", slot + 1);
            param.name = nameBuf;
            param.symbol = symBuf;
            param.hints = kParameterIsOutput;
            param.ranges = {0.0f, 0.0f, 1.0f};
            return;
        }

        if (index >= kPlayheadParamsBase && index < kParamSliceMode) {
            const uint32_t v = index - kPlayheadParamsBase;
            char nameBuf[32], symBuf[32];
            std::snprintf(nameBuf, sizeof(nameBuf), "Voice %u Playhead", v + 1);
            std::snprintf(symBuf, sizeof(symBuf), "voice_%u_playhead", v + 1);
            param.name = nameBuf;
            param.symbol = symBuf;
            param.hints = kParameterIsOutput;
            param.ranges = {-1.0f, -1.0f, 1.0f};
            return;
        }
        if (index == kParamSliceMode) {
            param.name = "Slice Mode";
            param.symbol = "slice_mode";
            param.hints = kParameterIsBoolean;
            param.ranges = {0.0f, 0.0f, 1.0f};
            return;
        }
    }

    float getParameterValue(uint32_t index) const override {
        using namespace gridlet;

        if (index == kParamSelectedPad)    return static_cast<float>(fSelectedPad.load(std::memory_order_relaxed));
        if (index == kParamSelectedBank)   return static_cast<float>(fSelectedBank.load(std::memory_order_relaxed));
        if (index == kParamPolyMode)       return fPolyMode.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
        if (index == kParamAutoplay)       return fAutoplay.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
        if (index == kParamMasterGainDb)   return fMasterGainDb.load(std::memory_order_relaxed);
        if (index == kParamPreviewTrigger) return static_cast<float>(fLastPreviewCounter.load(std::memory_order_relaxed));
        if (index == kParamShowEnvOverlay) return fShowEnvOverlay.load(std::memory_order_relaxed) ? 1.0f : 0.0f;

        if (index >= kLedParamsBase && index < kPlayheadParamsBase) {
            const int bank = std::clamp(fSelectedBank.load(std::memory_order_relaxed), 0, kNumBanks - 1);
            const int padIdx = bank * kPadsPerBank + static_cast<int>(index - kLedParamsBase);
            return fPads[static_cast<size_t>(padIdx)].getTriggerLevel();
        }

        if (index >= kPlayheadParamsBase && index < kParamSliceMode) {
            const int sel = std::clamp(fSelectedPad.load(std::memory_order_relaxed), 0, kNumPads - 1);
            const int v = static_cast<int>(index - kPlayheadParamsBase);
            return fPads[static_cast<size_t>(sel)].getVoicePlayheadNorm(v);
        }
        if (index == kParamSliceMode) return fSliceMode.load(std::memory_order_relaxed) ? 1.0f : 0.0f;

        return 0.0f;
    }

    void setParameterValue(uint32_t index, float value) override {
        using namespace gridlet;

        if (index == kParamSelectedPad) {
            fSelectedPad.store(std::clamp(static_cast<int>(std::lround(value)), 0, kNumPads - 1), std::memory_order_relaxed);
            return;
        }
        if (index == kParamSelectedBank) {
            fSelectedBank.store(std::clamp(static_cast<int>(std::lround(value)), 0, kNumBanks - 1), std::memory_order_relaxed);
            return;
        }
        if (index == kParamPolyMode) {
            const bool on = (value >= 0.5f);
            fPolyMode.store(on, std::memory_order_relaxed);
            if (on) fSliceMode.store(false, std::memory_order_relaxed);
            return;
        }
        if (index == kParamSliceMode) {
            const bool on = (value >= 0.5f);
            fSliceMode.store(on, std::memory_order_relaxed);
            if (on) fPolyMode.store(false, std::memory_order_relaxed);
            return;
        }
        if (index == kParamAutoplay) {
            fAutoplay.store(value >= 0.5f, std::memory_order_relaxed);
            return;
        }
        if (index == kParamMasterGainDb) {
            fMasterGainDb.store(std::clamp(value, -48.0f, 12.0f), std::memory_order_relaxed);
            return;
        }
        if (index == kParamPreviewTrigger) {
            const uint32_t v = static_cast<uint32_t>(std::max(0.0f, std::round(value)));
            const uint32_t prev = fLastPreviewCounter.exchange(v, std::memory_order_relaxed);
            if (v != prev && v > 0) {
                fPendingAudition.store(true, std::memory_order_release);
            }
            return;
        }
        if (index == kParamShowEnvOverlay) {
            fShowEnvOverlay.store(value >= 0.5f, std::memory_order_relaxed);
            return;
        }
    }

    void initState(uint32_t index, State& state) override {
        if (index == 0) {
            state.key = gridlet::kStateKitJson;
            state.defaultValue = "";
        } else if (index == 1) {
            state.key = gridlet::kStatePadPatch;
            state.defaultValue = "";
        } else if (index == 2) {
            state.key = gridlet::kStateLoadSample;
            state.defaultValue = "";
        }
    }

    void setState(const char* key, const char* value) override {
        if (!key) return;
        const std::string k(key);
        const std::string v = value ? value : "";

        if (k == gridlet::kStateLoadSample) {
            const size_t sep = v.find('|');
            if (sep == std::string::npos) return;
            const int pad = std::clamp(std::atoi(v.substr(0, sep).c_str()), 0, gridlet::kNumPads - 1);
            const std::string path = v.substr(sep + 1);
            {
                std::lock_guard<std::mutex> lock(fMetaMutex);
                fSamplePaths[static_cast<size_t>(pad)] = path;
            }
            enqueueSampleLoad(pad, path);
            return;
        }

        if (k == gridlet::kStatePadPatch) {
            const size_t sep = v.find('|');
            if (sep == std::string::npos) return;
            const int pad = std::clamp(std::atoi(v.substr(0, sep).c_str()), 0, gridlet::kNumPads - 1);
            const std::string json = v.substr(sep + 1);

            gridlet::PadParams p = fPads[static_cast<size_t>(pad)].getParams();
            std::string path, name;
            {
                std::lock_guard<std::mutex> lock(fMetaMutex);
                path = fSamplePaths[static_cast<size_t>(pad)];
                name = fPadNames[static_cast<size_t>(pad)];
            }
            if (gridlet::StateSerializer::deserializePad(json, p, path, name)) {
                fPads[static_cast<size_t>(pad)].getParams() = p;
                fChoke.setPadGroup(pad, p.chokeGroup);
                bool pathChanged = false;
                {
                    std::lock_guard<std::mutex> lock(fMetaMutex);
                    pathChanged = (path != fSamplePaths[static_cast<size_t>(pad)]);
                    fSamplePaths[static_cast<size_t>(pad)] = path;
                    fPadNames[static_cast<size_t>(pad)] = name;
                }
                if (pathChanged) {
                    enqueueSampleLoad(pad, path);
                }
            }
            return;
        }

        if (k == gridlet::kStateKitJson && !v.empty()) {
            gridlet::KitState ks;
            if (gridlet::StateSerializer::deserialize(v, ks)) {
                fSelectedPad.store(ks.selectedPad, std::memory_order_relaxed);
                fSelectedBank.store(ks.selectedBank, std::memory_order_relaxed);
                fPolyMode.store(ks.polyMode && !ks.sliceMode, std::memory_order_relaxed);
                fSliceMode.store(ks.sliceMode, std::memory_order_relaxed);
                fAutoplay.store(ks.autoplay, std::memory_order_relaxed);
                fShowEnvOverlay.store(ks.showEnvOverlay, std::memory_order_relaxed);
                fMasterGainDb.store(ks.masterGainDb, std::memory_order_relaxed);

                for (int i = 0; i < gridlet::kNumPads; ++i) {
                    fPads[static_cast<size_t>(i)].getParams() = ks.pads[static_cast<size_t>(i)];
                    fChoke.setPadGroup(i, ks.pads[static_cast<size_t>(i)].chokeGroup);
                    std::string oldPath;
                    {
                        std::lock_guard<std::mutex> lock(fMetaMutex);
                        oldPath = fSamplePaths[static_cast<size_t>(i)];
                        fSamplePaths[static_cast<size_t>(i)] = ks.samplePaths[static_cast<size_t>(i)];
                        fPadNames[static_cast<size_t>(i)] = ks.padNames[static_cast<size_t>(i)];
                    }
                    if (ks.samplePaths[static_cast<size_t>(i)] != oldPath) {
                        enqueueSampleLoad(i, ks.samplePaths[static_cast<size_t>(i)]);
                    }
                }
            }
        }
    }

    String getState(const char* key) const override {
        if (!key) return String("");
        if (std::strcmp(key, gridlet::kStateKitJson) == 0) {
            gridlet::KitState ks;
            ks.selectedPad = fSelectedPad.load(std::memory_order_relaxed);
            ks.selectedBank = fSelectedBank.load(std::memory_order_relaxed);
            ks.polyMode = fPolyMode.load(std::memory_order_relaxed);
            ks.sliceMode = fSliceMode.load(std::memory_order_relaxed);
            ks.autoplay = fAutoplay.load(std::memory_order_relaxed);
            ks.showEnvOverlay = fShowEnvOverlay.load(std::memory_order_relaxed);
            ks.masterGainDb = fMasterGainDb.load(std::memory_order_relaxed);
            {
                std::lock_guard<std::mutex> lock(fMetaMutex);
                for (int i = 0; i < gridlet::kNumPads; ++i) {
                    ks.pads[static_cast<size_t>(i)] = fPads[static_cast<size_t>(i)].getParams();
                    ks.samplePaths[static_cast<size_t>(i)] = fSamplePaths[static_cast<size_t>(i)];
                    ks.padNames[static_cast<size_t>(i)] = fPadNames[static_cast<size_t>(i)];
                }
            }
            const std::string json = gridlet::StateSerializer::serialize(ks);
            return String(json.c_str());
        }
        return String("");
    }

    void sampleRateChanged(double newSampleRate) override {
        const float sr = (newSampleRate > 1.0) ? static_cast<float>(newSampleRate) : 44100.0f;
        for (auto& pad : fPads) {
            pad.setSampleRate(sr);
        }
    }

    void deactivate() override {
        for (auto& pad : fPads) {
            pad.panicStop();
        }
    }

    // Real-time audio callback: ZERO allocations, ZERO locks, ZERO disk I/O.
    void run(const float**, float** outputs, uint32_t frames,
             const MidiEvent* midiEvents, uint32_t midiEventCount) override {
        if (!outputs || frames == 0) return;

        // Clear all 8 stereo output buses (16 channels)
        for (int ch = 0; ch < gridlet::kNumOutputBuses * 2; ++ch) {
            if (outputs[ch]) {
                std::memset(outputs[ch], 0, frames * sizeof(float));
            }
        }

        // Wait-free sync of newly loaded samples
        for (int i = 0; i < gridlet::kNumPads; ++i) {
            fPads[static_cast<size_t>(i)].syncPendingSample();
        }

        // Handle UI audition trigger
        if (fPendingAudition.exchange(false, std::memory_order_acquire)) {
            const int sel = std::clamp(fSelectedPad.load(std::memory_order_relaxed), 0, gridlet::kNumPads - 1);
            const gridlet::PadParams& sp = fPads[static_cast<size_t>(sel)].getParams();
            if (fSliceMode.load(std::memory_order_relaxed) && sp.mode == gridlet::PlayMode::Slice && sp.numSlices > 0) {
                const float s0 = std::clamp(sp.sliceMarkers[0], sp.startNorm, sp.endNorm);
                const float e0 = (sp.slicePlayback == gridlet::SlicePlayback::Thru)
                    ? 1.0f
                    : std::clamp((sp.numSlices > 1) ? sp.sliceMarkers[1] : sp.endNorm, s0, sp.endNorm);
                triggerPad(sel, 36, 0.95f, 0.0f, s0, e0);
            } else {
                triggerPad(sel, static_cast<uint8_t>(sp.midiNote), 0.95f, 0.0f);
            }
        }

        const bool anySolo = computeAnySolo();
        const float masterGain = std::pow(10.0f, std::clamp(fMasterGainDb.load(std::memory_order_relaxed), -48.0f, 12.0f) * 0.05f);

        uint32_t midiIdx = 0;
        for (uint32_t f = 0; f < frames; ++f) {
            while (midiIdx < midiEventCount && midiEvents[midiIdx].frame <= f) {
                handleMidiEvent(midiEvents[midiIdx]);
                ++midiIdx;
            }

            float busL[gridlet::kNumOutputBuses]{};
            float busR[gridlet::kNumOutputBuses]{};

            for (int i = 0; i < gridlet::kNumPads; ++i) {
                const gridlet::PadParams& p = fPads[static_cast<size_t>(i)].getParams();
                const bool audible = !p.mute && (!anySolo || p.solo);
                const int bus = std::clamp(p.outBus, 0, gridlet::kNumOutputBuses - 1);
                fPads[static_cast<size_t>(i)].renderFrame(busL[bus], busR[bus], audible);
            }

            for (int b = 0; b < gridlet::kNumOutputBuses; ++b) {
                float* outL = outputs[b * 2];
                float* outR = outputs[b * 2 + 1];
                const float l = busL[b] * masterGain;
                const float r = busR[b] * masterGain;
                if (outL) outL[f] = std::isfinite(l) ? l : 0.0f;
                if (outR) outR[f] = std::isfinite(r) ? r : 0.0f;
            }
        }

        for (int i = 0; i < gridlet::kNumPads; ++i) {
            fPads[static_cast<size_t>(i)].decayLed(frames);
        }
    }

private:
    struct LoadRequest {
        int padIndex = 0;
        std::string path;
    };

    void startLoaderThread() {
        fLoaderRunning.store(true, std::memory_order_relaxed);
        fLoaderThread = std::thread([this]() { loaderLoop(); });
    }

    void stopLoaderThread() {
        fLoaderRunning.store(false, std::memory_order_relaxed);
        fLoaderCv.notify_all();
        if (fLoaderThread.joinable()) {
            fLoaderThread.join();
        }
    }

    void enqueueSampleLoad(int padIndex, const std::string& path) {
        if (padIndex < 0 || padIndex >= gridlet::kNumPads) return;
        {
            std::lock_guard<std::mutex> lock(fLoaderMutex);
            for (auto it = fLoadQueue.begin(); it != fLoadQueue.end();) {
                if (it->padIndex == padIndex) it = fLoadQueue.erase(it);
                else ++it;
            }
            fLoadQueue.push_back({padIndex, path});
        }
        fLoaderCv.notify_one();
    }

    void loaderLoop() {
        while (fLoaderRunning.load(std::memory_order_relaxed)) {
            LoadRequest req;
            {
                std::unique_lock<std::mutex> lock(fLoaderMutex);
                fLoaderCv.wait(lock, [this]() {
                    return !fLoaderRunning.load(std::memory_order_relaxed) || !fLoadQueue.empty();
                });
                if (!fLoaderRunning.load(std::memory_order_relaxed) && fLoadQueue.empty()) break;
                req = std::move(fLoadQueue.front());
                fLoadQueue.pop_front();
            }

            if (req.path.empty()) {
                fPads[static_cast<size_t>(req.padIndex)].publishSample(nullptr, false);
            } else {
                // Buffer-sharing cache: loading the same file for multiple pads
                // (e.g. Slice -> 16) decodes it only once and shares the buffer.
                gridlet::SampleData* sharedPtr = nullptr;
                {
                    std::lock_guard<std::mutex> lock(fLoaderMutex);
                    const auto it = fSampleCache.find(req.path);
                    if (it != fSampleCache.end()) {
                        sharedPtr = it->second.get();
                    }
                }
                if (!sharedPtr) {
                    auto loaded = gridlet::loadSampleFromFile(req.path, nullptr);
                    if (loaded) {
                        sharedPtr = loaded.get();
                        std::lock_guard<std::mutex> lock(fLoaderMutex);
                        fSampleCache.emplace(req.path, std::shared_ptr<gridlet::SampleData>(loaded.release()));
                    }
                }
                fPads[static_cast<size_t>(req.padIndex)].publishSample(sharedPtr, false);
            }

            for (auto& pad : fPads) {
                pad.drainRetiredSamples();
            }
        }
    }

    bool computeAnySolo() const noexcept {
        for (int i = 0; i < gridlet::kNumPads; ++i) {
            if (fPads[static_cast<size_t>(i)].getParams().solo) return true;
        }
        return false;
    }

    void triggerPad(int padIdx, uint8_t midiNote, float velocity, float pitchOffsetSemitones,
                    float sliceStartNorm = -1.0f, float sliceEndNorm = -1.0f) noexcept {
        if (padIdx < 0 || padIdx >= gridlet::kNumPads) return;
        for (int other = 0; other < gridlet::kNumPads; ++other) {
            if (fChoke.shouldChoke(padIdx, other)) {
                fPads[static_cast<size_t>(other)].chokeAll();
            }
        }
        fPads[static_cast<size_t>(padIdx)].trigger(midiNote, velocity, pitchOffsetSemitones,
                                                   sliceStartNorm, sliceEndNorm);
    }

    void handleMidiEvent(const MidiEvent& ev) noexcept {
        if (ev.size < 3) return;
        const uint8_t status = ev.data[0] & 0xF0;
        const uint8_t note = ev.data[1] & 0x7F;
        const uint8_t vel = ev.data[2] & 0x7F;

        const bool isNoteOn = (status == 0x90 && vel > 0);
        const bool isNoteOff = (status == 0x80) || (status == 0x90 && vel == 0);

        if (isNoteOn) {
            const float normVel = static_cast<float>(vel) / 127.0f;

            // Exclusive Slice main mode: C1..D#2 (36..36+numSlices-1) play the
            // corresponding slice of the selected pad within [startNorm, endNorm].
            const int selPad = std::clamp(fSelectedPad.load(std::memory_order_relaxed), 0, gridlet::kNumPads - 1);
            const gridlet::PadParams& selParams = fPads[static_cast<size_t>(selPad)].getParams();
            const int numSlices = std::clamp(selParams.numSlices, 1, gridlet::kMaxSlices);
            const bool sliceMode = fSliceMode.load(std::memory_order_relaxed);
            if (sliceMode && selParams.mode == gridlet::PlayMode::Slice &&
                note >= 36 && static_cast<int>(note) < 36 + numSlices) {
                const int sliceIdx = static_cast<int>(note) - 36;
                const float startNorm = std::clamp(selParams.sliceMarkers[static_cast<size_t>(sliceIdx)],
                                                   selParams.startNorm, selParams.endNorm);
                const float endNorm = (selParams.slicePlayback == gridlet::SlicePlayback::Thru)
                    ? 1.0f
                    : std::clamp((sliceIdx + 1 >= numSlices)
                                     ? selParams.endNorm
                                     : selParams.sliceMarkers[static_cast<size_t>(sliceIdx + 1)],
                                 startNorm, selParams.endNorm);
                triggerPad(selPad, note, normVel, 0.0f, startNorm, endNorm);
                return;
            }

            if (!sliceMode && fPolyMode.load(std::memory_order_relaxed)) {
                const int sel = std::clamp(fSelectedPad.load(std::memory_order_relaxed), 0, gridlet::kNumPads - 1);
                const int root = fPads[static_cast<size_t>(sel)].getParams().rootNote;
                const float semitoneOffset = static_cast<float>(static_cast<int>(note) - root);
                triggerPad(sel, note, normVel, semitoneOffset);
            } else {
                for (int i = 0; i < gridlet::kNumPads; ++i) {
                    if (fPads[static_cast<size_t>(i)].getParams().midiNote == static_cast<int>(note)) {
                        triggerPad(i, note, normVel, 0.0f);
                    }
                }
            }
        } else if (isNoteOff) {
            const int sel = std::clamp(fSelectedPad.load(std::memory_order_relaxed), 0, gridlet::kNumPads - 1);
            const gridlet::PadParams& selParams = fPads[static_cast<size_t>(sel)].getParams();
            const int numSlices = std::clamp(selParams.numSlices, 1, gridlet::kMaxSlices);
            const bool sliceMode = fSliceMode.load(std::memory_order_relaxed);
            if (sliceMode && selParams.mode == gridlet::PlayMode::Slice &&
                note >= 36 && static_cast<int>(note) < 36 + numSlices) {
                fPads[static_cast<size_t>(sel)].noteOff(note);
            }
            if (!sliceMode && fPolyMode.load(std::memory_order_relaxed)) {
                fPads[static_cast<size_t>(sel)].noteOff(note);
            } else {
                for (int i = 0; i < gridlet::kNumPads; ++i) {
                    fPads[static_cast<size_t>(i)].noteOff(note);
                }
            }
        }
    }

    std::array<gridlet::PadEngine, gridlet::kNumPads> fPads{};
    gridlet::ChokeManager fChoke;

    std::atomic<int> fSelectedPad{0};
    std::atomic<int> fSelectedBank{0};
    std::atomic<bool> fPolyMode{false};
    std::atomic<bool> fSliceMode{false};
    std::atomic<bool> fAutoplay{true};
    std::atomic<bool> fShowEnvOverlay{true};
    std::atomic<float> fMasterGainDb{0.0f};
    std::atomic<uint32_t> fLastPreviewCounter{0};
    std::atomic<bool> fPendingAudition{false};

    mutable std::mutex fMetaMutex;
    std::array<std::string, gridlet::kNumPads> fSamplePaths{};
    std::array<std::string, gridlet::kNumPads> fPadNames{};

    std::thread fLoaderThread;
    std::mutex fLoaderMutex;
    std::condition_variable fLoaderCv;
    std::deque<LoadRequest> fLoadQueue;
    std::atomic<bool> fLoaderRunning{false};
    std::unordered_map<std::string, std::shared_ptr<gridlet::SampleData>> fSampleCache;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GridletPlugin)
};

Plugin* createPlugin() {
    return new GridletPlugin();
}

END_NAMESPACE_DISTRHO
