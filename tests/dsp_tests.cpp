#include "AutoSlicer.hpp"
#include "ChokeManager.hpp"
#include "Envelope.hpp"
#include "Filter.hpp"
#include "KitArchive.hpp"
#include "PadEngine.hpp"
#include "PitchDetector.hpp"
#include "SampleData.hpp"
#include "SliceDetector.hpp"
#include "StateSerializer.hpp"
#include "Voice.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

using namespace gridlet;

static int gFailures = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::cerr << "[FAIL] " << (msg) << " (" << __FILE__ << ":"         \
                      << __LINE__ << ")\n";                                    \
            ++gFailures;                                                       \
        }                                                                      \
    } while (0)

static void testEnvelope() {
    Envelope env;
    env.setSampleRate(48000.0f);
    env.setADSR(0.01f, 0.02f, 0.5f, 0.01f);

    CHECK(!env.isActive(), "Envelope starts idle");
    env.noteOn();
    CHECK(env.isActive(), "Envelope active after noteOn");

    float maxVal = 0.0f;
    for (int i = 0; i < 600; ++i) maxVal = std::max(maxVal, env.process());
    CHECK(maxVal >= 0.99f, "Envelope reaches peak 1.0 during attack");

    for (int i = 0; i < 2000; ++i) env.process();
    CHECK(std::abs(env.getLevel() - 0.5f) < 0.02f, "Envelope settles at sustain 0.5");

    env.noteOff();
    for (int i = 0; i < 1000; ++i) env.process();
    CHECK(!env.isActive(), "Envelope returns to idle after release");

    env.noteOn();
    for (int i = 0; i < 500; ++i) env.process();
    env.choke();
    for (int i = 0; i < 400; ++i) env.process();
    CHECK(!env.isActive(), "Envelope fades out cleanly on choke");
}

static void testFilter() {
    Filter flt;
    flt.setSampleRate(48000.0f);
    flt.setParams(FilterMode::LowPass, 500.0f, 0.3f);

    float peakIn = 0.0f, peakOut = 0.0f;
    constexpr float kTwoPi = 6.28318530718f;
    for (int i = 0; i < 2000; ++i) {
        const float x = std::sin(kTwoPi * 10000.0f * i / 48000.0f);
        float l = x, r = x;
        flt.processStereo(l, r);
        if (i > 500) {
            peakIn = std::max(peakIn, std::abs(x));
            peakOut = std::max(peakOut, std::abs(l));
        }
    }
    CHECK(std::isfinite(peakOut), "Filter output is finite");
    CHECK(peakOut < peakIn * 0.1f, "LP filter strongly attenuates 10kHz at 500Hz cutoff");

    flt.reset();
    flt.setParams(FilterMode::HighPass, 500.0f, 0.1f);
    float dcOut = 1.0f;
    for (int i = 0; i < 4000; ++i) {
        float l = 1.0f, r = 1.0f;
        flt.processStereo(l, r);
        dcOut = l;
    }
    CHECK(std::abs(dcOut) < 0.05f, "HP filter attenuates DC");
}

static void testChokeManager() {
    ChokeManager cm;
    cm.reset();
    cm.setPadGroup(0, 1);
    cm.setPadGroup(1, 1);
    cm.setPadGroup(32, 1); // Across banks!
    cm.setPadGroup(2, 2);
    cm.setPadGroup(3, 0);

    CHECK(cm.shouldChoke(0, 1), "Same choke group chokes target pad");
    CHECK(cm.shouldChoke(0, 32), "Choke works across banks");
    CHECK(!cm.shouldChoke(0, 0), "Pad does not choke itself via ChokeManager");
    CHECK(!cm.shouldChoke(0, 2), "Different choke groups do not choke");
    CHECK(!cm.shouldChoke(3, 0), "Group 0 never chokes");
}

