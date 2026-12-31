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
              const InspectorCallbacks& cb,
              const ImVec2& size) {
        ImGui::BeginChild("##inspector_panel", size, true);

        const ImU32 accent = getPadColor(p.colorIndex);
        char header[64], noteBuf[16];
        midiNoteName(p.midiNote, noteBuf, sizeof(noteBuf));
        std::snprintf(header, sizeof(header), "INSPECTOR  -  PAD %02d (%s)", padIndex + 1, noteBuf);
        ImGui::TextColored(ImColor(accent).Value, "%s", header);
        ImGui::Separator();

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

        // Pitch & Voice section (Serato / ReaSamplOmatic5000 inspired)
        ImGui::Spacing();
        sectionLabel("PITCH & VOICE");
        dirty |= ImGui::SliderFloat("Coarse", &np.pitchCoarse, -24.0f, 24.0f, "%.0f st");
        if (dirty) np.pitchCoarse = std::round(np.pitchCoarse);
        dirty |= ImGui::SliderFloat("Fine", &np.pitchFine, -100.0f, 100.0f, "%.0f ct");
        dirty |= ImGui::Checkbox("Mono", &np.mono);
        ImGui::SameLine(0, 12);
        dirty |= ImGui::Checkbox("Pitch Tracks Key", &np.pitchFollowsNote);

        // Envelope (ADSR) section with Show Env overlay flag
        ImGui::Spacing();
        const bool isClassic = (p.mode == PlayMode::Classic);
        sectionLabel(isClassic ? "ENVELOPE (CLASSIC ADSR)" : "ENVELOPE (ONE-SHOT)");
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 78.0f);
        bool showEnv = showEnvOverlay;
        if (ImGui::Checkbox("Show", &showEnv)) {
            if (cb.onShowEnvChanged) cb.onShowEnvChanged(showEnv);
        }

        if (!isClassic) ImGui::BeginDisabled();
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
        if (!isClassic) ImGui::EndDisabled();

        dirty |= ImGui::SliderFloat("Fade In", &np.fadeInMs, 0.0f, 250.0f, "%.1f ms");
        dirty |= ImGui::SliderFloat("Fade Out", &np.fadeOutMs, 0.0f, 250.0f, "%.1f ms");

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

        // Multi-channel output bus selector (default Main 1/2)
        static const char* kBuses[kNumOutputBuses] = {
            "Main 1/2 (LR)", "Aux 3/4", "Aux 5/6", "Aux 7/8",
            "Aux 9/10", "Aux 11/12", "Aux 13/14", "Aux 15/16"
        };
        dirty |= ImGui::Combo("Output Bus", &np.outBus, kBuses, kNumOutputBuses);

        // Choke group CHOKE1-8
        static const char* kChokes[kMaxChokeGroups + 1] = {
            "Off", "CHOKE1", "CHOKE2", "CHOKE3", "CHOKE4",
            "CHOKE5", "CHOKE6", "CHOKE7", "CHOKE8"
        };
        dirty |= ImGui::Combo("Choke Group", &np.chokeGroup, kChokes, kMaxChokeGroups + 1);

        // MIDI note & Poly root note
        char noteFormat[32];
        midiNoteName(np.midiNote, noteBuf, sizeof(noteBuf));
        std::snprintf(noteFormat, sizeof(noteFormat), "%%d (%s)", noteBuf);
        dirty |= ImGui::SliderInt("MIDI Note", &np.midiNote, 0, 127, noteFormat);

        char rootBuf[16], rootFormat[32];
        midiNoteName(np.rootNote, rootBuf, sizeof(rootBuf));
        std::snprintf(rootFormat, sizeof(rootFormat), "%%d (%s)", rootBuf);
        dirty |= ImGui::SliderInt("Poly Root", &np.rootNote, 0, 127, rootFormat);

        if (dirty && cb.onParamsChanged) {
            cb.onParamsChanged(np);
        }

        ImGui::EndChild();
    }

private:
    static void sectionLabel(const char* label) {
        ImGui::TextColored(ImColor(kColTextDim).Value, "%s", label);
    }

    int fLastPadIndex = -1;
    bool fNameFieldActive = false;
    char fNameBuf[64]{};
};

} // namespace gridlet::ui
