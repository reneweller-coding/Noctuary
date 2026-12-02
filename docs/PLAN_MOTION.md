# Motion -- the plan against "sehr, sehr statisch" (Noctuary, Empyrean, Zodiacal)

Written 27.11.2026 (Fable 5.2) for Opus 5.5, who carries out the programming. State of the code it refers to:
Noctuary e34e70e, Empyrean 9fcfdab, Zodiacal 15b8ab5, plus the conductor interface of section 2 (same day).

The user, after the frame learned to play pieces (27.11.2026): "Es klingt im Prinzip gut (von der Tonauswahl),
jedenfalls deutlich besser als bisher, aber sehr, sehr statisch. Da wäre die Idee, nicht nur ein einzelnes Preset zu
verwenden, sondern mehrere (minimal ein Preset für Dirigent 1, ein zweites für Dirigent 2), vielleicht sogar noch
flexibler?"

What is known: both conductors of a preset play the same sound (the second only stands on another plane and in another
register); a preset's sound never changes while it plays; 45 pieces in a hundred hold one chord or one field for their
whole length (3 .. 22 minutes); and the texture survey of 11.11.2026 measured both synths as standing (Noctuary 3.5
onsets a minute, Empyrean 1.5, the references 25).

## 1. Ground rules for whoever carries a part out

- One repository per worker; never edit another repository. `Tools/family/ClusterBrain.h.in` and every
  `ClusterBrain.h` copy belong to the session's lead (Fable) alone -- they may change under you while you work (an
  additive sync); if the music audit's golden moves because of that, record it again and say so. Never run
  `sync_brain.py` yourself. If you need something from the conductor, write it into your report.
- Local commits only, staged **by path** (other sessions leave untracked files: Noctuary's `Level*.obj`,
  `MeshBuilder.obj`, `Tools/make_textures.py`, `build.log` are not yours). German commit title without umlauts, the
  body ends with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Never push, never publish.
- Builds through `<scratch>\agents\build.ps1 <Repo>` (hidden, below normal, 6 jobs). Everything that opens CUDA
  (Empyrean's and Zodiacal's ctest, their render and audit tools) through `<scratch>\agents\gpu_run.ps1` and nothing
  else: one user of the card at a time across all sessions. Keep each claim short.
- Every run that makes sound is muted (`AMBIENT_MUTE`, `ADDITIV_MUTE`, `GRANULAR_MUTE`, `ZODIACAL_MUTE` = 1; the two
  scripts set them). Long renders below normal priority, at most three at once.
- No bank work: no re-measure, no `rebuild_all`, no change to pack files, nothing written to the installed copies
  (ProgramData, Common Files) or to `%APPDATA%`. Never write into Noctuary's `Tools/TextureGen/.venv`.
