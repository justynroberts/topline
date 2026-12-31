# Topline

Writes eight-bar EDM lead melodies for the key and chords of your track. Route a chord track's MIDI into it and it
hears the key and the chord in each bar; press Generate until one is worth keeping, then drag it into a track as a MIDI
clip. An instrument (VST3, AU) with a plain built-in sound for auditioning and MIDI out. By Fintonlabs.

## Using it in Ableton Live

1. Put Topline on a MIDI track. On that track set **MIDI From** to the track with your chords, and Monitor to **In**.
2. Press play for one pass of the chords. The line under the piano roll shows the key and chords it heard.
   Key and Chords can also be set by hand, which wins over what it heard.
3. Press **Generate**. The melody plays in time with the song; the arrows go back to earlier ones.
4. Drag the dot in the pad to make it sparser or busier (across) and more or less repetitive (up). Letting go rewrites
   the melody; the one before is a step back on the arrows.
5. When one is nearly right, change only the part that is wrong:
   - **New notes** keeps the rhythm and writes new notes on it.
   - **New rhythm** keeps the tune and sets it to a new rhythm.
   - Click a **chord name** above the roll to keep that bar (it gets a padlock). Kept bars come back note for note,
     and the rest of the next melody is built around them.
6. Drag **Drag MIDI** onto a track to keep it. Switch off **Play with host** once it is in the track.

## Teaching it your taste

**Keep** marks a melody as one you like. **Skip** marks it as a miss and writes another. Dragging a melody into a
track counts as Keep. From 8 ratings, with at least 3 of each, your ratings help choose each new melody, and they count
in full from 40. The line beside the arrows says how many there are and whether they are in use.

Ratings are yours, not the project's: they live in one file (`~/Library/Application Support/Fintonlabs/Topline/taste.txt`
on a Mac) shared by every instance. Nothing is sent anywhere. The `i` button has **Choose by my ratings**, to compare
with and without, and **Forget all ratings**.

If the chords you route in have a rhythm of their own (stabs, not held chords), the melody is steered into the gaps
they leave.

## Build and test

```sh
cmake -B build                       # fetches JUCE 8.0.9, or pass -DTOPLINE_JUCE_PATH=<checkout>
cmake --build build -j6
ctest --test-dir build --output-on-failure
build/topline_plugin_tests_artefacts/Release/topline_plugin_tests --snapshots build/shots   # pictures of the window
```

Add `-DTOPLINE_INSTALL=ON` to copy the plug-ins to `~/Library/Audio/Plug-Ins` after each build.

## Licence

MIT. Built with [JUCE](https://juce.com), which has its own licence. The typeface is Barlow, under the SIL Open Font
Licence (`assets/OFL-Barlow.txt`).
