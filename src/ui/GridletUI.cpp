#include "DistrhoUI.hpp"
#include "Window.hpp"

#include "AutoSlicer.hpp"
#include "ChokeManager.hpp"
#include "GridletParams.hpp"
#include "GridletTheme.hpp"
#include "InspectorWidget.hpp"
#include "KitArchive.hpp"
#include "PadGridWidget.hpp"
#include "SampleData.hpp"
#include "StateSerializer.hpp"
#include "WaveformWidget.hpp"

#include "imgui.h"
#include "backends/imgui_impl_opengl2.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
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
        if (index >= kPlayheadParamsBase && index < kTotalParams) {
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

        const float spacing = 8.0f;
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float waveH = std::max(160.0f, std::floor(avail.y * 0.39f));
        const float bottomH = std::max(180.0f, avail.y - waveH - spacing);
        const float gridW = std::max(320.0f, std::floor(avail.x * 0.54f));
        const float inspW = std::max(260.0f, avail.x - gridW - spacing);

        // Waveform panel
        gridlet::ui::WaveformCallbacks wfCb;
        wfCb.onParamsChanged = [this](const gridlet::PadParams& updated) {
            fPads[static_cast<size_t>(fSelectedPad)] = updated;
            pushPadPatch(fSelectedPad);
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
        wfCb.onSliceGrid = [this](int numSlices) {
            sliceSelectedPadByGrid(numSlices);
        };
        wfCb.onSliceTransients = [this](float sens, int maxSlices) {
            sliceSelectedPadByTransients(sens, maxSlices);
        };

        const gridlet::SampleData* activePreview = fPreviews[static_cast<size_t>(fSelectedPad)].get();
        fWaveform.draw(fSelectedPad,
                       fPads[static_cast<size_t>(fSelectedPad)],
                       fPadNames[static_cast<size_t>(fSelectedPad)],
                       activePreview,
                       fSamplePaths[static_cast<size_t>(fSelectedPad)],
                       fPlayheads,
                       fShowEnvOverlay,
                       wfCb,
                       ImVec2(avail.x, waveH));

        ImGui::Dummy(ImVec2(0, spacing - ImGui::GetStyle().ItemSpacing.y));

        // 4x4 Pad Grid with Bank A/B/C/D tabs
        gridlet::ui::PadGridCallbacks pgCb;
        pgCb.onSelectBank = [this](int bank) {
            fSelectedBank = std::clamp(bank, 0, gridlet::kNumBanks - 1);
            setParameterValue(gridlet::kParamSelectedBank, static_cast<float>(fSelectedBank));
            fBankLeds.fill(0.0f);
        };
        pgCb.onSelectPad = [this](int pad) {
            const bool changed = (pad != fSelectedPad);
            fSelectedPad = std::clamp(pad, 0, gridlet::kNumPads - 1);
            setParameterValue(gridlet::kParamSelectedPad, static_cast<float>(fSelectedPad));
            if (changed) fWaveform.resetView();
            if (fAutoplay) triggerAudition();
        };
        pgCb.onPadParamsChanged = [this](int pad, const gridlet::PadParams& updated) {
            fPads[static_cast<size_t>(pad)] = updated;
            pushPadPatch(pad);
        };

        fPadGrid.draw(fSelectedBank, fSelectedPad, fPads, fSampleNames, fPadNames, fBankLeds,
                      pgCb, ImVec2(gridW, bottomH));

        ImGui::SameLine(0, spacing);

        // Inspector panel
        gridlet::ui::InspectorCallbacks icb;
        icb.onParamsChanged = [this](const gridlet::PadParams& updated) {
            fPads[static_cast<size_t>(fSelectedPad)] = updated;
            pushPadPatch(fSelectedPad);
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
                        fPads[static_cast<size_t>(fSelectedPad)],
                        fPadNames[static_cast<size_t>(fSelectedPad)],
                        fShowEnvOverlay,
                        icb,
                        ImVec2(inspW, bottomH));

        ImGui::End();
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

        // Delete / Canc key clears selected pad sample when not editing text
        if (ev.press && key == ImGuiKey_Delete && !io.WantTextInput) {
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

    void drawTopBar() {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImColor(gridlet::ui::kColAccent).Value, "GRIDLET");
        ImGui::SameLine(0, 4);
        ImGui::TextUnformatted("SAMPLER");
        ImGui::SameLine(0, 14);

        // Poly Keyboard mode toggle
        if (headerToggle("Poly Keys", fPolyMode)) {
            fPolyMode = !fPolyMode;
            setParameterValue(gridlet::kParamPolyMode, fPolyMode ? 1.0f : 0.0f);
        }
        ImGui::SameLine(0, 5);

        // Global Autoplay toggle
        if (headerToggle("Autoplay", fAutoplay)) {
            fAutoplay = !fAutoplay;
            setParameterValue(gridlet::kParamAutoplay, fAutoplay ? 1.0f : 0.0f);
        }
        ImGui::SameLine(0, 10);

        // Save/Load Kit ZIP buttons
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

        // Right-aligned Master Gain slider
        const float masterW = 185.0f;
        const float rx = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - masterW;
        if (rx > ImGui::GetCursorPosX() + 10.0f) ImGui::SameLine(rx);
        else ImGui::SameLine();

        ImGui::SetNextItemWidth(125.0f);
        float mg = fMasterGainDb;
        if (ImGui::SliderFloat("Master", &mg, -48.0f, 12.0f, "%.1f dB")) {
            fMasterGainDb = mg;
            setParameterValue(gridlet::kParamMasterGainDb, mg);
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
        fPolyMode = ks.polyMode;
        fAutoplay = ks.autoplay;
        fShowEnvOverlay = ks.showEnvOverlay;
        fMasterGainDb = ks.masterGainDb;
        fPads = ks.pads;
        fPadNames = ks.padNames;
        for (int i = 0; i < gridlet::kNumPads; ++i) {
            if (ks.samplePaths[static_cast<size_t>(i)] != fSamplePaths[static_cast<size_t>(i)]) {
                loadPreviewForPad(i, ks.samplePaths[static_cast<size_t>(i)]);
            }
        }
    }

    void assignSampleToPad(int pad, const std::string& path) {
        if (pad < 0 || pad >= gridlet::kNumPads) return;
        const std::string msg = std::to_string(pad) + "|" + path;
        setState(gridlet::kStateLoadSample, msg.c_str());
        loadPreviewForPad(pad, path);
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

    void normalizeSelectedPad() {
        const auto* sample = fPreviews[static_cast<size_t>(fSelectedPad)].get();
        if (!sample || !sample->isValid()) return;
        const float peak = sample->computePeakAmplitude();
        if (peak < 1e-5f) return;
        const float gainDb = std::clamp(-20.0f * std::log10(peak), -48.0f, 12.0f);
        fPads[static_cast<size_t>(fSelectedPad)].gainDb = gainDb;
        pushPadPatch(fSelectedPad);
        repaint();
    }

    void applySlices(const std::vector<gridlet::SliceRegion>& slices) {
        if (slices.empty()) return;
        const int srcPad = fSelectedPad;
        const std::string srcPath = fSamplePaths[static_cast<size_t>(srcPad)];
        if (srcPath.empty()) return;
        const gridlet::PadParams baseParams = fPads[static_cast<size_t>(srcPad)];
        const std::string baseName = !fPadNames[static_cast<size_t>(srcPad)].empty()
                                         ? fPadNames[static_cast<size_t>(srcPad)]
                                         : fSampleNames[static_cast<size_t>(srcPad)];

        for (size_t i = 0; i < slices.size(); ++i) {
            const int dstPad = srcPad + static_cast<int>(i);
            if (dstPad >= gridlet::kNumPads) break;
            gridlet::PadParams np = baseParams;
            np.startNorm = slices[i].startNorm;
            np.endNorm = slices[i].endNorm;
            np.loopStartNorm = slices[i].startNorm;
            np.loopEndNorm = slices[i].endNorm;
            np.midiNote = fPads[static_cast<size_t>(dstPad)].midiNote;
            fPads[static_cast<size_t>(dstPad)] = np;
            fSamplePaths[static_cast<size_t>(dstPad)] = srcPath;
            fSampleNames[static_cast<size_t>(dstPad)] = gridlet::SampleData::extractDisplayName(srcPath);
            if (dstPad != srcPad) {
                loadPreviewForPad(dstPad, srcPath);
            }
            char nameBuf[48];
            std::snprintf(nameBuf, sizeof(nameBuf), "%s %zu", baseName.substr(0, 8).c_str(), i + 1);
            fPadNames[static_cast<size_t>(dstPad)] = nameBuf;
        }
        pushFullKitStateToPlugin(buildCurrentKitState());
        repaint();
    }

    void sliceSelectedPadByGrid(int numSlices) {
        const auto& p = fPads[static_cast<size_t>(fSelectedPad)];
        auto slices = gridlet::AutoSlicer::sliceByGrid(numSlices, p.startNorm, p.endNorm);
        applySlices(slices);
    }

    void sliceSelectedPadByTransients(float sensitivity, int maxSlices) {
        const auto* sample = fPreviews[static_cast<size_t>(fSelectedPad)].get();
        if (!sample || !sample->isValid()) return;
        const auto& p = fPads[static_cast<size_t>(fSelectedPad)];
        auto slices = gridlet::AutoSlicer::sliceByTransients(*sample, sensitivity, maxSlices, p.startNorm, p.endNorm);
        applySlices(slices);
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
        auto sample = gridlet::loadSampleFromFile(path, nullptr);
        if (sample) fPreviews[static_cast<size_t>(pad)] = std::move(sample);
        else fPreviews[static_cast<size_t>(pad)].reset();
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
    bool fAutoplay = true;
    bool fShowEnvOverlay = true;
    float fMasterGainDb = 0.0f;
    uint32_t fPreviewCounter = 0;

    std::array<gridlet::PadParams, gridlet::kNumPads> fPads{};
    std::array<std::string, gridlet::kNumPads> fSamplePaths{};
    std::array<std::string, gridlet::kNumPads> fSampleNames{};
    std::array<std::string, gridlet::kNumPads> fPadNames{};
    std::array<std::unique_ptr<gridlet::SampleData>, gridlet::kNumPads> fPreviews{};
    std::array<float, gridlet::kPadsPerBank> fBankLeds{};
    std::array<float, gridlet::kVoicesPerPad> fPlayheads{};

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