- Code style as the repository's `docs/STYLE.md` (CGVR names, Doxygen with `@param[in]`, 120 columns; the doc check
  fails on any warning). New parameters go at the **end** of the parameter list; an old state must load with their
  defaults (set them in `setState`, pluginval's state test passes only by luck otherwise).
- Tests once per phase, before its commit -- not after every edit.
- Stop starting new things at 16:30; the last tested commit by 16:45; then the report.

## 2. Words and the conductor's interface

- **Home**: the preset that is loaded. **Guest**: another preset that lends its sound. **Sound**: what one note is
  made of. **Cast**: which sound plays whose notes. **Piece**: what the frame plays between two root changes.
- The conductor (already synced into all three copies; reading it costs nothing and changes nothing):
  - `int ClusterBrain::pieceCount()` -- pieces begun since reset; 0 without a frame. A new number = a new piece.
  - `double piecePhase()` -- 0 .. 1 through the piece.
  - `float pieceArc()` -- the piece's form: 0 at its edges, 1 at its height (45 .. 70 hundredths of the way); the
    first piece begins at its height, so a preset opens as it always did; 1 without a frame.
  - `int pieceGrade()` -- PieceStill .. PieceLoop.
  - `BrainParams::m_form` (0 .. 1, neutral 0) and `BrainParams::m_answer` (0 .. 1, neutral 0, read by the second
    conductor): the engines only hand the knobs over; the behaviour behind them is the lead's (M4, M7).
  Read these from the **first** conductor; the second follows it.

## 3. The ideas

### M1 -- Cast: a second sound for the second conductor  (all three; the user's own idea)

An engine keeps up to four sounds: 0 is home (it follows the knobs, the modulation, the morph and the map as today),
1 .. 3 are guests, set from outside as another preset's raw parameter values. Every sounding note belongs to one
sound, chosen when it starts and kept until it has rung out. A guest's place may be given to another preset only
while no voice plays it (the request waits otherwise).

What a guest brings and what stays home's:
- **The guest**: everything that makes one note's timbre -- sources and spectrum (Noctuary: the slots, partials,
  tilt, brightness, odd/even, inharmonicity, unison, detune, stack, air, strike, FM, fold, the voice filter's
  character; Empyrean: the cloud's spectrum and width and whatever else a `CloudVoice` carries per voice; Zodiacal: the
  guest's own clips and its grain shape).
- **Home**: the amplitude envelope's times (attack, decay, sustain, release -- the conductor's sense of time rests on
  them), both conductors and the frame, the planes and the space, every effect, the master, Key Dark, Tame, the low
  cuts and floors, the modulation (it moves home's sound only).
- **Level**: a guest's notes are as loud as home's would be. Correct by the two presets' measured levels where the
  bank stores them, then check by ear's measure: the guest alone inside the home (all notes cast on it) within
  2 LU of home alone (render as `measure_packs` does: skip the attack, 60 s).
- A guest that needs something the engine cannot hold beside home's (a resource, an engine-wide mode) is not a
  guest: leave it out of the pool and report how much of the library that concerns.

Knobs (the same ids in all three, group "Cast"): `cast_on` (switch, default on), `cast_pieces` (switch, default on),
`cast_split` (0 .. 1, default 0.35, "Registers"), `cast_level` (-12 .. +6 dB, default 0, "Guest Level").

With no guests, or `cast_on` off, the output is **bit-identical** to before (the goldens hold): every draw of the
cast comes from a random stream of its own.

### M2 -- A new cast for every piece  (all three)

Per piece the engine holds two sounds, A and B.
- Opening (the first piece, or `cast_pieces` off): A = home, B = the pool's first guest.
- Every new piece (`pieceCount()` of the first conductor changed): B becomes a guest other than the old B and other
  than A (as far as the pool allows); A stays one time in two, else it changes sides (home -> a guest other than B,
  guest -> home). So at least one sound changes with every piece and home keeps coming back.
- Notes that sound keep their sound and go when the conductor lets them go: the change spreads note by note, there is
  no crossfade and nothing is cut.

### M3 -- Cast by register  (all three)

Which sound a new note takes:
- A keyboard note and a near event: as today.
- One time in `cast_split` by register: under the split pitch A, over it B (the split: the middle of the lowest and
  the highest note the conductors may play; within two semitones of it a coin).
- Otherwise by conductor: the first conductor's notes A, the second's B; in a preset whose second conductor is off, a
  coin per note.

### M4 -- Form: a piece sets out, rises and recedes  (conductor: lead; engines: all three)

Knob `piece_form` (0 .. 1, default 0.5, "Form", with the conductor's knobs). The engine hands it to both conductors
as `BrainParams::m_form`. Behind it in the conductor (done 27.11.2026, `formPace()`, `formDensity()`): the events
gather where the piece stands highest -- at Form 1 the mean gap is half itself there and double at the edges -- and
the density thins at the edges, never under three voices (thinned to two, pieces lost their third). Measured on
thirty presets: the first conductor's voices 2.76 -> 2.43 in the mean at Form 0.5, their spread over the minutes
1.17 -> 1.26 (1.59 at Form 1); pieces without a third 58 in a hundred, as before. The engine uses the knob itself
when a conductor's note starts, with a = `pieceArc()`:
- brightness (the engine's own measure of it) down by up to `piece_form` x 30 % at a = 0, never above the preset's;
- the plane farther by up to `piece_form` x 0.2 at a = 0, at the preset's place at a = 1.
A note keeps what it started with.

### M5 -- Fewer standing pieces  (conductor: lead)

Still 20 -> 10, field 25 -> 20, pendulum 30 -> 35, loop 25 -> 35 in a hundred (done 27.11.2026).

### M6 -- Every note a little different  (all three)

Knob `note_vary` (0 .. 1, default 0.3, "Vary", group "Cast"). When a conductor's note starts, from the cast's
stream: brightness within +-15 % x v, detune or cloud width within +-25 % x v, the attack between x0.75 and x1.5
(scaled by v), the plane within +-0.08 x v, and a slow swell of the note's level (depth up to 2 dB x v, a period of
20 .. 60 s drawn per note; where the engine has a breath or shimmer per voice already, vary its depth and rate
instead of adding a second one). Nothing moves inside a block in steps (no zipper, no clicks).

### M7 -- Call and answer  (conductor: lead; engines hand the knob over)

Knob `brain2_answer` (0 .. 1, default 0.5, "Answer", with the second conductor's knobs) -> the second conductor's
`BrainParams::m_answer`. Behind it (done 27.11.2026, `answerClock()`): when the first conductor's note begins, the
second's next decision is drawn in to half its attack plus two to eight seconds behind it (Answer is the chance); a
decision that falls due while the first has long been silent is put off, twice at most. Measured: the second
conductor's onsets within 2 .. 25 s of the first's rise from 33 to 44 in a hundred at 0.5 (55 at 1); rubs between
the conductors stay at 0.65 % of the time.

### M8 -- The pool: who may be a guest  (all three, the layer above the engine: plugin and render tool)

Up to three guests, handed to the engine when a preset is applied (the way the preset map's vectors or the near
bank's preset reach the audio thread -- never a race):
- in a journey: the journey's other steps, the nearest first (the next, the one before, the one after next);
- otherwise the preset's 3rd, 8th and 16th nearest neighbour on the preset map (the nearest two are near twins);
- no map, a user preset, nothing fitting: no guests, and nothing changes.
Render tool: `--cast auto` (the rule above), `--cast "Name;Name;Name"` (by hand), `--cast off`; the note log, where
the tool has one, says which sound a note took. The plugin: on by default.

### M9 -- Listening examples and checks  (all three)

`work/renders/hoerprobe2711/` in each repository: four presets of different families, each twice -- `vorher`
(cast off, `note_vary` 0, `piece_form` 0, `brain2_answer` 0) and `nachher` (the defaults, `--cast auto`), twelve
minutes, both at -20 LUFS; Noctuary also twenty minutes of the Dream Depth journey `nachher`. A `LIESMICH.txt`
(German) says what each file is. Checks: no clicks at a change of cast (`<scratch>\clicks.py`), the bass share of
`nachher` within 2 dB of `vorher`, the level within 2 LU.

### M10 -- Journeys of Empyrean and Zodiacal keep their key  (Empyrean, Zodiacal; last)

Noctuary's journey steps changed key by a semitone or a tritone until `journeyKey()` (Core/include/ambient/Journey.h,
27.11.2026: a step keeps its own key unless it lies a semitone or a tritone from the one before; then the same key,
or the fifth). Check whether the two GPU synths' journeys do the same and, if so, give them the rule.

### M11 -- A yardstick for motion  (Family/tools; its own worker)

`Family/tools/motion.py`: how much a stretch of music changes over minutes -- the timbre's drift (a log-mel picture
per ten seconds, its distance at lags of 30 s, 2, 5 and 10 minutes), onsets and loudness range per minute
(`texture.py`'s measures), measured on whole reference tracks of ten minutes and more (Rich, Roach, Stars of the Lid,
Eno, Lustmord) and on our `vorher` / `nachher` renders. It tells whether "static" moved; it tunes nothing.

### M12 -- Pace: how often anything begins  (conductor: lead, done; the knob neutral; a faster default is the user's)

Measured 27.11.2026 on thirty library presets, ninety minutes each, conductors only: the first conductor begins 48
notes an hour, the second 18 -- together about one new note a minute, 2.8 + 1.2 voices sounding. A piece of seven
minutes is eight notes. Whatever the cast does, a new sound can only be heard as fast as notes begin.

Knob `brain_pace` (0.5 .. 4, default 1, "Pace", with the conductor's knobs) -> both conductors'
`BrainParams::m_pace`: the mean gap, the shortest gap, the holds and the frame's dwell are divided by it -- as many
voices as before, changing more often; the pieces keep their lengths. At 1 nothing changes, to the bit. Measured at 2
(the golden's 200 presets, an hour each): onsets 12648 -> 18935 (the attacks and the arrival rules hold the rest
back), notes shorter than their attack 54 -> 114, rubs unchanged, pieces without a third 58 -> 49 in a hundred. At 3:
116 onsets an hour against 66. Form (M4) gathers the events where a piece stands highest; Pace moves the whole.
Whether the library should play at 1.5 or 2 by default is the user's to hear: each synth's hoerprobe2711 has one
example `_tempo2`.

### M13 -- The floor stood five decibels too high  (Noctuary: done; the others: to measure first)

What the yardstick (M11, `Family/tools/motion.py`, 68 reference tracks) and three scratch measures said, 27.11.2026:
- Timbre over minutes does not separate our renders from the references (drift after 30 s: 3.4 against 4.1 dB, inside
  their quartiles). Harmony over 200 Hz does not either: the pitch classes there change as much as theirs (0.40
  against 0.41 after thirty seconds, 0.58 against 0.51 after two minutes).
- Under 200 Hz nothing moves (0.00 against 0.35), and that register owns the sound: one low semitone holds 66 % of
  Noctuary's power and is the same one in every frame (references: 14 %, the same one in 40 % of the frames; Empyrean
  28 % and 68 %, Zodiacal 26 % and 53 %). The band 200 Hz .. 2 kHz lies 6 dB under the band below it; in the
  references they are level.
- That tone is not the conductors' (their lowest voice was absent for minutes while it stood): it is the Foundation
  with the floor (FloorMatch). Its crossover meters read a single tone inside a band low -- the bass voice at 92 Hz
  at 55 hundredths of its power, the Foundation at 46 Hz at 47 -- so the floor was raised until it held two thirds of
  the whole for aims that ask for under four tenths.
Done in Noctuary (`FloorMatch::solve`): the voices' readings are scaled to their whole power. The floor stands
5.2 dB lower where it is added; over eight presets the strongest low tone holds 50 % instead of 66 %, the band over
200 Hz lies 2.5 dB under the one below instead of 5.7, the bass band at -3.1 dB of the whole instead of -2.1 (aim
-5.2; references -6.1, their upper quartile -3.8). Open: the last two decibels to the aim (stages after the floor
take from the rest -- and the balance stage holds the bass band between -5.2 and -2.4 dB of the whole, its table for
this genre (`BalanceLo` / `BalanceHi` in Engine.cpp; the floor's aims are that table's lower edges). A knob on the
floor's level was built and thrown away for that reason: 6 dB less floor moved the bass band by half a decibel,
because the balance lifts it back). So the share is where the genre's references have it (Rich's Perpetual -4.4,
Stars of the Lid -4.2, Lustmord -2.9); what differs is that ours is ONE pure tone -- see M15. The other products were
checked the same day by a second session: FloorMatch is called only in Noctuary and
Zodiacal; Zodiacal's aims (-7.8 / -24 dB, set by the user's ear in its Phase 7.1) compensate -- its bass band reads
-5.3 dB of the whole, the strongest low tone 22 % -- and it was left alone; Empyrean's floor is its own stage.

### M14 -- The bass goes with the chord  (the user: "vorsichtig einbauen und eine Hoerprobe"; in Noctuary, off by default)

`BrainParams::m_bassMove`: in a pendulum or a loop the bass rule reads the chord's root instead of the centre
(under 100 Hz one tone alone, to 200 Hz it and its fifth -- but the chord's), and the Foundation goes down, takes
the new tone and comes back rather than sliding. Limited to chords on the fourth and the fifth (two bass tones a
second or a third apart under 200 Hz during a release are what the rule keeps out) the lowest pitch class changed
11 times an hour instead of 9, and the strongest low tone was the same one in 92 % of the frames instead of 96: too
little, because the frame's chords seldom stand on those degrees. Without the limit: 17 an hour. To make it count the
frame would have to choose chords on the fourth and fifth on purpose -- a change of the harmony the user has just
called good, so his word first.

27.11.2026, his word: built cautiously. Conductor (all copies, neutral at 0): `m_bassMove`, `frameBassOffset()`, a
walking piece chooses chords on the fourth and fifth three times as readily. Noctuary: knob `brain_bass_move`
("Bass Move", default 0), the Foundation dips and takes the new tone. Listening files `(bassgang)` in
hoerprobe2711; the default stays 0 until he has heard them.

### M15 -- A floor that is not one tone  (the user: "baue 2 ueberall ein"; Noctuary done 27.11.2026)

After M13 Noctuary's bass band holds what Rich's and Lustmord's does, but as a single sine-like tone: the strongest
low semitone holds 44 .. 51 % of the power and is the same one all the time; in the references the same band is
spread (the strongest semitone 10 / 14 / 21 %, the same one in 40 % of the frames). Ways to spread it without leaving
the bass rule (under 100 Hz the root alone, to 200 Hz the root and its fifth or octave): a third floor voice on the
fifth between 100 and 200 Hz whose level trades slowly with the bass voice's (a tanpura's breathing, a minute or
three a turn); the bass voice a narrow band of several partials or a slow beating pair rather than one sine; the
octave coming and going with the piece's form. Each changes what "a solid bass floor" sounds like -- his ears first.