static void testMultiPlayheadsAndMono() {
    PadEngine pad;
    pad.setSampleRate(44100.0f);
    pad.getParams().mode = PlayMode::Classic;
    pad.getParams().mono = false;

    std::vector<float> buf(44100, 0.5f);
    auto s = SampleData::createFromInterleaved(buf.data(), 22050, 2, 44100, "pad.wav", 1);
    pad.publishSample(s.release());
    pad.syncPendingSample();

    pad.trigger(60, 1.0f, 0.0f);
    for (int i = 0; i < 2000; ++i) {
        float l = 0, r = 0;
        pad.renderFrame(l, r, true);
    }
    pad.trigger(64, 1.0f, 4.0f);
    for (int i = 0; i < 500; ++i) {
        float l = 0, r = 0;
        pad.renderFrame(l, r, true);
    }

    int activePlayheads = 0;
    for (int v = 0; v < kVoicesPerPad; ++v) {
        if (pad.getVoicePlayheadNorm(v) >= 0.0f) ++activePlayheads;
    }
    CHECK(activePlayheads == 2, "Two simultaneous playhead cursors exposed in Classic mode");
}

static void testAutoSlicer() {
    auto grid = AutoSlicer::sliceByGrid(8, 0.0f, 1.0f);
    CHECK(grid.size() == 8, "Grid slicer returns 8 slices");
    CHECK(std::abs(grid[0].startNorm - 0.0f) < 1e-4f, "First grid slice starts at 0");
    CHECK(std::abs(grid[7].endNorm - 1.0f) < 1e-4f, "Last grid slice ends at 1");

    // Create 4 clear percussive transients spaced 0.25s apart at 44100 Hz
    constexpr uint32_t kSr = 44100;
    std::vector<float> loop(kSr, 0.0f);
    for (int hit = 0; hit < 4; ++hit) {
        const uint32_t base = static_cast<uint32_t>(hit * (kSr / 4));
        for (uint32_t i = 0; i < 2000 && base + i < kSr; ++i) {
            loop[base + i] = std::exp(-static_cast<float>(i) / 400.0f);
        }
    }
    auto sample = SampleData::createFromInterleaved(loop.data(), kSr, 1, kSr, "loop.wav", 1);
    auto trans = AutoSlicer::sliceByTransients(*sample, 0.6f, 16, 0.0f, 1.0f);
    CHECK(trans.size() >= 3 && trans.size() <= 5, "Transient slicer detects percussive hits");
    CHECK(sample->computePeakAmplitude() > 0.9f, "computePeakAmplitude detects peak");
}

static void testResamplingAndReverse() {
    constexpr uint32_t kLen = 4410;
    std::vector<float> ramp(kLen);
    for (uint32_t i = 0; i < kLen; ++i) {
        ramp[i] = static_cast<float>(i) / static_cast<float>(kLen - 1);
    }
    auto sample = SampleData::createFromInterleaved(ramp.data(), kLen, 1, 44100, "test_ramp.wav", 1);
    CHECK(sample != nullptr && sample->isValid(), "Synthetic mono sample created");

    Voice v;
    v.setHostSampleRate(88200.0f);
    PadParams p;
    p.mode = PlayMode::OneShot;
    p.reverse = false;
    v.trigger(sample.get(), p, 36, 1.0f, 0.0f, 1);

    int framesRendered = 0;
    float firstOut = 0.0f, midOut = 0.0f;
    for (int i = 0; i < 20000 && v.isActive(); ++i) {
        float l = 0.0f, r = 0.0f;
        v.renderFrame(p, l, r);
        if (i == 100) firstOut = l;
        if (i == 4000) midOut = l;
        ++framesRendered;
    }
    CHECK(framesRendered > 8000 && framesRendered < 9200, "Resampling 44.1k -> 88.2k doubles frame count");
    CHECK(midOut > firstOut, "Forward ramp rises in amplitude");

    p.reverse = true;
    v.trigger(sample.get(), p, 36, 1.0f, 0.0f, 2);
    float revFirst = 0.0f, revMid = 0.0f;
    for (int i = 0; i < 20000 && v.isActive(); ++i) {
        float l = 0.0f, r = 0.0f;
        v.renderFrame(p, l, r);
        if (i == 100) revFirst = l;
        if (i == 4000) revMid = l;
    }
    CHECK(revMid < revFirst, "Reverse ramp falls in amplitude");
}

