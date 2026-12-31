#pragma once

#include "GridletTheme.hpp"
#include "PadEngine.hpp"
#include "SampleData.hpp"
#include "Voice.hpp"

#include "imgui.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

namespace gridlet::ui {

struct WaveformCallbacks {
    std::function<void(const PadParams& updated)> onParamsChanged;
    std::function<void(const std::string& newName)> onNameChanged;
    std::function<void()> onLoadClick;
    std::function<void()> onClearClick;
    std::function<void()> onNormalizeClick;
    std::function<void(int numSlices)> onSliceGrid;
    std::function<void(float sensitivity, int maxSlices)> onSliceTransients;
};

class WaveformWidget {
public:
    void resetView() noexcept {
        fZoom = 1.0f;
        fScroll = 0.0f;
    }

    void draw(int padIndex,
              const PadParams& params,
              const std::string& customName,
              const SampleData* preview,
              const std::string& samplePath,
              const std::array<float, kVoicesPerPad>& playheads,
              bool showEnvOverlay,
              const WaveformCallbacks& cb,
              const ImVec2& size) {
        ImGui::BeginChild("##waveform_panel", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        const ImU32 accent = getPadColor(params.colorIndex);
        const ImU32 accentBg = getPadColor(params.colorIndex, 0x26);
        const ImU32 envFill = getPadColor(params.colorIndex, 0x22);
        const ImU32 envStroke = getPadColor(params.colorIndex, 0xCC);

        // Header toolbar with clickable inline rename on pad/sample name
        if (fLastPadIndex != padIndex) {
            fLastPadIndex = padIndex;
            fEditingName = false;
        }
        std::string titleName = !customName.empty()
                                    ? customName
                                    : ((preview && !preview->displayName.empty())
                                           ? preview->displayName
                                           : (samplePath.empty() ? "No sample loaded" : SampleData::extractDisplayName(samplePath)));
        char prefix[32];
        std::snprintf(prefix, sizeof(prefix), "PAD %02d  |", padIndex + 1);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImColor(accent).Value, "%s", prefix);
        ImGui::SameLine(0, 6);

        if (fEditingName) {
            ImGui::SetNextItemWidth(210.0f);
            if (fFocusNameNext) {
                ImGui::SetKeyboardFocusHere();
                fFocusNameNext = false;
            }
            const bool enterPressed = ImGui::InputText(
                "##wf_inline_rename", fRenameBuf, sizeof(fRenameBuf),
                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            if (enterPressed) {
                if (cb.onNameChanged) cb.onNameChanged(std::string(fRenameBuf));
                fEditingName = false;
            } else if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                fEditingName = false;
            } else if (!ImGui::IsItemActive() && !fFocusNameNext && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                if (cb.onNameChanged) cb.onNameChanged(std::string(fRenameBuf));
                fEditingName = false;
            }
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImColor(kColSurfaceHi).Value);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImColor(kColSurfaceHi).Value);
            ImGui::PushStyleColor(ImGuiCol_Text, ImColor(accent).Value);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 3));
            if (ImGui::Button((titleName + "##rename_btn").c_str())) {
                std::strncpy(fRenameBuf, customName.empty() ? titleName.c_str() : customName.c_str(), sizeof(fRenameBuf) - 1);
                fRenameBuf[sizeof(fRenameBuf) - 1] = '\0';
                fEditingName = true;
                fFocusNameNext = true;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to rename pad");
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(4);
        }

        if (preview && preview->isValid()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%.2fs %uHz %s %.0fx",
                                preview->getDurationSeconds(),
                                preview->sampleRate,
                                preview->originalChannels >= 2 ? "ST" : "MO",
                                fZoom);
        }

        // Right-aligned toolbar controls
        const float toolbarW = 505.0f;
        const float availRight = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - toolbarW;
        if (availRight > ImGui::GetCursorPosX() + 8.0f) {
            ImGui::SameLine(availRight);
        } else {
            ImGui::SameLine();
        }

        const bool isClassic = (params.mode == PlayMode::Classic);
        if (toggleButton("Classic", isClassic, accent)) {
            PadParams np = params; np.mode = PlayMode::Classic;
            if (cb.onParamsChanged) cb.onParamsChanged(np);
        }
        ImGui::SameLine(0, 2);
        if (toggleButton("One-Shot", !isClassic, accent)) {
            PadParams np = params; np.mode = PlayMode::OneShot;
            if (cb.onParamsChanged) cb.onParamsChanged(np);
        }
        ImGui::SameLine(0, 5);

        if (!isClassic) ImGui::BeginDisabled();
        if (toggleButton("Loop", params.loopEnabled, accent)) {
            PadParams np = params; np.loopEnabled = !np.loopEnabled;
            if (cb.onParamsChanged) cb.onParamsChanged(np);
        }
        if (!isClassic) ImGui::EndDisabled();
        ImGui::SameLine(0, 3);

        if (toggleButton("Rev", params.reverse, accent)) {
            PadParams np = params; np.reverse = !np.reverse;
            if (cb.onParamsChanged) cb.onParamsChanged(np);
        }
        ImGui::SameLine(0, 6);

        // Auto-Slice popover button (Ableton-style)
        if (!preview || !preview->isValid()) ImGui::BeginDisabled();
        if (ImGui::Button("Slice")) {
            ImGui::OpenPopup("##autoslice_popup");
        }
        if (ImGui::BeginPopup("##autoslice_popup")) {
            ImGui::TextDisabled("AUTO-SLICE (from active pad)");
            ImGui::Separator();
            ImGui::TextUnformatted("Grid Divisions:");
            static constexpr int kGrids[5] = {2, 4, 8, 16, 32};
            for (int g = 0; g < 5; ++g) {
                char gb[16];
                std::snprintf(gb, sizeof(gb), "%d", kGrids[g]);
                if (g > 0) ImGui::SameLine(0, 4);
                if (ImGui::Button(gb, ImVec2(34, 0))) {
                    if (cb.onSliceGrid) cb.onSliceGrid(kGrids[g]);
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextUnformatted("Transients:");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Sensitivity", &fSliceSensitivity, 0.05f, 1.0f, "%.2f");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderInt("Max Slices", &fSliceMax, 2, 32);
            if (ImGui::Button("Slice by Transients", ImVec2(160, 0))) {
                if (cb.onSliceTransients) cb.onSliceTransients(fSliceSensitivity, fSliceMax);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine(0, 3);

        if (ImGui::Button("Norm")) {
            if (cb.onNormalizeClick) cb.onNormalizeClick();
        }
        ImGui::SameLine(0, 3);
        if (ImGui::Button("Full")) {
            PadParams np = params;
            np.startNorm = 0.0f;
            np.endNorm = 1.0f;
            if (cb.onParamsChanged) cb.onParamsChanged(np);
            resetView();
        }
        if (!preview || !preview->isValid()) ImGui::EndDisabled();

        ImGui::SameLine(0, 5);
        if (ImGui::Button("Load")) {
            if (cb.onLoadClick) cb.onLoadClick();
        }
        ImGui::SameLine(0, 3);
        if (ImGui::Button("Clear")) {
            if (cb.onClearClick) cb.onClearClick();
        }

        // Waveform canvas
        ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        ImVec2 canvasSize = ImGui::GetContentRegionAvail();
        if (canvasSize.x < 40.0f) canvasSize.x = 40.0f;
        if (canvasSize.y < 40.0f) canvasSize.y = 40.0f;

        ImGui::InvisibleButton("##wf_canvas", canvasSize);
        const bool hovered = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        const ImVec2 p0 = canvasPos;
        const ImVec2 p1 = ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y);
        dl->AddRectFilled(p0, p1, kColBg);
        dl->AddRect(p0, p1, kColBorder);

        const float midY = 0.5f * (p0.y + p1.y);
        dl->AddLine(ImVec2(p0.x, midY), ImVec2(p1.x, midY), IM_COL32(0x2C, 0x30, 0x3A, 0x88));

        if (!preview || !preview->isValid() || preview->peaks.empty()) {
            const char* hint = samplePath.empty()
                ? "Drop a .wav/.flac/.mp3/.ogg/.aiff file onto any pad, or click Load  (Del to clear)"
                : "Sample file missing or unreadable";
            ImVec2 ts = ImGui::CalcTextSize(hint);
            dl->AddText(ImVec2(p0.x + (canvasSize.x - ts.x) * 0.5f,
                               p0.y + (canvasSize.y - ts.y) * 0.5f),
                        kColTextDim, hint);
            fDragHandle = DragHandle::None;
            ImGui::EndChild();
            return;
        }

        ImGuiIO& io = ImGui::GetIO();
        const float mouseX = io.MousePos.x;
        const float mouseFrac = std::clamp((mouseX - p0.x) / std::max(1.0f, canvasSize.x), 0.0f, 1.0f);

        // Mouse wheel zoom (anchored at cursor) & Shift+Wheel pan
        if (hovered && io.MouseWheel != 0.0f) {
            if (io.KeyShift) {
                const float viewSpan = 1.0f / fZoom;
                fScroll = std::clamp(fScroll - io.MouseWheel * viewSpan * 0.15f, 0.0f, std::max(0.0f, 1.0f - viewSpan));
            } else {
                const float viewSpanOld = 1.0f / fZoom;
                const float anchorNorm = fScroll + mouseFrac * viewSpanOld;
                const float factor = (io.MouseWheel > 0.0f) ? 1.25f : (1.0f / 1.25f);
                fZoom = std::clamp(fZoom * factor, 1.0f, 64.0f);
                const float viewSpanNew = 1.0f / fZoom;
                fScroll = std::clamp(anchorNorm - mouseFrac * viewSpanNew, 0.0f, std::max(0.0f, 1.0f - viewSpanNew));
            }
        }
        // Double click resets zoom
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            resetView();
        }
        // Middle mouse drag to pan
        if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
            const float viewSpan = 1.0f / fZoom;
            fScroll = std::clamp(fScroll - (io.MouseDelta.x / std::max(1.0f, canvasSize.x)) * viewSpan,
                                 0.0f, std::max(0.0f, 1.0f - viewSpan));
        }

        const float viewSpan = 1.0f / fZoom;
        const float viewStart = fScroll;
        const float viewEnd = std::min(1.0f, fScroll + viewSpan);
        auto normToX = [&](float norm) -> float {
            return p0.x + ((norm - viewStart) / std::max(1e-5f, viewSpan)) * canvasSize.x;
        };
        auto xToNorm = [&](float x) -> float {
            return std::clamp(viewStart + ((x - p0.x) / std::max(1.0f, canvasSize.x)) * viewSpan, 0.0f, 1.0f);
        };

        dl->PushClipRect(p0, p1, true);

        const float startX = normToX(params.startNorm);
        const float endX   = normToX(params.endNorm);
        if (startX > p0.x) dl->AddRectFilled(p0, ImVec2(std::min(startX, p1.x), p1.y), IM_COL32(0, 0, 0, 0x88));
        if (endX < p1.x)   dl->AddRectFilled(ImVec2(std::max(endX, p0.x), p0.y), p1, IM_COL32(0, 0, 0, 0x88));

        const float loopSX = normToX(params.loopStartNorm);
        const float loopEX = normToX(params.loopEndNorm);
        if (isClassic && params.loopEnabled && loopEX > loopSX) {
            dl->AddRectFilled(ImVec2(loopSX, p0.y), ImVec2(loopEX, p1.y), accentBg);
        }

        // Draw waveform peaks across visible zoomed region
        const size_t numBins = preview->peaks.size();
        const float halfH = canvasSize.y * 0.44f;
        const int drawW = static_cast<int>(canvasSize.x);
        for (int x = 0; x < drawW; ++x) {
            const float normX = viewStart + (static_cast<float>(x) / std::max(1.0f, canvasSize.x - 1.0f)) * viewSpan;
            if (normX < 0.0f || normX > 1.0f) continue;
            const size_t idx = std::min(numBins - 1, static_cast<size_t>(normX * static_cast<float>(numBins - 1)));
            const PeakPoint& pk = preview->peaks[idx];
            const bool inside = (normX >= params.startNorm && normX <= params.endNorm);
            const ImU32 col = inside ? accent : kColMuted;
            const float yTop = midY - pk.maxVal * halfH;
            const float yBot = midY - pk.minVal * halfH;
            dl->AddLine(ImVec2(p0.x + static_cast<float>(x), yTop),
                        ImVec2(p0.x + static_cast<float>(x), std::max(yTop + 1.0f, yBot)),
                        col, 1.0f);
        }

        // Transparent ADSR envelope overlay (Classic mode when Show Env flag is ON)
        if (isClassic && showEnvOverlay && endX > startX + 8.0f) {
            const float dur = std::max(0.01f, preview->getDurationSeconds() * std::max(0.01f, params.endNorm - params.startNorm));
            const float rx0 = startX;
            const float rx1 = endX;
            const float rw = rx1 - rx0;
            const float yBot = p1.y - 2.0f;
            const float yTop = p0.y + 4.0f;
            const float eh = yBot - yTop;

            const float aFrac = std::clamp(params.attackSec / dur, 0.01f, 0.35f);
            const float dFrac = std::clamp(params.decaySec / dur, 0.01f, 0.35f);
            const float rFrac = std::clamp(params.releaseSec / dur, 0.02f, 0.30f);

            const float ax = rx0 + aFrac * rw;
            const float dx = std::min(rx1 - rFrac * rw, ax + dFrac * rw);
            const float sx = std::max(dx, rx1 - rFrac * rw);
            const float sy = yBot - std::clamp(params.sustain, 0.0f, 1.0f) * eh;

            const ImVec2 pts[5] = {
                ImVec2(rx0, yBot),
                ImVec2(ax, yTop),
                ImVec2(dx, sy),
                ImVec2(sx, sy),
                ImVec2(rx1, yBot)
            };
            dl->AddConvexPolyFilled(pts, 5, envFill);
            dl->AddPolyline(pts, 5, envStroke, 0, 1.75f);
        }

        // Draw ALL active voice playhead cursors (multi-cursor in Classic / Poly mode!)
        for (int v = 0; v < kVoicesPerPad; ++v) {
            const float ph = playheads[static_cast<size_t>(v)];
            if (ph >= 0.0f && ph <= 1.0f) {
                const float phX = normToX(ph);
                if (phX >= p0.x - 2.0f && phX <= p1.x + 2.0f) {
                    dl->AddLine(ImVec2(phX, p0.y), ImVec2(phX, p1.y), IM_COL32(0xFF, 0xFF, 0xFF, 0xD8), 1.5f);
                }
            }
        }

        // Draggable handles: Start, End, LoopStart, LoopEnd
        const float mouseNorm = xToNorm(mouseX);
        constexpr float kHitPx = 7.0f;

        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            const float dStart = std::abs(mouseX - startX);
            const float dEnd   = std::abs(mouseX - endX);
            const float dLoopS = (isClassic && params.loopEnabled) ? std::abs(mouseX - loopSX) : 1e9f;
            const float dLoopE = (isClassic && params.loopEnabled) ? std::abs(mouseX - loopEX) : 1e9f;
            const float minD = std::min({dStart, dEnd, dLoopS, dLoopE});
            if (minD <= kHitPx) {
                if (minD == dStart)      fDragHandle = DragHandle::Start;
                else if (minD == dEnd)   fDragHandle = DragHandle::End;
                else if (minD == dLoopS) fDragHandle = DragHandle::LoopStart;
                else                     fDragHandle = DragHandle::LoopEnd;
            }
        }

        if (fDragHandle != DragHandle::None) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                PadParams np = params;
                switch (fDragHandle) {
                case DragHandle::Start:
                    np.startNorm = std::min(mouseNorm, std::max(0.0f, params.endNorm - 0.002f));
                    break;
                case DragHandle::End:
                    np.endNorm = std::max(mouseNorm, std::min(1.0f, params.startNorm + 0.002f));
                    break;
                case DragHandle::LoopStart:
                    np.loopStartNorm = std::min(mouseNorm, std::max(0.0f, params.loopEndNorm - 0.002f));
                    break;
                case DragHandle::LoopEnd:
                    np.loopEndNorm = std::max(mouseNorm, std::min(1.0f, params.loopStartNorm + 0.002f));
                    break;
                default:
                    break;
                }
                if (cb.onParamsChanged) cb.onParamsChanged(np);
            } else {
                fDragHandle = DragHandle::None;
            }
        }

        drawHandle(dl, startX, p0.y, p1.y, kColText, "S", true);
        drawHandle(dl, endX,   p0.y, p1.y, kColText, "E", false);
        if (isClassic && params.loopEnabled) {
            drawHandle(dl, loopSX, p0.y, p1.y, accent, "LS", true, 18.0f);
            drawHandle(dl, loopEX, p0.y, p1.y, accent, "LE", false, 18.0f);
        }

        dl->PopClipRect();

        if (hovered && fDragHandle == DragHandle::None) {
            const float dMin = std::min({
                std::abs(mouseX - startX),
                std::abs(mouseX - endX),
                (isClassic && params.loopEnabled) ? std::abs(mouseX - loopSX) : 1e9f,
                (isClassic && params.loopEnabled) ? std::abs(mouseX - loopEX) : 1e9f
            });
            if (dMin <= kHitPx) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        } else if (fDragHandle != DragHandle::None) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }

        // Subtle zoom hint if zoomed in
        if (fZoom > 1.01f) {
            const float barH = 4.0f;
            const float bx0 = p0.x + viewStart * canvasSize.x;
            const float bx1 = p0.x + viewEnd * canvasSize.x;
            dl->AddRectFilled(ImVec2(bx0, p1.y - barH), ImVec2(bx1, p1.y), getPadColor(params.colorIndex, 0x99));
        }

        ImGui::EndChild();
    }

private:
    enum class DragHandle { None, Start, End, LoopStart, LoopEnd };
    DragHandle fDragHandle = DragHandle::None;
    float fZoom = 1.0f;
    float fScroll = 0.0f;
    float fSliceSensitivity = 0.5f;
    int fSliceMax = 16;
    int fLastPadIndex = -1;
    bool fEditingName = false;
    bool fFocusNameNext = false;
    char fRenameBuf[64]{};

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

    static void drawHandle(ImDrawList* dl, float x, float y0, float y1, ImU32 col,
                           const char* label, bool tagRight, float yOffset = 0.0f) {
        dl->AddLine(ImVec2(x, y0), ImVec2(x, y1), col, 1.5f);
        const ImVec2 ts = ImGui::CalcTextSize(label);
        const float boxW = ts.x + 6.0f;
        const float boxH = ts.y + 2.0f;
        const float bx = tagRight ? x : (x - boxW);
        const float by = y0 + yOffset;
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + boxW, by + boxH), col);
        dl->AddText(ImVec2(bx + 3.0f, by + 1.0f), kColBg, label);
    }
};

} // namespace gridlet::ui