Built as knob `floor_spread` ("Spread", 0 .. 1, default 0.6; 0 = one tone, bit-identical): shares of the bass voice's
power -- fifth spread x 0.45 x w5, octave spread x 0.30 x (0.3 + 0.7 x pieceArc) x w8, the root the rest; w5 and w8
slow wanders (sines of 97 and 61 s, 131 and 79 s); the fifth and the octave folded into 100 .. 215 Hz; the fifth only
where the tuning's lies within 20 cents of 3:2 and the frame's chord holds it or has no neighbour a semitone beside it
(shares glide three seconds); the three are measured by FloorMatch as its one bass voice. Dockside Expanse: strongest
low semitone 52 -> 42 % (35 % at 1), bass band unchanged. Empyrean and Zodiacal: the same rule in their floors.

### M16 -- What the reviews found  (27.11.2026, ten read-only reviews by Opus; fixed the same evening unless marked open)

The conductor:
- Answer could push a decision LATER (it set the timer instead of taking the smaller one) and so undo the frame's
  hurry after a change of chord; its second half, putting a decision off, never ran. Now it only draws in.
- A piece with a colour (the minor ninth over the centre) does not walk its bass: over the fifth it is a tritone.
- The opening piece is one of the shorter ones (3 .. 7 min): drawn like any other, the root first moved after a
  median of fourteen minutes (618 / 838 / 1042 s over 36 presets; six not within the hour), so a journey's step in
  Noctuary -- a fresh conductor each -- saw a second piece in 8 steps of a hundred, now in about 60. Empyrean's and
  Zodiacal's conductors run on through a journey (about 60 and 85 of a hundred either way).
- Open: where a piece ends the root is asked to move but declines about every second time (pieces end at a median of
  seven minutes, the root moves after fourteen); and with a walking bass the new bass tone waits a decision for the
  old one to go (the one-voice-under-100-Hz rule counts it).

The cast, all three:
- A listener's knobs were reset by every preset change and journey step (no preset names them): Cast switched off
  came back on. They are kept across presets now (Noctuary `isListenerParam` outside every preset's scope and read
  live under the map and Morph; Empyrean and Zodiacal `keptByPresets`): cast_on, cast_pieces, cast_split,
  cast_level, note_vary, piece_form, brain2_answer, brain_pace, floor_spread (and Noctuary's brain_bass_move).
- A state saved before today loads them at their DEFAULTS (on). The reviews asked for neutral values (cast off,
  Vary, Form, Answer, Spread 0: an old project as it was saved) and that was built first; but nothing is released,
  the only old states are the user's own sessions, and a standalone that restores its last state would have started
  with everything new switched off. The tables are still there (setStateInformation): turn them round before a
  release.
- Noctuary: a voice taken from another note kept that note's shape (gain, brightness, detune, swell) and a shaped
  note multiplied on top -- with default knobs and no guests; the level measure compared the two conductors' planes
  rather than timbres (a note's plane and velocity are taken out now); the measure survived a reset; a NaN could
  poison a trim; `--cast-solo 4` read out of bounds.
- Empyrean: every new pool made all three places wait, even for a guest already seated (the cast was off for minutes
  after each journey step); the render app had no cast; a kept guest's level follows home now. Open: a guest's notes
  do not get home's modulation of the timbre (matrix, the jam's energy); a heavy guest's partial count raises the load.
- Zodiacal: one guest could be loaded into two places; `--cast-only 40` shifted out of range; a reloaded journey
  state lost its pool. Every change of a place reloaded the whole corpus (up to four reloads in a row after a step):
  fixed the same evening -- the loader keeps the corpus's parts (home's palette with its near colour, each guest) by
  their keys and reads only what is new (selftest: a new guest reads its 4 clips, not home's 6 again); the host holds
  one corpus's audio while guests are asked for, none otherwise. Open: guests are trimmed silently when home's palette
  is large (the render tool now counts them); a race on a generation's data during a corpus fade (older than the
  cast).

The floor's Spread:
- Noctuary: under Source "Lowest" or "Difference" the walk dipped the Foundation for nothing (the walk is Source
  "Root" only); the octave could fold onto the bass voice and beat with it (it is silent over 215 Hz instead); the
  fifth changes its octave only while silent; the gates read the pitch class the bass voice really has. Open: power
  is shared but peaks add (up to +4.7 dB into the Foundation's limiter at Spread 1).
- Empyrean: the floor is voices, not a sine. A released fifth or octave voice jumped to the foundation's level (a
  floor voice knows its role now and keeps its level when released); with a modulated Fifth knob the fifth flipped
  octaves; the two voices are held only while their share is up (16 voices in all).
- Zodiacal: the ground is grains; the fifth and the octave are sines beside it, sized from the ground's leveller.
  Its floor measure reads the bass band alone, so what leaves the band is added on top: smaller shares there (0.30
  and 0.20 at 1; about a decibel). The tones never slide: they fade, take their pitch and come back.

The bass yardstick (`Family/tools/bass.py`, `refs/bass.json`, 68 references, d07bad4): the power on the strongest low
tone's fifth and on its octaves (60 .. 220 Hz) lies about 12 dB under that tone (quartiles -17 .. -8); 80 % of the
low register's power spreads over 5 semitones (3 .. 8; ours 1 .. 2 before Spread); when the strongest low tone
changes it moves by a fourth or fifth most often (0.17 of the moves, a quarter of the pieces over 0.35), by steps and
minor thirds next (0.07 .. 0.08 each), by a tritone almost never. Spread at 0.6 puts the fifth about 8 dB and the
octave about 11 dB under the root in the mean.

The two click candidates in the listening files (27.11.2026, evening): Noctuary's "05 Dream Depth Journey (bassgang)"
at 3:50 is a guest's Wood strike -- Undertow Drift (Strike Wood, 28 % of its notes) played a conductor's note there;
the same render with Cast off has the note and no tick, Undertow Drift alone ticks on its own notes, and with its
Strike at 0 the tick is gone: a knock of about 10 ms, 15 to 20 dB under the music, the preset's design. Zodiacal's
"02 Choir Psalm (boden)" at 2:35 is one sample 0.005 off its neighbours (-46 dBFS) in both channels, 2 dB over the
highs around it, and the levelled FLAC does not trip the finder: inaudible, left. Empyrean's full selftest ran on the
committed state the same evening: 128 of 128.

### Done the same evening (27.11.2026, the user: "unbedingt die Besetzungs-Seite")

- **Near events for Empyrean** -- Noctuary's Near.h (a copy, the step always free) as voices of their own (source 6)
  with the figures' envelope and sound knobs: a Phrase slides and bends (its glide as a bend that ends on the meri)
  and comes from the horizon and goes back (Approach moves the voice's plane), a Sequence's gate is a share of Figure
  Release and its bloom brightens; the conductors hold their onsets under a Phrase and their root under a Sequence.
  Nine knobs on the Figures page (near_kind ... near_scatter), off by default and in no preset yet. Selftest 129.
- **A Cast page in all three panels**: home and its three guests in four places with their presets' names, this
  piece's A and B outlined (conductor 1 / low notes, conductor 2 / high notes), the piece's number, kind and progress
  with its form drawn as it unfolds, and the conductors' notes that sound, each in the row of the sound it plays,
  along the keyboard (dot: conductor 1, ring: conductor 2). The engines publish it per block (castPicture(), relaxed
  atomics). Noctuary: page "Cast" under CONDUCTOR (the Cast section moved there from Autoplay); Empyrean: page "Cast"
  in Harmony (the Cast group left the Figures page, the near events took its place; Form, Answer, Pace and Spread
  with it); Zodiacal: a big page "Cast" beside the map (the Cast group left the Harmony page).

### The click hunt (27.11.2026, late evening; the user: "gehe dem Klicken nach", "auch in Noctuary und Zodiacal")

Measured on dense near Sequences (seven minutes, a note every half second) and on the presets alone: the high-passed
signal's second difference against its running level, by note event and by the position in a block (a step at a
block's edge piles up in one position; a step every 100 ms is Balance's).
- Empyrean: a sounding memory ghost was cut for a new one (fixed: it fades out over 50 ms); the Balance's equaliser
  jumped to new trims every 100 ms; Tame's shelves every block. After: no jump over six times the running level in
  seven minutes (before 154), the click finder none (before 3).
