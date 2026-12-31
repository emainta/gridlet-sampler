#include "SampleData.hpp"

#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"

#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"

#if defined(_MSC_VER)
  #pragma warning(push)
  #pragma warning(disable: 4244 4245 4456 4457 4701)
#endif
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#if defined(_MSC_VER)
  #pragma warning(pop)
#endif

namespace gridlet {

namespace {

std::atomic<uint64_t> gNextSampleId{1};

constexpr uint64_t kMaxSupportedFrames = 48000ULL * 60ULL * 15ULL; // 15 min @ 48kHz safety cap

std::string toLowerExt(const std::string& path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string ext = path.substr(dot + 1);
    for (char& c : ext) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return ext;
}

uint16_t readBE16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint32_t readBE32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24)
         | (static_cast<uint32_t>(p[1]) << 16)
         | (static_cast<uint32_t>(p[2]) << 8)
         |  static_cast<uint32_t>(p[3]);
}

// Parse 80-bit IEEE 754 extended float (used for AIFF sample rate)
double readBE80(const uint8_t* p) noexcept {
    const int sign = (p[0] & 0x80) ? -1 : 1;
    const int exponent = ((static_cast<int>(p[0] & 0x7F) << 8) | p[1]) - 16383;
    uint64_t hiMant = 0;
    for (int i = 2; i < 6; ++i) hiMant = (hiMant << 8) | p[i];
    uint64_t loMant = 0;
    for (int i = 6; i < 10; ++i) loMant = (loMant << 8) | p[i];
    if (exponent == -16383 && hiMant == 0 && loMant == 0) return 0.0;
    double val = std::ldexp(static_cast<double>(hiMant), exponent - 31)
               + std::ldexp(static_cast<double>(loMant), exponent - 63);
    return sign * val;
}

std::unique_ptr<SampleData> loadWav(const std::string& path, std::string* errorOut) noexcept {
    drwav wav;
    if (!drwav_init_file(&wav, path.c_str(), nullptr)) {
        if (errorOut) *errorOut = "Failed to open or parse WAV file.";
        return nullptr;
    }
    if (wav.channels == 0 || wav.sampleRate == 0 || wav.totalPCMFrameCount == 0 ||
        wav.totalPCMFrameCount > kMaxSupportedFrames) {
        drwav_uninit(&wav);
        if (errorOut) *errorOut = "WAV file is empty, invalid, or too long.";
        return nullptr;
    }

    const uint32_t frames = static_cast<uint32_t>(wav.totalPCMFrameCount);
    const uint32_t channels = wav.channels;
    const uint32_t sr = wav.sampleRate;

    std::vector<float> interleaved;
    try {
        interleaved.resize(static_cast<size_t>(frames) * channels);
    } catch (...) {
        drwav_uninit(&wav);
        if (errorOut) *errorOut = "Out of memory decoding WAV file.";
        return nullptr;
    }

    const drwav_uint64 readFrames = drwav_read_pcm_frames_f32(&wav, frames, interleaved.data());
    drwav_uninit(&wav);
    if (readFrames == 0) {
        if (errorOut) *errorOut = "WAV file contains no readable audio frames.";
        return nullptr;
    }

    try {
        const uint64_t id = gNextSampleId.fetch_add(1, std::memory_order_relaxed);
        return SampleData::createFromInterleaved(
            interleaved.data(), static_cast<uint32_t>(readFrames), channels, sr, path, id);
    } catch (...) {
        if (errorOut) *errorOut = "Out of memory building WAV sample buffer.";
        return nullptr;
    }
}

std::unique_ptr<SampleData> loadFlac(const std::string& path, std::string* errorOut) noexcept {
    unsigned int channels = 0;
    unsigned int sampleRate = 0;
    drflac_uint64 totalFrames = 0;

    float* interleaved = drflac_open_file_and_read_pcm_frames_f32(
        path.c_str(), &channels, &sampleRate, &totalFrames, nullptr);
    if (!interleaved) {
        if (errorOut) *errorOut = "Failed to open or decode FLAC file.";
        return nullptr;
    }
    if (channels == 0 || sampleRate == 0 || totalFrames == 0 || totalFrames > kMaxSupportedFrames) {
        drflac_free(interleaved, nullptr);
        if (errorOut) *errorOut = "FLAC file is empty, invalid, or too long.";
        return nullptr;
    }

    std::unique_ptr<SampleData> sample;
    try {
        const uint64_t id = gNextSampleId.fetch_add(1, std::memory_order_relaxed);
        sample = SampleData::createFromInterleaved(
            interleaved, static_cast<uint32_t>(totalFrames), channels, sampleRate, path, id);
    } catch (...) {
        sample.reset();
        if (errorOut) *errorOut = "Out of memory building FLAC sample buffer.";
    }
    drflac_free(interleaved, nullptr);
    return sample;
}

