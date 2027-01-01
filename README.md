<img src="docs/logo-128.png" width="96" align="left" alt="Noctuary" />

# Noctuary

A drone instrument for slowly breathing clusters, built to one brief: the sleep concerts Robert
Rich has played since 1982 — dense chords in just intonation, no rhythm, changes that take
minutes, a piece that can run all night without repeating and without anyone touching it. Almost
every decision in the instrument follows from taking that brief literally, including the ones that
cost it features other synthesizers have.

**VST3 plugin and standalone application** (on macOS also an Audio Unit, on Linux an LV2) for Windows (x64), macOS (Apple Silicon) and Linux (x86-64). Licence: AGPL-3.0.

<br clear="left" />

![The main page](docs/screenshot.png)

## Download

**[Noctuary-2.15.0-Setup.exe](https://github.com/reneweller-coding/Noctuary/releases/download/v2.15.0/Noctuary-2.15.0-Setup.exe)**
installs the standalone, the VST3 and the preset library, and offers to fetch the sample library as
well. Nothing else has to be installed: the runtime is linked in. There is a
**[portable zip](https://github.com/reneweller-coding/Noctuary/releases/download/v2.15.0/Noctuary-2.15.0-portable.zip)**
for anyone who would rather not run an installer, and a
**[manual](https://github.com/reneweller-coding/Noctuary/releases/download/v2.15.0/Noctuary-Manual.pdf)**
— every tab of the panel as a picture, what each knob does, and seven chapters on why the
instrument is built the way it is, with the mathematics and the references.

**[macOS zip](https://github.com/reneweller-coding/Noctuary/releases/download/v2.15.0/Noctuary-2.15.0-macOS.zip)** for Apple Silicon (macOS 12 or newer): the standalone,
the VST3 and the Audio Unit, the packs and the journeys, built on GitHub's runners and attached to the release within the hour after it; signed ad hoc,
not notarized (README-macOS.txt inside says how to open it), and not yet tried on a real Mac.

**[Linux archive](https://github.com/reneweller-coding/Noctuary/releases/download/v2.15.0/Noctuary-2.15.0-linux-x86_64.tar.gz)** for x86-64 (glibc 2.35 or newer: Ubuntu 22.04, Debian 12,
Fedora 36 and later): the standalone, the VST3, the LV2 and the renderer, the packs and the journeys, built and tested on GitHub's Ubuntu runners
and tried under WSL; README-Linux.txt inside says where everything goes.

Requirements: Windows 10 or 11, a 64-bit processor with AVX2 (every x86-64 since 2013), and a VST3
host if you want the plugin. The synthesizer and its 15616 presets take under 100 MB on disk; the
sample library is optional: the setup offers a starter library of 2 GB, with which 1,231 presets play
completely, or the full one of 100 GB for all of them, and puts it into any folder on any drive. Without either the 256 built-in presets and
everything that does not name a recording still play.

## Demos

[![Noctuary, the Consonant Expanse demo, with pictures by KaleidoscopeEnhanced (click for the video)](docs/demo.jpg)](https://github.com/reneweller-coding/Noctuary/releases/download/demos/consonant_expanse.mp4)

A few minutes per preset, rendered by `ambient_render` and nothing else: [Consonant Expanse](https://github.com/reneweller-coding/Noctuary/releases/download/demos/consonant_expanse.mp3), [Somnus Field](https://github.com/reneweller-coding/Noctuary/releases/download/demos/somnus_field.mp3), [Harmonic Hours](https://github.com/reneweller-coding/Noctuary/releases/download/demos/harmonic_hours.mp3) (MP3). The video is the Consonant Expanse demo with pictures by
[KaleidoscopeEnhanced](https://github.com/reneweller-coding/KaleidoscopeEnhanced), following the music
alone (an ambient piece has no bars to cut on). `Tools/demo/make_demos.py` renders them all again; they live on the release
[demos](https://github.com/reneweller-coding/Noctuary/releases/tag/demos).

## How it is put together

![The signal flow](docs/flow.png)

Every note carries a **distance**: 0 at the ear, 1 the infinite background. Brightness, level,
dryness, presence, the interaural time difference and the reverb it reaches all follow from that
one number, so depth is a landscape rather than an effect. The near plane is dry, bright and close;
the far plane is 100 % wet, dark, wide, and pulled towards the centre while the foreground stays
wide — which is what the ear reads as distance. Since 25.09.2026 the same number also sets how much level a
source loses on its way to the horizon (20 dB by default, the production guide's layering), the gap
between its direct sound and its far reverb (40 ms at the ear, none on the horizon) and how wide its
strands fan out (a third at the ear, all of it far away); every reverb has a high-pass in front of
its input, and the Foundation sits two octaves under the root with the residue harmonics that let a
small speaker hear it.

## The instrument

* **Sixteen voices, four equal source slots each, any slot any of twenty-four types.** Nine carry
  the drone: an additive bank whose partials live their own lives, a harmonic table, a classic
  wavetable of cycles, two-operator FM, granular texture from a recording, a thirty-two-band
  spectral model, a Paulstretch, a bowed string and ten noise colours. The other fifteen belong to
  the near layer below. A Vector reads four slots as the corners of one square, and a
  struck string, wood or metal sits on top. **Each slot enters on its own clock**: up to half a
  minute of silence after the note, then a fade or a sixteen-breakpoint shape of its own, so a
  texture can arrive twenty seconds under a wavetable that is already sounding. A slot can also be
  given a role — the lowest note of the cluster, an inner one, the highest — so the cello under the
  chord is not also the chime on top of it. The header's **Mix** window has the four sources' levels side by
  side, with Mute and Solo to hear one of them alone; those two are for listening and are never saved.
* **Two filters.** Ten models with a wavefolder, and a Z-plane morphing filter after the E-mu
  Morpheus with 155 shapes on a cube rather than a square, plus a modal mode that turns it into a
  struck body.
* **A spatial model** with a true interaural time difference, Doppler on moving voices, headphone
  externalisation, air absorption, and a vertical axis heard through the pinna's elevation notch.
* **Three reverb tiers.** A near room; a far reverb of eight feedback lines with four characters
  (classic, scattering, colourless, and a rotating matrix whose modes drift instead of ringing in
  one place) plus diffusion, rotation, envelopment and a co-modulation that breathes the whole
  background to one slow envelope so the foreground is heard past it; and a convolution room that
  takes two impulses and morphs between them inside the one convolution — partitioned in three
  sizes with the long partitions' work spread across the blocks before their deadline, so a minute
  of hall costs about 1.4 % of a core instead of arriving as a spike.
* **A grain cloud in the Aetherizer lineage.** Grains of the recent foreground, transposed and
  dropped into the background: feedback so they hear their own echoes, a shift on every pass of the
  loop, resonators that ring on after their grain has ended, scatter that follows the instrument's
  own tuning rather than a fixed twelve-tone menu, and onsets as a self-exciting process so the
  grains arrive in flocks.
* **The Cosmos**: a parallel path of frequency shifter, tuned resonators, a vowel filter, a spectral
  nebula and a self-regulating shimmer loop. It adds and never replaces.
* **A near layer** with a second, smaller conductor of its own: a flute, a murmur, a bowl, ice,
  drops or a clip playing close to the ear as a note, a gliding phrase or a Berlin-school shift
  register that mutates, plus nine signal sources — whistler, shaker, chime, geiger, tube, Krell,
  beacon, morse, dial. It is a bank beside the sound presets, 512 of them in thirteen families, so a
  night's foreground can be chosen once and the backgrounds changed under it. Its **Night** switch guards
  sleep: then no event rises faster over the background, or stands further out of its own mean, than
  limits measured over the whole bank (`Tools/library/near_night.py`). It is on by default; off, nothing changes.
* **A conductor that plays all night.** The Cluster Brain chooses notes from the scale, places them
  on the planes and holds them for minutes. It judges a chord several ways at once, finds the key it
  has drifted into, makes its clock self-exciting — events that cause events — and tunes each
  arriving note pure against what is already sounding.
* **Thirteen tunings**: twelve just and historical tables, Scala files, and one that sweeps the
  instrument's own roughness curve and puts a degree wherever it dips, so the tuning follows the
  sound.
* **Modulation everywhere**: eight LFOs, six hand-drawn envelopes, eight macros, four coupled
  Kuramoto oscillators, a Lenia field, the Lorenz and Rössler attractors on a scale of minutes,
  aftertouch, wheel and slide — forty-nine sources through a matrix of thirty-two routes onto any
  knob, including the modulators' own.
* **No compressor, no limiter, no dithering.** What you hear is the dynamics of the drone.

Every rate that can sit on a grid has a sync choice beside its free knob, from 64 bars to 1/32 with
dotted and triplet values. Every voice, plane and effect answers to MIDI, MPE, OSC or hand
tracking through the same parameters.

## The library

![The preset map](docs/map.png)

**15616 presets** — 256 compiled into the instrument and 15360 in 60 packs, each pack written in the
spirit of an artist who works in one corner of the drone repertoire. Nothing in the library is
described; everything is measured. Every preset is rendered offline for a minute and nine
descriptors are taken from the render: how bright, how dense, how wide, how far the sound travels
over that minute, how rough its partials are against each other, how much of it comes back from the
far planes. Those nine become the browser's columns, the level matching, and the position on the
map.

The map is a free cloud laid out by springs on a nearest-neighbour graph, dense where the library
repeats itself and empty where it is thin, turned until dark is left and evolving is up, and
coloured by groups the same nine numbers fall into. Put the cursor between points with map blend on
and the instrument glides to a blend of the presets around it — a sound nobody saved. A point on the
map is where a preset sounds, not where somebody put it.

![The browser](docs/browser.png)

Sort and filter by family, character, motion and features, or search; star what you like and the
favourites rise to the top of any sort and ring gold on the map; mark what you never want to hear again
and the night director and every journey pass over it. A **route** walks the map by
itself between waypoints. A **journey** is a list of presets for an evening that plays itself —
each held for a time drawn from a range, then crossfaded into the next — and 255 of them ship with
the library, a journey and a night for every pack and a crossing for every family. **Noctuary Journeys**
(`NoctuaryJourneys.exe`, in the Start menu) renders them into files with a small window of its own: every journey with
the length of its rendering, as WAV or FLAC (24 bit), Ogg Vorbis or MP3 (320 kbit/s), faster than real time and
crossfaded as the instrument plays it; `NoctuaryJourneys --render "NAME" --format flac` without the window.

The **night director** (the Journey button, then Night ...) writes a whole night as a journey with a form --
falling asleep, a middle in slow waves that are fullest in the first hours, a morning -- along a curve of the measured
motion and brightness, every crossfade a step to a preset that measures alike, never one twice. Its table
of the library is `Core/src/NightDirector.inc` (`Tools/make_night.py`, from the measurement the journeys are made
from); `ambient_night` prints a night and `Tools/night_plot.py` draws it.

Beside the presets: **9321 samples** (6383 textures and 2938 field recordings, every one of the
latter made seamless by construction), **2191 wavetables** on three shelves, and **1100 impulse
responses** — not only rooms but tuned partial banks that ring in key, inharmonic modal metal,
reversed swells, combs and pipes, and struck objects cut from the recordings, 421 of them as a/b
pairs for the room morph. All of that is generated for this instrument, and the clips carry the
artist they were written for, so a pack plays the material made for it. Beside it sits an archive
of 931 recordings that are not generated at all: Mars wind and marsquakes and the Webb
sonifications from NASA, 724 cylinder and early-radio transfers from the Library of Congress, and
120 shortwave and numbers-station captures — all public domain, each one credited to its source in
`Library/Archive/SOURCES.md`.

## Layout

| Directory | What | Depends on |
|---|---|---|
| `Core/` | The whole synthesizer: parameters, tuning, voices, spatial routing, effects, conductor, presets, engine. Pure C++20, no allocations while rendering. | nothing |
| `Plugin/` | JUCE wrapper: VST3 + standalone, the panel, preset browser and map, state. | JUCE 9 (fetched by CMake) |
| `Tools/render/` | `ambient_render`: offline renderer to WAV with per-second measurements, journeys and a rule-book audit of the conductor; `ambient_night`: the night director's night as a table. | Core |
| `Tools/library/` | The library pipeline: generates, renders, measures and lays out the presets. | Python, numpy |
| `Tests/` | The self test, the host test, the race test and the SIMD path tests (below). | Core, JUCE for the host test |
| `Deploy/` | `build_release.ps1` builds, checks and packages; `Noctuary.iss` is the installer. | Inno Setup 6+ |
| `Quest/` | A native Meta Quest app against the same core: OpenXR, hand tracking, Oboe. Builds; not yet run on a headset. | NDK, OpenXR, Oboe |
| `docs/concept.md` | Sound-design and architecture notes. | |
| `docs/Doxyfile` | Doxygen configuration for the C++ sources (below). | Doxygen |

**Sound out:** the standalone starts at 48 kHz and, on Windows, through ASIO: Voicemeeter's output if it runs, else the ASIO
driver of the device Windows plays through, else Windows' own output. Options > Audio/MIDI Settings changes it for good.

**Around the panel** (15.10.2026): Ctrl+K searches any knob, preset, page or action; the night mode, A|B held for the preset as loaded (and a star while the knobs have moved), the journeys over time, each route's depth in a knob's menu; the first steps on the first start; the standalone's window comes back where it was left, and its audio settings offer ASIO (Windows). The layout chosen last is the one a new instance opens with, and Settings > New seed with every preset lets a preset play differently each time it is loaded (23.12.2026).

**Pop out a section** (09.12.2026): Settings > Pop out a section, or Ctrl-click a section's title, takes the section into a window of its own, as large as you like -- on a second screen, or beside the panel on a wide one. The panel closes up without it; closing the window puts it back. Its knobs are the panel's own (right-click, MIDI Learn, undo, a card dragged from the modulation strip), and the windows that were out open again with the editor. The modulation strip goes out the same way (23.12.2026): Settings > Modulation strip in a window of its own.

## With a DAW and other apps

In a DAW Noctuary sends what its conductors play as MIDI (channel 1 the Cluster Brain, 2 the second brain, 3 the
near events) and has a stereo output for each plane — Near, Far, Cosmos, Room — besides the main one, off until
the host switches them on. The standalone joins an **Ableton Link** session (Settings > Ableton Link; Clock >
Source on Host follows it). The manual's chapters Clock and sync and MIDI, OSC, files have the details.

**The family jam** (Settings > Family jam): the five instruments of the family play as one band on the local network.
Noctuary following holds the leader's root and takes the energy of its sections on its filters; leading, it gives the
others its root, its tuning and the notes its conductors sound. With **Hear leader** on (the default) a follower
chooses its notes against the leader's too, and lets go of one the leader's new note rubs against.

**Score cues** (Settings > Score cues for a visualiser) send its bars, its key, its scenes, every note and the layers of
the sound over OSC; [KaleidoscopeEnhanced](https://github.com/reneweller-coding/KaleidoscopeEnhanced) cuts its pictures
to them and answers single notes. `NoctuaryJourneys --cues track.cues.tsv` writes the same beside a rendering, the notes
into `track.notes.tsv`.

## Build

The same in every instrument of the family (`build.ps1`, `CMakePresets.json`, `cmake/Family.cmake`):

```powershell
.\build.ps1               # Visual Studio's compiler, Release: build\msvc (the solution), the programs in bin\msvc
.\build.ps1 icx           # Intel's oneAPI compiler: build\icx, the programs in bin\icx
.\build.ps1 msvc -Test    # and the tests (ctest)
.\build.ps1 icx -Run      # and start the standalone
.\build.ps1 quest         # the Meta Quest app: bin\quest\NoctuaryQuest.apk
```

| Folder | What is in it |
|---|---|
| `bin\msvc`, `bin\icx` | what can be started: the standalone, the VST3, the renderer (and the files they read) |
| `build\<preset>` | the build trees -- `build\msvc\Noctuary.slnx` for Visual Studio |
| `dist\` | the release: setup, portable zip, checksums (`Deploy\build_release.ps1`, from `build\release`) |
| `work\` | local data, renders and logs, never in git |

Without the script: `cmake --preset msvc`, `cmake --build --preset msvc`, `ctest --preset msvc`; the icx presets need
Visual Studio's and oneAPI's environment, which `build.ps1` sets up.

`bin\msvc` then holds the standalone, the VST3 (copy the folder to `C:\Program Files\Common Files\VST3`),
`ambient_render` and `ambient_brain_audit`; the tests stay in `build\msvc\Tests\Release`. JUCE comes from
`ThirdParty/JUCE`, the sibling Phosphene's checkout, or is fetched on the first configure. `-DAMBIENT_BUILD_PLUGIN=OFF` builds only the core and the tools, which needs no
JUCE and also builds on Linux.

### Reference documentation

Every C++ file in `Core/`, `Plugin/`, `Quest/`, `Tools/render/` and `Tests/` is documented in
Doxygen form, in the same style as [Phosphene](https://github.com/reneweller-coding/Phosphene): a
`@file` block that explains what the file is for and why it is built the way it is, a block on every
class, function and constant, and `///<` on every member. The comments carry the design history
(measurements, dates, what was tried and rejected), so the generated pages are the place to read the
instrument's reasoning rather than a list of signatures.

```bash
doxygen docs/Doxyfile
```

writes the HTML to `build/doxygen/html/index.html`, with this README as the main page. The
configuration lives in `docs/Doxyfile` and needs Doxygen 1.9 or newer; Graphviz is not required.

## Checking it

`ambient_selftest` measures the instrument: tuning, envelopes, the conductor, determinism, and the
largest sample-to-sample step of every render it makes. `ambient_hosttest` measures the plugin
around it — rates from 44.1 to 96 kHz and blocks from 16 to 2048 with mismatched short blocks
between them, a state that comes back exactly as it went out, programs changed while audio runs,
and four seconds of two threads writing every parameter while it plays. Run it **without**
`AMBIENT_MUTE`: it measures levels. `ambient_racetest` renders on one thread while another changes
everything a window can change, as fast as it can; it exists because nearly every serious fault
this instrument has had was a handover between those two threads.

The self test takes a few minutes in full. `--list` numbers its test functions, and `--only` runs
some of them — numbers, ranges or parts of a name, comma-separated — so a change to the conductor
needs `--only conductor`, not the whole run. Every run prints each test's wall time and the five
slowest.

`Tools/library/music_audit.py` plays both conductors for an hour over library presets without audio
(`ambient_brain_audit`) and counts the musical faults found by ear — rubs inside a conductor and
between the two, one doubling the other's note, a pitch struck again soon after it was let go, notes
shorter than their own attack — in cents of what the tuning plays. The ctest `music_audit` (label
`slow`) checks a fixed sample of 200 against `Tests/golden/music_audit.json`; `--update` writes it
again, `--all` measures the whole library.

**Arrival repairs (on).** Four repairs keep the conductor from letting a note go before its attack has brought it in
(plan F1b, 20.11.2026; a sum of `BrainParams::Arrive*` bits): 1 the pivot tone of a changeover stays (Free), 2 Layers
never shortens a hold below the voice's attack, 4 Chords never exchanges a voice that has not arrived (the decision
waits; add 16 and the oldest goes instead), 8 Free never retires a voice that has not arrived when the room is full
(it waits); 15 is all four; 32 (Chords: the old root's voices go at a changeover's end) and 64 (Free: a changeover's end lets
no voice go that has not arrived) are measurements and not part of them. They change how
presets play; Rene heard them on 20.11.2026 and all four (15) are the default since, the initialiser of
`Engine::m_arriveMask` (`Core/include/ambient/Engine.h`). `ambient_render --arrive N`, `ambient_brain_audit --arrive N`
or `AMBIENT_BRAIN_ARRIVE=N` in their environment (which `music_audit.py` passes on) play another mask for a run, and
0 the conductor exactly as it was before them; no panel, preset or pack sees them. The shared conductor reads nothing
but the mask the engine hands it (`BrainParams::m_arrive` stays 0 by default there, so Empyrean and Zodiacal are
untouched until their engines set one). The golden sample (`Tests/golden/music_audit.json`) is measured with the
default. The library's measurement (`work/library/packs.json`, 60 s of every pack preset), from which the journeys
in `Library/Journeys`, `Core/src/NightDirector.inc` and the packs' descriptors and gains are made, was rendered again
on 22.11.2026 with them and with every conductor change of 19.-21.11. (`work/library/remeasure_brain22.py`).
`testConductorArrives` sets its masks itself and keeps checking both sides.

The conductor, `Core/include/ambient/ClusterBrain.h`, is shared with the family's other two
instruments (Empyrean, Zodiacal), and each repository checks in its own copy so that it builds
alone. The copies are generated: the canonical file is `Tools/family/ClusterBrain.h.in` (this
repository is its home), and `python Tools/family/sync_brain.py --product ambient --out
Core/include/ambient/ClusterBrain.h` writes Noctuary's. Never edit the copy by hand — edit the
canonical file, run the sync here and in the other two repositories, commit each. The ctest
`brain_in_sync` fails when the copy is not what the sync writes; `sync_brain.py --all` checks all
three copies at once where the repositories sit side by side. The other files the three share --
tuning, effects, balance, image, the window's frame, the jam -- have one home each and copies written
by `Tools/family/sync_shared.py` (ctest `shared_in_sync`); values that hold everywhere, the sample rate
first, stand in `Constants.h` alone (ctest `constants_once`). See `docs/STYLE.md`, "Written once".

```bash
build/Tests/Release/ambient_selftest.exe
build/Tests/Release/ambient_selftest.exe --list
build/Tests/Release/ambient_selftest.exe --only 64-66,brain
build/Tests/Release/ambient_hosttest.exe
build/Tests/Release/ambient_racetest.exe 4
```

The hot inner loops — the partial bank, the grain ring, the convolution — exist as AVX2, NEON and
scalar. `ambient_banktest`, `ambient_convtest` and their `_neon` and `_scalar` variants check that
the three agree sample by sample, and each one names the path it actually took, because a test that
compares a vector path with a scalar one passes trivially when no vector path was compiled.
`AMBIENT_FUZZ=1` turns the host test into a tool: it sets every parameter at random, then moves one
section at a time while a chord plays, and names any section whose sound stops being a number.

Before a release, two more that do not live here. [pluginval](https://github.com/Tracktion/pluginval)
at strictness 10 exercises the VST3 through the format itself. The thread sanitizer exists only on
Linux, which is where the framework-free core comes in:

```bash
cmake -S . -B build-tsan -DAMBIENT_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=RelWithDebInfo \
      -DCMAKE_CXX_FLAGS="-fsanitize=thread -g -O1" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=thread"
cmake --build build-tsan -j && setarch $(uname -m) -R ./build-tsan/Tests/ambient_racetest 60
```

## Releasing

```powershell
powershell -File Deploy\build_release.ps1
```

Builds in its own tree with the runtime linked in and AVX2 on, runs the tests in that exact
configuration, refuses to package a binary that still asks for any redistributable — Microsoft's or
Intel's — and leaves a setup and a portable zip in `dist\` with their SHA-256 sums.

Releases are built with Intel's oneAPI compiler, which is about a fifth faster through the plugin
under load than MSVC. It puts a generative instrument on a different floating-point trajectory, so
it plays a different take of the same patch; over sixty presets the descriptors the map is laid out
from move by 5 % of a typical distance between two presets and the loudness by a hundredth of a
decibel, so the map and the loudness matching hold. `-Toolchain msvc` builds the same source with
Microsoft's compiler, for comparing the two rather than for packaging.

The sample library is 100 GB of FLAC split across 59 archives on its own release tag; the installer
downloads them with your consent, one after the other, verifies each against a manifest and unpacks it into the folder you
choose, and the portable zip points at them in its README. The starter library is one archive of 2 GB, on the tag `library-starter-1`.

## What it does not do

It has no compressor, no limiter and no dithering, and does not intend to — mastering is a separate
craft with its own tools. The four-pole ladder filter is not zero-delay. The Quest application
builds against the same core and has not yet been run on a headset. The spectral model is
thirty-two bands and one partial per band, so a dense chord in one band comes back as its loudest
member plus noise. The manual's last chapter lists the rest of the caveats in full, because the
instrument's manual is also its record.

## The family

Noctuary is one of five instruments that share their build, their panel (or part of it) and the hands of a Meta Quest: [Noctuary](https://github.com/reneweller-coding/Noctuary) (ambient), [Phosphene](https://github.com/reneweller-coding/Phosphene) (psytrance), [Ephemeris](https://github.com/reneweller-coding/Ephemeris) (Berlin School), [Totality](https://github.com/reneweller-coding/Totality) (techno) and [Parhelion](https://github.com/reneweller-coding/Parhelion) (trance).

All five, with their demos, on one page: **[reneweller-coding.github.io/VRAudio](https://reneweller-coding.github.io/VRAudio/)**.

## Licence

AGPL-3.0. The generated samples, wavetables and impulse responses are the author's own and ship
under the same terms. The archive recordings are public domain and credited file by file in
`Library/Archive/SOURCES.md`; the only measured rooms in the impulse folder are the Aula Carolina
responses from the Aachen AIR database, under their own permissive licence, credited in
`Library/Impulses/CREDITS.txt`. No material is sampled from, or affiliated with, any of the artists
the preset packs are named in the spirit of.