- Noctuary: a sounding voice a new note took (the same pitch struck again while it rang out, or a stolen voice) had
  its level, pan and plane set to the new note's between two samples -- a jump at 58 % of the near events' retriggers.
  Now the two cross over 10 ms and the plane glides over 50 ms (Voice::noteOn, only for a voice that sounds). Balance
  and Tame as in Empyrean. After: retriggers at the level of fresh onsets, the block's edge at the level of any other
  sample in the normal setting, the click finder none (before 5).
- Zodiacal: the Spread sines' amplitude was set once a block (today's code); the resonators' make-up gain once a
  block, and a resonance still ringing was emptied when its voice took a new note; Balance as above (its tamer
  ramped already). After: no pile-up at any block position, the click finder 3 in seven minutes of dense Sequence (7
  before), single grains 3 .. 5 dB over the highs for 2 ms -- the material, not a step.
- Balance (Balance.cpp) and Tame (Tame.h) are family modules: the generators' copies (Totality, Parhelion, Phosphene,
  Ephemeris, Analemma ...) still set their equalisers a block at a time.

### M17 -- The body: 100 .. 400 Hz  (27.11.2026, late; the user: "es fehlt der Basskoerper zwischen ca 100 und 200 Hz",
"extrem duenn"; his choice: Tenor fuellen, Mindestdichte 4, Boden 3 dB leiser)

Third-octave curves against the 40 .. 140 Hz band, against Robert Rich's 228 recordings (median 160 Hz -7, 250 -5,
400 -3 dB): Noctuary's Steel Span stood at -21 / -17 / -11, Genome Veil -13 / -12 / -19, Empyrean's Lunar Hall -17 / -12 /
-4 (one take: -24 / -14 / -21); Zodiacal near Rich's. Three causes together:
- the conductor: under 200 Hz the frame lets the centre and its fifth sound, but nothing drew a voice there, and over
  200 Hz the colours were six times as welcome -- the chord stood over 200 Hz, the low register spaced wide;
- the voices: 9041 of Noctuary's 14448 pack presets, 116 of its 256 built-ins and 2727 of Empyrean's 16384 presets
  played one to three voices of the first conductor (Genome Veil two);
- the balance's table: Noctuary aimed at Ultimae's and Polymorph's masters, which keep the bass at -5.2 .. -2.4 dB of
  the whole and 141 .. 449 Hz at -10 .. -5.6 -- Robert Rich's the other way round (-10.6 .. -5.7 and -4.9 .. -2.4).
Built: the family conductor welcomes a tone the rule allows in 100 .. 200 Hz, and a chord tone in 200 .. 400 Hz, six
times where nothing sounds there yet; no preset under four voices (both generators clamp too, the draws unchanged);
the sub and bass bands' ranges and the floor's aims 3 dB lower (Noctuary -8.2 / -14.2, Empyrean's bass -10.6 .. -6.2);
Empyrean's chord no longer begins an octave over the foundation for Spread. Measured after (same presets, seven
minutes): 200 .. 500 Hz 4 to 17 dB nearer Rich's (Steel Span 400 Hz -8 -> -4, Genome Veil 200 Hz -25 -> -16, Lunar Hall
400 Hz -21 -> -4); the band round 160 Hz stays thin in Steel Span and Lunar Hall (there only the centre and its fifth
may sound). Open, his word: the balance's 141 .. 449 Hz range toward Rich's (-4.9 .. -2.4). Noctuary's soundcheck
recorded again: the mixes moved 1.0 .. 1.4 LU, the far plane against the mix by up to 4.7 LU (more voices, some of them
far). The banks' levels moved again (more voices): the re-measure, as before, on his word.

Also that evening, his remark "Die Presets muessen nicht gleichzeitig enden": the cast's B changes where a piece
begins, A -- when it changes sides, one time in two -- 30 to 70 % through the piece, in all three.

### M18 -- Dissonant journeys (28.11.2026; the user: "noch nie ein wirklich harmonisches Beispiel ... immer dissonant")

Far Relay's journey, eight minutes, measured on the engine's own lists of what sounds at each onset: a semitone class
(minor second, major seventh, minor ninth, any octave) 36 % of the time, a tritone 18 %; the same presets alone 0 / 0
(Ion Span's Harmonic 8-16 tuning: tritones 45 %). The golden sample of 200 presets with this wider ear: median 0 / 0,
6 presets over 50 %. The cause was the step: the arriving preset adopted the leaving one's MIDI keys and played them in
its own tuning and key. Now only common tones go over (Engine::adoptCluster with the leaving pitches, decided at the
first block in takeAdoption). After: semitone class 33 %, tritone 0 %. What is left is the frame's colour chords (a
minor ninth chord: its minor third and its ninth a major seventh apart) -- the harmony paper's choice; a switch towards
plain triads would be the user's.

### M19 -- Thin after the step, and the 8-bar metronome (28.11.2026; the user: "deutlich duenner ... teils nur zwei
Noten gleichzeitig", then: "Macht das Sinn, wenn sich alles nur innerhalb eines solcherart starren Rasters von 16 Takten
aendert?")

With only common tones going over (M18), a step that shared none began on an empty chord, and the conductor filled it
at its event rate. Two things kept it thin. Density was a ceiling only: what sounds settles at Hold over Event Rate,
2.8 voices in the median. And Quantize: 1616 of the library's presets (and 15 built-ins) put the conductor on a grid of
4, 8 or 16 bars, and the engine updated it once per grid line -- a fill placed one note every 21 s (8 bars at 90 BPM),
and the conductor itself became a metronome: Starfield Bloom's onsets four times in a row 21.33 s apart, whatever its
own clock said.

- The family conductor tops up (ClusterBrain::topUp): under min(Density, 4) sounding voices the next note comes within
  four seconds, one at a time (all five copies).
- A fill runs every block, Quantize or not; and Quantize holds a decision at most to the next bar line (2.67 s at
  90 BPM): the notes stay on the beat, the dice decide when. The packs' and built-ins' 2 .. 16 bars became "1 bar",
  the generator draws 1 bar or 1/2.

Far Relay, the same eight minutes: two or fewer conductor notes 18 % of the time before, 1 % after; 4.7 notes on
average before, 7.1 after; the lowest 100 Hz on average before, 72 Hz after. The golden sample's 200 presets with the
wider ear (both conductors, any octave): semitone class median 0 -> 2 %, quartiles 0 .. 6 -> 0 .. 13 %, still 6 over
half; tritone quartiles 0 .. 1 -> 0 .. 4 %; music_audit's own/cross rubs 0.2 / 0.8 -> 0.2 / 0.9 %. More notes, more
pairs a major seventh or ninth apart; the close rubs stayed where they were. The soundcheck's three built-ins play
1.8 .. 4 LU louder with the voices that now sound (re-recorded) -- the banks' levels move with it (re-measure: below).

### M20 -- Heard, not only measured; and the infrasound (29.11.2026; the user: "Berücksichtigst du dabei auch die
Wahrnehmung ...?", "extrem viel echten Tiefbass 0-30 Hz ... wird der nicht abgeschnitten?")

Every balance check so far compared band POWER with the references; LUFS is only K-weighted. Ear-weighted (ISO 226 at
55 and 70 dB SPL, equal K-loudness, sones per third summed per band; no masking), four journeys, minute 1 .. 6, against
159 arhythmic Rich, 308 Ultimae, 75 Polymorph recordings: the mids 449 .. 1425 Hz carry 50 .. 59 % of what is heard
(Rich 44, Ultimae / Polymorph 36 .. 37), 600 .. 1000 Hz 3 .. 4 dB over Rich (Deep Earth +7 at 1 kHz); over 2 kHz 5 ..
20 dB UNDER Rich; the bass 56 .. 141 Hz by power at or over Rich's. Mid-heavy, not bass-poor. A/B/C of Deep Earth
(mids 0 / -3 / -6 dB at 775 Hz, all -23 LUFS) in work/renders/hoerprobe2911 -- the user's verdict decides what follows.

Under 22 Hz the renders held -28 .. -35 dB of the whole, real masters (8 Rich, 6 Ultimae albums from the NAS) mostly
-38 .. -55; Far Relay's band under 16 Hz was as strong as its sub at 44 .. 56 Hz (a tone at 14.3 Hz). The source: the
Foundation two octaves under a low root. Every factory preset had Subsonic at 18 Hz, but four one-poles with a shifted
corner took only 5 dB at 14 Hz. And FloorMatch measured its sub from 0 Hz, so that tone fulfilled the sub's aim
unheard; the Balance's sub band likewise (the references' curves begin at 22.1 Hz).

