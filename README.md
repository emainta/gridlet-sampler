# Gridlet Sampler

**Gridlet Sampler** è un plugin audio gratuito (**VST3** e **CLAP**, più versione **JSFX** per REAPER) che unisce un **Drum Rack a 64 pad** (4 banchi da 16) e un **sampler in stile Simpler** con Auto-Slice, salvataggio kit in `.zip` e zero watermark.

> Vuoi compilarlo da te partendo dal codice sorgente? Leggi [BUILD.md](BUILD.md).  
> Novità delle versioni: vedi [CHANGELOG.md](CHANGELOG.md).

---

## Come installare il plugin

### Windows
1. Scarica il pacchetto di **Gridlet Sampler** (estrai lo `.zip` se presente).
2. Copia i file nelle cartelle dei plugin:
   - **VST3:** copia la cartella `GridletSampler.vst3` dentro  
     `C:\Program Files\Common Files\VST3\`
   - **CLAP:** copia il file `GridletSampler.clap` dentro  
     `C:\Program Files\Common Files\CLAP\`  
     *(oppure dentro `%LOCALAPPDATA%\Programs\Common\CLAP\` se Windows chiede i permessi di amministratore)*
3. Apri la tua DAW (es. **REAPER**, Ableton Live, Bitwig, FL Studio).
4. Fai **Clear cache / Re-scan** dei plugin dalle preferenze audio/plugin.

> **Suggerimento per REAPER (VST3):** se sostituisci una vecchia versione mentre REAPER è aperto, Windows può bloccare il file `.vst3`. Chiudi REAPER prima di aggiornare e poi fai **Re-scan** (`Options -> Preferences -> Plug-ins -> VST -> Re-scan`).

### macOS
1. Copia `GridletSampler.vst3` in `~/Library/Audio/Plug-Ins/VST3/`.
2. Copia `GridletSampler.clap` in `~/Library/Audio/Plug-Ins/CLAP/`.
3. Riavvia la DAW e fai una nuova scansione dei plugin.

### Linux
1. Copia `GridletSampler.vst3` in `~/.vst3/`.
2. Copia `GridletSampler.clap` in `~/.clap/`.
3. Riavvia la DAW e fai una nuova scansione dei plugin.

### Versione JSFX per REAPER (opzionale)
1. In REAPER vai su `Options -> Show REAPER resource path in explorer/finder`.
2. Copia [`jsfx/GridletSampler.jsfx`](jsfx/GridletSampler.jsfx) nella cartella `Effects/`.
3. Metti i tuoi file `.wav` in `Data/gridlet_samples/` dentro la cartella risorse di REAPER.
4. Su una traccia strumento inserisci **JS: Gridlet Sampler (JSFX Edition)**.

---

## Formati audio supportati

Puoi caricare file audio in formato:
- **`.wav`**, **`.flac`**, **`.mp3`**, **`.ogg`**, **`.aiff` / `.aif`**

Trascinali direttamente su un pad (Windows) oppure premi **Load** nella barra della waveform.

---

## Guida completa alle funzioni

### Barra superiore
- **Modalita' principali (mutuamente esclusive):** la UI si adatta dinamicamente alla modalita' attiva:
  - **`Pads`:** drum rack 4x4, ogni pad ha la sua nota MIDI e il suo sample.
  - **`Poly Keys`:** il pad selezionato diventa uno strumento cromatico su tutta la tastiera MIDI (nota radice configurabile con **Poly Root** nell'Inspector, default `C3`). Una mini-tastiera in basso alla waveform evidenzia la nota radice; sui pad non viene piu' mostrata una nota fuorviante, ma `ROOT` sul pad sorgente e `POLY` sugli altri.
  - **`Slice`:** modalita' in stile Ableton Simpler sul pad selezionato, con taglio dentro l'intervallo `S -> E`.
- **Autoplay:** quando attivo, cliccare su un pad o caricare un nuovo sample fa partire subito l'anteprima audio. Disattivalo se vuoi solo selezionare i pad in silenzio.
- **Save ZIP / Load ZIP:** salva o ripristina l'intero kit (impostazioni dei 64 pad + file sample) in un unico `.zip` portatile.
- **Clear All:** richiede conferma e svuota tutti i 64 pad (sample, nomi, range e slice).
- **Master:** regola il volume generale d'uscita in dB (`-48` a `+12 dB`).

### Area Waveform (in alto)
- **Rinomina rapida:** **clicca direttamente sul nome del sample/pad** in alto a sinistra (`PAD XX | Nome`), digita il nuovo nome e premi **Invio** (`Esc` per annullare). Se il nome e' troppo lungo viene tagliato con `...` prima dei tasti, senza mai sovrapporli (passa il mouse per il nome completo e durata/frequenza).
- **Classic / One-Shot** (modalita' *Pads* e *Poly Keys*):
  - *One-Shot* (default): riproduce tutto il tratto `S -> E` modellato dall'**ADSR**, ignorando il rilascio del tasto.
  - *Classic*: segue l'inviluppo **ADSR** finché tieni premuta la nota (con loop e cursori di tutte le voci attive).
- **Loop:** (solo in *Classic*) ripete in ciclo il tratto tra le maniglie `LS` e `LE`.
- **Rev:** riproduce il sample al contrario.
- **Detect Pitch:** analizza il sample (o il tratto `S -> E`) del solo pad selezionato, mostra la nota fondamentale rilevata (nota, Hz, centesimi) e chiede se spostare la **MIDI Note** del pad su quella nota.
- **Norm:** imposta automaticamente il guadagno del pad per portare il picco del sample a `0 dBFS` senza modificare il file originale (ristampa anche la threshold post-gain).
- **Full:** riporta i punti `Start / End` a `0% - 100%` e resetta lo zoom.
- **Load / Clear:** carica un nuovo file audio o svuota il pad (puoi anche premere il tasto **`Canc` / `Delete`** sulla tastiera).
- **Controlli con il mouse sulla waveform:**
  - **Rotella:** zoom orizzontale (`1x` - `64x`) centrato sul cursore.
  - **`Shift` + Rotella** oppure **tasto centrale + trascina:** sposta la vista quando sei zoomato.
  - **Doppio click:** in *Pads* / *Poly Keys* resetta lo zoom a `1x`; in *Slice* aggiunge un marker (o lo rimuove se clicchi su una linea).
  - **Trascina le maniglie `S` / `E` / `LS` / `LE`:** regola inizio, fine e loop del sample. In *Slice* **`S` ed `E` definiscono l'intervallo su cui viene eseguito lo slicing** (transienti o griglia): trascinarle ricalcola i tagli in tempo reale.
  - **Tasto destro su un marker** in *Slice*: rimuove il marker (il marker `1` resta ancorato a `S`).

### Griglia Pad 4x4 (in basso a sinistra)
- **4 Banchi (`BANK A / B / C / D`):** 64 pad totali (16 per pagina). Di default il Banco A è mappato sulle note MIDI **`C1`–`D#2`** (36–51).
- **Click sinistro sul pad:** lo seleziona (e lo suona se **Autoplay** è attivo).
- **Click destro sul pad:** apre il menu rapido per cambiare il **colore** del pad (10 colori flat).
- **LED superiore:** si illumina ad ogni trigger MIDI o audition.
- **Pulsante `M` (Mute):** silenzia il pad.
- **Pulsante `S` (Solo):** ascolta solo i pad in Solo.
- **Pulsante `CHK-` / `CHOKE1`–`CHOKE8`:** assegna il pad a un gruppo di choke (es. metti Closed Hat e Open Hat entrambi su `CHOKE1` così si interrompono a vicenda; funziona anche tra banchi diversi).
- **Tab `SETTINGS`:** permette di cambiare **nota di inizio** e **spaziatura (1–12 semitoni)** per ciascun banco `A/B/C/D`, con anteprima della nota finale e pulsante `Reset All Banks` per ripristinare il mapping di default (`C1`, `E2`, `G3`, `A#4`). I valori sono salvati per pad nel kit.

