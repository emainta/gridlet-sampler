#pragma once

#include "GridletTheme.hpp"
#include "PadEngine.hpp"
#include "SampleData.hpp"
#include "SliceDetector.hpp"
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
    std::function<void()> onDetectPitch;
    std::function<void()> onSliceRangeCommitted;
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
              MainMode mainMode,
              int polyRoot,
              const WaveformCallbacks& cb,
              const ImVec2& size) {
        ImGui::BeginChild("##waveform_panel", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        const ImU32 accent = getPadColor(params.colorIndex);
        const ImU32 accentBg = getPadColor(params.colorIndex, 0x26);
        const ImU32 envFill = getPadColor(params.colorIndex, 0x22);
        const ImU32 envStroke = getPadColor(params.colorIndex, 0xCC);
        const bool isClassic = (params.mode == PlayMode::Classic);
        const bool isOneShot = (params.mode == PlayMode::OneShot);
        const bool isSlice = (mainMode == MainMode::Slice && params.mode == PlayMode::Slice);

        // Header toolbar with clickable inline rename on pad/sample name
        if (fLastPadIndex != padIndex) {
            fLastPadIndex = padIndex;
            fEditingName = false;
            fDragHandle = DragHandle::None;
            fDragSliceMarker = -1;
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

        // Compute actual toolbar width so long names are truncated with "..." and never overlap buttons.
        const ImGuiStyle& st = ImGui::GetStyle();
        auto btnW = [&](const char* label) -> float {
            return ImGui::CalcTextSize(label).x + st.FramePadding.x * 2.0f + st.FrameBorderSize * 2.0f;
        };
        float toolbarW = 0.0f;
        if (isSlice) {
            toolbarW += btnW("Slice") + 3.0f;
            toolbarW += ImGui::CalcTextSize("Cuts: 16").x + 10.0f;
        } else {
            toolbarW += btnW("Classic") + 2.0f + btnW("One-Shot") + 2.0f + btnW("Slice") + 5.0f;
            toolbarW += btnW("Loop") + 5.0f;
        }
        toolbarW += btnW("Rev") + 5.0f;
        toolbarW += btnW("Detect Pitch") + 3.0f + btnW("Norm") + 3.0f + btnW("Full") + 5.0f;
        toolbarW += btnW("Load") + 3.0f + btnW("Clear");

        const float availRight = ImGui::GetWindowWidth() - st.WindowPadding.x - toolbarW;
        const float maxNameW = std::clamp(availRight - ImGui::GetCursorPosX() - 8.0f, 45.0f, 300.0f);

        if (fEditingName) {
            ImGui::SetNextItemWidth(maxNameW);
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
            const std::string shown = truncateToWidth(titleName, maxNameW - 14.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImColor(kColSurfaceHi).Value);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImColor(kColSurfaceHi).Value);
            ImGui::PushStyleColor(ImGuiCol_Text, ImColor(accent).Value);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 3));
            if (ImGui::Button((shown + "##rename_btn").c_str(), ImVec2(maxNameW, 0))) {
                std::strncpy(fRenameBuf, customName.empty() ? titleName.c_str() : customName.c_str(), sizeof(fRenameBuf) - 1);
                fRenameBuf[sizeof(fRenameBuf) - 1] = '\0';
                fEditingName = true;
                fFocusNameNext = true;
            }
            if (ImGui::IsItemHovered()) {
                if (preview && preview->isValid()) {
                    ImGui::SetTooltip("%s  [%.2fs / %u Hz]  (click to rename)",
                                      titleName.c_str(), preview->getDurationSeconds(), preview->sampleRate);
                } else {
                    ImGui::SetTooltip("%s (click to rename)", titleName.c_str());
                }
            }
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(4);
        }

        ImGui::SameLine(std::max(availRight, ImGui::GetCursorPosX() + 8.0f));

        // Play mode toggles adapt dynamically to the active main mode.
        if (isSlice) {
            ImGui::BeginDisabled();
            toggleButton("Slice", true, accent);
            ImGui::EndDisabled();
            ImGui::SameLine(0, 3);
            char b[38];
            std::snprintf(b, sizeof(b), "Cuts: %d", std::clamp(params.numSlices, 1, kMaxSlices));
            ImGui::TextDisabled("%s", b);
            ImGui::SameLine(0, 5);
        } else {
            if (toggleButton("Classic", isClassic, accent)) {
                PadParams np = params; np.mode = PlayMode::Classic;
                if (cb.onParamsChanged) cb.onParamsChanged(np);
            }
            ImGui::SameLine(0, 2);
            if (toggleButton("One-Shot", isOneShot, accent)) {
                PadParams np = params; np.mode = PlayMode::OneShot;
                if (cb.onParamsChanged) cb.onParamsChanged(np);
            }
            ImGui::SameLine(0, 2);
            ImGui::BeginDisabled();
            toggleButton("Slice", false, accent);
            ImGui::EndDisabled();
            ImGui::SameLine(0, 5);

            if (!isClassic) ImGui::BeginDisabled();
            if (toggleButton("Loop", params.loopEnabled, accent)) {
                PadParams np = params; np.loopEnabled = !np.loopEnabled;
                if (cb.onParamsChanged) cb.onParamsChanged(np);
            }
            if (!isClassic) ImGui::EndDisabled();
            ImGui::SameLine(0, 5);
        }

        if (toggleButton("Rev", params.reverse, accent)) {
            PadParams np = params; np.reverse = !np.reverse;
            if (cb.onParamsChanged) cb.onParamsChanged(np);
        }
        ImGui::SameLine(0, 5);

        if (!preview || !preview->isValid()) ImGui::BeginDisabled();
        if (ImGui::Button("Detect Pitch")) {
            if (cb.onDetectPitch) cb.onDetectPitch();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Analyze fundamental note of this pad's sample");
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

        // Waveform canvas (leave room for the chromatic mini-keyboard in Poly Keys mode)
        ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        ImVec2 canvasSize = ImGui::GetContentRegionAvail();
        const float keyboardH = (mainMode == MainMode::PolyKeys) ? 42.0f : 0.0f;
        canvasSize.y = std::max(40.0f, canvasSize.y - keyboardH);
        canvasSize.x = std::max(40.0f, canvasSize.x);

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
            fDragSliceMarker = -1;
            if (keyboardH > 0.0f) {
                drawMiniKeyboard(dl, ImVec2(p0.x, p1.y + 4.0f), canvasSize.x, keyboardH - 4.0f, polyRoot, accent);
            }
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
        // Double click resets zoom (non-Slice modes)
        if (hovered && !isSlice && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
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

        // Post-gain scaling matches SliceDetector's post-gain analysis so threshold
        // lines and visible peaks represent exactly the same signal.
        const float gainLinear = std::pow(10.0f, std::clamp(params.gainDb, -48.0f, 12.0f) / 20.0f);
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
            const float yTop = midY - std::clamp(pk.maxVal * gainLinear, -1.0f, 1.0f) * halfH;
            const float yBot = midY - std::clamp(pk.minVal * gainLinear, -1.0f, 1.0f) * halfH;
            dl->AddLine(ImVec2(p0.x + static_cast<float>(x), yTop),
                        ImVec2(p0.x + static_cast<float>(x), std::max(yTop + 1.0f, yBot)),
                        col, 1.0f);
        }

        // Transparent ADSR envelope overlay (Classic and One-Shot when Show is ON)
        if ((isClassic || isOneShot) && showEnvOverlay && endX > startX + 8.0f) {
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

        // Slice mode: threshold lines + live numbered cut lines 1..16 inside [S, E]
        constexpr float kHitPx = 7.0f;
        std::array<float, kMaxSlices> cutX{};
        const int numSlices = std::clamp(params.numSlices, 1, kMaxSlices);
        if (isSlice) {
            if (params.sliceBy == SliceBy::Transient && params.sliceThresholdAmp > 0.0f) {
                const float thr = std::clamp(params.sliceThresholdAmp, 0.0f, 1.0f) * halfH;
                const ImU32 thrCol = getPadColor(params.colorIndex, 0xBB);
                const float tx0 = std::max(p0.x, startX);
                const float tx1 = std::min(p1.x, endX);
                if (tx1 > tx0) {
                    dl->AddLine(ImVec2(tx0, midY - thr), ImVec2(tx1, midY - thr), thrCol, 1.0f);
                    dl->AddLine(ImVec2(tx0, midY + thr), ImVec2(tx1, midY + thr), thrCol, 1.0f);
                    dl->AddText(ImVec2(tx1 - 56.0f, midY - thr - 12.0f), thrCol, "+thresh");
                    dl->AddText(ImVec2(tx1 - 56.0f, midY + thr + 2.0f), thrCol, "-thresh");
                }
            }

            for (int i = 0; i < numSlices; ++i) {
                cutX[static_cast<size_t>(i)] = normToX(params.sliceMarkers[static_cast<size_t>(i)]);
                const float cx = cutX[static_cast<size_t>(i)];
                if (cx < p0.x - 2.0f || cx > p1.x + 2.0f) continue;
                const bool hot = (fDragSliceMarker == i) || (hovered && std::abs(mouseX - cx) <= kHitPx);
                const ImU32 cutCol = hot ? accent : IM_COL32(0xE6, 0xEA, 0xF2, 0x7A);
                dl->AddLine(ImVec2(cx, p0.y), ImVec2(cx, p1.y), cutCol, hot ? 2.0f : 1.0f);
                char lbl[4];
                std::snprintf(lbl, sizeof(lbl), "%d", i + 1);
                dl->AddText(ImVec2(cx + 3.0f, p0.y + 2.0f), hot ? accent : IM_COL32(0xE6, 0xEA, 0xF2, 0xCC), lbl);
            }
        }

        // Draw ALL active voice playhead cursors
        for (int v = 0; v < kVoicesPerPad; ++v) {
            const float ph = playheads[static_cast<size_t>(v)];
            if (ph >= 0.0f && ph <= 1.0f) {
                const float phX = normToX(ph);
                if (phX >= p0.x - 2.0f && phX <= p1.x + 2.0f) {
                    dl->AddLine(ImVec2(phX, p0.y), ImVec2(phX, p1.y), IM_COL32(0xFF, 0xFF, 0xFF, 0xD8), 1.5f);
                }
            }
        }

        const float mouseNorm = xToNorm(mouseX);

        // Start/End handles are always available; in Slice mode they define the
        // region in which slicing happens (transients or grid).
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !isSlice) {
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

        if (isSlice) {
            // Start/End take precedence over slice markers when dragging
            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                const float dStart = std::abs(mouseX - startX);
                const float dEnd = std::abs(mouseX - endX);
                if (std::min(dStart, dEnd) <= kHitPx) {
                    fDragHandle = (dStart <= dEnd) ? DragHandle::Start : DragHandle::End;
                    fDragSliceMarker = -1;
                } else {
                    fDragHandle = DragHandle::None;
                    int best = -1;
                    float bestD = kHitPx;
                    for (int i = 1; i < numSlices; ++i) {
                        const float d = std::abs(mouseX - cutX[static_cast<size_t>(i)]);
                        if (d <= bestD) { best = i; bestD = d; }
                    }
                    fDragSliceMarker = best;
                }
            }

            if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
                std::min(std::abs(mouseX - startX), std::abs(mouseX - endX)) > kHitPx) {
                PadParams np = params;
                int hit = -1;
                float bestD = kHitPx;
                for (int i = 1; i < np.numSlices; ++i) {
                    const float d = std::abs(mouseX - cutX[static_cast<size_t>(i)]);
                    if (d <= bestD) { hit = i; bestD = d; }
                }
                if (hit > 0) {
                    for (int i = hit; i < np.numSlices - 1; ++i) {
                        np.sliceMarkers[static_cast<size_t>(i)] = np.sliceMarkers[static_cast<size_t>(i + 1)];
                    }
                    --np.numSlices;
                    np.sliceBy = SliceBy::Manual;
                    SliceDetector::sanitizeMarkers(np.sliceMarkers, np.numSlices, np.startNorm, np.endNorm);
                    if (cb.onParamsChanged) cb.onParamsChanged(np);
                    fDragSliceMarker = -1;
                } else if (np.numSlices < kMaxSlices &&
                           mouseNorm > np.startNorm + 0.002f && mouseNorm < np.endNorm - 0.002f) {
                    np.sliceMarkers[static_cast<size_t>(np.numSlices)] = mouseNorm;
                    ++np.numSlices;
                    np.sliceBy = SliceBy::Manual;
                    SliceDetector::sanitizeMarkers(np.sliceMarkers, np.numSlices, np.startNorm, np.endNorm);
                    if (cb.onParamsChanged) cb.onParamsChanged(np);
                }
            }

            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                int hit = -1;
                float bestD = kHitPx;
                for (int i = 1; i < numSlices; ++i) {
                    const float d = std::abs(mouseX - cutX[static_cast<size_t>(i)]);
                    if (d <= bestD) { hit = i; bestD = d; }
                }
                if (hit > 0) {
                    PadParams np = params;
                    for (int i = hit; i < np.numSlices - 1; ++i) {
                        np.sliceMarkers[static_cast<size_t>(i)] = np.sliceMarkers[static_cast<size_t>(i + 1)];
                    }
                    --np.numSlices;
                    np.sliceBy = SliceBy::Manual;
                    SliceDetector::sanitizeMarkers(np.sliceMarkers, np.numSlices, np.startNorm, np.endNorm);
                    if (cb.onParamsChanged) cb.onParamsChanged(np);
                }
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
                // Final range committed: force exact slice recomputation on release
                if (cb.onSliceRangeCommitted) cb.onSliceRangeCommitted();
            }
        }

        if (isSlice && fDragSliceMarker > 0 && fDragSliceMarker < numSlices) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                PadParams np = params;
                const int idx = fDragSliceMarker;
                const float lo = np.sliceMarkers[static_cast<size_t>(idx - 1)] + 0.002f;
                const float hi = (idx + 1 < np.numSlices)
                    ? np.sliceMarkers[static_cast<size_t>(idx + 1)] - 0.002f
                    : np.endNorm - 0.002f;
                np.sliceMarkers[static_cast<size_t>(idx)] = std::clamp(mouseNorm, lo, std::max(lo, hi));
                np.sliceBy = SliceBy::Manual;
                if (cb.onParamsChanged) cb.onParamsChanged(np);
            } else {
                fDragSliceMarker = -1;
            }
        }

        drawHandle(dl, startX, p0.y, p1.y, isSlice ? accent : kColText, "S", true);
        drawHandle(dl, endX,   p0.y, p1.y, isSlice ? accent : kColText, "E", false);
        if (isClassic && params.loopEnabled) {
            drawHandle(dl, loopSX, p0.y, p1.y, accent, "LS", true, 18.0f);
            drawHandle(dl, loopEX, p0.y, p1.y, accent, "LE", false, 18.0f);
        }

        // Contextual hint in Poly Keys mode
        if (mainMode == MainMode::PolyKeys) {
            char hint[96];
            std::snprintf(hint, sizeof(hint), "POLY KEYS: chromatic on PAD %02d (click another pad to change source)", padIndex + 1);
            dl->AddText(ImVec2(p0.x + 8.0f, p1.y - 16.0f), getPadColor(params.colorIndex, 0xDD), hint);
        }

        dl->PopClipRect();

        if (hovered) {
            bool resizeCursor = false;
            if (fDragHandle != DragHandle::None) resizeCursor = true;
            else if (std::min(std::abs(mouseX - startX), std::abs(mouseX - endX)) <= kHitPx) resizeCursor = true;
            else if (isSlice && fDragSliceMarker > 0) resizeCursor = true;
            else if (!isSlice && isClassic && params.loopEnabled &&
                     std::min(std::abs(mouseX - loopSX), std::abs(mouseX - loopEX)) <= kHitPx) resizeCursor = true;
            if (resizeCursor) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }

        // Subtle zoom hint if zoomed in
        if (fZoom > 1.01f) {
            const float barH = 4.0f;
            const float bx0 = p0.x + viewStart * canvasSize.x;
            const float bx1 = p0.x + viewEnd * canvasSize.x;
            dl->AddRectFilled(ImVec2(bx0, p1.y - barH), ImVec2(bx1, p1.y), getPadColor(params.colorIndex, 0x99));
        }

        if (keyboardH > 0.0f) {
            drawMiniKeyboard(dl, ImVec2(p0.x, p1.y + 4.0f), canvasSize.x, keyboardH - 4.0f, polyRoot, accent);
        }

        ImGui::EndChild();
    }

