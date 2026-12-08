# OXZYGEN

[![Support me on Ko-fi](https://img.shields.io/badge/Support%20me%20on-Ko--fi-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/3dthc)

A dark, cinematic VST2 instrument for Akai MPC standalone units: choirs, vowels and sung "doo"s, flutes, reeds, brass,
atmospheric strings, bells, Juno-style synths, soundscapes and textures, inside a metal chamber whose vents glow as you play.

![OxZygen on the MPC: the Player page](docs/img/player.png)

![BROWSE page: categories and every preset, theme picker at the top](docs/img/browse.png)

| Sound page | FX page |
|---|---|
| ![Sound page: two slots, category and sound pickers, octave, four knobs](docs/img/sound.png) | ![FX page: reverb, delay, drive, sub and output](docs/img/fx.png) |

![The five themes: Aluminum, Green, Navy, Graphite, Nebula](docs/img/themes.png)

- Two sound slots: pick a category (Voices, Winds, Brass, Strings, Bells, Synth, Air, Keys, Mallets, Pads, World), then one of its sounds
- Player page: Velocity, Breath, Attack, Release, Air, Filter (resonant), Lo-Fi, Motion; the mod wheel works on every sound
- FX: reverb, ping-pong delay, drive, and a gliding sub
- 400 presets tagged by category (VOX, WND, BRS, STR, BEL, SYN, AIR, NOIR, ASTRO, GEMS, KEY, PAD, WLD, SEQ, SCP): beds and textures, up-front leads, keys,
  plucks, basses and stabs that carry a track alone, NOIR (sad keys, crying leads, muffled pads), ASTRO (dark flutes,
  far-off bells, spacey leads), GEMS (soft warm bells, sparkling keys, high reed-and-synth leads), PADS (the five pad
  sounds as the main voice), WORLD (sitar, shehnai, balafon, frame drum, gong, didgeridoo, mbira, dan tranh), SEQUENCES
  (tempo-synced patterns) and SOUNDSCAPES (textures, soundscapes, FX); gothic horror and classical colours throughout
- Sequencer, on its own SEQ page: PATTERN (Up, Down, Up-Down, Random, Chord, Pulse, Broken), RATE, GATE, OCTAVES, HOLD, SWING and ACCENT,
  locked to MPC's tempo
- FX 2 (tap FX again): Decay, Sustain, vibrato depth/rate, pad pressure (aftertouch), filter resonance and sweep, and the synth's wave, detune, sub and
  filter envelope
- Favourites: the ★ beside BROWSE stars the loaded preset; the filter beside it lists only starred presets; stars are shared by every OxZygen on the device (`user/favorites.txt`, kept on upgrade)
- Browse page Q-Links: Q-Link 1 steps through the categories, Q-Link 2 through that category's presets (one click per step)
- Tempo sync: the delay in note values and Motion locked to the bar (FX page)
- Gen1 (MPC OS 3.x and 2.x) and Gen2; all samples CC0 ([CREDITS.md](CREDITS.md)), code MIT ([LICENSE](LICENSE))

## Install

1. Download the zip for your MPC from the [latest release](https://github.com/3dthc/OxZygen/releases/latest):

   | Zip | For |
   |---|---|
   | `OxZygen-<version>-mpc-armv7.zip` | **Gen1**: MPC Live, Live II, One, X, Force on **MPC OS 3.x** |
   | `OxZygen-<version>-mpc-armv7-os2.zip` | the same Gen1 devices still on **MPC OS 2.x** |
   | `OxZygen-<version>-mpc-aarch64.zip` | **Gen2**: MPC Live III and the other 64-bit models (MPC OS 3.x) |

2. Install it with your MPC plugin manager, or unzip it and follow `INSTALL.md` inside.
3. On the MPC, add a plugin track and pick **OxZygen**. Presets are in the PRESET menu, grouped by tag.

Needs about 130 MB free on the internal drive; OxZygen uses about 275 MB of RAM once loaded (the samples are stored
as lossless FLAC and decoded when it loads). Tested on an MPC Live II
(MPC OS 3.10). The OS 2.x and Gen2 builds haven't been tried on those units yet, so reports are welcome in Issues.

## Pages

- **Player**: the preset's name under the logo (◀ ▶ step through the presets of the category shown on Browse);
  Velocity, Breath, Attack, Release on the left wall; Air, Filter, Lo-Fi, Motion on the right; the chamber's vents
  in the middle glow with the sound.
  The mod wheel adds movement on every sound (vibrato, drift, filter, shimmer).
- **Browse**: the categories on the left (All, Voices, Winds, Brass, Strings, Bells, Synth, Air, Noir, Astro, Gems, Keys, Pads, World, Seqs, Scapes), that category's
  presets on the right; tap one to load it. ▲ ▼ turn the pages of a long list.
- **Sound**: two slots. Pick a category, then a sound, an octave, and its three knobs (their names follow the sound) and Level.
- **FX**: reverb, ping-pong delay, drive, A4 Tune (415–466 Hz reference pitch), and a sub that follows the lowest note
  (Drop sets how it slides in), plus Output.

## Credits and license

Every sample is CC0 (public domain); sources are listed in [CREDITS.md](CREDITS.md). The code is MIT ([LICENSE](LICENSE)).
Built with the [MPC VST toolchain](https://github.com/open-mpc/mpc-vst-plugins).

## On a computer (MPC Desktop, Logic Pro, DAWs)

Each release also has OxZygen for a computer, with the same sound and touchscreen skin. A project saved on the MPC opens in MPC Desktop (controller mode) with the plugin in place.

### Installing on macOS (Audio Unit and VST3)
**Which zip?**
- **Logic Pro / GarageBand:** `<Name>-<version>-macos-au.zip` (the **Audio Unit**)
- **MPC Desktop / other VST3 hosts:** `<Name>-<version>-macos-vst3.zip` (the **VST3**)

Both work on **Apple Silicon and Intel** Macs. Download one or both.

**1. Leave the zip(s) in your Downloads folder.** Unzipped or not, both are fine.

**2. Open Terminal** (Applications › Utilities › Terminal), **paste this and press Return.** It installs the plugins and clears macOS's *"can't be verified"* block. No password needed.
```
curl -fsSL https://raw.githubusercontent.com/3dthc/mpc-vst-plugins/desktop-vst3-openmpc/tools/install_mac_vst3.sh | bash
```

**3. Check the Audio Unit:** paste this and press Return. **Every plugin should say `PASS`.**
```
curl -fsSL https://raw.githubusercontent.com/3dthc/mpc-vst-plugins/desktop-vst3-openmpc/tools/install_mac_vst3.sh | bash -s -- --check
```

**4. Restart Logic Pro** (it looks for new Audio Units when it starts), **or rescan plugins in MPC Desktop.**

### Installing on Windows
**64-bit.** `-windows-vst3.zip` is a single `.vst3` file; copy it into `C:\Program Files\Common Files\VST3`. Then rescan plugins in MPC Desktop or your DAW.

## Building it yourself (Ubuntu / WSL)

Needs the toolchain checked out at `~/mpc-vst-plugins` (or set `MPC_VST`) and Docker running.

```bash
./build.sh            # OxZygen: Gen1 (OS 3 and OS 2 zips) and Gen2, into dist/
./build.sh sdtest     # the SD card access test plugin
```

This builds, runs the offline test, and writes the three zips to `dist/`. In WSL it also copies them to your
Windows Desktop. The first build downloads the toolchain's build images, which takes a few minutes once.

The skin artwork is pre-rendered and committed. To change the design, edit `vst/skin/make_skin.py` and run
`python3 vst/skin/make_skin.py` (needs Python with Playwright and Pillow), then build.

## Layout
- `vst/`: the plugin: `engine.c` (two sound slots and the effects), `make_presets.py` (writes `presets.json`), `params.json` (parameter order is fixed; saved
  projects depend on it; new parameters go at the end), `skin/make_skin.py` (all skin artwork and `layout.conf`)
- `vst/data/`: the prepared samples the plugin ships with (128 MB of lossless FLAC, CC0; made by `samples/prepare.py`)
- `tests/sdtest/`: SD card access test plugin
- `samples/`: fetch the CC0 sources, trim them (`trim.sh`) and prepare them for the engine (`prepare.py`: pitch,
  seamless loops, levels)
- `docs/PLAN.md`: version history and device budget