### Inspector (in basso a destra)
- **Nome e colore:** campo testo per rinominare il pad e tavolozza dei 10 colori.
- **Pitch & Voice:**
  - *Coarse* (`-24` / `+24` semitoni) e *Fine* (`-100` / `+100` centesimi).
  - *Mono:* una nuova nota sul pad taglia la voce precedente dello stesso pad.
  - *Pitch Tracks Key:* abilita/disabilita il cambio di intonazione in modalità *Poly Keys*.
- **Envelope (ADSR) & Fade:**
  - Spunta **`Show`** per mostrare/nascondere il profilo ADSR in trasparenza sopra la waveform (in *Classic* e *One-Shot*).
  - Controlli *Attack*, *Decay*, *Sustain*, *Release* attivi sia in *Classic* sia in *One-Shot*; dissolvenze non distruttive *Fade In* / *Fade Out* (ms) in *Classic* / *One-Shot*.
- **Slice** (visibile solo in modalita' *Slice*):
  - **Slice By** (mutuamente esclusivo): **`Transient`** | **`Regions`** | **`Manual`**. In tutti i casi la waveform mostra in tempo reale i tagli numerati `1..16` **dentro `S -> E`**.
  - *Transient:* **Sensitivity**, numero massimo di slice in potenze di 2 (**`2 | 4 | 8 | 16`**) e linee orizzontali **`+thresh` / `-thresh`** calcolate **post-gain** (`Gain` / `Norm` cambiano la rilevazione e le linee mostrate); refractory minimo di 40 ms.
  - *Regions:* griglia regolare **`2 | 4 | 8 | 16`** tra `S` ed `E`.
  - *Manual:* aggiungi/sposta/rimuovi i marker direttamente sulla waveform.
  - **Playback:** `Mono` (nuovo slice chiude la voce precedente), `Poly` (voci sovrapposte), `Thru` (suona fino alla fine del sample).
  - **Mode:** `Trigger` (ignora il note-off) oppure `Gate` (rilascio con ADSR).
  - **Slice Fade In** (default `2.0 ms`) / **Slice Fade Out** (default `5.0 ms`): dissolvenze anti-click dedicate ai bordi dello slice.
  - **MIDI:** le note `C1`..`D#2` (`36..36+numSlices-1`) suonano direttamente gli slice del pad selezionato.
- **Filter:** filtro multimodale *Off / Low-Pass / High-Pass / Band-Pass* con *Cutoff* e *Resonance*.
- **Output & Mapping:**
  - *Pan* (`-1` sinistra / `+1` destra) e *Gain* (`-48` / `+12 dB`).
  - *Vel Sens* (`0%` - `100%`): quanto la forza della nota MIDI influenza il volume.
  - *Output Bus:* tutti i pad escono di default su **`Main 1/2 (LR)`**, ma puoi indirizzare ogni pad su un bus stereo separato (`Aux 3/4` fino a `Aux 15/16`).
  - *Choke Group:* `Off` o `CHOKE1`–`CHOKE8`.
  - *MIDI Note* (solo in *Pads*): nota che attiva il pad nel drum rack.
  - *Poly Root* (solo in *Poly Keys*): nota radice (intonazione originale) usata per l'intonazione cromatica.

---

## Licenza

Distribuito con licenza permissiva **ISC** ([LICENSE](LICENSE)): gratuito, senza watermark, senza schermate di avvio e senza limiti d'uso.