static void testCorruptAndMissingFiles() {
    std::string err;
    CHECK(loadSampleFromFile("", &err) == nullptr, "Empty path returns nullptr safely");
    CHECK(loadSampleFromFile("Z:/does/not/exist/missing.wav", &err) == nullptr, "Missing WAV returns nullptr safely");

    const char* badPath = "gridlet_corrupt_test.wav";
    {
        std::ofstream f(badPath, std::ios::binary);
        f << "NOT_A_VALID_WAV_HEADER_1234567890";
    }
    CHECK(loadSampleFromFile(badPath, &err) == nullptr, "Corrupt WAV returns nullptr without crash");
    std::remove(badPath);

    // Corrupt MP3/OGG/AIFF regression
    CHECK(loadSampleFromFile("Z:/does/not/exist/missing.mp3", &err) == nullptr, "Missing MP3 returns nullptr safely");
    CHECK(loadSampleFromFile("Z:/does/not/exist/missing.ogg", &err) == nullptr, "Missing OGG returns nullptr safely");
    CHECK(loadSampleFromFile("Z:/does/not/exist/missing.aiff", &err) == nullptr, "Missing AIFF returns nullptr safely");

    // Minimal valid 16-bit mono big-endian AIFF round-trip test
    const char* aiffPath = "gridlet_test_tone.aiff";
    {
        const uint32_t frames = 64;
        const uint32_t ssndSize = 8 + frames * 2;
        const uint32_t formSize = 4 + (8 + 18) + (8 + ssndSize);
        auto wBE32 = [](std::ofstream& o, uint32_t v) {
            char b[4] = {char((v>>24)&0xFF), char((v>>16)&0xFF), char((v>>8)&0xFF), char(v&0xFF)};
            o.write(b, 4);
        };
        auto wBE16 = [](std::ofstream& o, uint16_t v) {
            char b[2] = {char((v>>8)&0xFF), char(v&0xFF)};
            o.write(b, 2);
        };
        std::ofstream f(aiffPath, std::ios::binary);
        f.write("FORM", 4); wBE32(f, formSize); f.write("AIFF", 4);
        f.write("COMM", 4); wBE32(f, 18);
        wBE16(f, 1); wBE32(f, frames); wBE16(f, 16);
        const char sr44100[10] = {0x40, 0x0E, char(0xAC), 0x44, 0, 0, 0, 0, 0, 0};
        f.write(sr44100, 10);
        f.write("SSND", 4); wBE32(f, ssndSize); wBE32(f, 0); wBE32(f, 0);
        for (uint32_t i = 0; i < frames; ++i) wBE16(f, 16384);
    }
    auto aiffSample = loadSampleFromFile(aiffPath, &err);
    CHECK(aiffSample != nullptr && aiffSample->isValid(), "Valid AIFF decodes cleanly");
    CHECK(aiffSample && aiffSample->sampleRate == 44100 && aiffSample->numFrames == 64, "AIFF header parsed accurately");
    std::remove(aiffPath);
}

