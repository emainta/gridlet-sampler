#pragma once

#include "imgui.h"
#include <array>
#include <cstdio>

namespace gridlet::ui {

// Three mutually exclusive top-level working modes.
enum class MainMode : int {
    Pads = 0,     // 4x4 drum rack, per-pad MIDI notes
    PolyKeys = 1, // Chromatic keyboard on the selected pad
    Slice = 2     // Ableton Simpler-style slicing on the selected pad
};

constexpr ImU32 kColBg        = IM_COL32(0x12, 0x13, 0x16, 0xFF);
constexpr ImU32 kColSurface   = IM_COL32(0x1A, 0x1C, 0x21, 0xFF);
constexpr ImU32 kColSurfaceHi = IM_COL32(0x22, 0x25, 0x2C, 0xFF);
constexpr ImU32 kColBorder    = IM_COL32(0x2C, 0x30, 0x3A, 0xFF);
constexpr ImU32 kColText      = IM_COL32(0xE6, 0xE8, 0xEC, 0xFF);
constexpr ImU32 kColTextDim   = IM_COL32(0x8A, 0x91, 0x9F, 0xFF);
constexpr ImU32 kColAccent    = IM_COL32(0x4F, 0xA3, 0xB8, 0xFF);
constexpr ImU32 kColAccentDim = IM_COL32(0x4F, 0xA3, 0xB8, 0x55);
constexpr ImU32 kColAccentBg  = IM_COL32(0x4F, 0xA3, 0xB8, 0x26);
constexpr ImU32 kColMuted     = IM_COL32(0x55, 0x5A, 0x66, 0xFF);

// 10 sober, minimalist flat colors for per-pad customization
constexpr int kNumPadColors = 10;

inline ImU32 getPadColor(int index, uint8_t alpha = 0xFF) {
    static constexpr uint8_t kPalette[kNumPadColors][3] = {
        {0x4F, 0xA3, 0xB8}, // 0: Cyan (default)
        {0xD9, 0x9B, 0x38}, // 1: Amber
        {0xC9, 0x64, 0x5B}, // 2: Coral
        {0x6E, 0xAD, 0x7A}, // 3: Sage
        {0x8E, 0x7C, 0xC3}, // 4: Violet
        {0x5A, 0x8F, 0xC7}, // 5: Steel Blue
        {0xC7, 0x7F, 0xA8}, // 6: Dusty Rose
        {0xB8, 0xB2, 0x56}, // 7: Olive Gold
        {0x4D, 0xB3, 0x9E}, // 8: Teal
        {0x8F, 0x97, 0xA6}, // 9: Slate
    };
    const int i = (index >= 0 && index < kNumPadColors) ? index : 0;
    return IM_COL32(kPalette[i][0], kPalette[i][1], kPalette[i][2], alpha);
}

inline void applyTheme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 0.0f;
    s.ChildRounding     = 2.0f;
    s.FrameRounding     = 2.0f;
    s.PopupRounding     = 2.0f;
    s.ScrollbarRounding = 2.0f;
    s.GrabRounding      = 2.0f;
    s.TabRounding       = 2.0f;
    s.WindowBorderSize  = 0.0f;
    s.ChildBorderSize   = 1.0f;
    s.FrameBorderSize   = 1.0f;
    s.ItemSpacing       = ImVec2(6.0f, 5.0f);
    s.FramePadding      = ImVec2(6.0f, 3.0f);
    s.WindowPadding     = ImVec2(10.0f, 10.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]            = ImColor(kColBg).Value;
    c[ImGuiCol_ChildBg]             = ImColor(kColSurface).Value;
    c[ImGuiCol_PopupBg]             = ImColor(kColSurfaceHi).Value;
    c[ImGuiCol_Border]              = ImColor(kColBorder).Value;
    c[ImGuiCol_BorderShadow]        = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_Text]                = ImColor(kColText).Value;
    c[ImGuiCol_TextDisabled]        = ImColor(kColTextDim).Value;
    c[ImGuiCol_FrameBg]             = ImColor(kColBg).Value;
    c[ImGuiCol_FrameBgHovered]      = ImColor(kColSurfaceHi).Value;
    c[ImGuiCol_FrameBgActive]       = ImColor(0x28, 0x2C, 0x35, 0xFF).Value;
    c[ImGuiCol_Button]              = ImColor(kColSurfaceHi).Value;
    c[ImGuiCol_ButtonHovered]       = ImColor(0x2B, 0x30, 0x3A, 0xFF).Value;
    c[ImGuiCol_ButtonActive]        = ImColor(kColAccentDim).Value;
    c[ImGuiCol_SliderGrab]          = ImColor(kColAccent).Value;
    c[ImGuiCol_SliderGrabActive]    = ImColor(0x6D, 0xBF, 0xD4, 0xFF).Value;
    c[ImGuiCol_CheckMark]           = ImColor(kColAccent).Value;
    c[ImGuiCol_Header]              = ImColor(kColAccentBg).Value;
    c[ImGuiCol_HeaderHovered]       = ImColor(kColAccentDim).Value;
    c[ImGuiCol_HeaderActive]        = ImColor(kColAccent).Value;
    c[ImGuiCol_Separator]           = ImColor(kColBorder).Value;
    c[ImGuiCol_TitleBg]             = ImColor(kColSurface).Value;
    c[ImGuiCol_TitleBgActive]       = ImColor(kColSurface).Value;
}

inline void midiNoteName(int note, char* buf, size_t bufSize) {
    static const char* kNotes[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    const int octave = (note / 12) - 2; // C1 = 36
    std::snprintf(buf, bufSize, "%s%d", kNotes[note % 12], octave);
}

} // namespace gridlet::ui