- Subsonic: a fourth-order Butterworth (two SVF stages, Q 0.541 / 1.307), -3 dB at the knob, 25 Hz by default and in
  all 14591 factory presets (18 before); the guide's floor 25.
- The Foundation never under 27.5 Hz (folded up by octaves, the pitch class stays).
- BalanceMatch::setLowEdge(22.1) and FloorMatch's sub from 22.1 Hz: the sub as the references measure it.

Far Relay, minute 1 .. 6: under 16 Hz -27.6 -> -43.6 dB, 44 .. 56 Hz -26.7 -> -16.3 dB, the sub 22 .. 56 Hz -22.3 ->
-15.5 dB; Deep Earth under 16 Hz -33.0 -> -47.9. Loudness 0 / -0.6 LU; the soundcheck inside its bands.

### M21 -- What sounds is not only what the conductor chose (29.11.2026; the user: "Passiert das auch mit anderen
Noten, dass sie nicht als das gespielt werden, als was sie vom Dirigenten angespielt werden?")

Far Relay's dominant F (M19's listening) was Starfield Bloom's Source 1 (Harmonic, level 0.82, Ratio 3/2) over a B flat
the conductor held. Library census (sources at level >= 0.15): 55 % of the presets had a source on a ratio off the
octaves (9/8, 6/5, 5/4, 4/3, 3/2, 8/5, 5/3, 7/4, about 3 % each, drawn uniformly); 24 % a pitched clip (Texture or
Stretch, its pitch in its name) at Pitch = Free, which played at its recorded pitch in any key -- against the root a
minor second, a tritone or a major seventh as often as a fifth.

- A: a pitched clip at Pitch = Free moves to the nearest root or fifth of the conductor's root (Engine::keyFreeClips,
  SlotParams::m_keyShift, at most about 3.5 semitones; Texture::m_pitched from the name, the loaders pass 0 without).
- B: the family conductor weighs a candidate by all its sources' pitches (BrainParams::m_srcMul, filled by
  Engine::fillSourceMultiples from home's and the guests' loud slots that follow the note, octaves included):
  a minor second, minor ninth or tritone between any of them and a sounding note is out (sourcesRub(), in rubsOwn()
  and againstOther()); the major seventh stays.
- The presets (the user: "sollten wir die Presets nicht besser so einstellen, dass es solche Dissonanzen gar nicht erst
  gibt?"): where the conductor is set for consonance (0.5 and up) 9/8 -> 1/1, 6/5 and 5/4 -> 4/3, 8/5 and 5/3 -> 3/2,
  7/4 -> 2/1 (Tools/library/consonant_ratios.py; 6371 packs' presets, 232 built-ins; make_library runs it). A fifth or
  fourth still lands off the scale on one degree in seven -- that is what B catches; a preset set for clusters keeps
  its ratios.

Sethares roughness of the sound itself, the same seeds: Far Relay median 0.144 -> 0.115, Deep Earth 0.246 -> 0.213
(upper quartile 0.338 -> 0.260); Deep Earth Night unchanged at 0.314 -- its roughness is its design (notes 29 .. 220 Hz,
inharmonic partials a median 0.30 against the Journey's 0.21, the filter at 854 Hz against 538). Onsets unchanged
(Far Relay 27 against 26). The arrival test's golden hash moved with M17 and M19, not with this (it sets no sources).

### M22 -- Rich's pace (29.11.2026; the user: "eher bei 6-10 Sekunden (schon um näher an Rich ranzukommen)", the
details left to me)

The library held a note a median 223 .. 529 s (Hold Min .. Max, 95 % of the presets over a minute) and decided every
20 .. 100 s; in Chords mode (45 % of the presets) the conductor exchanged one voice every Autoplay "Every", a median
126 s -- a note lived eight minutes. Rich's 159 arhythmic recordings (rich_measure.py): a note stands a median 6 .. 7.5 s
(upper quartile 10 .. 12, the tenth decile 18 .. 21), 5 .. 8 sound, the harmony moves 7 .. 15 times a minute.

Every preset (Tools/library/rich_pace.py, also run by make_library): Hold 6 .. 10 s, Layers off, Bass Hold 3.75 (the
lowest voice 22 .. 38 s), Event Rate and Every 8 / Density s (Autoplay off the clock), Overlap at most 2.5 s; the second
conductor 20 .. 40 s at 30 / its Density. The parameters' defaults the same. The conductor's onset guard (no two onsets
0.03 .. 3 s apart) moves in with the mean gap: three quarters of it, 1.2 .. 3 s.

Far Relay, eight minutes, before -> after: onsets 3.4 -> 11 a minute, notes sounding 7 -> 11, the first conductor's
hold a median 54 -> 27 s (Chords mode: at most one exchange a bar, and the breath stretches the gaps up to double), the
second's 32 -> 17 s; windows in which one tone carries over 30 % of the power 30 % -> 7 %. Deep Earth Night: the first
conductor's hold a median 9.8 s; its dominant tone is the floor's 88 Hz (34 of 90 windows) -- power, which the ear
weighs little at 88 Hz; the prominence guard has to be weighed by ear (next).

### M23 -- The prominence guard (29.11.2026)

Every conductor voice is rendered apart, its power weighed by ear (A-weighting at the pitch its loudest following slot
sounds at) and compared with the other conductor voices' (Engine::guardStep, Voice::Guard): one over 40 % for 15 s,
while at least three sound, recedes at 0.5 dB a second, by 6 dB at most, and comes back under 30 %. At Rich's pace it
seldom acts (a note stands 6 .. 10 s): the share of 5 s windows in which one tone carries over 30 % of the A-weighted
power, Far Relay 46 -> 43 %, Deep Earth Night 51 -> 50 % -- against Rich's Star Maker 29 %, Cave Paintings 53 %,
Pathways 81 % (the same measure, Scratch dom_ear.py). Before the pace Far Relay stood at 61 %. A safety net for the
pedal and for presets set back to long holds.

### M24 -- The mids as the user chose them (29.11.2026; hoerprobe2911: "Prinzipiell tendiere ich zu C (oder B)")

C was a bell at 775 Hz, Q 1.1, -6 dB. Letting the tonal balance cut 8 dB instead of 4 moved little (Deep Earth's mids
61 -> 58 % of the loudness, Far Relay 53 -> 52 %): it weighs power, and by power the mids stood only 1 .. 4 dB over
its range; by ear they were too loud because the body and the presence were weak. So C itself, after the balance
(Engine::m_midDip): the mids' share of the loudness (ISO 226 at 55 dB, sones) Deep Earth 61 -> 53 %, Far Relay 53 ->
47 %, Deep Earth Night 44 -> 37 % (its body 46 -> 49 %); Rich 44 %. The bass band's share 3 -> 4 %.

### M25 -- Night against Journey, and inharmonicity in the bass (29.11.2026; the user: "Was ist bei Night anders als bei
Journey?", "Verwendet Night etwa nicht die Dirigenten?", "Deep Earth Night bitte auch anpassen")

A pack's Journey takes its twelve most different presets (farthest-point sampling on the descriptors), a Night its
twelve stillest (least flux and evolution, the darkest centroid, Tools/make_journeys.py), dwelling 3 .. 15 minutes. Both
play only through the conductors: Nadir Pressure with both off renders -70 LUFS against -38. A and B found more to do in
Deep Earth's Night (10 rubbing ratios, 4 pitched clips) than in its Journey (6, 4); its roughness lay inside the voices:
low notes whose partials stand dense in 200 .. 1000 Hz, stretched by Inharmonic (a median 0.30 against the Journey's
0.21) and let through by a brighter filter (854 Hz against 538). Nadir Pressure with harmonic partials: the rough
quarter 0.368 -> 0.259; switching any single source off smoothed nothing.

Inharmonic now follows the register (inharmonicAt, Dsp.h; the voice's bank and the Additive slot): all of it from C4
up, half at C3, a tenth from C2 down, as a piano's wound bass strings. Deep Earth Night, seven minutes: roughness median
0.276 -> 0.238, upper quartile 0.431 -> 0.340; the Journey unchanged. The mid dip (M24) goes with Balance (at 0 the master
is a true bypass again), an unnamed clip counts as unpitched (setTexture's default pitch is 0), and without a conductor a
free clip goes to the preset's root.

### M26 -- Every note blooms (29.11.2026; the user, on Deep Earth after M22: "da wird praktisch kaum noch eine Note
gespielt ... ist das so gewollt?")

No. Holds of 6 .. 10 s met Noctuary's attacks -- a median 18.5 s, 89 % of the presets over 6 s (Catacomb Vault 30.6 s):
a note was let go long before it had swelled; the notes were there (7.7 sounding) and next to inaudible, and the level
fell 2 .. 6 LU (M22's and M24's loudness drop was mostly this). Now a Free-mode note holds at least its attack and
ArriveSustain (4 s) more (keepArrival, for every note, not only those Layers shortened), and Chords mode exchanges no
voice before that (arrived()); notes under about 200 Hz hold as the bass (Bass Hold), where the frame allows only root
and fifth and a low register had run out of notes while its last ones rested (Deep Earth: 70 s without an onset).
Deep Earth, seven minutes: holds a median 29 s (the attacks'), 7 onsets a minute, 10 notes sounding, -32.8 LUFS (-34.4
without); Far Relay 9.4 onsets a minute. Rich's 6 .. 10 s need attacks shorter than that -- the user's choice.

### M27 -- A chord that could not move (29.11.2026; the user, on Empyrean: "hart dominierende, kaum bewegliche Mitten")

All of Empyrean's bank plays Chords mode. Under the harmonic frame (Frame 1, the default) an exchange found no note at
all in 3 of 10 sampled presets and the chord stood for minutes: Crimson Giant's first conductor began 4 notes in three
minutes (85 with the frame off). Four causes, one after the other (additiv_brain_audit, an instrumented build): the
Smooth branch returned where it found nothing, so the widening never ran; the rests and the constellation memory barred
the few chord tones left; only the oldest voice was ever tried; and in a narrow register (Crimson Giant's top G4, both
conductors on the frame's chord) every pitch the frame allows was taken. Now an exchange (or a fill) that finds nothing
tries again relaxed (ClusterBrain::m_relax): the rests and the memory waived, then the frame's chord a leaning above
200 Hz (its other degrees at 0.3 of their weight), then the register open an octave upward -- every voice that may go,
the chosen one first. The bass under 200 Hz stays the frame's. Empyrean, conductor 1's onsets in three minutes:
Crimson Giant 4 -> 115, Coiling Fern 4 -> 115, Ghost Lawn 6 -> 118; of 41 sampled presets 2 still barely move (low,
narrow registers with the second conductor one or two octaves under -- the frame leaves them almost nothing).

### M28 -- The rests stay, and the background stands still under the foreground (29.11.2026, afternoon)

Found by the music audits after Empyrean got Noctuary's near layer and Zodiacal's bank its near events. (1) M27's first
relaxation waived the rests: Empyrean's audit counted 79 % of the onsets as a pitch struck again within 30 s of its
release, and Zodiacal's selftest "a pitch let go rests" failed (79 of 1037). The rests now hold at every relaxation --
the constellation memory, the frame's leaning and the wider register remain. (2) Hold Brain stopped the conductor's
onsets while a near Note or Phrase spoke, but its holds ran on: at M22's pace (holds of 6 .. 10 s) a phrase of fifteen
seconds and the ten after it let every voice of a Free-mode conductor go, and the soloist played into silence --
Zodiacal's audit 24,315 s of silence where the golden had 2,176. Now its holds wait too (Chords mode exchanges only on
its clock, which the hold stops already): 634 s. Zodiacal's harmony then moves 14.7 times a minute, in Rich's 7 .. 15.

### M29 -- The top-up at the clock's pace, and its notes guarded (29.11.2026, afternoon)

The selftest, run whole after M22 .. M28, failed in eight checks; two were the conductor's. (1) The top-up (28.11.2026)
filled at TopUpSeconds, four seconds a note, also where the conductor's own clock is faster: at Rich's pace -- a
decision every two seconds -- the cold start and every fill came at half the conductor's speed (three seconds brought
one note where the rule book asks for the second decision). Now min(TopUpSeconds, the mean gap). (2) The Onset Guard
skipped every fill, the top-up's too, so a top-up note could land half a second after the last onset -- the chord
played inaccurately that the guard exists to prevent; only requestFill's entrance is exempt now. The other six asked
for this morning's fixed numbers: the guard's far side (3 s, now 0.75 of the mean gap), Rate Breath (the top-up made
the gaps, not the clock), the stems' sum (the Subsonic is the master's), the chord's pitch classes and Blend (both the
top-up), the changeover (a window that ended after the run), Cluster's lead (1.146 over ten minutes, the top-up's
notes come where the cascade has no say) and the floor's spread (the conductor now sounds the bass's fifth itself in
the minute: its register over the band measured). Empyrean switches the arrival repairs on, as Noctuary has them
(its audit: notes ending before their attack 45 % -> 0.03 %).

