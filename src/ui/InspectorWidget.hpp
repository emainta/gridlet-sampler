#pragma once

#include "ChokeManager.hpp"
#include "GridletTheme.hpp"
#include "Voice.hpp"

#include "imgui.h"
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

namespace gridlet::ui {

struct InspectorCallbacks {
    std::function<void(const PadParams& updated)> onParamsChanged;
    std::function<void(const std::string& newName)> onNameChanged;
    std::function<void(bool show)> onShowEnvChanged;
};

class InspectorWidget {
public:
    void draw(int padIndex,
              const PadParams& p,
              const std::string& customName,
              bool showEnvOverlay,
              MainMode mainMode,
              int polyRoot,
              const InspectorCallbacks& cb,
              const ImVec2& size) {
        ImGui::BeginChild("##inspector_panel", size, true);

        const ImU32 accent = getPadColor(p.colorIndex);
        char header[64], noteBuf[16];
        midiNoteName(p.midiNote, noteBuf, sizeof(noteBuf));
        if (mainMode == MainMode::Slice) {
            std::snprintf(header, sizeof(header), "INSPECTOR  -  SLICE PAD %02d", padIndex + 1);
        } else if (mainMode == MainMode::PolyKeys) {
            char rootBuf[16];
            midiNoteName(polyRoot, rootBuf, sizeof(rootBuf));
            std::snprintf(header, sizeof(header), "INSPECTOR  -  POLY ROOT %s", rootBuf);
        } else {
            std::snprintf(header, sizeof(header), "INSPECTOR  -  PAD %02d (%s)", padIndex + 1, noteBuf);
        }
        ImGui::TextColored(ImColor(accent).Value, "%s", header);
        ImGui::Separator();

        // Contextual explanation for Poly Keys (exclusive mode)
        if (mainMode == MainMode::PolyKeys) {
            char rootBuf[16];
            midiNoteName(polyRoot, rootBuf, sizeof(rootBuf));
            ImGui::TextColored(ImColor(accent).Value, "CHROMATIC ON PAD %02d  -  ROOT %s", padIndex + 1, rootBuf);
            ImGui::TextDisabled("Any MIDI key plays this pad, pitched from the root. Click another pad to switch source.");
            ImGui::Spacing();
        } else if (mainMode == MainMode::Slice) {
            ImGui::TextColored(ImColor(accent).Value, "SLICE  -  C1..D#%d PLAY CUTS", std::clamp(p.numSlices, 1, kMaxSlices));
            ImGui::TextDisabled("Drag S / E to set the slice range, then pick Transient, Regions or Manual.");
            ImGui::Spacing();
        }

        // Persistent pad rename buffer (don't overwrite while typing)
        if (fLastPadIndex != padIndex || !fNameFieldActive) {
            fLastPadIndex = padIndex;
            std::strncpy(fNameBuf, customName.c_str(), sizeof(fNameBuf) - 1);
            fNameBuf[sizeof(fNameBuf) - 1] = '\0';
        }
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.52f);
        const bool nameChanged = ImGui::InputText("##pad_name", fNameBuf, sizeof(fNameBuf));
        fNameFieldActive = ImGui::IsItemActive();
        if (nameChanged) {
            if (cb.onNameChanged) cb.onNameChanged(std::string(fNameBuf));
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pad name (or click the name at top)");

        ImGui::SameLine(0, 6);
        for (int c = 0; c < kNumPadColors; ++c) {
            if (c > 0) ImGui::SameLine(0, 2);
            ImGui::PushID(1000 + c);
            const bool active = (p.colorIndex == c);
            ImGui::PushStyleColor(ImGuiCol_Button, ImColor(getPadColor(c)).Value);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImColor(getPadColor(c)).Value);
            ImGui::PushStyleColor(ImGuiCol_Border, active ? ImColor(kColText).Value : ImColor(kColBg).Value);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, active ? 2.0f : 1.0f);
            if (ImGui::Button("##sw", ImVec2(14, 18))) {
                PadParams np = p; np.colorIndex = c;
                if (cb.onParamsChanged) cb.onParamsChanged(np);
            }
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(3);
            ImGui::PopID();
        }

        PadParams np = p;
        bool dirty = false;
        const bool isSlice = (mainMode == MainMode::Slice);

        // Pitch & Voice section
        ImGui::Spacing();
        sectionLabel(isSlice ? "VOICE" : "PITCH & VOICE");
        if (!isSlice) {
            dirty |= ImGui::SliderFloat("Coarse", &np.pitchCoarse, -24.0f, 24.0f, "%.0f st");
            if (dirty) np.pitchCoarse = std::round(np.pitchCoarse);
            dirty |= ImGui::SliderFloat("Fine", &np.pitchFine, -100.0f, 100.0f, "%.0f ct");
        }
        dirty |= ImGui::Checkbox("Mono", &np.mono);
        if (!isSlice) {
            ImGui::SameLine(0, 12);
            dirty |= ImGui::Checkbox("Pitch Tracks Key", &np.pitchFollowsNote);
        }