static void testStateSerializationAndZip() {
    KitState src;
    src.selectedPad = 19; // Bank B pad 4
    src.selectedBank = 1;
    src.polyMode = true;
    src.autoplay = false;
    src.showEnvOverlay = true;
    src.masterGainDb = -3.5f;
    src.pads[0].mode = PlayMode::Classic;
    src.pads[0].loopEnabled = true;
    src.pads[0].reverse = true;
    src.pads[0].mono = true;
    src.pads[0].colorIndex = 2;
    src.pads[0].outBus = 3;
    src.pads[0].chokeGroup = 5;
    src.pads[0].velSensitivity = 0.65f;
    src.pads[0].fadeInMs = 12.5f;
    src.pads[0].fadeOutMs = 25.0f;
    src.pads[0].rootNote = 48;
    src.padNames[0] = "Fat Kick";

    // Create a dummy file to archive into ZIP
    const std::string tmpSample = "gridlet_tmp_sample.wav";
    {
        std::ofstream f(tmpSample, std::ios::binary);
        f << "RIFF_DUMMY_SAMPLE_DATA_12345";
    }
    src.samplePaths[0] = tmpSample;

    const std::string json = StateSerializer::serialize(src);
    KitState dst;
    CHECK(StateSerializer::deserialize(json, dst), "v2 JSON deserializes cleanly");
    CHECK(dst.selectedPad == 19, "selectedPad round-trips");
    CHECK(dst.selectedBank == 1, "selectedBank round-trips");
    CHECK(dst.polyMode == true, "polyMode round-trips");
    CHECK(dst.autoplay == false, "autoplay round-trips");
    CHECK(dst.pads[0].mono == true, "mono round-trips");
    CHECK(dst.pads[0].colorIndex == 2, "colorIndex round-trips");
    CHECK(dst.pads[0].outBus == 3, "outBus round-trips");
    CHECK(dst.pads[0].chokeGroup == 5, "chokeGroup round-trips");
    CHECK(dst.pads[0].rootNote == 48, "rootNote round-trips");
    CHECK(dst.padNames[0] == "Fat Kick", "custom pad name round-trips");

    // ZIP round-trip test
    const std::string zipPath = "gridlet_test_kit.zip";
    const std::string extractDir = "gridlet_test_kit_extracted";
    CHECK(KitArchive::saveKitZip(zipPath, src), "saveKitZip succeeds");
    KitState loadedZip;
    CHECK(KitArchive::loadKitZip(zipPath, loadedZip, extractDir), "loadKitZip succeeds");
    CHECK(loadedZip.padNames[0] == "Fat Kick", "ZIP preserves custom pad name");
    CHECK(std::filesystem::exists(loadedZip.samplePaths[0]), "ZIP extracts sample file");

    std::error_code ec;
    std::filesystem::remove(tmpSample, ec);
    std::filesystem::remove(zipPath, ec);
    std::filesystem::remove_all(extractDir, ec);

    // Corrupt/empty JSON regression
    KitState bad;
    CHECK(!StateSerializer::deserialize("", bad), "Empty JSON rejected gracefully");
    CHECK(!StateSerializer::deserialize("{truncated", bad), "Truncated JSON rejected gracefully");
}