### M30 -- Hold Brain at most twenty seconds; the check against Rich (29.11.2026, evening)

The user asked whether the pieces had been checked for too few notes, for mids and for tuning again. Renders of the
three synths (Noctuary: Far Relay, Deep Earth, Deep Earth Night journeys; Empyrean: Lunar Hall, Bells, Gong Blooms,
Abyssal Plains, Whistler Nights, Looping Carousel; Zodiacal: Cloud Bowl, Scan Chant, Reverse Bell, Pulse Harp; 420 s,
Auto near layer, cast auto) through GranularSynth's rich_measure.py against Robert Rich's 162 arhythmic recordings, and
tone_vs_refs.py (ISO 226 at 70 dB SPL) against his tone:

- Tuning: the share of sounding-note pairs a semitone class or a tritone apart is at or under Rich's (Noctuary 0.14 ..
  0.24, Empyrean 0.01 .. 0.21, Zodiacal 0.10 .. 0.21; Rich 0.15 / 0.21 / 0.25).
- Mids, heard: 449 .. 1425 Hz carry 35 .. 47 % of the loudness (Rich 40 %); Empyrean's Abyssal Plains is the exception
  the other way, 77 % in 141 .. 449 Hz.
- Notes sounding at once: Noctuary 6 .. 7, Zodiacal 5 .. 7 (Rich 5 / 7 / 8); Empyrean 4 .. 6.
- Motion: Zodiacal's harmony moves 3.1 .. 8.8 times a minute; Noctuary's 0.2 .. 2.6 and Empyrean's 0.2 .. 2.6 (Rich 7.5 /
  11.4 / 15.1). Lunar Hall through all its listening files: 3.4 (11.11.), 5.6 before the frame (25.11.), 0 .. 1.4 since.
  Empyrean's conductors sound three to five pitch classes in seven minutes, root and fifth always among them -- the
  frame lets only the chord in force sound over 200 Hz. A shorter chord dwell (a unit of 2.5 s instead of 4) changed
  nothing measurable (pitch-class sets a minute 2.6 .. 6.6 either way) and was not kept. Open, the user's word first:
  mode tones over 200 Hz.

Found and fixed: Hold Brain held the conductor for a whole near event. Noctuary's Wind on Mars is 240 s long; Deep
Earth's first piece stood 211 s on one chord under it. Now NearEvents::HoldMaxSeconds (20 s), the ten seconds' tail only
after an event that ended within them, and a recording at its own pitch (Clip, Texture, Stretch, Spectral with Follow
Free) holds nothing (Noctuary EngineControl, Empyrean NearLayer; Zodiacal's Near.h copy the cap). Longest gap without
a conductor onset: Deep Earth 211 -> 96 s, Far Relay 50 -> 19 s, Deep Earth Night 109 -> 60 s; what is left are presets
of 40 .. 60 s attack (every note holds attack + 4 s).

### M31 -- The mode's tones over 200 Hz; the conductors' attack at most 12 s; the rest of 30 s again (29.11.2026, night)

The user, on M30's two proposals: "Ja, bitte beides umsetzen."

1. The frame (ClusterBrain::frameAllows): over 200 Hz the mode's tones come and go beside the chord in force, not its
   minor second or major seventh over the centre (as in a field piece); the chord's tones not yet sounding stay six
   times as welcome, the mode's others three times (the colour's weight). The bass rule and the veto on a close second
   under C6 stand.
2. Noctuary: a conductor's note swells for Engine::ConductorAttackMax (12 s) at the most -- a factor on the note's
   shape, so a note played on the keyboard keeps the preset's Attack -- and the conductor is told so (its holds:
   attack + 4 s). The music audit reads the attack the same way.
3. Found on the way: Empyrean's and Zodiacal's pitch rest had shrunk with the pace (4 x the rate: 8 s at a decision
   every two seconds), and Empyrean struck 16 .. 86 % of its conductor notes on a pitch let go less than 30 s before
   -- H-Beta Bell's fault of 20.11.2026. Thirty seconds again at any pace: the mode's tones give a register the pitches
   to rest. Restrikes 0 % in every check render, the onsets a minute unchanged.

