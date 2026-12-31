#pragma once

#include "ChokeManager.hpp"
#include "Voice.hpp"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <string>

namespace gridlet {

struct KitState {
    int selectedPad = 0;
    int selectedBank = 0;
    bool polyMode = false;
    bool sliceMode = false;
    bool autoplay = true;
    bool showEnvOverlay = true;
    float masterGainDb = 0.0f;
    std::array<PadParams, kNumPads> pads{};
    std::array<std::string, kNumPads> samplePaths{};
    std::array<std::string, kNumPads> padNames{};

    KitState() {
        for (int i = 0; i < kNumPads; ++i) {
            pads[static_cast<size_t>(i)].midiNote = 36 + i; // Bank A: C1..D#2, B: E2..G3, etc.
            pads[static_cast<size_t>(i)].rootNote = 60;     // C3
            pads[static_cast<size_t>(i)].outBus = 0;        // Main LR 1/2
            pads[static_cast<size_t>(i)].colorIndex = 0;
        }
    }
};

namespace StateSerializer {

inline std::string escapeJson(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"':  out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:   out += c; break;
        }
    }
    return out;
}

inline std::string serializePad(const PadParams& p, const std::string& path, const std::string& customName) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(5);
    os << "{"
       << "\"mode\":" << static_cast<int>(p.mode)
       << ",\"loop\":" << (p.loopEnabled ? 1 : 0)
       << ",\"rev\":" << (p.reverse ? 1 : 0)
       << ",\"mute\":" << (p.mute ? 1 : 0)
       << ",\"solo\":" << (p.solo ? 1 : 0)
       << ",\"mono\":" << (p.mono ? 1 : 0)
       << ",\"pFollow\":" << (p.pitchFollowsNote ? 1 : 0)
       << ",\"start\":" << p.startNorm
       << ",\"end\":" << p.endNorm
       << ",\"loopStart\":" << p.loopStartNorm
       << ",\"loopEnd\":" << p.loopEndNorm
       << ",\"coarse\":" << p.pitchCoarse
       << ",\"fine\":" << p.pitchFine
       << ",\"atk\":" << p.attackSec
       << ",\"dec\":" << p.decaySec
       << ",\"sus\":" << p.sustain
       << ",\"rel\":" << p.releaseSec
       << ",\"fadeIn\":" << p.fadeInMs
       << ",\"fadeOut\":" << p.fadeOutMs
       << ",\"fMode\":" << static_cast<int>(p.filterMode)
       << ",\"fCut\":" << p.filterCutoff
       << ",\"fRes\":" << p.filterRes
       << ",\"pan\":" << p.pan
       << ",\"gain\":" << p.gainDb
       << ",\"velSens\":" << p.velSensitivity
       << ",\"choke\":" << p.chokeGroup
       << ",\"note\":" << p.midiNote
       << ",\"root\":" << p.rootNote
       << ",\"outBus\":" << p.outBus
       << ",\"color\":" << p.colorIndex
       << ",\"sliceBy\":" << static_cast<int>(p.sliceBy)
       << ",\"slicePlay\":" << static_cast<int>(p.slicePlayback)
       << ",\"sliceGate\":" << (p.sliceGateMode ? 1 : 0)
       << ",\"sliceSens\":" << p.sliceSensitivity
       << ",\"sliceMax\":" << SliceDetector::clampPowerOfTwo(p.sliceMaxSlices)
       << ",\"sliceReg\":" << p.sliceRegions
       << ",\"sliceThr\":" << p.sliceThresholdAmp
       << ",\"sliceFI\":" << p.sliceFadeInMs
       << ",\"sliceFO\":" << p.sliceFadeOutMs
       << ",\"numSlices\":" << p.numSlices
       << ",\"slices\":[";
    const int numMarkers = std::clamp(p.numSlices, 1, kMaxSlices);
    for (int i = 0; i < numMarkers; ++i) {
        if (i > 0) os << ",";
        os << p.sliceMarkers[static_cast<size_t>(i)];
    }
    os << "]"
       << ",\"name\":\"" << escapeJson(customName) << "\""
       << ",\"path\":\"" << escapeJson(path) << "\""
       << "}";
    return os.str();
}

