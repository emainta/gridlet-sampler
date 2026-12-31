#include "DistrhoUI.hpp"
#include "Window.hpp"

#include "ChokeManager.hpp"
#include "GridletParams.hpp"
#include "GridletTheme.hpp"
#include "InspectorWidget.hpp"
#include "KitArchive.hpp"
#include "PadGridWidget.hpp"
#include "PitchDetector.hpp"
#include "SampleData.hpp"
#include "SliceDetector.hpp"
#include "StateSerializer.hpp"
#include "WaveformWidget.hpp"

#include "imgui.h"
#include "backends/imgui_impl_opengl2.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
  #include <windows.h>
  #include <shellapi.h>
#endif

START_NAMESPACE_DISTRHO

class GridletUI : public UI {
public:
    GridletUI()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT) {
        for (int i = 0; i < gridlet::kNumPads; ++i) {
            fPads[static_cast<size_t>(i)].midiNote = 36 + i;
            fPads[static_cast<size_t>(i)].rootNote = 60;
            fPads[static_cast<size_t>(i)].outBus = 0;
        }
        fBankLeds.fill(0.0f);
        fPlayheads.fill(-1.0f);

        IMGUI_CHECKVERSION();
        fImGuiCtx = ImGui::CreateContext();
        ImGui::SetCurrentContext(fImGuiCtx);

        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

        gridlet::ui::applyTheme();
        ImGui_ImplOpenGL2_Init();
        fImGuiInitialized = true;

#if defined(_WIN32)
        attachWin32DropTarget();
#endif
    }

    ~GridletUI() override {
#if defined(_WIN32)
        detachWin32DropTarget();
#endif
        if (fImGuiInitialized) {
            ImGui::SetCurrentContext(fImGuiCtx);
            ImGui_ImplOpenGL2_Shutdown();
            ImGui::DestroyContext(fImGuiCtx);
            fImGuiCtx = nullptr;
            fImGuiInitialized = false;
        }
    }

