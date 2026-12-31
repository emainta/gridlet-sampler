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
- **Poly Keys:** trasforma il pad selezionato in uno strumento cromatico su tutta la tastiera MIDI (nota radice configurabile con **Poly Root** nell'Inspector, default `C3`).
- **Autoplay:** quando attivo, cliccare su un pad o caricare un nuovo sample fa partire subito l'anteprima audio. Disattivalo se vuoi solo selezionare i pad in silenzio.
- **Save ZIP:** salva l'intero kit (tutte le impostazioni dei 64 pad + tutti i file sample collegati) in un unico file `.zip` portatile.
- **Load ZIP:** apre un archivio `.zip` salvato in precedenza e ripristina subito kit e sample.
- **Master:** regola il volume generale d'uscita in dB (`-48` a `+12 dB`).

### Area Waveform (in alto)
- **Rinomina rapida:** **clicca direttamente sul nome del sample/pad** in alto a sinistra (`PAD XX | Nome`), digita il nuovo nome e premi **Invio** (`Esc` per annullare).
- **Classic / One-Shot:**
  - *One-Shot* (default): riproduce sempre tutto il tratto `S -> E` ignorando il rilascio del tasto.
  - *Classic*: segue l'inviluppo **ADSR** finché tieni premuta la nota e mostra i **cursori di tutte le voci attive** contemporaneamente.
- **Loop:** (solo in *Classic*) ripete in ciclo il tratto tra le maniglie `LS` e `LE`.
- **Rev:** riproduce il sample al contrario.
- **Slice (Auto-Slice):** taglia automaticamente il sample del pad attivo in più pad consecutivi (anche tra bank diversi):
  - *Grid Divisions:* `2`, `4`, `8`, `16`, `32` fette uguali.
  - *Transients:* rileva gli attacchi ritmici regolando **Sensitivity** e **Max Slices**.
- **Norm:** imposta automaticamente il guadagno del pad per portare il picco del sample a `0 dBFS` senza modificare il file originale.
- **Full:** riporta i punti `Start / End` a `0% - 100%` e resetta lo zoom.
- **Load / Clear:** carica un nuovo file audio o svuota il pad (puoi anche premere il tasto **`Canc` / `Delete`** sulla tastiera).
- **Controlli con il mouse sulla waveform:**
  - **Rotella:** zoom orizzontale (`1x` - `64x`) centrato sul cursore.
  - **`Shift` + Rotella** oppure **tasto centrale + trascina:** sposta la vista quando sei zoomato.
  - **Doppio click:** resetta lo zoom a `1x`.
  - **Trascina le maniglie `S` / `E` / `LS` / `LE`:** regola inizio, fine e loop del sample.

### Griglia Pad 4x4 (in basso a sinistra)
- **4 Banchi (`BANK A / B / C / D`):** 64 pad totali (16 per pagina). Di default il Banco A è mappato sulle note MIDI **`C1`–`D#2`** (36–51).
- **Click sinistro sul pad:** lo seleziona (e lo suona se **Autoplay** è attivo).
- **Click destro sul pad:** apre il menu rapido per cambiare il **colore** del pad (10 colori flat).
- **LED superiore:** si illumina ad ogni trigger MIDI o audition.
- **Pulsante `M` (Mute):** silenzia il pad.
- **Pulsante `S` (Solo):** ascolta solo i pad in Solo.
- **Pulsante `CHK-` / `CHOKE1`–`CHOKE8`:** assegna il pad a un gruppo di choke (es. metti Closed Hat e Open Hat entrambi su `CHOKE1` così si interrompono a vicenda; funziona anche tra banchi diversi).

### Inspector (in basso a destra)
- **Nome e colore:** campo testo per rinominare il pad e tavolozza dei 10 colori.
- **Pitch & Voice:**
  - *Coarse* (`-24` / `+24` semitoni) e *Fine* (`-100` / `+100` centesimi).
  - *Mono:* una nuova nota sul pad taglia la voce precedente dello stesso pad.
  - *Pitch Tracks Key:* abilita/disabilita il cambio di intonazione in modalità *Poly Keys*.
- **Envelope (ADSR) & Fade:**
  - Spunta **`Show`** per mostrare/nascondere il profilo ADSR in trasparenza sopra la waveform (in modalità *Classic*).
  - Controlli *Attack*, *Decay*, *Sustain*, *Release* e dissolvenze non distruttive *Fade In* / *Fade Out* (ms).
- **Filter:** filtro multimodale *Off / Low-Pass / High-Pass / Band-Pass* con *Cutoff* e *Resonance*.
- **Output & Mapping:**
  - *Pan* (`-1` sinistra / `+1` destra) e *Gain* (`-48` / `+12 dB`).
  - *Vel Sens* (`0%` - `100%`): quanto la forza della nota MIDI influenza il volume.
  - *Output Bus:* tutti i pad escono di default su **`Main 1/2 (LR)`**, ma puoi indirizzare ogni pad su un bus stereo separato (`Aux 3/4` fino a `Aux 15/16`).
  - *Choke Group:* `Off` o `CHOKE1`–`CHOKE8`.
  - *MIDI Note:* nota che attiva il pad in modalità Drum Rack.
  - *Poly Root:* nota radice (intonazione originale) usata in modalità *Poly Keys*.

---

## Licenza

Distribuito con licenza permissiva **ISC** ([LICENSE](LICENSE)): gratuito, senza watermark, senza schermate di avvio e senza limiti d'uso.