static void testSliceDetector() {
    constexpr uint32_t kSr = 44100;
    std::vector<float> loop(kSr, 0.0f);
    for (int hit = 0; hit < 4; ++hit) {
        const uint32_t base = static_cast<uint32_t>(hit * (kSr / 4));
        for (uint32_t i = 0; i < 2000 && base + i < kSr; ++i) {
            loop[base + i] = std::exp(-static_cast<float>(i) / 400.0f);
        }
    }
    auto sample = SampleData::createFromInterleaved(loop.data(), kSr, 1, kSr, "loop4.wav", 1);
    const SliceResult r = SliceDetector::detectTransients(*sample, 0.6f, 16, 0.0f);
    CHECK(r.numSlices == 4, "Transient detector finds the 4 main impulses");
    const float expected[4] = {0.0f, 0.25f, 0.5f, 0.75f};
    for (int i = 0; i < std::min(r.numSlices, 4); ++i) {
        CHECK(std::abs(r.markers[static_cast<size_t>(i)] - expected[i]) < 0.03f,
              "Detected marker aligns with impulse position");
    }
    CHECK(r.thresholdAmp > 0.0f && r.thresholdAmp <= 1.0f,
          "Post-gain visual threshold amplitude is valid");
    for (int i = 1; i < r.numSlices; ++i) {
        const float secGap = (r.markers[static_cast<size_t>(i)] - r.markers[static_cast<size_t>(i - 1)])
                             * sample->getDurationSeconds();
        CHECK(secGap >= 0.039f, "Refractory period >= 40 ms between cuts");
    }

    // Power-of-two clamping
    CHECK(SliceDetector::clampPowerOfTwo(1) == 2, "clampPowerOfTwo(1) == 2");
    CHECK(SliceDetector::clampPowerOfTwo(3) == 2, "clampPowerOfTwo(3) == 2");
    CHECK(SliceDetector::clampPowerOfTwo(5) == 4, "clampPowerOfTwo(5) == 4");
    CHECK(SliceDetector::clampPowerOfTwo(9) == 8, "clampPowerOfTwo(9) == 8");
    CHECK(SliceDetector::clampPowerOfTwo(100) == 16, "clampPowerOfTwo(100) == 16");

    // Post-gain analysis: quiet sample becomes detectable after +12 dB gain
    std::vector<float> quiet(kSr, 0.0f);
    for (int hit = 0; hit < 4; ++hit) {
        const uint32_t base = static_cast<uint32_t>(hit * (kSr / 4));
        for (uint32_t i = 0; i < 2000 && base + i < kSr; ++i) {
            quiet[base + i] = 0.03f * std::exp(-static_cast<float>(i) / 400.0f);
        }
    }
    auto quietSample = SampleData::createFromInterleaved(quiet.data(), kSr, 1, kSr, "quiet.wav", 2);
    const SliceResult dry = SliceDetector::detectTransients(*quietSample, 0.6f, 16, 0.0f);
    const SliceResult boosted = SliceDetector::detectTransients(*quietSample, 0.6f, 16, 12.0f);
    CHECK(boosted.numSlices > dry.numSlices, "Post-gain boost increases detected transients");

    const SliceResult regions = SliceDetector::detectRegions(8);
    CHECK(regions.numSlices == 8, "Regions detector returns 8 equal slices");
    CHECK(std::abs(regions.markers[4] - 0.5f) < 1e-5f, "Regions are evenly spaced");
}

static void testSanitizeMarkers() {
    std::array<float, kMaxSlices> m{};
    m[0] = 0.6f; m[1] = -0.2f; m[2] = 0.3f; m[3] = 0.3f; m[4] = 2.0f;
    int count = 5;
    SliceDetector::sanitizeMarkers(m, count);
    CHECK(count >= 1 && count <= kMaxSlices, "Marker count clamped");
    CHECK(std::abs(m[0]) < 1e-6f, "First marker anchored at 0.0");
    for (int i = 0; i < count; ++i) {
        CHECK(m[static_cast<size_t>(i)] >= 0.0f && m[static_cast<size_t>(i)] <= 1.0f,
              "Marker within [0, 1]");
        if (i > 0) CHECK(m[static_cast<size_t>(i)] > m[static_cast<size_t>(i - 1)],
                         "Markers strictly ascending");
    }

    std::array<float, kMaxSlices> many{};
    for (int i = 0; i < kMaxSlices; ++i) many[static_cast<size_t>(i)] = 0.02f * static_cast<float>(i);
    int big = 32;
    SliceDetector::sanitizeMarkers(many, big);
    CHECK(big == kMaxSlices, "Marker count capped at 16");
}