        // Envelope (ADSR) section - only in Drum Rack / Poly Keys modes
        if (!isSlice) {
            const bool isClassic = (p.mode == PlayMode::Classic);
            ImGui::Spacing();
            sectionLabel(isClassic ? "ENVELOPE (CLASSIC ADSR)" : "ENVELOPE (ONE-SHOT ADSR)");
            ImGui::SameLine(ImGui::GetContentRegionAvail().x - 78.0f);
            bool showEnv = showEnvOverlay;
            if (ImGui::Checkbox("Show", &showEnv)) {
                if (cb.onShowEnvChanged) cb.onShowEnvChanged(showEnv);
            }

            float atk = np.attackSec * 1000.0f;
            if (ImGui::SliderFloat("Attack", &atk, 0.5f, 2000.0f, "%.1f ms", ImGuiSliderFlags_Logarithmic)) {
                np.attackSec = atk * 0.001f; dirty = true;
            }
            float dec = np.decaySec * 1000.0f;
            if (ImGui::SliderFloat("Decay", &dec, 0.5f, 2000.0f, "%.1f ms", ImGuiSliderFlags_Logarithmic)) {
                np.decaySec = dec * 0.001f; dirty = true;
            }
            float sus = np.sustain * 100.0f;
            if (ImGui::SliderFloat("Sustain", &sus, 0.0f, 100.0f, "%.0f %%")) {
                np.sustain = sus * 0.01f; dirty = true;
            }
            float rel = np.releaseSec * 1000.0f;
            if (ImGui::SliderFloat("Release", &rel, 1.0f, 3000.0f, "%.1f ms", ImGuiSliderFlags_Logarithmic)) {
                np.releaseSec = rel * 0.001f; dirty = true;
            }
            dirty |= ImGui::SliderFloat("Fade In", &np.fadeInMs, 0.0f, 250.0f, "%.1f ms");
            dirty |= ImGui::SliderFloat("Fade Out", &np.fadeOutMs, 0.0f, 250.0f, "%.1f ms");
        }

        // Slice section (mutually exclusive Slice By strategies)
        if (isSlice) {
            ImGui::Spacing();
            sectionLabel("SLICE");

            auto radioBtn = [&](const char* label, bool active) -> bool {
                return toggleButton(label, active, accent);
            };

            ImGui::TextUnformatted("Slice By:");
            ImGui::SameLine(0, 8);
            if (radioBtn("Transient", p.sliceBy == SliceBy::Transient)) {
                np.sliceBy = SliceBy::Transient;
                dirty = true;
            }
            ImGui::SameLine(0, 3);
            if (radioBtn("Regions", p.sliceBy == SliceBy::Regions)) {
                np.sliceBy = SliceBy::Regions;
                dirty = true;
            }
            ImGui::SameLine(0, 3);
            if (radioBtn("Manual", p.sliceBy == SliceBy::Manual)) {
                np.sliceBy = SliceBy::Manual;
                dirty = true;
            }

            if (p.sliceBy == SliceBy::Transient) {
                dirty |= ImGui::SliderFloat("Sensitivity", &np.sliceSensitivity, 0.0f, 1.0f, "%.2f");
                ImGui::TextUnformatted("Max Slices (post-gain):");
                ImGui::SameLine(0, 6);
                static constexpr int kPow2[4] = {2, 4, 8, 16};
                for (int i = 0; i < 4; ++i) {
                    char b[8];
                    std::snprintf(b, sizeof(b), "%d", kPow2[i]);
                    if (i > 0) ImGui::SameLine(0, 3);
                    if (radioBtn(b, np.sliceMaxSlices == kPow2[i])) {
                        np.sliceMaxSlices = kPow2[i];
                        dirty = true;
                    }
                }
                ImGui::TextDisabled("Threshold shown on waveform (+thresh / -thresh)");
                ImGui::TextDisabled("Drag S / E handles to choose the slice range");
            } else if (p.sliceBy == SliceBy::Regions) {
                ImGui::TextUnformatted("Grid:");
                ImGui::SameLine(0, 6);
                static constexpr int kPow2[4] = {2, 4, 8, 16};
                for (int i = 0; i < 4; ++i) {
                    char b[8];
                    std::snprintf(b, sizeof(b), "%d", kPow2[i]);
                    if (i > 0) ImGui::SameLine(0, 3);
                    if (radioBtn(b, np.sliceRegions == kPow2[i])) {
                        np.sliceRegions = kPow2[i];
                        dirty = true;
                    }
                }
                ImGui::TextDisabled("Drag S / E handles to choose the slice range");
            } else {
                ImGui::TextDisabled("Double-click waveform to add/remove markers");
                ImGui::TextDisabled("Drag S / E handles to choose the slice range");
            }

            ImGui::Spacing();
            ImGui::TextUnformatted("Playback:");
            ImGui::SameLine(0, 8);
            if (radioBtn("Mono", p.slicePlayback == SlicePlayback::Mono)) {
                np.slicePlayback = SlicePlayback::Mono;
                dirty = true;
            }
            ImGui::SameLine(0, 3);
            if (radioBtn("Poly", p.slicePlayback == SlicePlayback::Poly)) {
                np.slicePlayback = SlicePlayback::Poly;
                dirty = true;
            }
            ImGui::SameLine(0, 3);
            if (radioBtn("Thru", p.slicePlayback == SlicePlayback::Thru)) {
                np.slicePlayback = SlicePlayback::Thru;
                dirty = true;
            }

            ImGui::TextUnformatted("Mode:");
            ImGui::SameLine(0, 8);
            if (radioBtn("Trigger", !p.sliceGateMode)) {
                np.sliceGateMode = false;
                dirty = true;
            }
            ImGui::SameLine(0, 3);
            if (radioBtn("Gate", p.sliceGateMode)) {
                np.sliceGateMode = true;
                dirty = true;
            }

            dirty |= ImGui::SliderFloat("Slice Fade In", &np.sliceFadeInMs, 0.0f, 100.0f, "%.1f ms");
            dirty |= ImGui::SliderFloat("Slice Fade Out", &np.sliceFadeOutMs, 0.0f, 100.0f, "%.1f ms");

            char sliceLastBuf[16];
            midiNoteName(36 + std::clamp(np.numSlices, 1, kMaxSlices) - 1, sliceLastBuf, sizeof(sliceLastBuf));
            ImGui::TextDisabled("Cuts: %d   (MIDI C1..%s)", np.numSlices, sliceLastBuf);
        }