Measured as in M30 (rich_measure, 420 s from 30 s on; Rich arhythmic 7.5 / 11.4 / 15.1 moves a minute, rubs 0.15 /
0.21 / 0.25):

| | moves/min before -> after | rubs after |
|---|---|---|
| Zodiacal (4 presets) | 3.1 .. 8.8 -> 7.9 .. 11.4 | 0.17 .. 0.27 |
| Empyrean Looping Carousel, Lunar Hall, Bells | 1.4 / 0.6 / 2.6 -> 6.3 / 3.4 .. 4.3 / 3.1 | 0.07 .. 0.23 |
| Empyrean Whistler Nights, Gong Blooms, Abyssal Plains | 0.2 / 0.6 / 0.2 -> 0.9 / 0.6 / 1.5 | 0.01 .. 0.13 |
| Noctuary Deep Earth Night, Deep Earth, Far Relay | 2.6 / 0.6 / 0.2 -> 4.9 / 0.6 / 0.3 | 0.12 .. 0.28 |

Where the measure stays low the notes do move: Empyrean's Whistler Nights and Gong Blooms change their conductors'
pitch-class set 6 .. 7 times a minute, with more classes than before (Gong Blooms A, B, D, E besides its old five), but
glides and a gong's partials hide it from a chroma; Bells is pentatonic, five classes are all its mode has. Noctuary's
Far Relay sounds eleven pitch classes in every half minute -- its Corona Threshold releases for 43 s, so the last
minute's notes stand on each other: a release of 12 s took it from 0 to 1.8 moves a minute, 6 s to 2.9 (not built; the
user's word). Music audit, Noctuary: onsets +24 %, notes ending before their attack 4766 -> 215, own rubs 1.2 -> 1.5 %.

### M32 -- Harmonic and in tune in every preset, checked over the banks (30.11.2026, night)

The user, on a journey he picked at random in Empyrean (Labyrinths; then Microtonal - Night's Tilted Mode): "praktisch
keinen Bass und kaum Praesenz und klingt auch nicht harmonisch", and "direkt die erste, zufaellig ausgewaehlte Journey
verstoesst gegen alle Regeln, die du eigentlich eben reparieren wolltest" -- M31 had been checked on six chosen presets.
Checked now over 512 presets of each bank (the conductors' audits) and eight random journeys of each synth (rendered,
measured as heard -- and as the tones really sound, the user: "nicht nur die reinen generierten Noten testen, sondern
auch die wirklich generierten Toene"): Family/tools/family_check.py, kept for every change from now on.

Found and fixed (the family conductor, all three):
1. The frame stays a veto at every step of an exchange's relaxation (m_relax). With the rest of 30 s again (M31) a
   quick conductor had let the mode's tones go, found nothing in the frame and took what was left as a leaning:
   Empyrean's audit struck nine to eleven pitch classes a minute in 234 of 497 presets (Labyrinths, Coiled Maze:
   eleven every minute); none now.
2. No interval more than 40 cents off an equal-tempered one between a candidate and the voices that stay
   (ClusterBrain::detuned, DetunedCents), and the frame's scale leaves out a degree that far off its semitone over
   the centre: the rules counted semitones and never saw a just scale's wolf (the 7-limit on A: a C chord's G is 7/4
   over A, 47 cents flat of its fifth over C; the harmonic and otonal scales' 11/8 and 13/8). Empyrean's presets with
   such pairs more than 5 % of the time: 22 -> 1. Not against the voice leaving nor those sounding out their
   release: a voice out of tune with every candidate could then never be replaced.
3. A chord the frame cannot fill to Density still moves: when nothing can be added, even relaxed, the decision is an
   exchange. Kept filling, 49 presets of Empyrean's sample stood on their first four notes for five minutes once the
   frame was a veto (Apsidal Chancel: 44 onsets a minute, then none); conductors under two onsets a minute: Empyrean
   24 -> 0, Noctuary 15 -> 5. Not inside a changeover: there the pivot decides which voices go. (Noctuary's
   changeover selftest runs in Bohlen-Pierce, where a voice on a degree left out of the new centre's frame goes with
   the changeover: its tolerance an eighth of the windows, was a tenth.)

Empyrean alone:
4. Nothing under 32 Hz (Engine::FoundationMinHz): the foundation a period of the scale up while lower (keys that walk
   Bohlen-Pierce degree by degree had put it at 20 .. 22 Hz: Tilted Mode's and Tangled Corridors' "no bass"), the
   floor's sub only where it can be heard, and neither conductor's register under it (a second conductor two octaves
   down had played at 18 Hz): presets with their lowest note under 30 Hz a fifth of the time, 70 -> 0.
5. Bohlen-Pierce (no octave, no fifth) only in the Microtonal group's journeys: thirteen steps of twelve other
   journeys took the nearest preset of their group in another tuning (Tools/presets/make_journeys.py says so for
   the next run; it ran again once the figures' parameter it still read was gone).

The sounding tones of eight Empyrean journeys before -> after (pitch classes over 200 Hz a minute, the references' 90th
percentile 7): Cathedral Depths 9 -> 5, Overblown Flutes 9 -> 7, Labyrinths 8 -> 5, Swarm Rings 8 -> 5, Islands 8 -> 7;
pairs more than 40 cents off: Labyrinths 0.14 -> 0.04, Microtonal - Night 0.16 -> 0.09 (references' 90th percentile
0.20). The four presets the user heard: Tilted Mode, Tangled Corridors, Meandering Maze (10 classes a minute -> 6.5,
off-tune pairs 0.23 -> 0.07), Coiled Maze (8 -> 4) keep every rule now. Bass and presence of the journeys were within
the references before and stay so (bass 3 .. 7 %, presence 16 .. 23 % of what is heard; Rich 4.4 and 19.4).

Open: Noctuary's Forest Rite journey is dark (presence 7.8 %, bass 11.5 % -- its pack is made so: filters at 205 ..
440 Hz); six of Zodiacal's 512 presets in Free mode strike nine pitch classes a minute (seven of the mode, two beside
it; its sounding tones stay at 4 .. 6); two of Zodiacal's eight journey presets rub a little over the references (0.11
and 0.12 of the tone pairs, the 90th percentile 0.10) -- from the grains, not the notes.

### M33 -- The sound over minutes: tried, measured, taken out (30.11.2026, night)

The user's question: "sind sie zu starr oder wirken auch lange Sounds durch Modulation abwechslungsreich?" Measured
(motion.py, eight journeys of ten minutes per synth): within ten and thirty seconds the timbre moves as Eno's, Roach's,
Rich's and Stars of the Lid's does; over two and five minutes Empyrean's stayed under the references' first quartile in
seven of eight journeys (four without a single change point), Noctuary's in three of eight, Zodiacal's in none. What
moves is LFOs of twenty to a hundred seconds, which come back where they were.

Tried: a slow random walk (Ornstein-Uhlenbeck, 150 s) under Form -- first on each new note's brightness, width and
place, then on the whole sound as Night Arc pushes it (brightness and tilt together, the cloud's width, the far level,
and the conductors' register by up to four semitones). Neither moved the five-minute drift measurably in Empyrean
(Labyrinths 4.15 -> 4.27, then 4.00; noise of the run), in Noctuary a little (Far Relay 3.77 -> 4.08, River Loops
3.78 -> 4.11) at a cost to the sounding harmony (off-tune pairs up in four of eight journeys: the detune walk).
Taken out. The references change over minutes by form -- sections, who plays, how dense -- not by a knob drifting;
that is a design for the user to choose (a piece's cast changing within it, sections of different register and
density), not a fix for a night.

### M34 -- Sections: a piece's second sound changes within it (30.11.2026, morning)

The user, on M33's proposal: "Bitte setze den Vorschlag um, wenn die Tests funktionieren." Built in the family
conductor: a piece goes through sections of 75 .. 210 s (not in its last 75 s; ClusterBrain::sectionCount(), the
sections' own dice), and at each the engines give sound B another guest from the pool, A as it is (Noctuary
castFollowPiece, Empyrean castFor, Zodiacal CastDirector::step): Zodiacal's renders cast 3 .. 4 times in ten minutes
where they had cast once or twice.

Measured and left out: sections of their own register (the top a fourth, fifth or minor third up or down, the bottom
two semitones at most) and density (0.7 .. 1.3) -- the five-minute drift did not move (Empyrean's eight journeys up in
three, down in two), and Empyrean's audit of ten minutes lost a sixth of its notes (onsets 20.5 -> 17.2 a minute,
harmony moves 15.7 -> 12.7). The cast alone leaves the conductors as they were (no golden of the music audit moves).