inline std::string serialize(const KitState& state) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(5);
    os << "{\"version\":3"
       << ",\"selectedPad\":" << state.selectedPad
       << ",\"selectedBank\":" << state.selectedBank
       << ",\"polyMode\":" << (state.polyMode ? 1 : 0)
       << ",\"sliceMode\":" << (state.sliceMode ? 1 : 0)
       << ",\"autoplay\":" << (state.autoplay ? 1 : 0)
       << ",\"showEnv\":" << (state.showEnvOverlay ? 1 : 0)
       << ",\"masterGainDb\":" << state.masterGainDb
       << ",\"pads\":[";

    for (int i = 0; i < kNumPads; ++i) {
        if (i > 0) os << ",";
        os << serializePad(state.pads[static_cast<size_t>(i)],
                           state.samplePaths[static_cast<size_t>(i)],
                           state.padNames[static_cast<size_t>(i)]);
    }
    os << "]}";
    return os.str();
}

namespace detail {

inline bool findNumber(const std::string& obj, const char* key, double& out) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t pos = obj.find(needle);
    if (pos == std::string::npos) return false;
    size_t idx = pos + needle.size();
    while (idx < obj.size() && std::isspace(static_cast<unsigned char>(obj[idx]))) ++idx;
    if (idx >= obj.size()) return false;
    char* endPtr = nullptr;
    const double val = std::strtod(obj.c_str() + idx, &endPtr);
    if (endPtr == obj.c_str() + idx || !std::isfinite(val)) return false;
    out = val;
    return true;
}

inline bool findString(const std::string& obj, const char* key, std::string& out) {
    const std::string needle = std::string("\"") + key + "\":\"";
    const size_t pos = obj.find(needle);
    if (pos == std::string::npos) return false;
    size_t idx = pos + needle.size();
    std::string res;
    while (idx < obj.size()) {
        const char c = obj[idx++];
        if (c == '"') {
            out = res;
            return true;
        }
        if (c == '\\' && idx < obj.size()) {
            const char esc = obj[idx++];
            switch (esc) {
            case '\\': res += '\\'; break;
            case '"':  res += '"'; break;
            case 'n':  res += '\n'; break;
            case 'r':  res += '\r'; break;
            case 't':  res += '\t'; break;
            default:   res += esc; break;
            }
        } else {
            res += c;
        }
    }
    return false;
}

inline bool findFloatArray(const std::string& obj, const char* key,
                           std::array<float, kMaxSlices>& out, int& count) {
    const std::string needle = std::string("\"") + key + "\":[";
    const size_t pos = obj.find(needle);
    if (pos == std::string::npos) return false;
    size_t idx = pos + needle.size();
    count = 0;
    while (idx < obj.size() && count < kMaxSlices) {
        while (idx < obj.size() && (std::isspace(static_cast<unsigned char>(obj[idx])) || obj[idx] == ',')) ++idx;
        if (idx >= obj.size() || obj[idx] == ']') break;
        char* endPtr = nullptr;
        const double val = std::strtod(obj.c_str() + idx, &endPtr);
        if (endPtr == obj.c_str() + idx || !std::isfinite(val)) break;
        out[static_cast<size_t>(count)] = std::clamp(static_cast<float>(val), 0.0f, 1.0f);
        ++count;
        idx = static_cast<size_t>(endPtr - obj.c_str());
    }
    return count > 0;
}

} // namespace detail