static void testSlicePlaybackModes() {
    constexpr uint32_t kSr = 44100;
    std::vector<float> tone(kSr, 0.5f);
    auto sample = SampleData::createFromInterleaved(tone.data(), kSr, 1, kSr, "tone.wav", 3);

    PadParams p;
    p.mode = PlayMode::Slice;
    p.slicePlayback = SlicePlayback::Mono;
    p.sliceGateMode = false;
    p.numSlices = 4;
    p.sliceMarkers = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
    p.sliceFadeInMs = 2.0f;
    p.sliceFadeOutMs = 5.0f;

    PadEngine pad;
    pad.setSampleRate(static_cast<float>(kSr));
    pad.getParams() = p;
    pad.publishSample(sample.get(), false); // shared buffer owned by caller
    pad.syncPendingSample();

    pad.trigger(37, 1.0f, 0.0f, 0.25f, 0.50f); // slice 2
    for (int i = 0; i < 1000; ++i) { float l, r; pad.renderFrame(l, r, true); }
    CHECK(pad.getActiveVoiceCount() == 1, "Slice/Mono has 1 active voice");

    pad.trigger(38, 1.0f, 0.0f, 0.50f, 0.75f); // slice 3 chokes previous
    for (int i = 0; i < 1000; ++i) { float l, r; pad.renderFrame(l, r, true); }
    CHECK(pad.getActiveVoiceCount() == 1, "New trigger in Slice/Mono chokes previous slice voice");

    pad.panicStop();
    pad.getParams().slicePlayback = SlicePlayback::Poly;
    pad.trigger(37, 1.0f, 0.0f, 0.25f, 0.50f);
    for (int i = 0; i < 1000; ++i) { float l, r; pad.renderFrame(l, r, true); }
    pad.trigger(38, 1.0f, 0.0f, 0.50f, 0.75f);
    for (int i = 0; i < 1000; ++i) { float l, r; pad.renderFrame(l, r, true); }
    CHECK(pad.getActiveVoiceCount() == 2, "Slice/Poly keeps both slice voices active");

    pad.panicStop();
    pad.getParams().slicePlayback = SlicePlayback::Thru;
    pad.getParams().sliceGateMode = true;
    pad.trigger(37, 1.0f, 0.0f, 0.25f, 1.0f); // Thru: plays to end of sample
    for (int i = 0; i < 25000; ++i) { float l, r; pad.renderFrame(l, r, true); }
    CHECK(pad.getActiveVoiceCount() == 1, "Slice/Thru continues past sliceMarkers[i+1]");

    pad.noteOff(37);
    for (int i = 0; i < 5000; ++i) { float l, r; pad.renderFrame(l, r, true); }
    CHECK(pad.getActiveVoiceCount() == 0, "Slice/Gate noteOff releases the voice");
}

static void testOneShotEnvelope() {
    constexpr uint32_t kSr = 44100;
    std::vector<float> tone(static_cast<size_t>(kSr / 5), 0.5f); // 200 ms
    auto sample = SampleData::createFromInterleaved(tone.data(), static_cast<uint32_t>(tone.size()), 1, kSr, "short.wav", 4);

    PadParams slow;
    slow.mode = PlayMode::OneShot;
    slow.attackSec = 0.05f; // 50 ms
    slow.decaySec = 0.01f;
    slow.sustain = 1.0f;
    slow.releaseSec = 0.01f;

    Voice v;
    v.setHostSampleRate(static_cast<float>(kSr));
    v.trigger(sample.get(), slow, 36, 1.0f, 0.0f, 1);
    float slowFirst = 0.0f;
    for (int i = 0; i < 100; ++i) {
        float l = 0.0f, r = 0.0f;
        v.renderFrame(slow, l, r);
        if (i == 50) slowFirst = l;
    }
    // One-Shot ignores noteOff
    v.noteOff(36);
    CHECK(v.isActive(), "One-Shot ignores noteOff");
    for (int i = 0; i < 500; ++i) {
        float l = 0.0f, r = 0.0f;
        v.renderFrame(slow, l, r);
    }
    CHECK(v.isActive(), "One-Shot still active past noteOff");

    PadParams fast = slow;
    fast.attackSec = 0.0005f;
    v.trigger(sample.get(), fast, 36, 1.0f, 0.0f, 2);
    float fastFirst = 0.0f;
    for (int i = 0; i < 100; ++i) {
        float l = 0.0f, r = 0.0f;
        v.renderFrame(fast, l, r);
        if (i == 50) fastFirst = l;
    }
    CHECK(fastFirst > slowFirst * 3.0f, "One-Shot ADSR Attack actually shapes the first samples");
}