The drift it buys is small: over five minutes Labyrinths 4.15 -> 4.48, Far Relay 3.77 -> 3.98, River Loops 3.78 ->
4.08; Rain on Water and Shortwave Dark within their runs' noise. Neither a drifting knob (M33) nor sections moved the
measure to the references' first quartile; the listening files (hoerprobe3011, E/F in Empyrean, D in Noctuary and
Zodiacal) say whether the ear hears more than the measure.

### M35 -- The conductors' notes lower, the bass rule as it was (30.11.2026, midday)

The user, on Empyrean's Starfield journey "und eben ... ein Preset aus Noctuary": "Mir kommt die Auswahl der Noten
immer noch eher hoehenlastig vor." Measured as they sound (rich_measure's harmonic sieve), all notes together were not
higher than the references' (Starfield's middle note F sharp 3, Rich's C4, Eno's 57.5) -- but the conductors' alone
stood round A4 in Empyrean, G4 in Zodiacal, F4 in Noctuary (time-weighted, 512 presets each), 0 % under C3 in
Empyrean, the bass a drone of the floor under them. The cause: the bass rule leaves under 200 Hz the centre and its
fifth, which the floor holds, so the conductors have the upper half of their register; and when nothing in it was
free -- some ten pitches of the mode up to C5, resting thirty seconds at twenty onsets a minute -- the last
relaxation opened the register an octave upward: 26 % of the first conductor's notes in Empyrean's sample stood over
the register's top.

The user's choice ("C: tief, halbe Ruhe unten"), in the family conductor:
- a wide register (two octaves and more) opens upward at the last relaxation only after OpenAfterSeconds (20 s)
  without an onset -- a narrow one as before (Crimson Giant), and one whose part over 200 Hz is narrow (Arriving
  Glissando, F2 .. C5) does not freeze;
- under C5 a pitch let go rests half the rest (15 s where 30);
- three voices to an octave from middle C up (two under it, one under C2), the tenor (200 .. 400 Hz) wanted until two
  voices sound there, and over C5 a chord tone half as welcome every octave higher (FrameHighHz).
The bass rule stands.

Measured (conductors' notes, 512 presets each, five minutes; before -> after):

| | middle note | C3 .. C5 | over C6 | onsets a minute | under two a minute |
|---|---|---|---|---|---|
| Empyrean | A4 -> F4 (65) | 56 -> 71 % | 8 -> 0 % | 21.3 -> 16.4 | 1 -> 1 |
| Noctuary | F4 -> D4 (62) | 51 -> 60 % | 5 -> 0 % | 11.8 -> 12.7 | 5 -> 3 |
| Zodiacal | G4 -> E4 | 54 -> 65 % | 9 -> 2 % | 16.4 -> 16.4 | 0 -> 0 |

Empyrean's fewer onsets are the price the user chose (B, the rest kept, cost a third). Tried and not kept: a cap of a
wide register's top at E5, and a steeper weight above G4 -- neither moved anything while the opening upward stood.

### M36 -- A piece on one chord at most three to six minutes (30.11.2026, afternoon)

The user, on a field piece of Tilted Mode: "Das klingt jetzt schon seit Minuten so. Wuerdest du sagen, dass ist das,
was wir wollen?" A still piece (one in ten) and a field piece (one in five) never change their chord, and they were
drawn as long as the others -- up to twenty-two minutes. The user's choice "Kuerzer": such a piece lasts
StandingMinSeconds (180 s) to twice that at the most; their share stays. The length comes from the sections' dice, so
the frame's own stream draws as before. Empyrean's audit, 128 presets of twenty minutes: the longest stretch on one
root, 90th percentile 946 -> 601 s (the rest is pendulums and loops, whose chords change on the root); onsets and
harmony moves as they were (15.6 -> 15.1 and 12.1 -> 12.2 a minute).

(Bohlen-Pierce's 38 presets stay as they are -- the user had no preference; they play in the Microtonal journeys only.)

### M37 -- A near melody is a change, not a layer (02.12.2026)

The user, on Empyrean's Cosmic Floors journey: "dass offenbar im Near eine Melodie permanent durchspielte. Das ist viel
zu viel. Im Prinzip war die Melodie ja cool als Abwechslung, aber nicht durchgaengig ueber das gesamte Preset. Das
sollte auch in anderen Presets so nicht passieren." The near presets' Sequences ran 240 s (median; up to 360) with
60 .. 90 s between them -- a melody three quarters of the time; Cosmic Procession, the journey's near pack, draws a
Sequence a third of the time. Near.h: a figure (a Sequence's run, a Phrase) lasts NearEvents::FigureMaxSeconds (32 s; first 45, the user: "32 Sekunden maximal sollten auch genuegen")
at the most, and after one the near layer rests at least FigureRestTimes (3) times as long as it played: a quarter of
the time at most, whatever the Rate. A Note keeps its Length. In all three: Noctuary, Empyrean's mirror
(sync_near.py), Zodiacal's copy (its sequences ran 18 .. 32 s already; only the rest after them can grow).

### M38 -- Sounds of space, each synth its own (02.12.2026)

The user: "Haettest du vielleicht auch noch Ideen fuer mehr (Weltraum-orientierte) neue coole Presets ... und auch gerne
mehr (Weltraum-orientierte) Journeys", then on the other two: "Wir brauchen nicht unbedingt ueberall dieselben
Quellentypen, Abwechslung ist Trumpf." So each synth got sources of its own, each after what an instrument heard:

- **Noctuary:** four near source types (SourcesNear.cpp) -- Helio (the Sun's pressure modes, SOHO), Moonquake (the Moon
  ringing on after an impact, Apollo), Schumann (the Earth-ionosphere cavity, lit by lightning), Comet (67P's song,
  Rosetta) -- and four packs round them, Solar Chorus, Lunar Ringing, Schumann Field, Comet Song: 15360 presets in 60
  packs. **Found on the way:** the resonators were driven by a fixed amount, so their level followed the note -- on C2
  (where the packs play) Moonquake and Schumann were 20 .. 40 dB quieter than on A3 and a slow Moon's coda vanished;
  now every mode is normalised by its own gain (an impulse rings at drive / sin(theta), noise by the AR(2) variance),
  and the selftest checks both on C2 (within 6 dB of A3) and the slow coda. The 1024 presets measured: 5 under -22
  LUFS (the library: 34 of 14336). Then the whole map again (CLAP, 14 clusters), the journeys and the night table.
  **The family's rules** (family_check.py measure, the four packs' journeys 600 s): Solar Chorus and Lunar Ringing
  broke "sounding" (wolf 0.23 / rub 0.13 over the references' 90th percentile). The Sun's 7th, 11th and 13th harmonics
  and its dense comb, and the Moon's 2.14 (a minor ninth) and 3.65 (41 cents off) were cleaned -- Helio keeps the
  modes on clean harmonics (helioClean, as loud together as the whole comb), the Moon its plate spacing on semitones
  (0, 8, 14, 17, 20, 22) -- but that moved little (rub 0.13 -> 0.10): the rest is the library's own material (detune,
  inharmonic partials, textures). Four old cosmic journeys measured alike: Cosmic Procession wolf 0.24, Planetary
  0.25 -- the new packs sit where the library is. Open, library-wide, not this step.
- **Empyrean:** Phase 38 (its PLAN.md) -- Pulsar, Meteors, Primordial, Ring Particles on their own Sky page, 48 groups,
  3072 presets, six Voyages.
- **Zodiacal:** PLAN_SOUND.md 5.21 -- Saturn Radio, Perseus, Starlight, Plasma (Sky.h), eight groups, 2048 presets;
  at their first levels they went 17 .. 33 dB under the grains in their own presets, now 6 .. 18 dB under (twelve
  measured, the sky alone against the full render).

### Not today

- A bed of field recordings under the synths (Nacreous' field engine) -- the largest piece, and a matter of taste.
- (Near events in Empyrean: Noctuary's near layer since 29.11.2026, Auto in 96 % of the bank; its recordings next.)
- The banks: every level moves again -> re-measure (Noctuary ~8 h CPU, Zodiacal ~5 h and Empyrean ~11 h GPU), only
  on the user's word.

## 4. Order and who

| Part | Who | Phase |
|---|---|---|
| Conductor interface (section 2) | lead | done before the workers start |
| M1 + M8 + M2 + M3 | one worker per synth | A -- goldens must hold with no guests |
| M4 (engine side) + M6 + knob for M7 | the same worker | B -- goldens recorded again |
| M9 | the same worker | C |
| M10 | Empyrean's and Zodiacal's worker | D, if time is left |
| M5, M4 (density), M7, M12 | lead | beside the workers, synced when tested |
| M11 | a fourth worker | independent |
| M13 | lead (worktree), Noctuary's worker applies it | before Noctuary's listening examples |