std::unique_ptr<SampleData> loadMp3(const std::string& path, std::string* errorOut) noexcept {
    drmp3_config cfg{};
    drmp3_uint64 totalFrames = 0;
    float* interleaved = drmp3_open_file_and_read_pcm_frames_f32(
        path.c_str(), &cfg, &totalFrames, nullptr);
    if (!interleaved) {
        if (errorOut) *errorOut = "Failed to open or decode MP3 file.";
        return nullptr;
    }
    if (cfg.channels == 0 || cfg.sampleRate == 0 || totalFrames == 0 || totalFrames > kMaxSupportedFrames) {
        drmp3_free(interleaved, nullptr);
        if (errorOut) *errorOut = "MP3 file is empty, invalid, or too long.";
        return nullptr;
    }

    std::unique_ptr<SampleData> sample;
    try {
        const uint64_t id = gNextSampleId.fetch_add(1, std::memory_order_relaxed);
        sample = SampleData::createFromInterleaved(
            interleaved, static_cast<uint32_t>(totalFrames), cfg.channels, cfg.sampleRate, path, id);
    } catch (...) {
        sample.reset();
        if (errorOut) *errorOut = "Out of memory building MP3 sample buffer.";
    }
    drmp3_free(interleaved, nullptr);
    return sample;
}

std::unique_ptr<SampleData> loadOgg(const std::string& path, std::string* errorOut) noexcept {
    int channels = 0;
    int sampleRate = 0;
    short* pcm16 = nullptr;
    const int frames = stb_vorbis_decode_filename(path.c_str(), &channels, &sampleRate, &pcm16);
    if (frames <= 0 || !pcm16 || channels <= 0 || sampleRate <= 0 ||
        static_cast<uint64_t>(frames) > kMaxSupportedFrames) {
        if (pcm16) std::free(pcm16);
        if (errorOut) *errorOut = "Failed to open or decode OGG Vorbis file.";
        return nullptr;
    }

    std::unique_ptr<SampleData> sample;
    try {
        const size_t totalSamples = static_cast<size_t>(frames) * static_cast<size_t>(channels);
        std::vector<float> interleaved(totalSamples);
        for (size_t i = 0; i < totalSamples; ++i) {
            interleaved[i] = static_cast<float>(pcm16[i]) / 32768.0f;
        }
        const uint64_t id = gNextSampleId.fetch_add(1, std::memory_order_relaxed);
        sample = SampleData::createFromInterleaved(
            interleaved.data(), static_cast<uint32_t>(frames),
            static_cast<uint32_t>(channels), static_cast<uint32_t>(sampleRate), path, id);
    } catch (...) {
        sample.reset();
        if (errorOut) *errorOut = "Out of memory building OGG sample buffer.";
    }
    std::free(pcm16);
    return sample;
}

