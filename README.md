# Drums

Recorded drum kits: rock, jazz with sticks, jazz with brushes, Latin hand
percussion and world drums, each with a full set of percussion above. Built on [synthkit](https://github.com/10d6/synthkit). It runs in the
browser and as a VST3 / AU plugin.

## Playing it

- **In the browser:** every PR gets a preview link (posted on the PR), and
  `main` is at the repo's GitHub Pages site. This needs GitHub Pages turned
  on once: Settings → Pages → Deploy from a branch → `gh-pages` / root.
- **In your DAW:** each PR's CI run has a **plugin-windows**, **plugin-macos**
  and **plugin-linux** download (under *Checks → CI → Summary → Artifacts*).
  Unzip it and follow `INSTALL.md` inside. Tagging a version (`v0.2.0`)
  publishes them as a release.

## The keys

General MIDI, 35 to 81, so any drum pattern plays: 36 kick, 38 snare, 42 / 46
closed and open hi-hat, 51 ride, 49 crash, and Latin percussion from 60. The
pads on the page name them all. Below those, 21, 22 and 26 are more hi-hat
strokes, on the notes electronic kits send.

- **Kits:** the *Kit* control (or a preset) picks Rock, Jazz, Brushes, Latin or World.
- **Latin and World** put hand drums where a drum kit has its kick, snare and
  toms, so an ordinary drum pattern plays on them: in Latin, 36 cajon, 38 conga,
  40 quinto, 43 tumba, 42 / 44 shaker; in World, 36 / 38 / 40 darbuka doum, tak
  and pa, 35 and 48 frame drums, 42 castanets.
- **Tabla** (World): 14 strokes, from 82 to 95.
- **Brushes** follow General MIDI 2's brush kit: 38 tap, 39 slap, 40 stir.
- **Held sounds:** the jazz roll (25), the brush stir (40) and flutter (25) last
  as long as the key is down. How hard you play sets how strong they are.
- **More strokes**, below the General MIDI keys: 24 buzz (Jazz) or edge
  (Brushes), 31 stick shot.
- **Hi-hat pedal:** CC 4 (or the *Hi-hat Pedal* knob) picks how open note 46
  is, in up to five recorded openings, and closes one that's ringing.
- **Grabbing a cymbal:** poly aftertouch on a crash or ride stops it.
- Everything else is struck, not held: letting go changes nothing.

## The samples

`samples/drums.pack` isn't in git: it's made from the recordings that
`samples/kits.json` names, which are downloaded from their libraries at fixed
versions. Make it once, before building:

```
pip install numpy soundfile          # and a C compiler
python3 tools/pack/build.py
```

It comes out the same on every machine, and `samples/drums.pack.sha256` says
which file it must be. After changing `kits.json` (takes, layers, levels, pans,
keys) run it with `--accept`. CI builds it once and keeps it.

Every recording is CC0: free for any use, with no credit required. Thanks all
the same to **Karoryfer Samples** (Big Rusty Drums, Swirly Drums), **Versilian Studios**
(Virtuosity
Drums, the Versilian Community Sample Library), **FreePats with Xavimart** (World
Percussion) and **dio_333** (the tabla, by way of Sonic Pi, whose readme records
its licence: the original pages are gone).
`samples/SOURCES.json` lists each file. The QOA encoder in `third_party/qoa` is
Dominic Szablewski's, MIT licence.

## Building

```
git clone --recursive <this repo>
python3 tools/pack/build.py                       # the samples, once
cmake -S . -B build && cmake --build build
./build/drums_render --check . --out renders     # every check; WAVs into renders/
```

The browser page and the plugins are built the same way as in synthkit: see
[`synthkit/API.md`](synthkit/API.md) §11–12.

## Layout

| | |
|---|---|
| `synth.json` | identity (name, IDs, plugin codes) and kit features |
| `src/` | the sound engine: `Synth.cpp`, the pack's format and reader (`Pack.h`), the QOA player (`Qoa.h`) |
| `samples/`, `tools/pack/` | what the sample pack is made of, and what makes it |
| `presets/` | factory presets (`init.json` is what a new instance starts on); a subfolder is a category |
| `tests/` | render scenarios checked in CI |
| `ui/layout.json` | the panel layout (and `ui/custom.js` for custom widgets, `ui/style.css` for styles, or `ui/page.js` for a page of the synth's own: API.md §9a) |
| `synthkit/` | the kit, as a pinned submodule |