static void testSliceStateV3AndBackwardCompat() {
    KitState src;
    src.pads[0].mode = PlayMode::Slice;
    src.pads[0].sliceBy = SliceBy::Manual;
    src.pads[0].slicePlayback = SlicePlayback::Thru;
    src.pads[0].sliceGateMode = true;
    src.pads[0].sliceSensitivity = 0.72f;
    src.pads[0].sliceMaxSlices = 4;
    src.pads[0].sliceRegions = 16;
    src.pads[0].sliceThresholdAmp = 0.123f;
    src.pads[0].sliceFadeInMs = 3.5f;
    src.pads[0].sliceFadeOutMs = 7.5f;
    src.pads[0].sliceMarkers = {0.0f, 0.2f, 0.4f, 0.7f};
    src.pads[0].numSlices = 4;

    const std::string json = StateSerializer::serialize(src);
    CHECK(json.find("\"version\":3") != std::string::npos, "State serialized as JSON v3");
    KitState dst;
    CHECK(StateSerializer::deserialize(json, dst), "v3 JSON deserializes cleanly");
    const PadParams& d = dst.pads[0];
    CHECK(d.mode == PlayMode::Slice, "Slice mode round-trips");
    CHECK(d.sliceBy == SliceBy::Manual, "sliceBy round-trips");
    CHECK(d.slicePlayback == SlicePlayback::Thru, "slicePlayback round-trips");
    CHECK(d.sliceGateMode == true, "sliceGateMode round-trips");
    CHECK(std::abs(d.sliceSensitivity - 0.72f) < 1e-4f, "sliceSensitivity round-trips");
    CHECK(d.sliceMaxSlices == 4, "sliceMaxSlices round-trips");
    CHECK(d.sliceRegions == 16, "sliceRegions round-trips");
    CHECK(std::abs(d.sliceFadeInMs - 3.5f) < 1e-4f, "sliceFadeInMs round-trips");
    CHECK(std::abs(d.sliceFadeOutMs - 7.5f) < 1e-4f, "sliceFadeOutMs round-trips");
    CHECK(d.numSlices == 4, "numSlices round-trips");
    CHECK(std::abs(d.sliceMarkers[3] - 0.7f) < 1e-4f, "sliceMarkers round-trip");

    // v2 state without any slice fields must load with safe defaults
    const std::string minimal = "{\"version\":2,\"selectedPad\":0,\"pads\":[{\"mode\":1,\"gain\":-2.0}]}";
    KitState legacyState;
    CHECK(StateSerializer::deserialize(minimal, legacyState), "Legacy v2 JSON without slice fields deserializes");
    CHECK(legacyState.pads[0].mode == PlayMode::OneShot, "Legacy mode=1 maps to OneShot");
    CHECK(legacyState.pads[0].sliceBy == SliceBy::Transient, "Legacy sliceBy defaults to Transient");
    CHECK(legacyState.pads[0].numSlices == 1, "Legacy numSlices defaults to 1");
    CHECK(legacyState.pads[0].mode != PlayMode::Slice, "Legacy pad is not in Slice mode");
}