inline bool deserializePad(const std::string& obj, PadParams& p, std::string& path, std::string& customName) {
    if (obj.empty() || obj.front() != '{') return false;
    double num = 0.0;
    if (detail::findNumber(obj, "mode", num)) {
        const int m = static_cast<int>(num);
        p.mode = (m == 0) ? PlayMode::Classic : ((m == 2) ? PlayMode::Slice : PlayMode::OneShot);
    }
    if (detail::findNumber(obj, "loop", num))      p.loopEnabled = (num != 0.0);
    if (detail::findNumber(obj, "rev", num))       p.reverse = (num != 0.0);
    if (detail::findNumber(obj, "mute", num))      p.mute = (num != 0.0);
    if (detail::findNumber(obj, "solo", num))      p.solo = (num != 0.0);
    if (detail::findNumber(obj, "mono", num))      p.mono = (num != 0.0);
    if (detail::findNumber(obj, "pFollow", num))   p.pitchFollowsNote = (num != 0.0);
    if (detail::findNumber(obj, "start", num))     p.startNorm = std::clamp(static_cast<float>(num), 0.0f, 1.0f);
    if (detail::findNumber(obj, "end", num))       p.endNorm = std::clamp(static_cast<float>(num), 0.0f, 1.0f);
    if (detail::findNumber(obj, "loopStart", num)) p.loopStartNorm = std::clamp(static_cast<float>(num), 0.0f, 1.0f);
    if (detail::findNumber(obj, "loopEnd", num))   p.loopEndNorm = std::clamp(static_cast<float>(num), 0.0f, 1.0f);
    if (detail::findNumber(obj, "coarse", num))    p.pitchCoarse = std::clamp(static_cast<float>(num), -24.0f, 24.0f);
    if (detail::findNumber(obj, "fine", num))      p.pitchFine = std::clamp(static_cast<float>(num), -100.0f, 100.0f);
    if (detail::findNumber(obj, "atk", num))       p.attackSec = std::clamp(static_cast<float>(num), 0.0005f, 5.0f);
    if (detail::findNumber(obj, "dec", num))       p.decaySec = std::clamp(static_cast<float>(num), 0.0005f, 5.0f);
    if (detail::findNumber(obj, "sus", num))       p.sustain = std::clamp(static_cast<float>(num), 0.0f, 1.0f);
    if (detail::findNumber(obj, "rel", num))       p.releaseSec = std::clamp(static_cast<float>(num), 0.001f, 5.0f);
    if (detail::findNumber(obj, "fadeIn", num))    p.fadeInMs = std::clamp(static_cast<float>(num), 0.0f, 500.0f);
    if (detail::findNumber(obj, "fadeOut", num))   p.fadeOutMs = std::clamp(static_cast<float>(num), 0.0f, 500.0f);
    if (detail::findNumber(obj, "fMode", num))     p.filterMode = static_cast<FilterMode>(std::clamp(static_cast<int>(num), 0, 3));
    if (detail::findNumber(obj, "fCut", num))      p.filterCutoff = std::clamp(static_cast<float>(num), 20.0f, 20000.0f);
    if (detail::findNumber(obj, "fRes", num))      p.filterRes = std::clamp(static_cast<float>(num), 0.0f, 0.98f);
    if (detail::findNumber(obj, "pan", num))       p.pan = std::clamp(static_cast<float>(num), -1.0f, 1.0f);
    if (detail::findNumber(obj, "gain", num))      p.gainDb = std::clamp(static_cast<float>(num), -48.0f, 12.0f);
    if (detail::findNumber(obj, "velSens", num))   p.velSensitivity = std::clamp(static_cast<float>(num), 0.0f, 1.0f);
    if (detail::findNumber(obj, "choke", num))     p.chokeGroup = std::clamp(static_cast<int>(num), 0, kMaxChokeGroups);
    if (detail::findNumber(obj, "note", num))      p.midiNote = std::clamp(static_cast<int>(num), 0, 127);
    if (detail::findNumber(obj, "root", num))      p.rootNote = std::clamp(static_cast<int>(num), 0, 127);
    if (detail::findNumber(obj, "outBus", num))    p.outBus = std::clamp(static_cast<int>(num), 0, kNumOutputBuses - 1);
    if (detail::findNumber(obj, "color", num))     p.colorIndex = std::clamp(static_cast<int>(num), 0, 9);
    if (detail::findNumber(obj, "sliceBy", num))   p.sliceBy = static_cast<SliceBy>(std::clamp(static_cast<int>(num), 0, 2));
    if (detail::findNumber(obj, "slicePlay", num)) p.slicePlayback = static_cast<SlicePlayback>(std::clamp(static_cast<int>(num), 0, 2));
    if (detail::findNumber(obj, "sliceGate", num)) p.sliceGateMode = (num != 0.0);
    if (detail::findNumber(obj, "sliceSens", num)) p.sliceSensitivity = std::clamp(static_cast<float>(num), 0.0f, 1.0f);
    if (detail::findNumber(obj, "sliceMax", num))  p.sliceMaxSlices = SliceDetector::clampPowerOfTwo(static_cast<int>(num));
    if (detail::findNumber(obj, "sliceReg", num))  p.sliceRegions = std::clamp(static_cast<int>(num), 2, kMaxSlices);
    if (detail::findNumber(obj, "sliceThr", num))  p.sliceThresholdAmp = std::clamp(static_cast<float>(num), 0.0f, 1.0f);
    if (detail::findNumber(obj, "sliceFI", num))   p.sliceFadeInMs = std::clamp(static_cast<float>(num), 0.0f, 100.0f);
    if (detail::findNumber(obj, "sliceFO", num))   p.sliceFadeOutMs = std::clamp(static_cast<float>(num), 0.0f, 100.0f);
    if (detail::findNumber(obj, "numSlices", num)) p.numSlices = std::clamp(static_cast<int>(num), 1, kMaxSlices);
    int markerCount = 0;
    if (detail::findFloatArray(obj, "slices", p.sliceMarkers, markerCount)) {
        p.numSlices = std::min(p.numSlices, markerCount);
        SliceDetector::sanitizeMarkers(p.sliceMarkers, p.numSlices);
    }

    std::string s;
    if (detail::findString(obj, "name", s)) customName = s;
    if (detail::findString(obj, "path", s)) path = s;
    return true;
}

