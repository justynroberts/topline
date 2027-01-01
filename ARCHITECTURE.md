# Architecture

- `core/` has no JUCE and holds everything that decides a note. `plugin/` wraps it. `tests/` covers both without a DAW.
  - `melody_engine.h`: key and chord detection, and the melody writer. Works in scale degrees until the last step, so a
    note cannot leave the key. Rhythm comes from hand-written two-bar phrases per style (an idea, then the same idea cut short so the phrase breathes); the five-note pull applies only to the notes a line lands on, and off-beat notes step through the whole key; three phrase forms repeat and
    vary a motif; `generate()` writes 300 candidates and keeps the one `Gen::score()` rates highest. Deterministic per seed
    on every platform (own `Rng`). The score is a list of rules, not a measure of quality: only listening measures that.
  - `Player.h`: `Player` turns song position into sample-accurate note starts and ends (loop wrap, jumps, stops, a host
    position that carries rounding). `Capture` keeps the last 192 notes played in, with their song positions.
  - `Engine.h`: the built-in sound, kept from the starter. It is for auditioning only.
  - `midi_file.h`: writes the dragged clip.
- **Threads.** The audio thread pushes incoming notes into a FIFO and never waits. A 5 Hz timer on the message thread
  drains it into `Capture`. A new melody reaches the audio thread through `pending` under a spin lock the audio thread only
  tries; it copies the pattern (no allocation) and ends any ringing note.
- **Chords are only captured while the host plays**, because without a song position there is no bar to put them in. Each of
  the eight bars keeps the chord from the last time that bar went by; bars not heard yet take the chord four bars earlier.
- **Changing Style, Key, Chords or a parameter from the host never changes the current melody.** They apply to the next
  Generate. The one exception is the X-Y pad in the window (density across, variation up): letting go of it calls
  `rewrite()`, which writes a new melody with the current one's seed and adds it to the list, so the old one is one step back.
- **Density** reshapes the rhythm itself (`Gen::shape`): below the middle the weakest notes drop out, above it the widest
  gaps are split; 0.5 leaves the templates as written. **Variation** sets how often a repeat of the motif gets a new tail.
- **Carrying a melody over** (`Params::keep`): the processor passes the current melody's notes to the engine with one of
  three wishes. `lockBars` returns those bars note for note, makes their rhythm the rhythm of every bar of the same kind in
  the form (so a kept motif is what the new bars repeat), and rules out forms the kept bars do not fit. `rhythm` (New
  notes) fixes every bar's rhythm and writes pitches as usual. `contour` (New rhythm) writes a new rhythm and lays the old
  tune over it bar by bar, moving only notes that would clash. Kept bars apply to Generate, the pad and both buttons.
- **Input rhythm** (`Params::inputHits`): where the chords played in start their notes. If they start anywhere but the
  bar lines, `score()` takes off up to 2 points for melody notes that land on them. Held chords change nothing.
- **Taste.** `tasteFeatures()` turns a melody into 20 numbers (how busy, how syncopated, repeats, steps and leaps, range,
  register, chord tones on the beat, how the ending sits, repeated bars and so on). `learnTaste()` fits a logistic model
  to the kept and skipped melodies, with the style as its own term. In `generate()` the rules still pick the top quarter
  of the 300 candidates; among those the winner is the rule score plus up to 2 x the model's value (within -4 to 4).
  Below 8 ratings or 3 of either kind the strength is 0 and the output is exactly what the rules alone choose.
  `plugin/Taste.h` keeps the ratings as notes, not numbers, in one text file for all instances; it is re-read when its
  modification time changes, and tests point `TasteStore::file()` at a file of their own. A model can only choose among
  what the engine writes, and the test proves it follows a made-up listener, not that it sounds better.
- **Sessions save the notes of every melody** (up to 32), not seeds, so retuning the engine cannot change a kept melody.
- Tuning the templates, weights or score changes what every seed produces. That is fine for saved sessions, but say so.
- Parameter IDs, the order of every choice list (styles, keys, progressions), `PLUGIN_CODE` (`Tpln`), the maker code and
  the bundle ID never change. Add to the end.
- Not built yet: an AU/CLAP MIDI-effect version, Windows, Intel, a release. The prototype CLI that writes batches of MIDI
  files for listening passes is in `~/work/melody` and shares `melody_engine.h`; keep the two copies the same.
- Hook is the style the user likes best (2026-12-31), so judge engine changes there first. Each style now carries its own
  pitch character in `StyleDef` (five-note pull, key-stable strong notes, register span, space, echoed cells).