        // Filter section
        ImGui::Spacing();
        sectionLabel("FILTER");
        static const char* kFilterModes[] = {"Off", "Low-Pass", "High-Pass", "Band-Pass"};
        int fMode = static_cast<int>(np.filterMode);
        if (ImGui::Combo("Filter", &fMode, kFilterModes, 4)) {
            np.filterMode = static_cast<FilterMode>(fMode); dirty = true;
        }
        if (np.filterMode == FilterMode::Off) ImGui::BeginDisabled();
        dirty |= ImGui::SliderFloat("Cutoff", &np.filterCutoff, 20.0f, 20000.0f, "%.0f Hz", ImGuiSliderFlags_Logarithmic);
        dirty |= ImGui::SliderFloat("Resonance", &np.filterRes, 0.0f, 0.98f, "%.2f");
        if (np.filterMode == FilterMode::Off) ImGui::EndDisabled();

        // Output & Routing section
        ImGui::Spacing();
        sectionLabel("OUTPUT & MAPPING");
        dirty |= ImGui::SliderFloat("Pan", &np.pan, -1.0f, 1.0f, "%.2f");
        dirty |= ImGui::SliderFloat("Gain", &np.gainDb, -48.0f, 12.0f, "%.1f dB");
        float velPct = np.velSensitivity * 100.0f;
        if (ImGui::SliderFloat("Vel Sens", &velPct, 0.0f, 100.0f, "%.0f %%")) {
            np.velSensitivity = velPct * 0.01f; dirty = true;
        }

        static const char* kBuses[kNumOutputBuses] = {
            "Main 1/2 (LR)", "Aux 3/4", "Aux 5/6", "Aux 7/8",
            "Aux 9/10", "Aux 11/12", "Aux 13/14", "Aux 15/16"
        };
        dirty |= ImGui::Combo("Output Bus", &np.outBus, kBuses, kNumOutputBuses);

        static const char* kChokes[kMaxChokeGroups + 1] = {
            "Off", "CHOKE1", "CHOKE2", "CHOKE3", "CHOKE4",
            "CHOKE5", "CHOKE6", "CHOKE7", "CHOKE8"
        };
        dirty |= ImGui::Combo("Choke Group", &np.chokeGroup, kChokes, kMaxChokeGroups + 1);

        if (mainMode == MainMode::Pads) {
            char noteFormat[32];
            midiNoteName(np.midiNote, noteBuf, sizeof(noteBuf));
            std::snprintf(noteFormat, sizeof(noteFormat), "%%d (%s)", noteBuf);
            dirty |= ImGui::SliderInt("MIDI Note", &np.midiNote, 0, 127, noteFormat);
        } else if (mainMode == MainMode::PolyKeys) {
            char rootBuf[16], rootFormat[32];
            midiNoteName(np.rootNote, rootBuf, sizeof(rootBuf));
            std::snprintf(rootFormat, sizeof(rootFormat), "%%d (%s)", rootBuf);
            dirty |= ImGui::SliderInt("Poly Root", &np.rootNote, 0, 127, rootFormat);
        }

        if (dirty && cb.onParamsChanged) {
            cb.onParamsChanged(np);
        }

        ImGui::EndChild();
    }

private:
    static void sectionLabel(const char* label) {
        ImGui::TextColored(ImColor(kColTextDim).Value, "%s", label);
    }

    static bool toggleButton(const char* label, bool active, ImU32 accent) {
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImColor(accent).Value);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImColor(accent).Value);
            ImGui::PushStyleColor(ImGuiCol_Text, ImColor(kColBg).Value);
        }
        const bool clicked = ImGui::Button(label);
        if (active) ImGui::PopStyleColor(3);
        return clicked;
    }

    int fLastPadIndex = -1;
    bool fNameFieldActive = false;
    char fNameBuf[64]{};
};

} // namespace gridlet::ui
