Da aggiungere alla prossima release:
- vorrei l'envelope anche nei one shot
- la funzione slice non è corretta (vedi sotto)

# Task: Aggiungi Modalità Slice + "Slice to 16 Pads" in Gridlet Sampler

Integra una modalità **Slice** in stile Ableton Simpler nel motore esistente di **Gridlet Sampler** (C++ / DPF / Dear ImGui), mantenendo:
- **Zero allocazioni dinamiche, zero lock e zero I/O** nell'audio thread (`run()`).
- UI flat e minimale coerente con lo stile attuale.
- Modifiche localizzate (diff minimi): non fare refactor non richiesti.

## 1. Struttura Dati per Pad (`src/dsp/SampleData.hpp` / `PadEngine.hpp`)
Aggiungi una terza modalità di playback oltre a `Classic` e `One-Shot`: `Slice`.
Ogni pad mantiene:
- `enum class SliceBy { Transient, Regions, Manual };`
- `enum class SlicePlayback { Mono, Poly, Thru };`
- `bool sliceGateMode = false;` (`false` = Trigger, `true` = Gate)
- `float sliceSensitivity = 0.5f;` (0.0 – 1.0, per `Transient`)
- `int sliceRegions = 8;` (2 – 16, per `Regions`)
- `float sliceFadeInMs = 2.0f;` / `float sliceFadeOutMs = 5.0f;` (anti-click)
- `std::array<float, 16> sliceMarkers;` (posizioni normalizzate `[0.0 .. 1.0]`, ordinate) + `int numSlices` (fino a 16 slice).

## 2. Algoritmo di Transient Detection (off-audio thread)
Implementa una funzione pura in `src/dsp/SliceDetector.hpp`:
- Calcola energia RMS a finestre brevi (es. 5–10 ms) o envelope follower veloce/lento.
- Rileva i picchi dove `(envFast - envSlow)` supera una soglia derivata da `sliceSensitivity`.
- Applica un *refractory period* minimo (es. 40 ms) per evitare doppi trigger sullo stesso transiente.
- Restituisce al massimo **16 marker** ordinati (includendo sempre `0.0` come primo punto).
- Esegui il calcolo **solo** quando cambia il sample, `SliceBy`, `Sensitivity` o `Regions` — mai nell'audio thread.

## 3. Logica DSP di Playback (`src/dsp/Voice.hpp` / `PadEngine.hpp`)
Quando un pad è in modalità `Slice`:
- **Mapping MIDI:** mappa gli slice consecutivamente sulle note a partire da `C1` (MIDI 36 + index slice) quando il pad è in focus/chromatic slice mode.
- **Start / End:**
  - `Mono` / `Poly`: la voce parte da `sliceMarkers[i]` e si ferma a `sliceMarkers[i + 1]` (o alla fine del sample per l'ultimo slice).
  - `Thru`: parte da `sliceMarkers[i]` e continua fino alla fine del sample.
- **Choke (Mono):** in modalità `Mono`, un nuovo note-on su qualsiasi slice tronca la voce precedente applicando una micro-rampa di fade-out (2–5 ms) per evitare click.
- **Trigger vs Gate:** in `Trigger` ignora il `note-off`; in `Gate` applica subito il fade-out al rilascio del tasto.
- Applica sempre `sliceFadeInMs` e `sliceFadeOutMs` ai bordi dello slice.

## 4. Azione "Slice to 16 Pads"
Aggiungi un pulsante **`Slice → 16`** nell'inspector/barra waveform:
- Copia il riferimento allo stesso buffer audio (senza duplicare i dati in memoria) sui pad `0 .. numSlices - 1` della griglia 4x4.
- Imposta ogni pad in modalità `One-Shot` con `start = sliceMarkers[i]` e `end = sliceMarkers[i + 1]` (o `1.0` per l'ultimo), mantenendo `fadeIn`/`fadeOut` anti-click.

## 5. UI Minimale (`src/ui/WaveformWidget.hpp` & `InspectorWidget.hpp`)
- Toggle modalità: `Classic | One-Shot | Slice`.
- Quando `Slice` è attivo:
  - Mostra i controlli compatti: `Slice By` (`Transient`/`Regions`/`Manual`), `Sensitivity` (o `Regions`), `Mode` (`Mono`/`Poly`/`Thru`), `Trigger`/`Gate`, `Fade In/Out`, e il pulsante `Slice → 16`.
  - **Waveform:** disegna linee verticali sottili per ogni marker con numero (`1..16`).
    - Doppio clic su punto vuoto → aggiunge un marker (in ordine, max 16).
    - Drag della linea → sposta il marker (clamped tra marker adiacenti).
    - Doppio clic su marker (o tasto destro) → rimuove il marker.

## 6. Persistenza & Test
- Aggiorna `StateSerializer.hpp` per salvare/ripristinare `SliceBy`, `SlicePlayback`, `sliceMarkers`, `numSlices`, `fadeIn/Out` in retrocompatibilità con stati precedenti.
- Aggiungi un test unitario headless in `tests/` che verifica:
  1. `SliceDetector` su un buffer sintetico con 4 impulsi netti.
  2. Ordinamento e clamping dei marker tra `0.0` e `1.0`.
  3. Comportamento `Mono` (choke della voce precedente) vs `Thru`.

## Vincoli di Output
- Rispondi sinteticamente elencando solo i file modificati e il riepilogo del diff.
- In caso di build/test, stampa solo eventuali errori rilevanti.