inline bool deserialize(const std::string& json, KitState& outState) {
    if (json.empty() || json.front() != '{') {
        return false;
    }

    double num = 0.0;
    if (detail::findNumber(json, "selectedPad", num))  outState.selectedPad = std::clamp(static_cast<int>(num), 0, kNumPads - 1);
    if (detail::findNumber(json, "selectedBank", num)) outState.selectedBank = std::clamp(static_cast<int>(num), 0, kNumBanks - 1);
    if (detail::findNumber(json, "polyMode", num))     outState.polyMode = (num != 0.0);
    if (detail::findNumber(json, "chromaticFocus", num)) outState.polyMode = (num != 0.0); // v1 compat
    if (detail::findNumber(json, "sliceMode", num))    outState.sliceMode = (num != 0.0);
    if (detail::findNumber(json, "autoplay", num))     outState.autoplay = (num != 0.0);
    if (detail::findNumber(json, "showEnv", num))      outState.showEnvOverlay = (num != 0.0);
    if (detail::findNumber(json, "masterGainDb", num)) outState.masterGainDb = std::clamp(static_cast<float>(num), -48.0f, 12.0f);

    const size_t padsPos = json.find("\"pads\":[");
    if (padsPos == std::string::npos) {
        return false;
    }

    size_t cursor = padsPos + 8;
    for (int i = 0; i < kNumPads; ++i) {
        const size_t objStart = json.find('{', cursor);
        if (objStart == std::string::npos) break;

        bool inStr = false;
        size_t objEnd = std::string::npos;
        for (size_t k = objStart + 1; k < json.size(); ++k) {
            const char c = json[k];
            if (inStr) {
                if (c == '\\') { ++k; continue; }
                if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == '}') { objEnd = k; break; }
            }
        }
        if (objEnd == std::string::npos) break;

        const std::string obj = json.substr(objStart, objEnd - objStart + 1);
        cursor = objEnd + 1;

        deserializePad(obj,
                       outState.pads[static_cast<size_t>(i)],
                       outState.samplePaths[static_cast<size_t>(i)],
                       outState.padNames[static_cast<size_t>(i)]);
    }
    return true;
}

} // namespace StateSerializer

} // namespace gridlet