protected:
    void parameterChanged(uint32_t index, float value) override {
        using namespace gridlet;

        if (index == kParamSelectedPad) {
            fSelectedPad = std::clamp(static_cast<int>(std::lround(value)), 0, kNumPads - 1);
            repaint();
            return;
        }
        if (index == kParamSelectedBank) {
            fSelectedBank = std::clamp(static_cast<int>(std::lround(value)), 0, kNumBanks - 1);
            repaint();
            return;
        }
        if (index == kParamPolyMode) {
            fPolyMode = (value >= 0.5f);
            if (fPolyMode) fSliceMode = false;
            repaint();
            return;
        }
        if (index == kParamSliceMode) {
            fSliceMode = (value >= 0.5f);
            if (fSliceMode) fPolyMode = false;
            repaint();
            return;
        }
        if (index == kParamAutoplay) {
            fAutoplay = (value >= 0.5f);
            repaint();
            return;
        }
        if (index == kParamMasterGainDb) {
            fMasterGainDb = std::clamp(value, -48.0f, 12.0f);
            repaint();
            return;
        }
        if (index == kParamPreviewTrigger) {
            fPreviewCounter = static_cast<uint32_t>(std::max(0.0f, std::round(value)));
            return;
        }
        if (index == kParamShowEnvOverlay) {
            fShowEnvOverlay = (value >= 0.5f);
            repaint();
            return;
        }
        if (index >= kLedParamsBase && index < kPlayheadParamsBase) {
            fBankLeds[index - kLedParamsBase] = value;
            repaint();
            return;
        }
        if (index >= kPlayheadParamsBase && index < kParamSliceMode) {
            fPlayheads[index - kPlayheadParamsBase] = value;
            repaint();
            return;
        }
    }

    void stateChanged(const char* key, const char* value) override {
        if (!key) return;
        const std::string k(key);
        const std::string v = value ? value : "";

        if (k == gridlet::kStateKitJson && !v.empty()) {
            gridlet::KitState ks;
            if (gridlet::StateSerializer::deserialize(v, ks)) {
                applyKitStateLocal(ks);
                repaint();
            }
        }
    }

    void uiFileBrowserSelected(const char* filename) override {
        if (!filename || filename[0] == '\0') return;
        std::string path(filename);

        switch (fFileBrowserAction) {
        case BrowserAction::LoadSample:
            assignSampleToPad(fFileBrowserTargetPad, path);
            if (fAutoplay) triggerAudition();
            break;
        case BrowserAction::SaveZip: {
            if (path.size() < 4 || path.substr(path.size() - 4) != ".zip") {
                path += ".zip";
            }
            const gridlet::KitState ks = buildCurrentKitState();
            gridlet::KitArchive::saveKitZip(path, ks);
            break;
        }
        case BrowserAction::LoadZip: {
            gridlet::KitState ks;
            if (gridlet::KitArchive::loadKitZip(path, ks)) {
                applyKitStateLocal(ks);
                pushFullKitStateToPlugin(ks);
                repaint();
            }
            break;
        }
        }
    }

    void uiIdle() override {
        drainPendingDrops();
        repaint();
    }

    void onDisplay() override {
        if (!fImGuiInitialized || !fImGuiCtx) return;

        ImGui::SetCurrentContext(fImGuiCtx);
        ImGuiIO& io = ImGui::GetIO();

        const float w = static_cast<float>(getWidth());
        const float h = static_cast<float>(getHeight());
        if (w <= 0.0f || h <= 0.0f) return;

        io.DisplaySize = ImVec2(w, h);
        io.DeltaTime = 1.0f / 60.0f;

        glViewport(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h));
        glClearColor(0.071f, 0.075f, 0.086f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        ImGui_ImplOpenGL2_NewFrame();
        ImGui::NewFrame();

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(w, h));
        ImGui::Begin("##gridlet_root", nullptr,
                     ImGuiWindowFlags_NoDecoration |
                     ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

        drawTopBar();

        const gridlet::ui::MainMode mainMode = currentMainMode();
        const float spacing = 8.0f;
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float waveH = std::max(160.0f, std::floor(avail.y * 0.39f));
        const float bottomH = std::max(180.0f, avail.y - waveH - spacing);
        const float gridW = std::max(320.0f, std::floor(avail.x * 0.54f));
        const float inspW = std::max(260.0f, avail.x - gridW - spacing);

        // Waveform panel
        gridlet::ui::WaveformCallbacks wfCb;
        wfCb.onParamsChanged = [this](const gridlet::PadParams& updated) {
            applyPadParams(fSelectedPad, updated);
        };
        wfCb.onNameChanged = [this](const std::string& newName) {
            fPadNames[static_cast<size_t>(fSelectedPad)] = newName;
            pushPadPatch(fSelectedPad);
        };
        wfCb.onLoadClick = [this]() {
            fFileBrowserAction = BrowserAction::LoadSample;
            fFileBrowserTargetPad = fSelectedPad;
            FileBrowserOptions opts;
            opts.title = "Load Audio Sample (.wav, .flac, .mp3, .ogg, .aiff)";
            openFileBrowser(opts);
        };
        wfCb.onClearClick = [this]() {
            clearPadSample(fSelectedPad);
        };
        wfCb.onNormalizeClick = [this]() {
            normalizeSelectedPad();
        };
        wfCb.onDetectPitch = [this]() {
            detectPitchSelectedPad();
        };
        wfCb.onSliceRangeCommitted = [this]() {
            recomputeSlicePreview(fSelectedPad, true);
            pushPadPatch(fSelectedPad);
        };

        const gridlet::SampleData* activePreview = fPreviews[static_cast<size_t>(fSelectedPad)].get();
        fWaveform.draw(fSelectedPad,
                       fPads[static_cast<size_t>(fSelectedPad)],
                       fPadNames[static_cast<size_t>(fSelectedPad)],
                       activePreview,
                       fSamplePaths[static_cast<size_t>(fSelectedPad)],
                       fPlayheads,
                       fShowEnvOverlay,
                       mainMode,
                       fPads[static_cast<size_t>(fSelectedPad)].rootNote,
                       wfCb,
                       ImVec2(avail.x, waveH));

        ImGui::Dummy(ImVec2(0, spacing - ImGui::GetStyle().ItemSpacing.y));

        // 4x4 Pad Grid with Bank A/B/C/D + SETTINGS tabs
        gridlet::ui::PadGridCallbacks pgCb;
        pgCb.onSelectBank = [this](int bank) {
            fSettingsTab = false;
            fSelectedBank = std::clamp(bank, 0, gridlet::kNumBanks - 1);
            setParameterValue(gridlet::kParamSelectedBank, static_cast<float>(fSelectedBank));
            fBankLeds.fill(0.0f);
        };
        pgCb.onOpenSettings = [this]() {
            fSettingsTab = true;
        };
        pgCb.onSelectPad = [this](int pad) {
            const bool changed = (pad != fSelectedPad);
            const int prevPad = fSelectedPad;
            fSelectedPad = std::clamp(pad, 0, gridlet::kNumPads - 1);
            setParameterValue(gridlet::kParamSelectedPad, static_cast<float>(fSelectedPad));
            if (changed) {
                fWaveform.resetView();
                if (fSliceMode && fPads[static_cast<size_t>(fSelectedPad)].mode != gridlet::PlayMode::Slice) {
                    gridlet::PadParams np = fPads[static_cast<size_t>(fSelectedPad)];
                    np.mode = gridlet::PlayMode::Slice;
                    applyPadParams(fSelectedPad, np);
                }
                if (fSliceMode && fPads[static_cast<size_t>(prevPad)].mode == gridlet::PlayMode::Slice) {
                    recomputeSlicePreview(prevPad);
                }
            }
            if (fAutoplay) triggerAudition();
        };
        pgCb.onPadParamsChanged = [this](int pad, const gridlet::PadParams& updated) {
            applyPadParams(pad, updated);
        };
        pgCb.onApplyBankMapping = [this](int bank, int start, int spacingSt) {
            applyBankMapping(bank, start, spacingSt);
        };
        pgCb.onApplyAllBankMappings = [this]() {
            for (int b = 0; b < gridlet::kNumBanks; ++b) {
                applyBankMapping(b, 36 + b * gridlet::kPadsPerBank, 1);
            }
        };

        const int padGridTab = fSettingsTab ? gridlet::kNumBanks : fSelectedBank;
        const gridlet::PadParams& sel = fPads[static_cast<size_t>(fSelectedPad)];
        fPadGrid.draw(padGridTab,
                      fSelectedPad,
                      mainMode,
                      sel.rootNote,
                      sel.numSlices,
                      fSelectedPad,
                      fPads,
                      fSampleNames,
                      fPadNames,
                      fBankLeds,
                      buildBankSettings(),
                      pgCb,
                      ImVec2(gridW, bottomH));

        ImGui::SameLine(0, spacing);

        // Inspector panel (adapts dynamically to the active main mode)
        gridlet::ui::InspectorCallbacks icb;
        icb.onParamsChanged = [this](const gridlet::PadParams& updated) {
            applyPadParams(fSelectedPad, updated);
        };
        icb.onNameChanged = [this](const std::string& newName) {
            fPadNames[static_cast<size_t>(fSelectedPad)] = newName;
            pushPadPatch(fSelectedPad);
        };
        icb.onShowEnvChanged = [this](bool show) {
            fShowEnvOverlay = show;
            setParameterValue(gridlet::kParamShowEnvOverlay, show ? 1.0f : 0.0f);
        };

        fInspector.draw(fSelectedPad,
                        sel,
                        fPadNames[static_cast<size_t>(fSelectedPad)],
                        fShowEnvOverlay,
                        mainMode,
                        sel.rootNote,
                        icb,
                        ImVec2(inspW, bottomH));

        ImGui::End();

        drawModals();
        ImGui::Render();
        ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
    }

    bool onMouse(const MouseEvent& ev) override {
        if (!fImGuiCtx) return false;
        ImGui::SetCurrentContext(fImGuiCtx);
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(static_cast<float>(ev.pos.getX()), static_cast<float>(ev.pos.getY()));
        int btn = 0;
        if (ev.button == 1) btn = 0;
        else if (ev.button == 2) btn = 1;
        else if (ev.button == 3) btn = 2;
        io.AddMouseButtonEvent(btn, ev.press);
        repaint();
        return io.WantCaptureMouse;
    }

    bool onMotion(const MotionEvent& ev) override {
        if (!fImGuiCtx) return false;
        ImGui::SetCurrentContext(fImGuiCtx);
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(static_cast<float>(ev.pos.getX()), static_cast<float>(ev.pos.getY()));
        repaint();
        return io.WantCaptureMouse;
    }

    bool onScroll(const ScrollEvent& ev) override {
        if (!fImGuiCtx) return false;
        ImGui::SetCurrentContext(fImGuiCtx);
        ImGuiIO& io = ImGui::GetIO();
        io.AddMouseWheelEvent(ev.delta.getX(), ev.delta.getY());
        repaint();
        return io.WantCaptureMouse;
    }

    bool onCharacterInput(const CharacterInputEvent& ev) override {
        if (!fImGuiCtx) return false;
        ImGui::SetCurrentContext(fImGuiCtx);
        ImGuiIO& io = ImGui::GetIO();
        io.AddInputCharacter(ev.character);
        repaint();
        return io.WantCaptureKeyboard;
    }

    bool onKeyboard(const KeyboardEvent& ev) override {
        if (!fImGuiCtx) return false;
        ImGui::SetCurrentContext(fImGuiCtx);
        ImGuiIO& io = ImGui::GetIO();
        ImGuiKey key = mapKey(ev.key);

        const bool modalOpen = fPendingPitchPrompt || fPendingPitchError || fPendingClearAll;
        if (ev.press && key == ImGuiKey_Delete && !io.WantTextInput && !modalOpen) {
            clearPadSample(fSelectedPad);
            repaint();
            return true;
        }

        if (key != ImGuiKey_None) {
            io.AddKeyEvent(key, ev.press);
        }
        io.AddKeyEvent(ImGuiMod_Shift, (ev.mod & kModifierShift) != 0);
        io.AddKeyEvent(ImGuiMod_Ctrl, (ev.mod & kModifierControl) != 0);
        repaint();
        return io.WantCaptureKeyboard;
    }

    void onResize(const ResizeEvent& ev) override {
        UI::onResize(ev);
        repaint();
    }

