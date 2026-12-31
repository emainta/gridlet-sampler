# Changelog

All notable changes to **Gridlet Sampler** are documented in this file.

## [0.5.0] - 2026-12-31

### Added
- **Three mutually exclusive main modes** (`Pads | Poly Keys | Slice`) with a dynamic UI: toolbar, waveform hints, pad labels and Inspector sections adapt to the active mode.
- **Slice range selection:** dragging the existing `S` / `E` handles chooses the sample region before slicing; `Transient` and `Regions` analyze and cut only inside `[S, E]`, anchored at `S`.
- **Clear All button** in the top bar (with confirmation modal) to clear samples, names, ranges and slices of all 64 pads.
- **Detect Pitch button:** analyzes the selected pad's sample (within `S -> E`) with a YIN-style fundamental estimator, shows the detected note/Hz/cents and asks whether to move the pad's MIDI note to that note.
- **SETTINGS tab** in the pad grid: per-bank MIDI start note and semitone spacing (`1..12`), plus `Reset All Banks`.
- **Long-name truncation** in the waveform header with `...` so names never overlap toolbar buttons; full name and duration/sample rate shown in tooltip.

### Changed
- Removed the `Slice -> 16` button; the exclusive mode selector replaces the standalone `Poly Keys` toggle.
- In `Poly Keys` mode pads now show `ROOT` / `POLY` instead of misleading note names, plus a two-octave mini keyboard highlighting the root note.
- Version bumped to `0.5.0` in `CMakeLists.txt` and `GridletPlugin.cpp`.

### Tests
- Added headless tests for ranged slicing (`[S, E]` anchoring and bounds), fundamental pitch detection (A3 sine + silence rejection), and JSON round-trip of exclusive main mode & custom bank mappings.

## [0.4.0] - 2026-12-31

### Added
- **ADSR envelope in One-Shot mode:** Attack, Decay, Sustain, Release now actually shape One-Shot playback (note-off is still ignored); transparent ADSR overlay is available in both Classic and One-Shot.
- **Ableton Simpler-style Slice mode** (`Classic | One-Shot | Slice`):
  - Mutually exclusive `Slice By` strategies: `Transient`, `Regions` (Grid), `Manual`.
  - **Live cut preview:** all cuts `1..16` are drawn on the waveform in every Slice mode; double-click empty space to add a marker, drag to move, double-click / right-click a marker to remove (marker `1` stays anchored at `0.0`).
  - **Enhanced transient slicing:** power-of-two max slice counts `2 | 4 | 8 | 16`, visible `+thresh` / `-thresh` horizontal lines, ~6 ms RMS flux onset detection with 40 ms refractory period, and **post-gain analysis** (`gainLinear = 10^(gainDb/20)`) with gain-scaled waveform so the displayed threshold matches the analyzed signal.
  - **Playback controls:** `Mono` / `Poly` / `Thru`, `Trigger` / `Gate`, dedicated anti-click `Slice Fade In` (`2.0 ms`) and `Slice Fade Out` (`5.0 ms`).
  - **Direct MIDI slice mapping:** notes `C1`..`D#2` (`36..36+numSlices-1`) trigger the corresponding slice of the selected Slice pad even with `Poly Keys` off.
  - **`Slice -> 16`** copies the current slices to pads `1..N` of the currently selected bank (`A/B/C/D`) as One-Shot pads sharing the same audio buffer (no memory duplication).
- **JSON state v3** storing all Slice parameters and markers, fully backward compatible with v1/v2 states.
- **Loader-thread sample cache** to decode a file once and share its buffer across pads.

### Changed
- Version bumped to `0.4.0` in `CMakeLists.txt` and `GridletPlugin.cpp`.
- `README.md` and `AGENT_CONTEXT.md` updated with the new Slice/ADSR controls.

### Tests
- Added 5 headless DSP test groups: `SliceDetector` (4 synthetic impulses, post-gain boost, regions), `sanitizeMarkers`, Slice playback (`Mono`/`Poly`/`Thru`, `Trigger`/`Gate`), One-Shot ADSR, and JSON v3 round-trip + v1/v2 compatibility.

## [0.3.0] - 2026-12-31

