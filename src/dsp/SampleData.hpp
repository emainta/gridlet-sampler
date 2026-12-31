#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace gridlet {

struct PeakPoint {
    float minVal = 0.0f;
    float maxVal = 0.0f;
};

struct SampleData {
    std::vector<float> left;
    std::vector<float> right;
    std::vector<PeakPoint> peaks; // Downsampled waveform overview for UI
    uint32_t numFrames = 0;
    uint32_t sampleRate = 44100;
    uint32_t originalChannels = 0;
    std::string filePath;
    std::string displayName;
    uint64_t id = 0;

    bool isValid() const noexcept {
        return numFrames > 0 && !left.empty() && !right.empty();
    }

    float getDurationSeconds() const noexcept {
        return (sampleRate > 0) ? static_cast<float>(numFrames) / static_cast<float>(sampleRate) : 0.0f;
    }

    float computePeakAmplitude() const noexcept {
        float peak = 0.0f;
        for (uint32_t i = 0; i < numFrames; ++i) {
            peak = std::max(peak, std::abs(left[i]));
            peak = std::max(peak, std::abs(right[i]));
        }
        return peak;
    }

    void buildPeaks(size_t targetBins = 512) {
        peaks.clear();
        if (numFrames == 0 || targetBins == 0) {
            return;
        }
        const size_t bins = std::min(targetBins, static_cast<size_t>(numFrames));
        peaks.resize(bins);
        const double framesPerBin = static_cast<double>(numFrames) / static_cast<double>(bins);
        for (size_t b = 0; b < bins; ++b) {
            const uint32_t start = static_cast<uint32_t>(std::floor(b * framesPerBin));
            const uint32_t end = std::min(numFrames, static_cast<uint32_t>(std::ceil((b + 1) * framesPerBin)));
            float mn = 1.0f;
            float mx = -1.0f;
            for (uint32_t i = start; i < end; ++i) {
                const float mono = 0.5f * (left[i] + right[i]);
                mn = std::min(mn, mono);
                mx = std::max(mx, mono);
            }
            if (start >= end) {
                mn = mx = 0.0f;
            }
            peaks[b] = {mn, mx};
        }
    }

    static std::string extractDisplayName(const std::string& path) {
        if (path.empty()) return {};
        const size_t slash = path.find_last_of("/\\");
        std::string name = (slash == std::string::npos) ? path : path.substr(slash + 1);
        const size_t dot = name.find_last_of('.');
        if (dot != std::string::npos && dot > 0) {
            name = name.substr(0, dot);
        }
        return name;
    }

    // Create a synthetic sample (useful for unit tests and defaults)
    static std::unique_ptr<SampleData> createFromInterleaved(
        const float* data, uint32_t frames, uint32_t channels, uint32_t sr,
        const std::string& path = "", uint64_t sampleId = 1) {
        if (!data || frames == 0 || channels == 0 || sr == 0) {
            return nullptr;
        }
        auto s = std::make_unique<SampleData>();
        s->numFrames = frames;
        s->sampleRate = sr;
        s->originalChannels = channels;
        s->filePath = path;
        s->displayName = extractDisplayName(path);
        s->id = sampleId;
        s->left.resize(frames);
        s->right.resize(frames);
        for (uint32_t i = 0; i < frames; ++i) {
            const float l = data[static_cast<size_t>(i) * channels];
            const float r = (channels >= 2) ? data[static_cast<size_t>(i) * channels + 1] : l;
            s->left[i] = std::isfinite(l) ? l : 0.0f;
            s->right[i] = std::isfinite(r) ? r : 0.0f;
        }
        s->buildPeaks(512);
        return s;
    }
};

// Loads a WAV or FLAC file using dr_libs. Returns nullptr on missing/corrupt/unsupported files.
// Never throws.
std::unique_ptr<SampleData> loadSampleFromFile(const std::string& path, std::string* errorOut = nullptr) noexcept;

} // namespace gridlet