// Built-in big-endian PCM AIFF / AIFC decoder (8/16/24/32-bit integer)
std::unique_ptr<SampleData> loadAiff(const std::string& path, std::string* errorOut) noexcept {
    try {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f.is_open()) {
            if (errorOut) *errorOut = "Failed to open AIFF file.";
            return nullptr;
        }
        const auto fileSize = f.tellg();
        if (fileSize < 12) {
            if (errorOut) *errorOut = "AIFF file too small.";
            return nullptr;
        }
        std::vector<uint8_t> buf(static_cast<size_t>(fileSize));
        f.seekg(0, std::ios::beg);
        f.read(reinterpret_cast<char*>(buf.data()), fileSize);

        if (std::memcmp(buf.data(), "FORM", 4) != 0 ||
            (std::memcmp(buf.data() + 8, "AIFF", 4) != 0 && std::memcmp(buf.data() + 8, "AIFC", 4) != 0)) {
            if (errorOut) *errorOut = "Not a valid AIFF/AIFC container.";
            return nullptr;
        }

        uint16_t channels = 0;
        uint32_t numFrames = 0;
        uint16_t bitDepth = 0;
        uint32_t sampleRate = 0;
        const uint8_t* pcmPtr = nullptr;
        size_t pcmBytes = 0;

        size_t pos = 12;
        while (pos + 8 <= buf.size()) {
            const uint8_t* ck = buf.data() + pos;
            const uint32_t ckSize = readBE32(ck + 4);
            pos += 8;
            if (pos + ckSize > buf.size()) break;

            if (std::memcmp(ck, "COMM", 4) == 0 && ckSize >= 18) {
                channels = readBE16(buf.data() + pos);
                numFrames = readBE32(buf.data() + pos + 2);
                bitDepth = readBE16(buf.data() + pos + 6);
                const double sr = readBE80(buf.data() + pos + 8);
                if (sr > 1.0 && sr < 1e7) sampleRate = static_cast<uint32_t>(std::lround(sr));
            } else if (std::memcmp(ck, "SSND", 4) == 0 && ckSize >= 8) {
                const uint32_t offset = readBE32(buf.data() + pos);
                const size_t dataStart = pos + 8 + offset;
                if (dataStart < pos + ckSize) {
                    pcmPtr = buf.data() + dataStart;
                    pcmBytes = (pos + ckSize) - dataStart;
                }
            }

            pos += ckSize + (ckSize & 1u); // pad byte for odd chunk sizes
        }

        if (!pcmPtr || channels == 0 || numFrames == 0 || sampleRate == 0 ||
            (bitDepth != 8 && bitDepth != 16 && bitDepth != 24 && bitDepth != 32) ||
            numFrames > kMaxSupportedFrames) {
            if (errorOut) *errorOut = "Unsupported or invalid AIFF format (supports 8/16/24/32-bit PCM).";
            return nullptr;
        }

        const size_t bytesPerSample = bitDepth / 8;
        const size_t frameStride = bytesPerSample * channels;
        const uint32_t availFrames = std::min(numFrames, static_cast<uint32_t>(pcmBytes / frameStride));
        if (availFrames == 0) {
            if (errorOut) *errorOut = "AIFF file contains no readable frames.";
            return nullptr;
        }

        std::vector<float> interleaved(static_cast<size_t>(availFrames) * channels);
        for (uint32_t i = 0; i < availFrames; ++i) {
            for (uint16_t c = 0; c < channels; ++c) {
                const uint8_t* s = pcmPtr + static_cast<size_t>(i) * frameStride + c * bytesPerSample;
                float v = 0.0f;
                if (bitDepth == 8) {
                    v = static_cast<float>(static_cast<int8_t>(s[0])) / 128.0f;
                } else if (bitDepth == 16) {
                    const int16_t iv = static_cast<int16_t>(readBE16(s));
                    v = static_cast<float>(iv) / 32768.0f;
                } else if (bitDepth == 24) {
                    int32_t iv = (static_cast<int32_t>(s[0]) << 16)
                               | (static_cast<int32_t>(s[1]) << 8)
                               |  static_cast<int32_t>(s[2]);
                    if (iv & 0x800000) iv |= ~0xFFFFFF; // sign extend
                    v = static_cast<float>(iv) / 8388608.0f;
                } else {
                    const int32_t iv = static_cast<int32_t>(readBE32(s));
                    v = static_cast<float>(static_cast<double>(iv) / 2147483648.0);
                }
                interleaved[static_cast<size_t>(i) * channels + c] = v;
            }
        }

        const uint64_t id = gNextSampleId.fetch_add(1, std::memory_order_relaxed);
        return SampleData::createFromInterleaved(interleaved.data(), availFrames, channels, sampleRate, path, id);
    } catch (...) {
        if (errorOut) *errorOut = "Unexpected error decoding AIFF file.";
        return nullptr;
    }
}

} // namespace

std::unique_ptr<SampleData> loadSampleFromFile(const std::string& path, std::string* errorOut) noexcept {
    if (path.empty()) {
        if (errorOut) *errorOut = "Empty file path.";
        return nullptr;
    }

    try {
        const std::string ext = toLowerExt(path);
        if (ext == "wav" || ext == "wave")  return loadWav(path, errorOut);
        if (ext == "flac")                  return loadFlac(path, errorOut);
        if (ext == "mp3")                   return loadMp3(path, errorOut);
        if (ext == "ogg")                   return loadOgg(path, errorOut);
        if (ext == "aiff" || ext == "aif")  return loadAiff(path, errorOut);
        if (errorOut) {
            *errorOut = "Unsupported audio format (supported: .wav, .flac, .mp3, .ogg, .aiff).";
        }
        return nullptr;
    } catch (...) {
        if (errorOut) *errorOut = "Unexpected error loading sample.";
        return nullptr;
    }
}

} // namespace gridlet