static void testSliceDetectorRangeAndPitch() {
    constexpr uint32_t kSr = 44100;
    std::vector<float> loop(kSr, 0.0f);
    for (int hit = 0; hit < 4; ++hit) {
        const uint32_t base = static_cast<uint32_t>(hit * (kSr / 4));
        for (uint32_t i = 0; i < 2000 && base + i < kSr; ++i) {
            loop[base + i] = std::exp(-static_cast<float>(i) / 400.0f);
        }
    }
    auto sample = SampleData::createFromInterleaved(loop.data(), kSr, 1, kSr, "loop4.wav", 1);

    // Slicing restricted to [0.25, 0.75] must anchor at 0.25 and never exceed 0.75
    const SliceResult ranged = SliceDetector::detectTransients(*sample, 0.6f, 16, 0.0f, 0.25f, 0.75f);
    CHECK(std::abs(ranged.markers[0] - 0.25f) < 1e-5f, "Ranged transients anchor marker 1 at startNorm");
    CHECK(ranged.numSlices >= 2, "Ranged transients find impulses inside [S, E]");
    for (int i = 0; i < ranged.numSlices; ++i) {
        const float m = ranged.markers[static_cast<size_t>(i)];
        CHECK(m >= 0.25f - 1e-5f && m <= 0.75f + 1e-5f, "Ranged markers stay inside [S, E]");
    }

    const SliceResult grid = SliceDetector::detectRegions(8, 0.25f, 0.75f);
    CHECK(grid.numSlices == 8, "Ranged grid returns 8 slices");
    CHECK(std::abs(grid.markers[0] - 0.25f) < 1e-5f, "Ranged grid starts at startNorm");
    CHECK(std::abs(grid.markers[4] - 0.5f) < 1e-5f, "Ranged grid midpoint is 0.5");
    CHECK(grid.markers[7] < 0.75f, "Ranged grid last cut stays before endNorm");

    // Pitch detection on A3 (220 Hz, MIDI 57)
    constexpr float kFreq = 220.0f;
    std::vector<float> sine(kSr, 0.0f);
    for (uint32_t i = 0; i < kSr; ++i) {
        sine[static_cast<size_t>(i)] = 0.6f * std::sin(6.28318530718f * kFreq * static_cast<float>(i) / static_cast<float>(kSr));
    }
    auto tone = SampleData::createFromInterleaved(sine.data(), kSr, 1, kSr, "a3.wav", 1);
    const PitchResult pitch = detectFundamental(*tone, 0.0f, 1.0f);
    CHECK(pitch.valid, "Pitch detector finds a valid fundamental on a sine wave");
    CHECK(std::abs(pitch.midiNote - 57.0f) < 0.3f, "Pitch detector identifies A3 (MIDI 57)");
    CHECK(std::abs(pitch.frequency - kFreq) < 1.0f, "Pitch detector frequency accurate within 1 Hz");

    std::vector<float> silence(kSr, 0.0f);
    auto silent = SampleData::createFromInterleaved(silence.data(), kSr, 1, kSr, "silence.wav", 1);
    CHECK(!detectFundamental(*silent).valid, "Pitch detector rejects silence");

    // Exclusive main mode & custom bank mapping round-trip in JSON v3
    KitState src;
    src.sliceMode = true;
    src.pads[0].midiNote = 48;
    src.pads[1].midiNote = 55;
    src.pads[16].midiNote = 72;
    const std::string json = StateSerializer::serialize(src);
    KitState dst;
    CHECK(StateSerializer::deserialize(json, dst), "JSON with sliceMode and custom bank mapping deserializes");
    CHECK(dst.sliceMode == true, "sliceMode round-trips");
    CHECK(dst.pads[0].midiNote == 48 && dst.pads[1].midiNote == 55 && dst.pads[16].midiNote == 72,
          "Custom bank start notes and spacing round-trip");
}

int main() {
    testEnvelope();
    testFilter();
    testChokeManager();
    testMultiPlayheadsAndMono();
    testAutoSlicer();
    testSliceDetector();
    testSanitizeMarkers();
    testSlicePlaybackModes();
    testOneShotEnvelope();
    testSliceStateV3AndBackwardCompat();
    testSliceDetectorRangeAndPitch();
    testResamplingAndReverse();
    testCorruptAndMissingFiles();
    testStateSerializationAndZip();

    if (gFailures == 0) {
        std::cout << "All Gridlet Sampler v0.5 DSP tests passed.\n";
        return 0;
    }
    std::cerr << gFailures << " test(s) failed.\n";
    return 1;
}
