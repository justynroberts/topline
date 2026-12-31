# Design

- **Palette (Obsidian Depth, from the `uncodixfy` tables):** ground `#0f0f0f`, raised `#1a1a1a`, hairline `#303030`, text
  `#f5f5f5`, quiet text `#a8a8a8`. Teal `#00d4aa` is the melody and the one main action (Generate). Pink `#ff6b9d` is the
  playhead and error text, nothing else.
- **Typeface:** Barlow (SIL OFL, in `assets/` with its licence), regular and semibold. Nothing under 14 px at the design size.
- **Layout:** one fixed 760 x 540 panel, scaled as a whole from 75% to 200%. A header (mark, name, the `i` button), a
  200 px column of settings with labels above the fields and an X-Y pad (density across, variation up), and the melody on
  the right. Everything sits on two columns (24 to 224, 248 to 736) and shared rows: the roll ends where the pad ends
  (426), the line saying what comes next shares a row with Play with host (438), the buttons end with the column (516).
- **Logo:** three notes climbing, the top one longer and teal: the top line. Drawn in code (`drawMark` in `Editor.cpp`);
  `assets/logo.svg` is the same shapes for anywhere else.
- **Rating row:** under the roll, the arrows and count on the left, Skip and Keep on the right, and between them one
  line saying how many melodies are rated and whether taste is in use. What the next melody will be written for (or an
  error, in pink) is at the end of the header.
- **Bar names are buttons.** Each chord name above the roll keeps its bar when pressed: a padlock, a teal underline and a
  faint tint down the bar.
- **The one recognisable idea:** the melody is the window. The piano roll shows the notes under the chords they were
  written for, bar by bar, and the dashed Drag MIDI box is where it leaves for the track.
- **Motion:** state changes only. A new melody arrives in a sweep from the left lasting under 0.4 s: a note that only
  changed pitch slides to its new place, a new one fades in, an unchanged one stays put. While playing, the playhead
  moves and the note under it turns pale, fading back over half a beat. With the system's reduce-motion setting on there
  is no sweep and no fade: the sounding note is simply pale, the current bar is tinted and the
  window redraws 8 times a second, not 30.
- **"Made by FintonLabs"** is behind the `i` button at the end of the header.
- **Differs from** KickAss (charcoal, five layer panels, colour per layer), Tenet (peat, mono type), Headcase (black, contour
  map, same typeface), ChordBlueprint (cyanotype) and the installer (light sand).