### Added
- **Extended audio format support:** `.mp3` (`dr_mp3.h`, Public Domain / MIT-0), `.ogg` (`stb_vorbis.c`, Public Domain / MIT), and `.aiff`/`.aif` (built-in 8/16/24/32-bit big-endian PCM decoder).
- **REAPER JSFX edition (`jsfx/GridletSampler.jsfx`):** lightweight EEL2 sampler with 8 voices, Classic/One-Shot, Reverse, Mono/Poly Keyboard, Start/End %, Pitch Coarse/Fine, ADSR, LP/HP filter, Pan, Gain, and Velocity Sensitivity.
- **Click-to-rename in waveform header:** click directly on the pad/sample name at the top to edit it inline (`Enter` confirms, `Esc` cancels).
- **Right-click color picker menu** on every pad in the 4x4 grid.
- **Detailed end-user feature guide** in `README.md` (including JSFX setup and VST3 cache tip).

### Fixed
- Replaced non-ASCII dashes (`–`, `—`) in UI labels (`Pads 1-16`, `INSPECTOR - PAD`) that rendered as `?` in Dear ImGui's default ASCII font atlas.
- Fixed pad rename `InputText` buffer resetting every frame while typing in `InspectorWidget.hpp`.

## [0.2.0] - 2026-12-31

### Added
- **64-pad Drum Rack (4 Banks: A / B / C / D)** with bank selector tabs and cross-bank choke groups.
- **Auto-Slicer** (Ableton-style): rhythmic grid divisions (`2 / 4 / 8 / 16 / 32`) and transient onset detection with adjustable sensitivity and max slice count.
- **Delete key shortcut:** press `Delete` / `Canc` to clear the selected pad's sample.
- **Multiple playhead cursors:** shows every active voice simultaneously in *Classic* and *Poly* modes.
- **Poly Keys mode** with configurable **Poly Root** note and **Pitch Tracks Key** toggle.
- **ZIP kit archiving:** `Save ZIP` and `Load ZIP` pack/unpack the entire kit and its referenced sample files into a portable `.zip` archive (zero external dependencies).
- **Per-pad customization:** editable pad name and 10 minimalist flat pad colors applied to pad borders, LEDs, waveform, and envelope overlay.
- **Global Autoplay toggle:** choose whether clicking a pad or loading a sample automatically auditions audio.
- **Waveform zoom & ADSR overlay:** mouse-wheel horizontal zoom (`1x–64x`), `Shift+Wheel` / middle-drag pan, double-click reset, and transparent ADSR envelope overlay with a `Show` checkbox.
- **Multi-channel output routing:** 8 stereo output buses (`Main 1/2 (LR)` + `Aux 3/4`..`Aux 15/16`); all pads default to `Main 1/2`.
- **Serato Sampler / ReaSamplOmatic5000-inspired controls:** `Vel Sens` (0–100%), per-pad `Mono` mode, non-destructive `Fade In / Fade Out` (ms), `Norm` (normalize to 0 dBFS), and `Full` (reset range).
- **Automatic dev install (`cmake/install_dev.cmake`):** optional `POST_BUILD` step copying VST3 and CLAP builds into `develop` folders for instant DAW testing.
- **Expanded headless DSP tests:** added coverage for `AutoSlicer`, multi-playheads, cross-bank choke, JSON v2, and `.zip` archive round-trips.

### Changed
- Renamed choke group labels from `C1`–`C8` to **`CHOKE1`–`CHOKE8`** (`CHK-` when off) to avoid confusion with MIDI note names.
- Compacted host parameter list (31 parameters) with state-based sync for all 64 pads for faster DAW plugin scanning.
- Separated end-user installation guide (`README.md`) from developer build instructions (`BUILD.md`).

### Fixed
- Fixed `PortGroupId` type mismatch when registering 8 stereo output buses in `GridletPlugin.cpp`.

## [0.1.0] - 2026-12-31

### Added
- Initial release of **Gridlet Sampler** (CLAP and VST3, optional LV2) under the permissive **ISC license** with zero watermark or splash screen.
- 16-pad (4×4) Drum Rack with Mute/Solo, 8 choke groups, trigger LEDs, and default General MIDI mapping (`C1`–`D#2`).
- Per-pad Simpler engine: Catmull-Rom cubic resampling, *Classic* (ADSR + loop) and *One-Shot* modes, *Reverse*, ZDF/SVF multimode filter (Off / LP / HP / BP), pan, gain, pitch coarse/fine, 8 voices per pad.
- Real-time safe audio thread (zero allocations, locks, or disk I/O in `run()`) with background WAV/FLAC decoding via `dr_libs`.
- Minimalist flat **Dear ImGui** UI with draggable Start/End/Loop handles, Windows drag & drop, and cross-platform file browser.
- Lightweight JSON state persistence and initial headless DSP unit tests.