private:
    enum class DragHandle { None, Start, End, LoopStart, LoopEnd };
    DragHandle fDragHandle = DragHandle::None;
    int fDragSliceMarker = -1;
    float fZoom = 1.0f;
    float fScroll = 0.0f;
    int fLastPadIndex = -1;
    bool fEditingName = false;
    bool fFocusNameNext = false;
    char fRenameBuf[64]{};

    static std::string truncateToWidth(const std::string& text, float maxWidth) {
        if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth) return text;
        const std::string dots = "...";
        const float dotsW = ImGui::CalcTextSize(dots.c_str()).x;
        std::string out = text;
        while (!out.empty() && ImGui::CalcTextSize(out.c_str()).x + dotsW > maxWidth) {
            out.pop_back();
        }
        return out + dots;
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

    // Two-octave visual keyboard for Poly Keys mode, with root key highlighted.
    static void drawMiniKeyboard(ImDrawList* dl, ImVec2 pos, float width, float height,
                                 int root, ImU32 accent) {
        static constexpr int kWhiteSemis[7] = {0, 2, 4, 5, 7, 9, 11};
        static constexpr int kBlackAfterWhite[5] = {0, 1, 3, 4, 5}; // black key between white i and i+1
        const int baseC = ((root / 12) - 1) * 12; // C one octave below root (2 octaves total)
        const float wk = width / 14.0f;

        for (int i = 0; i < 14; ++i) {
            const int semi = baseC + kWhiteSemis[i % 7];
            const ImVec2 k0(pos.x + i * wk, pos.y);
            const ImVec2 k1(pos.x + (i + 1) * wk - 1.0f, pos.y + height);
            const bool isRoot = (semi == root);
            dl->AddRectFilled(k0, k1, isRoot ? accent : IM_COL32(0xE0, 0xE3, 0xE8, 0xFF));
            dl->AddRect(k0, k1, kColBorder);
            char lbl[8];
            std::snprintf(lbl, sizeof(lbl), "%s", (i % 7 == 0) ? "C" : "");
            if (lbl[0]) {
                dl->AddText(ImVec2(k0.x + 3.0f, k1.y - 12.0f), kColBg, lbl);
            }
        }
        for (int oct = 0; oct < 2; ++oct) {
            for (int b = 0; b < 5; ++b) {
                const float bx = pos.x + (oct * 7 + kBlackAfterWhite[b] + 1) * wk - wk * 0.32f;
                dl->AddRectFilled(ImVec2(bx, pos.y), ImVec2(bx + wk * 0.64f, pos.y + height * 0.62f),
                                  IM_COL32(0x14, 0x16, 0x1B, 0xFF));
            }
        }
    }
};

} // namespace gridlet::ui