private:
    enum class BrowserAction { LoadSample, SaveZip, LoadZip };

    gridlet::ui::MainMode currentMainMode() const noexcept {
        if (fSliceMode) return gridlet::ui::MainMode::Slice;
        if (fPolyMode) return gridlet::ui::MainMode::PolyKeys;
        return gridlet::ui::MainMode::Pads;
    }

    void setMainMode(gridlet::ui::MainMode mode) {
        if (currentMainMode() == mode) return;
        if (currentMainMode() == gridlet::ui::MainMode::Slice) {
            for (int i = 0; i < gridlet::kNumPads; ++i) {
                gridlet::PadParams& np = fPads[static_cast<size_t>(i)];
                if (np.mode == gridlet::PlayMode::Slice) {
                    np.mode = gridlet::PlayMode::OneShot;
                    pushPadPatch(i);
                }
            }
        }
        fSliceMode = (mode == gridlet::ui::MainMode::Slice);
        fPolyMode = (mode == gridlet::ui::MainMode::PolyKeys);
        setParameterValue(gridlet::kParamPolyMode, fPolyMode ? 1.0f : 0.0f);
        setParameterValue(gridlet::kParamSliceMode, fSliceMode ? 1.0f : 0.0f);
        if (fSliceMode) {
            gridlet::PadParams np = fPads[static_cast<size_t>(fSelectedPad)];
            if (np.mode != gridlet::PlayMode::Slice) {
                np.mode = gridlet::PlayMode::Slice;
                applyPadParams(fSelectedPad, np);
            }
        }
        repaint();
    }

    void drawTopBar() {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImColor(gridlet::ui::kColAccent).Value, "GRIDLET");
        ImGui::SameLine(0, 4);
        ImGui::TextUnformatted("SAMPLER");
        ImGui::SameLine(0, 14);

        // Three mutually exclusive main modes: Pads / Poly Keys / Slice
        const gridlet::ui::MainMode mode = currentMainMode();
        if (headerToggle("Pads", mode == gridlet::ui::MainMode::Pads)) {
            setMainMode(gridlet::ui::MainMode::Pads);
        }
        ImGui::SameLine(0, 3);
        if (headerToggle("Poly Keys", mode == gridlet::ui::MainMode::PolyKeys)) {
            setMainMode(gridlet::ui::MainMode::PolyKeys);
        }
        ImGui::SameLine(0, 3);
        if (headerToggle("Slice", mode == gridlet::ui::MainMode::Slice)) {
            setMainMode(gridlet::ui::MainMode::Slice);
        }
        ImGui::SameLine(0, 8);

        if (headerToggle("Autoplay", fAutoplay)) {
            fAutoplay = !fAutoplay;
            setParameterValue(gridlet::kParamAutoplay, fAutoplay ? 1.0f : 0.0f);
        }
        ImGui::SameLine(0, 8);

        if (ImGui::Button("Save ZIP")) {
            fFileBrowserAction = BrowserAction::SaveZip;
            FileBrowserOptions opts;
            opts.saving = true;
            opts.title = "Save Kit Archive (.zip)";
            openFileBrowser(opts);
        }
        ImGui::SameLine(0, 4);
        if (ImGui::Button("Load ZIP")) {
            fFileBrowserAction = BrowserAction::LoadZip;
            FileBrowserOptions opts;
            opts.saving = false;
            opts.title = "Load Kit Archive (.zip)";
            openFileBrowser(opts);
        }
        ImGui::SameLine(0, 4);
        if (ImGui::Button("Clear All")) {
            fPendingClearAll = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear all 64 pads");

        // Right-aligned Master Gain slider
        const float masterW = 170.0f;
        const float rx = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - masterW;
        if (rx > ImGui::GetCursorPosX() + 10.0f) ImGui::SameLine(rx);
        else ImGui::SameLine();

        ImGui::SetNextItemWidth(115.0f);
        float mg = fMasterGainDb;
        if (ImGui::SliderFloat("Master", &mg, -48.0f, 12.0f, "%.1f dB")) {
            fMasterGainDb = mg;
            setParameterValue(gridlet::kParamMasterGainDb, mg);
        }
    }

    void drawModals() {
        if (fPendingClearAll) {
            ImGui::OpenPopup("Clear All Pads?");
            fPendingClearAll = false;
        }
        if (ImGui::BeginPopupModal("Clear All Pads?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Remove all samples and names from the 64 pads?");
            ImGui::Spacing();
            if (ImGui::Button("Yes, Clear All", ImVec2(120, 0))) {
                clearAllPads();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, 8);
            if (ImGui::Button("Cancel", ImVec2(90, 0))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (fPendingPitchPrompt) {
            ImGui::OpenPopup("Detected Fundamental");
            fPendingPitchPrompt = false;
        }
        char title[64];
        std::snprintf(title, sizeof(title), "Detected Fundamental - PAD %02d", fPitchPromptPad + 1);
        if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            char noteBuf[16];
            gridlet::ui::midiNoteName(fPitchPromptMidi, noteBuf, sizeof(noteBuf));
            ImGui::Text("Fundamental: %s (%.2f Hz, %+.0f cents)", noteBuf, fPitchPromptFreq, fPitchPromptCents);
            ImGui::Text("Current MIDI note: %d", fPads[static_cast<size_t>(fPitchPromptPad)].midiNote);
            ImGui::Spacing();
            ImGui::Text("Move this pad's MIDI note to %s (%d)?", noteBuf, fPitchPromptMidi);
            ImGui::Spacing();
            if (ImGui::Button("Yes, Move Note", ImVec2(130, 0))) {
                gridlet::PadParams np = fPads[static_cast<size_t>(fPitchPromptPad)];
                np.midiNote = fPitchPromptMidi;
                applyPadParams(fPitchPromptPad, np);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, 8);
            if (ImGui::Button("Cancel", ImVec2(90, 0))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (fPendingPitchError) {
            ImGui::OpenPopup("Pitch Detection");
            fPendingPitchError = false;
        }
        if (ImGui::BeginPopupModal("Pitch Detection", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Could not detect a clear fundamental in the selected range.");
            ImGui::Spacing();
            if (ImGui::Button("OK", ImVec2(90, 0))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    static bool headerToggle(const char* label, bool active) {
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImColor(gridlet::ui::kColAccent).Value);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImColor(gridlet::ui::kColAccent).Value);
            ImGui::PushStyleColor(ImGuiCol_Text, ImColor(gridlet::ui::kColBg).Value);
        }
        const bool clicked = ImGui::Button(label);
        if (active) ImGui::PopStyleColor(3);
        return clicked;
    }

    void triggerAudition() {
        fPreviewCounter += 1;
        setParameterValue(gridlet::kParamPreviewTrigger, static_cast<float>(fPreviewCounter));
    }

    void pushPadPatch(int pad) {
        if (pad < 0 || pad >= gridlet::kNumPads) return;
        const std::string json = gridlet::StateSerializer::serializePad(
            fPads[static_cast<size_t>(pad)],
            fSamplePaths[static_cast<size_t>(pad)],
            fPadNames[static_cast<size_t>(pad)]);
        const std::string msg = std::to_string(pad) + "|" + json;
        setState(gridlet::kStatePadPatch, msg.c_str());
    }

    void pushFullKitStateToPlugin(const gridlet::KitState& ks) {
        const std::string json = gridlet::StateSerializer::serialize(ks);
        setState(gridlet::kStateKitJson, json.c_str());
    }

    gridlet::KitState buildCurrentKitState() const {
        gridlet::KitState ks;
        ks.selectedPad = fSelectedPad;
        ks.selectedBank = fSelectedBank;
        ks.polyMode = fPolyMode;
        ks.sliceMode = fSliceMode;
        ks.autoplay = fAutoplay;
        ks.showEnvOverlay = fShowEnvOverlay;
        ks.masterGainDb = fMasterGainDb;
        ks.pads = fPads;
        ks.samplePaths = fSamplePaths;
        ks.padNames = fPadNames;
        return ks;
    }

    void applyKitStateLocal(const gridlet::KitState& ks) {
        fSelectedPad = ks.selectedPad;
        fSelectedBank = ks.selectedBank;
        fPolyMode = ks.polyMode && !ks.sliceMode;
        fSliceMode = ks.sliceMode;
        fAutoplay = ks.autoplay;
        fShowEnvOverlay = ks.showEnvOverlay;
        fMasterGainDb = ks.masterGainDb;
        fPads = ks.pads;
        fPadNames = ks.padNames;
        for (int i = 0; i < gridlet::kNumPads; ++i) {
            if (ks.samplePaths[static_cast<size_t>(i)] != fSamplePaths[static_cast<size_t>(i)]) {
                loadPreviewForPad(i, ks.samplePaths[static_cast<size_t>(i)]);
            }
            recomputeSlicePreview(i, true);
        }
    }

    void assignSampleToPad(int pad, const std::string& path) {
        if (pad < 0 || pad >= gridlet::kNumPads) return;
        const std::string msg = std::to_string(pad) + "|" + path;
        setState(gridlet::kStateLoadSample, msg.c_str());
        loadPreviewForPad(pad, path);
        recomputeSlicePreview(pad, true);
        repaint();
    }

    void clearPadSample(int pad) {
        if (pad < 0 || pad >= gridlet::kNumPads) return;
        assignSampleToPad(pad, "");
        fPadNames[static_cast<size_t>(pad)].clear();
        fPads[static_cast<size_t>(pad)].startNorm = 0.0f;
        fPads[static_cast<size_t>(pad)].endNorm = 1.0f;
        pushPadPatch(pad);
        repaint();
    }

    void clearAllPads() {
        for (int i = 0; i < gridlet::kNumPads; ++i) {
            gridlet::PadParams& p = fPads[static_cast<size_t>(i)];
            fSamplePaths[static_cast<size_t>(i)].clear();
            fSampleNames[static_cast<size_t>(i)].clear();
            fPadNames[static_cast<size_t>(i)].clear();
            fPreviews[static_cast<size_t>(i)].reset();
            p.startNorm = 0.0f;
            p.endNorm = 1.0f;
            p.loopStartNorm = 0.0f;
            p.loopEndNorm = 1.0f;
            p.loopEnabled = false;
            p.mode = gridlet::PlayMode::OneShot;
            p.sliceMarkers = gridlet::SliceDetector::singleSlice().markers;
            p.numSlices = 1;
            p.sliceThresholdAmp = 0.25f;
            const std::string msg = std::to_string(i) + "|";
            setState(gridlet::kStateLoadSample, msg.c_str());
        }
        pushFullKitStateToPlugin(buildCurrentKitState());
        repaint();
    }

    void normalizeSelectedPad() {
        const auto* sample = fPreviews[static_cast<size_t>(fSelectedPad)].get();
        if (!sample || !sample->isValid()) return;
        const float peak = sample->computePeakAmplitude();
        if (peak < 1e-5f) return;
        const float gainDb = std::clamp(-20.0f * std::log10(peak), -48.0f, 12.0f);
        fPads[static_cast<size_t>(fSelectedPad)].gainDb = gainDb;
        recomputeSlicePreview(fSelectedPad, true); // post-gain transient analysis
        pushPadPatch(fSelectedPad);
        repaint();
    }

    void detectPitchSelectedPad() {
        const auto* sample = fPreviews[static_cast<size_t>(fSelectedPad)].get();
        if (!sample || !sample->isValid()) {
            fPendingPitchError = true;
            return;
        }
        const gridlet::PadParams& p = fPads[static_cast<size_t>(fSelectedPad)];
        const gridlet::PitchResult res = gridlet::detectFundamental(*sample, p.startNorm, p.endNorm);
        if (!res.valid) {
            fPendingPitchError = true;
            return;
        }
        fPitchPromptPad = fSelectedPad;
        fPitchPromptMidi = std::clamp(static_cast<int>(std::lround(res.midiNote)), 0, 127);
        fPitchPromptFreq = res.frequency;
        fPitchPromptCents = res.cents;
        fPendingPitchPrompt = true;
        repaint();
    }

    int padSpacing(int bank) const noexcept {
        const int base = bank * gridlet::kPadsPerBank;
        const int step = fPads[static_cast<size_t>(base + 1)].midiNote - fPads[static_cast<size_t>(base)].midiNote;
        return std::clamp(step, 1, 12);
    }

    gridlet::ui::PadGridSettings buildBankSettings() const {
        gridlet::ui::PadGridSettings s;
        for (int b = 0; b < gridlet::kNumBanks; ++b) {
            s.startNotes[static_cast<size_t>(b)] = fPads[static_cast<size_t>(b * gridlet::kPadsPerBank)].midiNote;
            s.spacings[static_cast<size_t>(b)] = padSpacing(b);
        }
        return s;
    }

    void applyBankMapping(int bank, int start, int spacingSt) {
        if (bank < 0 || bank >= gridlet::kNumBanks) return;
        start = std::clamp(start, 0, 127);
        spacingSt = std::clamp(spacingSt, 1, 12);
        const int base = bank * gridlet::kPadsPerBank;
        for (int i = 0; i < gridlet::kPadsPerBank; ++i) {
            fPads[static_cast<size_t>(base + i)].midiNote = std::clamp(start + i * spacingSt, 0, 127);
        }
        pushFullKitStateToPlugin(buildCurrentKitState());
        repaint();
    }

    void applyPadParams(int pad, gridlet::PadParams updated) {
        if (pad < 0 || pad >= gridlet::kNumPads) return;
        const bool enteringSlice = (updated.mode == gridlet::PlayMode::Slice &&
                                    fPads[static_cast<size_t>(pad)].mode != gridlet::PlayMode::Slice);
        if (enteringSlice) {
            updated.sliceBy = gridlet::SliceBy::Transient;
        }
        fPads[static_cast<size_t>(pad)] = updated;
        if (updated.mode == gridlet::PlayMode::Slice) {
            recomputeSlicePreview(pad);
        }
        pushPadPatch(pad);
    }

    // Off-audio-thread live recalculation of markers, threshold and Start/End anchor.
    // Full transient detection is throttled while dragging S/E for responsiveness;
    // releasing the handle triggers an exact final recomputation.
    void recomputeSlicePreview(int pad, bool force = false) {
        if (pad < 0 || pad >= gridlet::kNumPads) return;
        gridlet::PadParams& p = fPads[static_cast<size_t>(pad)];
        if (p.mode != gridlet::PlayMode::Slice) return;
        const gridlet::SampleData* sample = fPreviews[static_cast<size_t>(pad)].get();
        if (!sample || !sample->isValid()) return;

        const bool rangeChanged = (p.startNorm != fLastSliceStart[static_cast<size_t>(pad)] ||
                                   p.endNorm != fLastSliceEnd[static_cast<size_t>(pad)]);
        const auto now = std::chrono::steady_clock::now();
        if (!force && rangeChanged && p.sliceBy == gridlet::SliceBy::Transient &&
            now - fLastTransientCalc < std::chrono::milliseconds(90)) {
            gridlet::SliceDetector::sanitizeMarkers(p.sliceMarkers, p.numSlices, p.startNorm, p.endNorm);
            return;
        }

        gridlet::SliceResult res = gridlet::SliceDetector::singleSlice(p.startNorm);
        switch (p.sliceBy) {
        case gridlet::SliceBy::Transient:
            fLastTransientCalc = now;
            res = gridlet::SliceDetector::detectTransients(*sample, p.sliceSensitivity,
                                                           p.sliceMaxSlices, p.gainDb,
                                                           p.startNorm, p.endNorm);
            break;
        case gridlet::SliceBy::Regions:
            res = gridlet::SliceDetector::detectRegions(p.sliceRegions, p.startNorm, p.endNorm);
            break;
        case gridlet::SliceBy::Manual:
            res.markers = p.sliceMarkers;
            res.numSlices = p.numSlices;
            res.thresholdAmp = p.sliceThresholdAmp;
            gridlet::SliceDetector::sanitizeMarkers(res.markers, res.numSlices, p.startNorm, p.endNorm);
            break;
        }
        p.sliceMarkers = res.markers;
        p.numSlices = res.numSlices;
        p.sliceThresholdAmp = res.thresholdAmp;
        fLastSliceStart[static_cast<size_t>(pad)] = p.startNorm;
        fLastSliceEnd[static_cast<size_t>(pad)] = p.endNorm;
    }

    void loadPreviewForPad(int pad, const std::string& path) {
        if (pad < 0 || pad >= gridlet::kNumPads) return;
        fSamplePaths[static_cast<size_t>(pad)] = path;
        if (path.empty()) {
            fPreviews[static_cast<size_t>(pad)].reset();
            fSampleNames[static_cast<size_t>(pad)].clear();
            return;
        }
        fSampleNames[static_cast<size_t>(pad)] = gridlet::SampleData::extractDisplayName(path);
        auto it = fPreviewCache.find(path);
        if (it == fPreviewCache.end()) {
            auto sample = gridlet::loadSampleFromFile(path, nullptr);
            if (sample) {
                it = fPreviewCache.emplace(path, std::shared_ptr<gridlet::SampleData>(std::move(sample))).first;
            }
        }
        fPreviews[static_cast<size_t>(pad)] = (it != fPreviewCache.end()) ? it->second : nullptr;
    }

    struct DropEvent {
        int pad = -1;
        std::string path;
    };

    void drainPendingDrops() {
        std::vector<DropEvent> drops;
        {
            std::lock_guard<std::mutex> lock(fDropMutex);
            if (fPendingDrops.empty()) return;
            drops.swap(fPendingDrops);
        }
        for (const auto& d : drops) {
            const int targetPad = (d.pad >= 0 && d.pad < gridlet::kNumPads) ? d.pad : fSelectedPad;
            assignSampleToPad(targetPad, d.path);
            if (targetPad != fSelectedPad) {
                fSelectedPad = targetPad;
                setParameterValue(gridlet::kParamSelectedPad, static_cast<float>(targetPad));
                fWaveform.resetView();
            }
            if (fAutoplay) triggerAudition();
        }
    }

    static ImGuiKey mapKey(uint32_t k) {
        switch (k) {
        case kKeyBackspace: return ImGuiKey_Backspace;
        case kKeyDelete:    return ImGuiKey_Delete;
        case kKeyEnter:     return ImGuiKey_Enter;
        case kKeyEscape:    return ImGuiKey_Escape;
        case kKeyLeft:      return ImGuiKey_LeftArrow;
        case kKeyRight:     return ImGuiKey_RightArrow;
        case kKeyUp:        return ImGuiKey_UpArrow;
        case kKeyDown:      return ImGuiKey_DownArrow;
        case kKeyHome:      return ImGuiKey_Home;
        case kKeyEnd:       return ImGuiKey_End;
        case kKeyTab:       return ImGuiKey_Tab;
        case ' ':           return ImGuiKey_Space;
        default:
            if (k >= 'a' && k <= 'z') return static_cast<ImGuiKey>(ImGuiKey_A + (k - 'a'));
            if (k >= 'A' && k <= 'Z') return static_cast<ImGuiKey>(ImGuiKey_A + (k - 'A'));
            if (k >= '0' && k <= '9') return static_cast<ImGuiKey>(ImGuiKey_0 + (k - '0'));
            return ImGuiKey_None;
        }
    }

#if defined(_WIN32)
    static LRESULT CALLBACK dropWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<GridletUI*>(GetPropA(hwnd, "GridletUIPtr"));
        if (msg == WM_DROPFILES && self) {
            HDROP hDrop = reinterpret_cast<HDROP>(wp);
            POINT pt{};
            DragQueryPoint(hDrop, &pt);
            const UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
            if (count > 0) {
                const UINT len = DragQueryFileW(hDrop, 0, nullptr, 0);
                std::wstring wpath(len + 1, L'\0');
                if (DragQueryFileW(hDrop, 0, wpath.data(), len + 1) > 0) {
                    const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, wpath.c_str(), -1, nullptr, 0, nullptr, nullptr);
                    std::string path;
                    if (utf8Len > 1) {
                        path.resize(static_cast<size_t>(utf8Len - 1));
                        WideCharToMultiByte(CP_UTF8, 0, wpath.c_str(), -1, path.data(), utf8Len, nullptr, nullptr);
                    }
                    const int hit = self->fPadGrid.hitTestPad(static_cast<float>(pt.x), static_cast<float>(pt.y));
                    std::lock_guard<std::mutex> lock(self->fDropMutex);
                    self->fPendingDrops.push_back({hit, path});
                }
            }
            DragFinish(hDrop);
            return 0;
        }
        if (self && self->fOrigWndProc) {
            return CallWindowProcA(self->fOrigWndProc, hwnd, msg, wp, lp);
        }
        return DefWindowProcA(hwnd, msg, wp, lp);
    }

    void attachWin32DropTarget() {
        HWND hwnd = reinterpret_cast<HWND>(getWindow().getNativeWindowHandle());
        if (!hwnd) return;
        fHwnd = hwnd;
        DragAcceptFiles(hwnd, TRUE);
        SetPropA(hwnd, "GridletUIPtr", this);
        fOrigWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrA(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(dropWndProc)));
    }

    void detachWin32DropTarget() {
        if (fHwnd && fOrigWndProc) {
            SetWindowLongPtrA(fHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(fOrigWndProc));
            RemovePropA(fHwnd, "GridletUIPtr");
            DragAcceptFiles(fHwnd, FALSE);
        }
        fHwnd = nullptr;
        fOrigWndProc = nullptr;
    }

    HWND fHwnd = nullptr;
    WNDPROC fOrigWndProc = nullptr;
#endif

    ImGuiContext* fImGuiCtx = nullptr;
    bool fImGuiInitialized = false;

    int fSelectedPad = 0;
    int fSelectedBank = 0;
    int fFileBrowserTargetPad = 0;
    BrowserAction fFileBrowserAction = BrowserAction::LoadSample;
    bool fPolyMode = false;
    bool fSliceMode = false;
    bool fSettingsTab = false;
    bool fAutoplay = true;
    bool fShowEnvOverlay = true;
    float fMasterGainDb = 0.0f;
    uint32_t fPreviewCounter = 0;

    bool fPendingClearAll = false;
    bool fPendingPitchPrompt = false;
    bool fPendingPitchError = false;
    int fPitchPromptPad = 0;
    int fPitchPromptMidi = 60;
    float fPitchPromptFreq = 261.63f;
    float fPitchPromptCents = 0.0f;

    std::array<gridlet::PadParams, gridlet::kNumPads> fPads{};
    std::array<std::string, gridlet::kNumPads> fSamplePaths{};
    std::array<std::string, gridlet::kNumPads> fSampleNames{};
    std::array<std::string, gridlet::kNumPads> fPadNames{};
    std::array<std::shared_ptr<gridlet::SampleData>, gridlet::kNumPads> fPreviews{};
    std::unordered_map<std::string, std::shared_ptr<gridlet::SampleData>> fPreviewCache;
    std::array<float, gridlet::kPadsPerBank> fBankLeds{};
    std::array<float, gridlet::kVoicesPerPad> fPlayheads{};
    std::array<float, gridlet::kNumPads> fLastSliceStart{};
    std::array<float, gridlet::kNumPads> fLastSliceEnd{};
    std::chrono::steady_clock::time_point fLastTransientCalc{};

    gridlet::ui::WaveformWidget fWaveform;
    gridlet::ui::PadGridWidget fPadGrid;
    gridlet::ui::InspectorWidget fInspector;

    std::mutex fDropMutex;
    std::vector<DropEvent> fPendingDrops;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GridletUI)
};

UI* createUI() {
    return new GridletUI();
}

END_NAMESPACE_DISTRHO
