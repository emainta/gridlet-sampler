#pragma once

#include "ChokeManager.hpp"
#include "GridletTheme.hpp"
#include "Voice.hpp"

#include "imgui.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <string>

namespace gridlet::ui {

struct PadGridSettings {
    std::array<int, kNumBanks> startNotes{36, 52, 68, 84};
    std::array<int, kNumBanks> spacings{1, 1, 1, 1};
};

struct PadGridCallbacks {
    std::function<void(int bank)> onSelectBank;
    std::function<void(int pad)> onSelectPad;
    std::function<void(int pad, const PadParams& updated)> onPadParamsChanged;
    std::function<void()> onOpenSettings;
    std::function<void(int bank, int startNote, int spacing)> onApplyBankMapping;
    std::function<void()> onApplyAllBankMappings;
};

class PadGridWidget {
public:
    int hitTestPad(float screenX, float screenY) const noexcept {
        if (fLastBank < 0 || fLastBank >= kNumBanks) return -1;
        for (int i = 0; i < kPadsPerBank; ++i) {
            const ImVec4& r = fSlotRects[static_cast<size_t>(i)];
            if (screenX >= r.x && screenX <= r.z && screenY >= r.y && screenY <= r.w) {
                return fLastBank * kPadsPerBank + i;
            }
        }
        return -1;
    }

