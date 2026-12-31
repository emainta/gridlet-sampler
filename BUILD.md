# Gridlet Sampler — Build & Developer Guide

This guide is for developers who want to compile **Gridlet Sampler** from source, run tests, or contribute.  
For end-user installation instructions, see [README.md](README.md).

---

## Requirements

- **CMake** >= 3.16
- **C++17 compiler** (MSVC 2019+, GCC 9+, or Clang 10+)
- **Git** (with DPF's `pugl` submodule)
- **OpenGL** headers/libraries:
  - Windows / macOS: included with the OS SDK
  - Linux (Debian/Ubuntu): `sudo apt install libgl1-mesa-dev libx11-dev libxrandr-dev libxcursor-dev`

### Cloning with submodules

```bash
git clone --recursive https://github.com/gridlet-sampler/gridlet-sampler.git
cd gridlet-sampler
```

If already cloned without `--recursive`, make sure DPF's `pugl` submodule is initialized:

```bash
git -C third_party/DPF submodule update --init --depth 1 dgl/src/pugl-upstream
```

---

## Build Commands

### Windows (MSVC / Ninja)

Run from a **Developer Command Prompt for VS** (or initialize `vcvars64.bat`):

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# Run headless DSP unit tests
ctest --test-dir build --output-on-failure -C Release
```

### Linux

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

ctest --test-dir build --output-on-failure
```

### macOS

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

ctest --test-dir build --output-on-failure
```

---

## CMake Options

| Option | Default | Description |
| --- | --- | --- |
| `GRIDLET_BUILD_CLAP` | `ON` | Build CLAP plugin (`build/bin/GridletSampler.clap`) |
| `GRIDLET_BUILD_VST3` | `ON` | Build VST3 bundle (`build/bin/GridletSampler.vst3`) |
| `GRIDLET_BUILD_LV2` | `OFF` | Build optional LV2 bundle |
| `GRIDLET_BUILD_TESTS` | `ON` | Build headless DSP unit tests (`gridlet_tests`) |
| `GRIDLET_AUTO_INSTALL_DEV` | `ON` | Copy built VST3 & CLAP into `develop/` folders after build via `cmake/install_dev.cmake` |

Example without auto-copy (useful for CI/release packaging):

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DGRIDLET_AUTO_INSTALL_DEV=OFF
```

### Auto-install `develop/` destinations

- **Windows VST3:** `C:\Program Files\Common Files\VST3\develop\` (fallback: `%LOCALAPPDATA%\Programs\Common\VST3\develop\`)
- **Windows CLAP:** `C:\Program Files\Common Files\CLAP\develop\` (fallback: `%LOCALAPPDATA%\Programs\Common\CLAP\develop\`)
- **Linux:** `~/.vst3/develop/` and `~/.clap/develop/`
- **macOS:** `~/Library/Audio/Plug-Ins/VST3/develop/` and `~/Library/Audio/Plug-Ins/CLAP/develop/`

---

## Dependencies & Licensing

| Component | Purpose | License |
| --- | --- | --- |
| **Gridlet Sampler** | Plugin source code | **ISC** (`LICENSE`) |
| [DPF](https://github.com/DISTRHO/DPF) | CLAP / VST3 / LV2 integration & OpenGL windowing | **ISC** |
| [Dear ImGui](https://github.com/ocornut/imgui) (`v1.91.5`) | Minimalist flat UI | **MIT** |
| [dr_libs](https://github.com/mackron/dr_libs) (`dr_wav.h`, `dr_flac.h`) | Single-header WAV & FLAC decoding | **Public Domain / MIT-0** |

Zero GPL, LGPL, or commercial-fee dependencies are used.

---

## Repository Structure

```text
gridlet-sampler/
├── CMakeLists.txt
├── LICENSE
├── CHANGELOG.md
├── README.md          # End-user installation guide
├── BUILD.md           # This developer build guide
├── cmake/
│   └── install_dev.cmake
├── third_party/
│   ├── DPF/
│   ├── imgui/
│   └── dr_libs/
├── src/
│   ├── dsp/           # AutoSlicer, ChokeManager, Envelope, Filter, PadEngine, SampleData, SampleLoader, Voice
│   ├── plugin/        # DistrhoPluginInfo.h, GridletParams.hpp, GridletPlugin.cpp, KitArchive.hpp, StateSerializer.hpp
│   └── ui/            # GridletTheme.hpp, GridletUI.cpp, InspectorWidget.hpp, PadGridWidget.hpp, WaveformWidget.hpp
└── tests/
    └── dsp_tests.cpp
```

---

## Known Limitations

- **OS Drag & Drop:** Native `WM_DROPFILES` drag & drop is implemented on Windows; on Linux/macOS use the **Load** button (DPF cross-platform file browser).
- **Audio Formats:** Currently supports `.wav` and `.flac`.
- **ZIP Archives:** Uses uncompressed PKZip STORE (no zlib dependency) — ideal for fast saving/loading and FLAC files.
- **Crossfade Looping:** Forward loop wraps immediately without crossfade smoothing.