    void draw(int selectedBank,
              int selectedPad,
              MainMode mainMode,
              int polyRoot,
              int sliceNumSlices,
              int sliceSrcPad,
              const std::array<PadParams, kNumPads>& pads,
              const std::array<std::string, kNumPads>& sampleNames,
              const std::array<std::string, kNumPads>& padNames,
              const std::array<float, kPadsPerBank>& bankLeds,
              const PadGridSettings& settings,
              const PadGridCallbacks& cb,
              const ImVec2& size) {
        const bool settingsTab = (selectedBank >= kNumBanks);
        fLastBank = selectedBank;

        ImGui::BeginChild("##pad_grid_panel", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        // Bank / Page tabs (A / B / C / D) + SETTINGS
        static const char* kBankLabels[kNumBanks + 1] = {"BANK A", "BANK B", "BANK C", "BANK D", "SETTINGS"};
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 2));
        for (int b = 0; b <= kNumBanks; ++b) {
            if (b > 0) ImGui::SameLine(0, 4);
            const bool active = (b == selectedBank);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImColor(kColAccent).Value);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImColor(kColAccent).Value);
                ImGui::PushStyleColor(ImGuiCol_Text, ImColor(kColBg).Value);
            }
            if (ImGui::Button(kBankLabels[b])) {
                if (b == kNumBanks) {
                    if (cb.onOpenSettings) cb.onOpenSettings();
                } else if (cb.onSelectBank) {
                    cb.onSelectBank(b);
                }
            }
            if (active) ImGui::PopStyleColor(3);
        }
        ImGui::PopStyleVar();

        if (settingsTab) {
            drawSettings(settings, cb);
            ImGui::EndChild();
            return;
        }

        ImGui::SameLine();
        ImGui::TextDisabled("  Pads %d-%d", selectedBank * 16 + 1, selectedBank * 16 + 16);

        if (mainMode == MainMode::PolyKeys) {
            char rootBuf[16];
            midiNoteName(polyRoot, rootBuf, sizeof(rootBuf));
            ImGui::TextColored(ImColor(kColAccent).Value,
                               "POLY KEYS  -  click a pad to choose the chromatic source (root %s)", rootBuf);
        } else if (mainMode == MainMode::Slice) {
            char lastBuf[16];
            midiNoteName(36 + std::clamp(sliceNumSlices, 1, 16) - 1, lastBuf, sizeof(lastBuf));
            ImGui::TextColored(ImColor(kColAccent).Value,
                               "SLICE  -  C1..%s play slices on PAD %02d (S/E sets range)",
                               lastBuf, sliceSrcPad + 1);
        }

        const float gap = 6.0f;
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float cellW = std::max(40.0f, (avail.x - gap * 3.0f) * 0.25f);
        const float cellH = std::max(36.0f, (avail.y - gap * 3.0f) * 0.25f);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                const int slot = (3 - row) * 4 + col;
                const int padIdx = selectedBank * kPadsPerBank + slot;
                const PadParams& p = pads[static_cast<size_t>(padIdx)];
                const bool isSelected = (padIdx == selectedPad);
                const float led = bankLeds[static_cast<size_t>(slot)];
                const ImU32 padCol = getPadColor(p.colorIndex);

                const ImVec2 p0(origin.x + col * (cellW + gap), origin.y + row * (cellH + gap));
                const ImVec2 p1(p0.x + cellW, p0.y + cellH);
                fSlotRects[static_cast<size_t>(slot)] = ImVec4(p0.x, p0.y, p1.x, p1.y);

                // Subtle color tint for pad background
                const ImU32 bg = isSelected ? getPadColor(p.colorIndex, 0x33) : getPadColor(p.colorIndex, 0x11);
                const ImU32 border = isSelected ? padCol : getPadColor(p.colorIndex, 0x66);
                dl->AddRectFilled(p0, p1, kColBg, 2.0f);
                dl->AddRectFilled(p0, p1, bg, 2.0f);
                dl->AddRect(p0, p1, border, 2.0f, 0, isSelected ? 2.0f : 1.0f);

                // Trigger LED strip at top
                if (led > 0.02f) {
                    const uint8_t alpha = static_cast<uint8_t>(std::clamp(led, 0.0f, 1.0f) * 255.0f);
                    dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p0.y + 5),
                                      getPadColor(p.colorIndex, alpha), 1.0f);
                }

                const float btnBarH = 19.0f;
                ImGui::PushID(padIdx);
                ImGui::SetCursorScreenPos(p0);
                if (ImGui::InvisibleButton("##pad_hit", ImVec2(cellW, std::max(10.0f, cellH - btnBarH - 4.0f)))) {
                    if (cb.onSelectPad) cb.onSelectPad(padIdx);
                }

                // Right-click context menu to pick pad color
                if (ImGui::BeginPopupContextItem("##pad_color_ctx")) {
                    ImGui::TextDisabled("PAD %02d COLOR", padIdx + 1);
                    ImGui::Separator();
                    for (int c = 0; c < kNumPadColors; ++c) {
                        if (c == 5) ImGui::NewLine();
                        else if (c > 0) ImGui::SameLine(0, 4);
                        ImGui::PushID(2000 + c);
                        const bool active = (p.colorIndex == c);
                        ImGui::PushStyleColor(ImGuiCol_Button, ImColor(getPadColor(c)).Value);
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImColor(getPadColor(c)).Value);
                        ImGui::PushStyleColor(ImGuiCol_Border, active ? ImColor(kColText).Value : ImColor(kColBg).Value);
                        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, active ? 2.0f : 1.0f);
                        if (ImGui::Button("##csw", ImVec2(22, 22))) {
                            PadParams np = p;
                            np.colorIndex = c;
                            if (cb.onPadParamsChanged) cb.onPadParamsChanged(padIdx, np);
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::PopStyleVar();
                        ImGui::PopStyleColor(3);
                        ImGui::PopID();
                    }
                    ImGui::EndPopup();
                }

                // Pad number & context-aware note label
                char numBuf[16], noteBuf[16];
                std::snprintf(numBuf, sizeof(numBuf), "%02d", padIdx + 1);
                ImU32 noteCol = kColTextDim;
                if (mainMode == MainMode::PolyKeys) {
                    std::snprintf(noteBuf, sizeof(noteBuf), "%s", isSelected ? "ROOT" : "POLY");
                    noteCol = isSelected ? padCol : kColTextDim;
                } else if (mainMode == MainMode::Slice) {
                    if (selectedBank == sliceSrcPad / kPadsPerBank && slot < sliceNumSlices) {
                        midiNoteName(36 + slot, noteBuf, sizeof(noteBuf));
                        noteCol = getPadColor(p.colorIndex, 0xCC);
                    } else {
                        noteBuf[0] = '\0';
                    }
                } else {
                    midiNoteName(p.midiNote, noteBuf, sizeof(noteBuf));
                }
                dl->AddText(ImVec2(p0.x + 5.0f, p0.y + 7.0f), isSelected ? padCol : kColTextDim, numBuf);
                if (noteBuf[0]) {
                    const ImVec2 noteSz = ImGui::CalcTextSize(noteBuf);
                    dl->AddText(ImVec2(p1.x - noteSz.x - 5.0f, p0.y + 7.0f), noteCol, noteBuf);
                }

                // Display custom name if set, else sample filename
                const std::string& cName = padNames[static_cast<size_t>(padIdx)];
                const std::string& sName = sampleNames[static_cast<size_t>(padIdx)];
                std::string display = !cName.empty() ? cName : (sName.empty() ? "---" : sName);
                if (display.size() > 13) display = display.substr(0, 12) + ".";
                const ImVec2 nameSz = ImGui::CalcTextSize(display.c_str());
                const ImU32 nameCol = (cName.empty() && sName.empty()) ? kColTextDim : (p.mute ? kColMuted : kColText);
                dl->AddText(ImVec2(p0.x + (cellW - nameSz.x) * 0.5f,
                                   p0.y + (cellH - btnBarH - nameSz.y) * 0.5f + 4.0f),
                            nameCol, display.c_str());

                // Bottom mini toolbar: M | S | CHOKE1-8
                const float by = p1.y - btnBarH - 3.0f;
                const float bw = 18.0f;
                ImGui::SetCursorScreenPos(ImVec2(p0.x + 4.0f, by));
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 1));

                if (p.mute) {
                    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0x8C, 0x4A, 0x4A, 0xFF));
                    ImGui::PushStyleColor(ImGuiCol_Text, kColText);
                }
                if (ImGui::Button("M", ImVec2(bw, btnBarH - 2.0f))) {
                    PadParams np = p; np.mute = !np.mute;
                    if (cb.onPadParamsChanged) cb.onPadParamsChanged(padIdx, np);
                }
                if (p.mute) ImGui::PopStyleColor(2);

                ImGui::SameLine(0, 2);
                if (p.solo) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImColor(padCol).Value);
                    ImGui::PushStyleColor(ImGuiCol_Text, ImColor(kColBg).Value);
                }
                if (ImGui::Button("S", ImVec2(bw, btnBarH - 2.0f))) {
                    PadParams np = p; np.solo = !np.solo;
                    if (cb.onPadParamsChanged) cb.onPadParamsChanged(padIdx, np);
                }
                if (p.solo) ImGui::PopStyleColor(2);

                // Renamed choke groups: CHOKE1..CHOKE8 (or CHK- when off)
                char chokeBuf[16];
                if (p.chokeGroup == 0) std::snprintf(chokeBuf, sizeof(chokeBuf), "CHK-");
                else std::snprintf(chokeBuf, sizeof(chokeBuf), "CHOKE%d", p.chokeGroup);
                const float cw = std::max(42.0f, cellW - bw * 2.0f - 14.0f);
                ImGui::SetCursorScreenPos(ImVec2(p1.x - cw - 4.0f, by));
                if (ImGui::Button(chokeBuf, ImVec2(cw, btnBarH - 2.0f))) {
                    PadParams np = p;
                    np.chokeGroup = (p.chokeGroup + 1) % (kMaxChokeGroups + 1);
                    if (cb.onPadParamsChanged) cb.onPadParamsChanged(padIdx, np);
                }

                ImGui::PopStyleVar();
                ImGui::PopID();
            }
        }

        ImGui::EndChild();
    }

private:
    static void drawSettings(const PadGridSettings& settings, const PadGridCallbacks& cb) {
        ImGui::Spacing();
        ImGui::TextColored(ImColor(kColAccent).Value, "MIDI MAPPING SETTINGS");
        ImGui::TextDisabled("Set the first note and semitone step for each 16-pad bank.");
        ImGui::Separator();

        static const char* kBankNames[kNumBanks] = {"BANK A", "BANK B", "BANK C", "BANK D"};
        for (int b = 0; b < kNumBanks; ++b) {
            ImGui::PushID(b);
            ImGui::TextColored(ImColor(kColAccent).Value, "%s", kBankNames[b]);
            ImGui::SameLine(0, 8);
            ImGui::SetNextItemWidth(150.0f);
            int start = settings.startNotes[b];
            char startFmt[48];
            char startName[16];
            midiNoteName(start, startName, sizeof(startName));
            std::snprintf(startFmt, sizeof(startFmt), "Start: %%d (%s)", startName);
            if (ImGui::SliderInt("##start", &start, 0, 127, startFmt)) {
                if (cb.onApplyBankMapping) cb.onApplyBankMapping(b, start, settings.spacings[b]);
            }
            ImGui::SameLine(0, 8);
            ImGui::SetNextItemWidth(110.0f);
            int step = settings.spacings[b];
            if (ImGui::SliderInt("##step", &step, 1, 12, "Step: %d st")) {
                if (cb.onApplyBankMapping) cb.onApplyBankMapping(b, settings.startNotes[b], step);
            }
            char lastBuf[16];
            const int last = std::clamp(start + 15 * step, 0, 127);
            midiNoteName(last, lastBuf, sizeof(lastBuf));
            ImGui::SameLine(0, 8);
            ImGui::TextDisabled("-> %s (%d)", lastBuf, last);
            ImGui::PopID();
        }

        ImGui::Spacing();
        if (ImGui::Button("Reset All Banks")) {
            if (cb.onApplyAllBankMappings) cb.onApplyAllBankMappings();
        }
        ImGui::SameLine(0, 8);
        ImGui::TextDisabled("Default: C1/E2/G3/A#4, semitone step");
    }

    int fLastBank = 0;
    std::array<ImVec4, kPadsPerBank> fSlotRects{};
};

} // namespace gridlet::ui
