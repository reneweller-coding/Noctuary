# Noctuary release notes

## Unreleased: the foundation is back

**What the conductor plays is 7 dB louder** (02.01.2027). The library is levelled with three keys held; the conductor plays
fewer notes and softer ones, and the journeys stood at -30 LUFS, 13 to 16 dB under recordings of dark and space ambient.
So quiet, the ear hears little of a bass that is there. The bass of twelve journeys now stands at -23.2 dB, where the
middle of 1,577 recordings of space ambient has it (-22.9), and it carries 46 per cent of the loudness under 160 Hz
(recordings of dark ambient 39, of space ambient 30). Their highs are darker than those recordings'. A fixed gain, no
compressor; a preset under your own hands is as loud as it was. The clip at the output leaves everything under 0.7 alone.

**A bass that rests does not leave** (02.01.2027). Since 2.15.0 the floor could be gone for a minute or two in up to two
pieces of five, and a journey turned thin and bright while it was. Now it rests in one piece of nine and sinks by 9 dB.

**Journeys are held to their bass** (02.01.2027). A station of a journey has to stand on its foundation, be dark enough and
loud enough as the conductor plays it, measured and not only ranked among its neighbours: all 255 are composed anew from
2,993 presets measured that way. Thirteen had more than a quarter of their stations thin; none has now.

## 2.15.0 (01.01.2027): the library where you want it, a window for the presets, and pieces of more than one form

**The sample library goes where you want it** (01.01.2027, asked for by Barry at Maximum Movement Theatre). The setup has a
page of its own for it: any folder on any drive. Noctuary, its plug-in, Noctuary Journeys, Empyrean and Zodiacal find it
there by themselves, and so does the next setup. The system drive has to hold one archive at a time while it is fetched,
2 GB at most -- until now all of them, a hundred gigabytes, before the first was unpacked. An archive that does not arrive
is tried three times and no longer costs the others. A library that is here already can be moved by hand: move its
folders together and name the new place in the setup or under Settings, Sample library folder; nothing of it is fetched
again, and one that lies half in one folder, half in the other plays too. Uninstalling asks before it touches a library in
a folder of yours, and then takes its own files only. `/LIBRARY=folder` says it to a silent setup.

**A preset chosen stays chosen** (01.01.2027, reported by Barry). The Sound box could fall back to the preset that was still
playing in the moment after a choice, and nothing was loaded; it looked as if the box had stopped taking clicks. The boxes
of the Cosmos, Strike, z-plane and near presets had the same gap.

**A window for choosing presets** (01.01.2027, after a patch by Barry). A click on the Sound box opens it: on the left your
own presets, the favourites, what was played last, all of them and every pack; on the right the presets, each with its star.
A click plays one, the arrow keys go from one to the next and play it, Return loads it again with its knobs as they were.
The field at the top searches as the browser does, by name and by sound, in English and German. It can stay open beside
the panel. A right click on the box opens the menu by packs as before.

**A switch for every section that can be off** (01.01.2027, after a patch by Barry). The small power sign beside a section's
title turns it off and brings it back at the value it had -- on the panel, in a window of its own and from the search
(Ctrl+K, "switch delay"). In the Pages layout the dot beside a page's name does it for the whole page: it switches off
what is on, and brings back exactly that. What was switched off is forgotten when another preset plays, and each click
is a step of the undo. Ensemble, the delays, the near and the far reverb, Blur, Loop, Foundation, Filter, the conductor,
Cast and the near layer now close to one row while they are off, as the sources and the cosmos always did.

**Every page has its own name** (01.01.2027, noticed by Barry). Cosmos, Memory and Near were all headed "Cosmos", and the
pages of the other groups shared a heading too.

**Folders with letters beyond ASCII** (01.01.2027). On Windows a library, a journey or a set in a folder with an umlaut or
an accent in its name could not be read or written by the instrument itself.

**Pieces of more than one form** (31.12.2026). A piece used to be one arch: out, up, back. Measured on 2,800 pieces of dark
ambient, space ambient, drone and ambient, three in ten are level, many only grow, some wear away, and brightness and
density go ways of their own beside the loudness. **Shape** now draws one of eight forms for each piece, never the same
twice running. **Rests** lets who plays step out for a while: the second conductor, the bass under 100 Hz for a minute or
two before it comes back, the foreground between its episodes -- never all at once, and never silence: a piece goes over
into the next on the tones both share. **Harmony** chooses among 29 written progressions, Deep, Mystic, Dark or Light;
Auto lets not quite every second piece take one that suits its scale and rubs nowhere. A piece rises and falls about the
level of its preset, so on the average it is as loud as before, and the first one sets out from the preset as it is. All three are the listener's; a
factory preset leaves them alone. What it rests on: [docs/ARRANGEMENT.md](https://github.com/reneweller-coding/Noctuary/blob/master/docs/ARRANGEMENT.md).

**The bass swells and recedes** (31.12.2026). In the measured pieces the share of the lowest octaves moves by five decibels
from one part of a piece to another; here it lay at one level from end to end. It now swells and recedes on a course of
its own, slower than half a decibel a second. **Form** sets how far, **Rests** too.
The light and the width of the whole mix go such ways too, each its own: over 500 Hz up to 4 dB darker and 2 dB brighter, the
sides 1.5 dB narrower and wider, over minutes. Until now only new notes had a piece's light, and nothing its width.

**The journeys are composed anew** (31.12.2026). All 255 of them: along a course of energy and brightness with one height
after the middle, in steps of about equal size and two or three contrasts instead of a chain of the nearest presets; a
quiet, long end near the sound it began with; neighbours share most of their scales' tones (52 % of them before, 81 % now), and the
jump in loudness between them fell from 1.2 to 0.2 dB.

**A night whose fullest hours are early** (31.12.2026). The night director's waves were highest towards the morning. Sleep
concerts do it the other way: rich in the first hours, emptiest after the middle, then the morning. So does it now, and
the brightness has waves of its own, longer than the stillness's, so that no two hours are alike.

**48 kHz and ASIO from the first start** (30.12.2026). The standalone opens at 48 kHz, and on Windows through ASIO:
Voicemeeter's output if Voicemeeter runs, else the ASIO driver of the device Windows plays through, else Windows' own
output as before. A choice made in the audio settings stays; where Voicemeeter was chosen and does not run, its output is
put aside until it does.

**The same piece whatever the buffer** (30.12.2026). With a buffer that is no multiple of 64 samples -- 480, as Windows
hands out -- the conductor's clock had taken half steps, and after a few notes the instrument played another piece than
Noctuary Journeys renders from the same preset. Its clock runs on from buffer to buffer now; at 64, 128, 256, 512 ..
nothing changes by a sample. With Quantize on the beat is read once a buffer: a note may stand up to 10 ms elsewhere, and
now and then one falls differently.

**The Foundation is a pedal** (30.12.2026). Under the harmonic frame it stands on the centre of the piece in every
preset, whatever its Source says, and goes to a new centre in a dip instead of a slide. Two presets in three have the
Source Lowest; their Foundation slid after the lowest voice and stood between two tones a quarter of the time.

## 2.14.0 (26.12.2026): every journey has an end, and the pictures see each note

**A journey has an end.** The 255 built-in journeys went round until somebody stopped them. Now a night ends with its
last step, as in Zodiacal: the sleep timer can follow it, and the night's curve knows when it is morning; the last preset
plays on until you choose otherwise. "Journeys begin again at their end" (Settings, Night and listening) brings the
endless ones back, and Noctuary Journeys goes round as often as you ask it to.

**The pictures see each note.** With the score cues on (Settings, Score cues for a visualiser) KaleidoscopeEnhanced was
told the bar, the key and the scene. Now it is told every note as well, when it begins, glides, swells and ends, how loud
it is and what plays it, and up to eight layers of the sound: the conductors, the keys, the near voices, the foundation,
the clouds and the cosmos. A rendering writes the same into a file beside its cues, `name.notes.tsv`. The sound is the
same with the cues on or off, sample for sample.

**One port, two programs.** Noctuary listens on port 9000 for its remote control, and Kaleidoscope expects its cues
there. On Windows the program that was started first got everything, so with Noctuary first the pictures heard nothing.
It makes way by itself now.

**The menus look like the instrument.** They came up in the grey of the toolkit; now they wear the panel's colours and
type, as do the windows that ask something.

## 2.13.0 (25.12.2026): a night's listening, a search that knows how a preset sounds, and 2 GB to begin with

**The sleep timer and the night's curve** (Settings, Night and listening). Silence in a quarter of an hour to eight hours,
or with the end of the journey, faded over the last half hour or what you choose; then the instrument stands still. A
journey of three hours or more can sink by 3, 6 or 9 dB after its first hour and a quarter and come back before its end,
as Robert Rich's sleep concerts do (6 dB on average over three of them). It starts even. A night of the night director
has an end; the built-in journeys begin again, unless you choose there that they end as well.

**The last ten minutes are kept.** The standalone always has them in memory; F8 writes them to a FLAC file. Recordings
can be FLAC as well as WAV, can begin with the minutes kept, survive a crash to within half a minute, and say when the
disk is full instead of going on without a word.

**F6 likes what plays, F7 never wants it again**, and in the morning the list of the night says what played when.

**Quiet listening** keeps the bass at bedroom level: a shelf after the equal-loudness contours, made as a cut of what
lies above the bass.

**A journey's step is led as on an album.** With a fade of 20 seconds or more the arriving preset takes up the root, the
mode and the chord of the one before it where its tuning holds them, and leads from the middle on; the leaving one begins
nothing after the middle and lets its voices go one by one; one bass at a time.

**Noctuary Journeys renders what the instrument plays.** The render program kept neither the key of a journey's steps nor
only their common tones, and drew no guests for the cast; the arriving conductors did not hear the chord that was fading. All of a
step's music is one piece of code now, for the instrument, the command line and the render program.

**The search finds what a preset sounds like** (25.12.2026). It knew the names only: "piano" found none of the 15,360
presets in the packs, although 691 of them play a recording of one. The browser and Ctrl+K look now in the recordings a
preset plays, its wavetable and its room, the foreground it brings, what was measured of it, the two phrases on its card,
its group and its pack, in English and in German: piano or Klavier, rain or Regen (535 presets play it), choir, Glocke,
Meer, cathedral.
Several words mean and: "Klavier Regen". The names come first, then the recordings, a preset of nothing but pianos before
one with a single piano, and behind each stands why it was found. "Night of these ..." under the list has the night
director make a night of what the list shows, and nothing else.

**A starter library of 2 GB.** The setup fetched 103 GB or nothing. A new installation gets 2 GB now, unless you choose
otherwise: every recording, wavetable and room of 975 presets, 13 or more out of each of the 60 packs, from all parts of
the map; with the 256 built-in ones 1,231 presets play completely. The full library is the second choice, and can be
fetched later by running the setup again; it comes in its own archives, so the 2 GB are fetched once more inside them.
An installation from before keeps what it has and is asked for nothing.

**What is not on the disk is said.** A preset whose recordings are not here is dimmed in the browser, its card and the
line at the top name what is missing ("2 of its 5 files are not on this computer: choir, rain on a roof"), and "only
what I can play" hides all of them. The night director takes none, every journey passes over them, and the Journey box says how many steps
are left.

**Corrected.** The Scene knob did nothing in a DAW, and came up to fifteen seconds late in the standalone. A recording, a
wavetable or a room that is not on the disk leaves its place empty and is named; the one of the preset before had gone on
under the new name. A journey's step that keeps or names its near preset had switched Near Auto off for the rest of the
night. Pace moves the chords as well as the notes. In an engine used again for a step the second conductor
began with a chord nobody heard, and Home pulled to the key of the preset before. The labels of the switches in the
browser are whole.

## 2.12.0 (24.12.2026): the installer fetches only what is missing

**Tick the sample library and the setup fetches what you do not have.** It took the whole of it until now, 103 GB, also when a new
version brought a single archive. It looks first which archives are here already -- every recording in place and of its
length -- and fetches the others; the last page before the installation says how many they are and how large. Whoever comes
from a version before 2.11.0 gets the archives added since that way, too. If one cannot be fetched, the rest is
installed all the same, and the next run fetches it.

**Inside** (24.12.2026): the files shared with Empyrean and Zodiacal have one home each and are copied by a script, and the sample
rate, the reference pitch and pi are each written in one place. The sound is the same: renders before and after differ by
no more than -84 dB of their level, the conductors play the same notes.

## 2.11.0 (24.12.2026): a mixer, and more clips of one note

**A mixer for everything that sounds** (23.12.2026, suggested by Barry at Maximum Movement Theatre). Mix in the header
had the four sources; behind them now stand the Strike, the Foundation and the near layer, then the spaces -- Cloud,
Delay, Cosmos, Room, Far Reverb -- and the Master. Each fader is the knob of its own section. Everything but the Master
has a Mute, and what sounds by itself a Solo: a source soloed also silences the Strike, the Foundation and the near
layer (until now only the other sources), and is still heard in its room, for the spaces stay. In a narrow window the
strips wrap. Each source has its Pan there too, a double click brings it back to the centre, and the Master a stereo
peak meter beside its fader (24.12.2026, both after a patch by Barry at Maximum Movement Theatre).

**A wavetable of its own for each source** (23.12.2026). The instrument had one table of yours, which every source set
to User played. Wavetable... in a source now loads one for that source alone; the others keep theirs. The first one
loaded, and the one a preset brings, is shared: a source without a table of its own plays it. Projects save them all.

**Bohlen-Pierce by pitch** (23.12.2026). In a scale the keys walk degree by degree, a key is no semitone (146 cents in
Bohlen-Pierce), but Lowest, Highest and the interval between the conductors' roots were counted in keys: Lowest 35
was 26 Hz, and a second conductor's notes at 14 Hz were notes nobody hears. They are pitches now, in every scale. And
in 26 of the 132 Bohlen-Pierce presets a conductor was set to a Consonance under a half, which allows clusters: in a scale whose
smallest step is a semitone and a half that was a rub at most changes. It is raised above a half. Over 60 of these presets
two notes rub 0.8 % of the time, before 4.4 %.

**More clips of one note** (23.12.2026). 298 new ones in twelve more kinds of sound -- analog pads, bowed metal, gongs, pipes and
tanks, tape loops, overtone voices, singing wires, feedback, steel guitar, brass, sub drones and chant --, and in 3520 presets
a clip that held a chord or a second gave way to a clean one of its own kind: 4125 of 19420 places. 75 % of them are clean
now, before 54 %. Choirs keep theirs: many voices beat against each other, and none of sixteen tries was one note.
The new clips are the library's 59th archive (1.8 GB); an installation from before needs it.
An installed library does not have to be fetched again: download AmbientSynth-library-v5-part59.zip from the release
library-v5 and unzip it into the Noctuary folder that holds Textures (C:\ProgramData\Noctuary, or %LOCALAPPDATA%\Noctuary when
installed for one user); coming from before 2.10.0, part58 too.

## 2.10.0 (23.12.2026): in tune, and no preset too quiet

**In tune with itself** (22.12.2026). Purity under 1 tempers the scale's degrees towards 12-TET. It had tempered the key
pressed: a key that is no degree of the scale snaps to its neighbour, and drawn back towards itself it stood a share of
a semitone beside it -- ten cents at the library's usual 0.9. So the same degree sounded at two pitches at once, up to
twenty cents apart, in 10,768 of the 15,360 presets: over 120 presets of the journeys a held unison or octave was
mistuned 31.7 % of the time, now 0.8 %. At Purity 0 the scale stays (tempered); for all twelve keys choose 12-TET. The
Adaptive tuning gives one pitch one offset, whichever key and octave it is played on.

**The conductors hear their notes sound out** (22.12.2026). They chose a note against the notes they hold; the ones let
go sounded on for their release, half a minute in the median preset, against whatever came next. Those count now, each by
how loud it still is: a tone a semitone, a minor ninth or a mistuned unison from one waits, up to sixteen seconds, and a
low second or third or a major seventh is less likely. No release is shortened. Over 100 presets a semitone or minor ninth
stood between two audible notes 19 % of the time, and stands 0.8 % now, at the same pace; in 72 of them none is left. (Since 23.12.2026 the note an
exchange lets go counts too, from the moment its successor is chosen: a step from it was free, and most of the rubs left
were it sounding out beside the new note. And a chord that has waited in vain halves the rest of its pitches -- Retrigger --
for that choice: better the note just gone, which fits its own tail, than its neighbour.)

**A fifth or a fourth, not both** (22.12.2026). 678 presets had one source a fifth and another a fourth over every note,
a whole tone against each other whatever the conductor played; the quieter of the two plays the note itself now.

**Samples on their note** (22.12.2026). A clip named with its pitch is followed along its length and every grain and
stretch window brought onto that note; where it holds other notes beside it, or a high harmonic louder than the note
itself, those are turned down. (Library/clip_pitch.json, Tools/library/clip_pitch.py: what each clip holds.)

**Clips of one note** (22.12.2026). Measured, one clip in six was a single clean note; the others held a chord, a second or
a glide, and a preset plays that on every note. 326 new clips of ice, bells and singing bowls, one note each, and in 31
kinds of sound -- strings, organs, guitars, winds, flutes, glass and those three -- a clip that is not one note gave way to
a clean one of its own kind: 6962 of 19428 places, 54 % of them clean now instead of 18 %. Gongs, choirs, water, wires and
hulls keep theirs: more than one note is what they are. Levels, map, journeys and the night director's
table are measured anew after it. The new clips are the library's 58th archive (1.3 GB); an installation from before needs it.

**No preset too quiet, none that falls silent** (23.12.2026). 576 presets stood under the loudness window with their gain
at its end, or fell silent for part of the minute: a band pass, a formant or a resonator let next to nothing of their
sources through, or their clip died away too soon. In 538 of them the levels, the filter, the resonator or the clip
changed, as little as it took; 38 that nothing helped gave their place to new presets of the same pack, under new names.
All 15,360 packed presets measure -23 LUFS or more over a minute now, and so do the built-ins: eight of them were
opened the same way.

**All four sources on one page** (23.12.2026, after a patch by Barry at Maximum Movement Theatre, as the next four). The Pages
layout opens on Sources: the four side by side, each with its own page and picture behind it as before.

**A wavetable from every source** (23.12.2026). The Wavetable... button stood in Source 2 only; each source has it now, and
the table loaded there plays there at once (its Table goes to User). The instrument has one table of yours at a time.

**The modulation strip in a window of its own** (23.12.2026). Settings > Modulation strip in a window of its own: the cards,
LFOs, envelopes and the matrix, any size, on a second screen if you like, two across where the window is tall; a card dragged from there onto a knob makes a
route as before. It opens again with the editor; closing it puts the strip back.

**The layout is remembered** (23.12.2026). A new instance opens in the layout chosen last (Normal, Compact, Expanded,
Pages); a project keeps its own, and loading one of your own presets no longer changes it.

**New seed with every preset** (23.12.2026). A switch in the settings, off by default: on, each preset loaded gets a Seed
drawn afresh, so its conductors play something else every time; off, a preset replays its own decisions.

**A third less work for the processor** (22.12.2026). Over 36 presets the same sound costs 32 % less time (28 % in the
Intel build that ships): the Fourier transform, the spectral source, the stretched clips and the meters of the balance,
image and floor stages go eight numbers at a time (AVX2), and the sine table no longer asks at every read whether it
exists. The samples are the same to the bit with Microsoft's compiler, and within -96 dB of the sound with Intel's.
Loading a clip is faster too.

**The circuit filters at half the cost** (23.12.2026). Moog, SEM, Prophet, Juno and Diode solve their circuit anew at
every sample; they start nearer to the solution now and stop when they have it, instead of taking three steps every time.
A preset that leans on them, like Bell Veil, takes a quarter less time; 3,500 of the packed presets use one. The
difference to the sound before is under -110 dB.

**No more pile of notes** (22.12.2026). Where onsets came as fast as the Release Gap let notes go, a conductor set to
four notes stood at eleven to fifteen (about one preset in seventy); the gap shortens while more than two wait.

## 2.9.0 (18.12.2026): patches from a player

**A mixer for the four sources** (18.12.2026, after a submitted patch). Mix in the header opens a small window:
each source's Level as a fader, its type and role, and a Mute and a Solo -- to hear one source alone, or the sound
without it. Mute and Solo fade in a tenth of a second and are for listening only: the source keeps its Role (a
soloed source on Highest still plays the highest notes only), and they are not saved in presets or projects, not
undone and never thrown by the dice. They stay set while the window or the editor is closed. Also in the search
(Ctrl+K): "Mixer".

**Every parameter has a name of its own in the host** (18.12.2026, reported from Ableton). A host lists a parameter
by its name alone, and 484 of the 705 shared theirs -- "Level" four times, "Depth" twenty-two times. A shared name now
has its section in front ("S2 Level", "Filter Depth"); presets, projects and automation are untouched, because they
find a parameter by its key.

**Your own presets** (18.12.2026). Save and Open in the header start in Documents/Noctuary/Presets, and every preset
there is listed first in the Sound box, under Your presets (and in the command palette). A project remembers which of
them was loaded.

**Window size** (18.12.2026). Settings > Window size (75 to 200 %) and "Fit the window to this screen" set how large
the panel opens, remembered; changing the layout keeps the size of the labels. The modulation strip along the bottom
can be hidden (Settings), and the panel takes its room.

**Lighter loudness meter** (18.12.2026). The sone model's fixed tables are built once instead of in every analysis
frame: the same figures to the bit, a tenth of the time on the audio thread. The browser no longer redraws while it
is hidden.

**Pop out a section** (09.12.2026, after a patch sent in by a player with a 3440 x 1440 screen). Settings > Pop out a
section, or Ctrl-click a section's title, puts that section into a window of its own, resizable, with the section's
shape kept on the window's content -- large on a second screen, or beside the panel on a wide one. The panel is laid
out without it in every layout (no hole where it stood); closing the window puts it back. The knobs are the panel's
own, so right-click, MIDI Learn, undo, the help line and dragging a card from the modulation strip onto them work in
the window too (the card and the ring on the target knob are drawn there). A section switched off shows whole in its
window, its title saying it is off. The windows stand over the plugin's window (owned by it on Windows), close with
the editor and open again where they were when the editor is opened again; the command palette has "Pop out: ...".

## 2.8.0 (04.12.2026): one family of panels

**The panel as the family's** (04.12.2026). Noctuary, Empyrean and Zodiacal now lay out their pages alike: the
same headings in the same order -- Sound, Worlds, Space, Modulation, Harmony, Journeys -- and the same names for the
same tasks (Conductor, Autoplay, Cast, Tuning under Harmony; Space, Effects, Rooms; Near). Fewer pages than before:
Filter and Envelope share one, the spectrum is the Modulation page's second picture. No knob was taken away.

**Journeys as a page of their own** (04.12.2026). The journey box (choose, Play, Stop, write, save) and the timeline
of the journey chosen stand together, as in Empyrean -- a click on a step goes there; Morph moved to the Modulation
page with the macros and the vector.

**128 journeys through space** (04.12.2026). Sixty-four places from the space packs -- Solar Chorus, Lunar Ringing,
Schumann Field, Comet Song and the others, and their mixtures -- each in four moods, each with a journey and a night:
255 journeys in all. The journey box sorts them under names: the space regions first (Sun & Comets, Moons & Planets,
Earth's Sky, Star Streams, Signals from the Deep, Stations & Ships), then the families (Slumber, Abyss, Rites, Frost,
Albion, Radiance, Space: The Packs), Crossings, and your own.

**Notes by name, the cast across the width, a Map page** (04.12.2026). The conductors' rolls name every note where it
begins and the notes sounding now at their right edge. The Cast page's view takes the whole width beside its knobs.
A Map page as Empyrean's: the map large, the Map and Route knobs, and the route with its waypoints to type (travel,
hold, radius); the browser keeps its map.

## 2.7.1 (04.12.2026): the library measured anew

**Every preset measured again** (04.12.2026). The library was last measured on 22.11.; since then the harmonic frame,
the bass rule, Key Dark and Tame Highs, the slower pace, the near layer and the four packs of space changed how the
presets sound, and with them their loudness. All 15360 pack presets and the built-ins were played again for a minute
each: the presets that had left the loudness window are back in it, and the map, the journeys and the night director
were made anew from the new measures. A Sleep night keeps its crossfades smooth rather than its brightness exact.

## 2.7.0 (03.12.2026): the sounds of space

**The sounds of space** (02.12.2026). Four new source types, made from what instruments in space heard: Helio (the
Sun ringing in its pressure modes, as SOHO measured them), Moonquake (the Moon ringing on for minutes after an impact,
as the Apollo seismometers recorded it), Schumann (the cavity between the ground and the ionosphere, lit by lightning)
and Comet (comet 67P's song, as Rosetta's magnetometer heard it). Four packs are built round them -- Solar Chorus,
Lunar Ringing, Schumann Field and Comet Song, 1024 presets -- so the library now holds 15360 presets in 60 packs.
Helio and Moonquake keep to the family's rules for sounding tones: Helio plays only the modes that fall on clean
harmonics (at the same loudness), the Moon rings on steps of the equal-tempered scale.

**A sweep of program changes reads its files once** (03.12.2026). A host that changes the program many times in a row
(automation, a test host) had the files of every step read off the disk -- the preset's samples, its cast's three
guests and its near clip, half a second or more each -- because the question "is a sweep still moving?" was asked after
the near clip had been read and timed from when the last change began. Now only the program left standing reads them.

**Near melodies as a change, not a constant** (02.12.2026). A near Sequence or Phrase plays for 32 seconds at the most;
then the near layer rests at least three times as long.

## 2.6.0 (30.11.2026): in tune, harmonic, and lower

**No chord for twenty minutes** (30.11.2026, afternoon): a piece that stays on one chord lasts three to six minutes
at the most, then the next piece begins.

**The conductors' notes lower** (30.11.2026, midday): they had stood round F4 over the floor's bass; now round D4,
none over C6 -- a pitch let go under C5 rests fifteen seconds, and a wide register no longer escapes an octave upward
when nothing in it is free.

**Sections** (30.11.2026, morning): a piece goes through sections of one to three and a half minutes, and at each
the cast's second sound becomes another guest -- the piece's colour turns within it.

**In tune, and harmonic, in every preset** (30.11.2026, night). The conductors keep to the piece's mode at every step,
sound no interval more than 40 cents off an equal-tempered one (a just scale's wolf fifth, its eleventh harmonic), and a
chord that cannot be filled still moves; presets that had hardly played (under two notes a minute) play.

**More notes, and they move** (29.11.2026, night). Over 200 Hz the conductors may sound the mode's tones beside the
chord in force -- the chord's own still first, the bass rule and no close second under C6 as before -- and a
conductor's note swells for twelve seconds at the most (a note you play keeps the preset's Attack): presets of 40 .. 60 s
attack had held every note a minute.

**Hold Brain at most twenty seconds** (29.11.2026, evening). A near event held the conductor as long as it lasted: Wind
on Mars is four minutes long, and Deep Earth's first piece stood three and a half minutes on one chord under it. Now
twenty seconds at the most, and a recording at its own pitch (a voice on the radio, wind) holds nothing.

**The conductor fills at its own pace** (29.11.2026, afternoon). Under four voices it had filled at four seconds a note
even where its own clock decides every two; now never slower than its clock, and its fill keeps the Onset Guard.

**The background stands still under the foreground, and a let-go pitch rests** (29.11.2026, afternoon). While a near
Note or Phrase speaks (Hold Brain) the conductor now neither begins nor lets go a note: at the quicker pace every voice
of a Free-mode conductor had gone before a phrase was over. And where an exchange finds nothing and relaxes, the pitch
just let go keeps its rest (it had come straight back).

**Fewer mids** (29.11.2026). After the tonal balance a bell takes 6 dB at 775 Hz -- the version the user chose by ear
in a listening test. By ear the mids had carried 52 .. 61 % of the loudness against Robert Rich's 44 %; now 47 .. 53 %.

**The conductors at Robert Rich's pace** (29.11.2026). Notes stand 6 .. 10 s (the lowest voice 22 .. 38 s, the second
conductor 20 .. 40 s) instead of minutes, and a new one comes every 8 / Density seconds -- in Chords mode as well,
whose exchange had come every two minutes. Rich's arhythmic recordings, measured: a note stands a median 6 .. 7.5 s,
the harmony moves 7 .. 15 times a minute. Far Relay: 11 onsets a minute instead of 3.4, and a single tone carries over
30 % of the power in 7 % of the time instead of 30 %.

**What sounds is in tune with what the conductor plays** (29.11.2026). A clip whose name carries its pitch, played at
Pitch = Free, now stands on the root or the fifth of the conductor's root and moves with it (it had played at its
recorded pitch in any key: in a quarter of the presets). The conductor weighs every note by all the pitches its sources
make -- a source a fifth or an octave off its note -- and leaves out a note whose sources would make a minor second,
minor ninth or tritone with what sounds. And presets set for consonance no longer put a source a whole tone, a third,
a sixth or a natural seventh over every note (6371 presets and 232 built-ins moved to the nearest perfect consonance).

**Modulators that no longer click** (29.11.2026). Ramp Up and Ramp Down jumped by their whole range at every turn of
the cycle -- Catacomb Vault's Ramp on Air every 50.4 s, at a control block's edge; their way back now takes 7 % of the
cycle around the turn, as the square's edges always did. Random and Steps stepped twice a cycle at any Phase but 0
(their next values were drawn where the LFO's own phase turned, not where the shape does). And a looping modulation
envelope whose end and start differ jumped at every turn (Deep Earth Night's Nadir Pressure, on Far Rotate); the
way back now takes 5 % of the loop. Deep Earth, Far Relay and Deep Earth Night, seven minutes each: no click left
that a finder at a tenth of the old threshold sees (before: four).

**No infrasound, and the sub as it is heard** (29.11.2026). Subsonic is a real 24 dB/oct high-pass now (a
fourth-order Butterworth), at 25 Hz by default and in every factory preset: the old one took 5 dB at 14 Hz, and the
Foundation two octaves under a low root put 14 .. 21 Hz tones into the output, about 10 dB over what real masters keep
there -- nothing to hear, headroom and speaker cones spent. The Foundation stays at or above 27.5 Hz, and the floor and
the tonal balance measure the sub from 22.1 Hz, as their references do: the inaudible tone had fulfilled the sub's aim,
and the sub that is heard stood low. Far Relay: under 16 Hz 16 dB less, 44 .. 56 Hz 10 dB more.

**Four voices, and no 8-bar metronome** (28.11.2026). The conductor tops up: under min(Density, 4) sounding voices the
next note comes within four seconds, one at a time -- after a journey's step that kept no common tone the chord had
come back one note per event, and two notes stood alone for long stretches. Quantize holds the conductor at most to the
next bar line: on 8 or 16 bars it had decided once per grid line, onsets 21.33 s apart four times in a row, a pattern
the ear learns at once. The factory presets' 2 .. 16 bars are "1 bar" now (1631). Far Relay, eight minutes: two or
fewer conductor notes 18 % of the time before, 1 % after.

**A journey's step keeps the chord in tune** (28.11.2026). At a step (any crossfade) the arriving preset took the
leaving one's MIDI keys and played them in its own tuning and key: Far Relay's G major (G2 A2 D3 B3 D4 G4 A5) became
G#1 G#2 C#3 A#3 C#4 F#4 G#5 in B flat minor, a chord nobody chose, and it stood for most of the step. Now only the
common tones go over -- the notes the arriving preset plays within 15 cents of where they sounded -- and the conductor
fills its own chord around them. Far Relay, eight minutes: a tritone between two of the conductors' notes 18 % of the
time before, none after.

**The body between 100 and 400 Hz** (27.11.2026, late). The conductor draws a voice into 100 .. 200 Hz (the
centre or its fifth) and one into 200 .. 400 Hz where nothing sounds there yet; no factory preset plays fewer than four
voices of the first conductor; the floor and the bass band stand 3 dB lower (the tonal balance had held them at the
Ultimae masters' level, over Robert Rich's, and the body under them). The cast's two sounds no longer change together:
B where a piece begins, A in its middle. Noctuary's docs/PLAN_MOTION.md M17.

**No ticks where a voice is taken over** (27.11.2026, late evening). A sounding voice that a new note takes -- the
same pitch struck again while it rings out, or a voice stolen -- had its level, pan and plane set to the new note's
between two samples: a jump at more than half of the near events' Sequence steps that struck a pitch again. Now the two
cross over 10 ms and the plane glides over 50 ms; a voice that is silent begins as before. The tonal balance's
equaliser glides to its new trims over 100 ms instead of jumping every 100 ms, and Tame's shelves across the block
instead of at its edge: both were faint steps in the highs, ten a second and one a block.

**The Cast page** (27.11.2026, evening). Under CONDUCTOR a page of its own for the cast: its knobs (moved there from
Autoplay) and a picture of who plays what -- home and its three guests by name, this piece's sounds A (the first
conductor's, or the low notes) and B (the second's, or the high notes), the piece's number, kind and progress with its
form as it unfolds, and the conductors' notes that sound, each in the row of the sound it plays, along the keyboard.

**After the reviews** (27.11.2026, docs/PLAN_MOTION.md M16). The listener's knobs -- Cast, Per Piece, Registers,
Guest Level, Vary, Form, Answer, Pace, Spread, Bass Move -- are no preset's: a preset change, a journey's step, the
preset map and Morph leave them as they stand (every step had set them back to their defaults, so Cast switched off came
back on), and a state saved before today loads them at their defaults (for now: nothing of this is released, and the
listener is to hear what is new; before a release an old project may want them neutral). A voice taken from another note no longer keeps that note's shape (its level,
brightness, detune and swell had carried over, with default knobs and no guests). The guests' level measure takes a
note's plane and velocity out, so it compares timbres and not the two conductors' places; it starts afresh at a reset.
The conductor's opening piece is one of the shorter ones (three to seven minutes): the root first moved after a median
of fourteen minutes, now after seven (36 presets: 376 / 437 / 613 s), and a journey's step sees a second piece six
times in ten instead of one. Answer only ever draws the second conductor's decision in; it could put one off and so
undo the frame's hurry after a change of chord.

**A floor of more than one tone** (27.11.2026, docs/PLAN_MOTION.md M15). Spread (0.6, with the Foundation's knobs): the
floor's bass voice shares its power with its fifth and its octave, both between 100 and 200 Hz, and the three trade
slowly (the fifth up to 45 per cent at 1, the octave up to 30 and more where a piece stands high; two sines each of
periods that never meet, no dice). The fifth sounds only where the tuning has one and the frame's chord holds it or has
no tone a semitone beside it. Measured against 23 reference pieces the bass band held what theirs does, but as one
tone; on Dockside Expanse the strongest low semitone now holds 42 % of the power instead of 52 (35 at Spread 1), the
bass band's share unchanged. At 0 the floor is one tone, to the bit.

**Bass Move** (27.11.2026, M14; 0 by default -- to be listened to first). The chance that a pendulum's or a loop's bass
goes with its chords: the bass rule then reads the chord's root where that is the centre's fourth or fifth, such chords
are chosen three times as readily, and the Foundation goes down, takes the new tone and comes back (two seconds down,
five up) instead of sliding. At 0 nothing changes.

**The cast levels itself** (27.11.2026). While a guest is set, each sound's mean power per sounding note (past its
attack, before any effect, the note's own shape taken out) is measured over about twenty seconds; once home and a guest
have been heard for ten seconds each, the guest's new notes are trimmed towards home's at half a decibel a second, within
15 dB either way (until then the estimate from the two presets' master gains and loudness). Plain power, not loudness.
Over fifteen guests in five homes, three minutes each: 11 land on home's level per note, 4 stop at the 15 dB limit (1.2,
1.6, 1.7 and 12.9 dB short). Before, a guest alone stood -6.9 .. +7.3 LU from home. The render tool prints the measure
with `--cast-levels`. An unknown guest never starts over home (its first notes take the lower of the estimate and
0 dB), and a guest that turns out more than 15 dB under home per note takes no more notes until its place is refilled.

**The floor counts its own voices at their whole power** (27.11.2026). FloorMatch read its two voices through crossover
meters that under-read a single tone inside a band, and so stood about 5 dB over its own aims; every preset's level moves.

**Motion: form, variety, answer, pace** (27.11.2026, docs/PLAN_MOTION.md M4, M6, M7). Form (0.5, with the
conductor's knobs): a piece sets out, rises and recedes -- at its edges its notes start up to 30 % darker and up to a
fifth of the planes farther back, at its height as the preset has them, and the conductors thin out and gather along
the same arc. Vary (0.3, group Cast): every conductor's note a little different as it starts -- brightness within 15 %,
detune within 25 %, the attack between 0.75 and 1.5 times, the plane within 0.08, and a slow swell of its level of up to
2 dB over 20 to 60 s (all at 1). Answer (0.5, with the second conductor's knobs): the second conductor waits for the
first to speak and answers shortly after. Pace (1, 0.5 .. 4): gaps, holds and the chords' dwell divided by it. The
frame's pieces stand still less often (still 20 -> 10 in a hundred, field 25 -> 20, pendulum 30 -> 35, loop 25 -> 35).
The goldens were recorded again.

**The cast** (27.11.2026, docs/PLAN_MOTION.md M1-M3, M8). Rene found the instrument "sehr, sehr statisch" although the
notes now fit, and asked for more than one preset at a time -- one for each conductor, or more. Up to three guests now
lend their sound to some of the conductors' notes: in a journey its other steps (the next, the one before, the one
after next), otherwise the preset's third, eighth and sixteenth neighbour on the map. A guest brings what one note's
timbre is made of (the sources, the spectrum, the strands, the air, the strike, the voice filter); home keeps the
envelope's times, both conductors and the frame, the planes, the space, every effect, the master and the modulation.
A guest's notes are levelled by both presets' master gains and measured loudness. With every piece the frame plays the
cast changes: the second sound becomes another guest and the first changes sides one time in two, note by note, with
no crossfade -- a sounding note keeps its sound, and a guest's place is given to another preset only once its notes
have rung out. A note takes its sound by register one time in Registers (0.35), otherwise by conductor. A guest brings
its own clips and wavetable, read from its files beside home's; only a preset that plays a clip or a user wavetable
without naming a file (a few built-ins) cannot be a guest. New knobs (group Cast, with the second conductor): Cast,
Per Piece, Registers, Guest Level. The render tool: `--cast auto|off|"Name;Name;Name"` (off by default),
`--cast-solo N`, `--cast-survey`; the note log names each note's sound. With no guests, or Cast off, nothing changes.

**A harmonic frame for the conductors** (25.11.2026). Rene, after hearing all three ambient synths: the chord
progressions -- the slow way from one chord to the next, which the conductor is there for -- did not fit. Measured,
every note had been weighed on its own against the root: under Steel Span the second conductor laid the second degree
under the root for two minutes and the notes above it held no chord at all. Both conductors now keep to one chord at a
time (Frame, 1 by default; 0 plays as before). The bass follows the rule of thumb Rene sent: under 100 Hz the root
alone, up to 200 Hz the root and its fifth or octave, and no second or third whose lower note is under 200 Hz. Above it
stands one chord built on the scale's own degrees, of the kinds that float -- sus2, sus4, add9, minor add9, major and
minor sevenths and ninths, 6/9, fourths or fifths stacked; never a dominant seventh; on a just scale the harmonic
seventh 7/4 and the otonal 4:5:6:7:9. A chord stands three to five units of a third of the event rate, uneven, then one
or two of its tones move by a semitone or a whole tone, the parsimonious moves of Neo-Riemannian theory -- two rather
than one, and to a chord on another degree rather than the same (26.11.2026: Rene asked for changes he can hear; they
had been one tone at a time and every one to two minutes); now and then it comes home, and three roots in ten swing
between two chords. The tones that left go one at a time, so one chord
dissolves into the next. A scale of more than seven pitch classes gets a mode per root (Dorian, Aeolian, Lydian, Ionian,
Mixolydian; the dark families Phrygian or Aeolian). The conductor is one source for the three instruments
(Tools/family/ClusterBrain.h.in). Over the music audit's 200 presets (an hour each): a semitone within a conductor 0.66
% -> 0.28 % of the time, between the two 1.14 % -> 0.28 %; the seconds and thirds over a note under 200 Hz, 20 to 45 %
of the time in the presets sampled, are gone. 42 of the 400 conductors now hold one pitch for the hour: second
conductors whose register lies under 100 Hz, where only the root may sound -- a pedal. The near layer's tones keep to
the chord too. The chord is voiced open (27.11.2026): under C6 no second stands close, whichever conductor holds the
other note, so the ninth sounds as a ninth and the major seventh as a seventh. Rene heard Dream Depth's journey as
"sehr viele Sekunden": the old cluster rule took a close second down only under middle C and only against the
conductor's own notes, and the welcome of a chord tone not yet sounding, with the Seconds knob the Troum presets set
to 0.2 .. 0.57, won it back -- G4 and A4 a third of Mirage Bed's ten minutes, C sharp 4 and D4 three of Undertow
Night's. Over the journey's twelve presets a close second sounded 6 to 45 % of the time, now none; under the frame the
Seconds knob seeks only the spread second, the ninth.

**Journeys keep their key** (27.11.2026). The same evening's other half: a journey drawn from the map walks the presets
in their own keys, and Dream Depth's went G, D sharp, D, D, G, E, E, A, A sharp, A, D, C sharp -- four of twelve steps a
semitone. For the length of each crossfade both presets sounded, and the arriving one took the leaving chord over by
its keys, which its own tuning played elsewhere: Mirage Descent's C4 D4 G4 F5 G5 became B3 F sharp 4 B flat 4 E flat 5
F sharp 5 in Trance Descent's just minor on D sharp, under the leaving C4 D4 G4 F5 G5, for 57 seconds. Now a step comes
in its own key unless that lies a semitone or a tritone from the step before, and then a semitone away (the same key or
the fifth; the register stays the preset's; the first step and one skipped to keep their own key) -- Trance Descent
keeps its D sharp, a third from G; Threnody Current, D after it, plays on D sharp. Rene's measured albums, whose pieces run into each other, move anywhere from piece to
piece (the same 15 %, thirds 31, fourths and fifths 18, a whole tone 15, a semitone 13, a tritone 7 of a hundred); the
semitone and the tritone share the fewest tones while a crossfade lets both presets sound. While the two sound together the arriving conductors place no close second against the leaving engine's notes, and
neither does the near layer. The near layer also voices by where its source plays a note: a near preset an octave or
two from its key (Low Voice two down, Ting-Sha two up) took a chord tone by its pitch class and stood a whole tone from a
conductor's note there; and a sequence step that fits nowhere is a rest rather than a rub. The render's note log gives
the pitches as the tuning plays them and, in a crossfade, the leaving engine's (ambient_render --note-log).

**The frame plays pieces** (27.11.2026, Rene's "Harmonik im (Dark) Ambient": the literature on Eno, Radigue, Rich,
Young and Malone, and 407 pieces of 56 albums measured). Checked against it, the conductors kept the paper's ground --
no dominant, a centre and a mode instead of a key, open chords, nothing rough in the bass -- and missed four things. A
third sounded over the bass in 17 % of the time (the albums: a third in the pitch set of 63 % of their pieces); the
modes were Dorian and Lydian most, where the paper's pieces are Mixolydian, minor and major and Lydian in none; the
minor second over the drone, the mark of the dark albums (49 to 67 % of their pieces), was all but absent; and the
music moved the same way for hours. Since the albums run their pieces into each other, an hour of a preset is measured
as an album: a piece lasts what theirs do (a median of seven minutes, quartiles five and eleven), the root moves only
where one ends (85 times in a hundred, as from piece to piece on the albums), and each piece moves its own way, from the
albums' flux -- still on one chord (20 %), a field of the mode's tones without its leading note (25 %), a pendulum of two
chords or a loop of three or four (55 %). The chord's third is voiced first; the Thirds knob chooses the kinds (a preset
under -0.3, a quarter of the library, gets the open chords); sus2, sus4 and the stacks weigh less; the lowest voice
stands on the root or the fifth. Modes for twelve-tone scales: Mixolydian 30, Aeolian 25, Ionian 20, Dorian 15, Lydian
10 of a hundred. A dark piece over a scale with a minor second lets, one time in two, the minor ninth over the root in
as a colour -- spread: under C6 no second stands close. Measured as the paper measures, per seven minutes of the music
audit's first sixty presets: no third in 58 % of the pieces (presets that do not avoid thirds 42 %, the paper 37 %),
a minor and a major third about even; Dream Depth's dark presets have the minor second over the bass in 9 % of
theirs; the root moves three to five times an hour.

**The Microshift ensemble clicked** (26.11.2026). Rene heard clicks now and then. The Ensemble's Microshift mode is two
delay-line pitch shifters, the left a few cents up, the right as many down; at the end of each 200 ms ramp a second
tap takes over in a cross-fade. Going up, the new tap starts a ramp further back, which is right; going down it did
too, 400 ms from where the old tap stood, so the right channel jumped at every hand-over -- a click every 40 or 50
seconds in every preset with Microshift (Galaxy Basin's held chord: four in four minutes, none now). Empyrean and
Zodiacal had the same code and the same fix.

**Darker highs** (25.11.2026). Rene: too noisy up high, low notes too bright, the whole too bright. Two new stages, on
by default. Key Dark low-passes every voice at 32 times its pitch, between 2 and 16 kHz, 12 dB an octave, so a low
note loses the presence its harmonics, counted per note, put there. Tame Highs takes presence and air down where they
stand over Robert Rich's calm recordings (159 measured: presence -23.6, air -39.9 dB of the whole; the aims a dB under),
by second-order shelves at 1.8 and 6 kHz up to 15 dB, quick to cut and slow to give back -- Zodiacal's tamer, now in all
three. On twelve presets as played (five minutes each, Zodiacal's sound audit): presence -20.9 -> -26.0 dB of the whole,
its loudest tenth -17.3 -> -20.5, the brightest preset (Genome Veil) -10.3 -> -20.6; the air, already under Rich's,
-52.6 -> -61.5. Rene heard it thin the next day; Key Dark moved from 24 times the pitch (1.5 .. 14 kHz) to 32 (2 .. 16
kHz): presence -25.5, air -58.6. The library's levels were measured before; the soundcheck's three cases moved by
-4.4, -2.5 and +1.3 LU, so the library is measured again.

**The library measured again** (22.11.2026). The measurement every preset's level, the map, the journeys and the night
director are made from dated from 11.11., before the conductors heard each other (19.11.) and before the arrival
repairs became the default (20.11.). Every pack preset and every built-in has been rendered again (60 s each, as
before) and everything made from it rebuilt. The levels: 2,080 pack presets and 25 built-ins move, the median by
+0.45 dB, 249 by more than 3 dB (at most +7.6 dB, 109 down, at most -3.8 dB); the rest stand where they were. Most of
the large lifts are presets with a second conductor whose deep bass has thinned since the conductors hear each other
(347 of the 361 that came out more than 3 LU quieter at their old level); the lift brings their loudness back, not the
bass. The map is laid out again, the 119 journeys are chosen again from the new measures, and the night director's
table is rewritten.

**The night director** (20.11.2026). A journey of the library is twelve presets of one pack, round and round, the
same all evening. A night has eight hours and a course. The night director writes one: the Journey button at the
top, then **Night ...**: how long (until a wake time, counted from now, or three to ten hours), which presets (every
pack, one family of artists, one pack), whether your favourites come a little more often, **Make**. The night has a
form: falling asleep (the first 30 to 45 minutes, darker and stiller), a deep middle in waves of about ninety minutes
(the later ones a little higher, as sleep grows lighter towards the morning), and a morning (the last 30 to 45
minutes, brighter). Motion and brightness are measured -- the motion of a minute of every pack preset (its flux
and how its level and tone evolve over the minute) and its spectral centroid -- and the curve asks for ranks among the
presets chosen from, so it fits any choice; the rougher two fifths are kept out of the falling asleep and the deep.
Step by step the director takes the preset nearest the curve that also measures like the one before, by the
journeys' own distance (eighteen measures); never one twice, never one marked never again. Each step stays as the
library's Nights do, by how much the preset moves by itself (3-6, 6-10 or 10-15 minutes). The result is the journey
being written: the panel draws its curve (motion and brightness, more of each higher up) and the timeline its steps; Save ... keeps it, Play starts it; nothing
starts by itself, and at the end the morning's preset stays (there is no sleep timer). An eight-hour night from every
pack (seed 1): 58 presets; its motion follows the curve with a Spearman of 0.94 (1.6 percentile points off on
average), its brightness with 0.85, and a step between neighbours measures 2.0 against 5.8 for a random pair and for
the steps of the library's Nights. Noctuary Journeys lists three ready nights (6, 8 and 10 hours); `ambient_night`
prints a night, `Tools/night_plot.py` draws it. A new selftest (`testNightDirector`) and ctest (`night_table`). The timeline over
the journeys now gives a journey's length as the player plays it: a fade lies inside its step's dwell, and the timeline
had added the fades on top, so an eight-hour night read "about 9:28:34". The browser's switches above the list are wide
enough for their labels again ("only f...", "favour...").

**Night, a sleep guard for the near layer** (20.11.2026). A switch beside the Near Events controls, on by default (since 21.11.).
On, no near event rises faster over the background than 15 dB in 100 ms, and none stands more than 14 dB out of its
own mean (as heard over the background). Every preset of the near bank was rendered as it plays and measured
(`Tools/library/near_night.py`); the two Rene took out as noise on 19.11. (Seed Pod, Geiger Counter) break both
limits, ten of the thirteen he liked pass them. 85 of the 511 presets break one -- pulses, heartbeats, whistlers,
sonar pings -- and get, decided once as each event begins, a fade-in over its first seconds and less level (median
5 dB, at most 16), from their row in `Core/src/NearNight.inc`. Nothing listens while an event plays, there is no
compressor on the sum, and when the events come and what they play stays as it was. Off, everything sounds as
before, bit for bit (checked on twelve near presets and the soundcheck). Night belongs to the player: no preset
switches it either way, and a session saved before 21.11. -- before Night existed, or while it was off by default --
loads with it on. A new ctest (`near_night`).

**Never again for sound presets** (20.11.2026), the counterpart to the favourites: in the browser a ring with a bar
beside each row's star (or **Never again** under the list) marks a preset you never want to hear again. The night
director never takes it, and every journey passes over it -- the step before crossfades into the one after; marked
while a journey runs, it counts from the next step; a journey whose every step is marked plays as written. Noctuary
Journeys passes over them too (and `ambient_render --never-again FILE`). The preset stays in the list, the search and
the map, dimmed and marked "(never again)", to be found and taken back; "only never again" lists just these. Kept by
name in `Documents/Noctuary/never_again.txt` beside the favourites, one a line: read when first needed, never written
when the instrument loads, written whole when a mark changes (beside it, then renamed); a missing or garbled file is
harmless. `AMBIENT_NEVER_AGAIN_FILE` points tests and screenshots at another file. Noctuary has no preset arrows and
no random preset choice, so there is nothing else to skip. A new selftest (`testNeverAgain`).

**Notes that arrive before they go** (20.11.2026; on by default since the same evening). Rene: the conductor strikes
notes that make no sense under long attack times -- a tone that swells and is gone before it is there. The library
measured, 13591 of 786882 conductor notes ended before their attack was over, by four paths. The conductor now knows
each voice's attack (Attack, and what Vel to Attack makes of it at the note's velocity), and four repairs are built,
one bit each: the pivot tone of a changeover stays (1), Layers never shortens a hold below the attack (2), Chords
never exchanges a voice that has not arrived (4), Free never retires one when the room is full (8). Rene heard them
and all four are **on** by default: presets whose conductor let notes go early play differently from the first changed
decision on. Over the music audit's 200 presets (an hour each) notes shorter than their attack fall from 87 to 27,
onsets per hour 54.3 to 53.7, rubs within a conductor 0.62 to 0.66 % and between the two 1.03 to 1.14 % of the time;
over the 2441 affected presets of the library 12733 to 2124 (-83 %), with 80 of them more than a third slower
(Waning Afternoon, Coolant Drift). `--arrive 0` (`ambient_render`, `ambient_brain_audit`, or `AMBIENT_BRAIN_ARRIVE=0`)
plays the conductor exactly as before them; a new selftest, `testConductorArrives`, checks both sides. With all four
on, its twenty draws let no note go early by those paths (159 before).

**Inside: one conductor for the family** (20.11.2026). The conductor, `ClusterBrain.h`, lived three times -- in
Noctuary, Empyrean and Zodiacal -- and every fix of 19. and 20.11. had to be carried into the other copies by hand,
with six port scripts; Zodiacal still has none of them. There is now one canonical file, `Tools/family/ClusterBrain.h.in`
in this repository, and `Tools/family/sync_brain.py` writes each instrument's copy from it (only the namespace
differs). What one instrument needs and the others do not stays in the one file as a knob the others leave at rest:
Empyrean's Follow Light (`BrainParams::m_light`) and its countdown (`untilNext()`) are now in Noctuary's copy too,
unused. Noctuary's conductor plays exactly as before: the music audit's 200 presets give the same 10852 onsets, 10066
notes, 87 short notes and 3 strikes again, preset by preset. A new ctest, `brain_in_sync`, fails when the checked-in
copy is not what the sync writes.

**The near bank learns your taste: like and never again** (20.11.2026). On 19.11. Rene rated fifteen near presets
by ear; the thirteen he liked became a list in the generator's source. Now the instrument asks: beside the near
preset box (Near Events) a heart (like) and a struck circle (never again), for the near preset that is playing, with
their meaning in the help line. Never again takes effect at once: Auto no longer draws that preset (and if Auto is
playing it, draws another straight away); it stays in the box, dimmed and marked "(never again)", to be chosen by
hand and taken back with the same button. A liked preset is marked "(liked)" and Auto draws it twice as often --
twice, because an artist's list holds about 130 entries in groups Rene weighted, so a handful of likes leans inside
his table instead of replacing it (ten likes of average weight go from about 8 % to about 14 % of the draws). The
verdicts are kept by name in `Documents/Noctuary/near_taste.txt` beside the favourites, one `like <name>` or
`never <name>` a line, written atomically when a verdict changes and never at load; a missing or garbled file is
harmless. `Tools/make_layer_presets.py --taste` and `Tools/library/near_table.py --taste` read the same file: a liked
preset becomes a parent of variants (a liked variant counts for its parent), a turned-down one and its variants are
left out, and the bank stays at 512. Without `--taste` both make today's banks and table byte for byte, which a new
ctest, `layer_presets` (`make_layer_presets.py --check`), now keeps. The bank was not regenerated. Selftest over 20000
preset names of one pack: the most drawn near preset (Flute Phrase, 1588 times) is drawn 0 times once turned down,
every name still gets a foreground, and a liked one (Shakuhachi) goes from 1483 to 2746, x1.85 against the x1.86
the arithmetic expects.

**Who plays: the stage names the source of every note** (20.11.2026). Rene could not tell which part of the
instrument had played a note he did not like. The stage now colours its dots by who plays them -- keys orange, the
conductor blue, the second conductor violet, the near layer green (before, the second conductor and the near layer
were drawn in the keys' orange) -- with a legend along its top, and lists beside the dots the last notes begun, newest
on top: the time on the instrument's clock, the source in its colour and the note, a conductor's exchange as
"D3 -> F3", the near layer with its kind (note, phrase, sequence step, ghost), a phrase's slide as a move too. A
column at the stage's right in Normal, Compact and Pages, a box in its corner in Expanded, where the stage is narrow;
no page grew. The engine writes each note into a ring of 32 atomics where notes begin and end, the same places that
feed MIDI out: no lock, no allocation. The plane labels "conductor" and "conductor 2" no longer print over each
other when the two planes stand at one depth. The selftest renders three minutes of both conductors and a near
sequence with ghosts and compares the ticker with the note log: 546 of 546 notes the same in order, source, note and
time (24 conductor, 13 Brain 2, 236 near onsets: 160 steps, 76 ghosts). No sound changed.

**A fourth layout, Pages, after Empyrean's** (20.11.2026). "Could we consider an arrangement of the elements like
Empyrean's?" Settings > Layout > Pages: a strip under the header names seventeen pages under five headings -- Sound,
Space, Worlds, Conductor, Movement -- with a dot beside each that is lit while something on the page is on, and one
page is open at a time: its sections fitted to two thirds of the width, and beside them, the height of the page, the
picture of what they change (beside rather than above: above made the page taller and, on a 32:9 screen, everything a
fifth smaller). Every section of the tabbed page
stands on exactly one page; hosttest checks every parameter of the table against the pages (the header, the
modulation strip and the browser's map are shared by all layouts). Maximised on a 32:9 screen: labels 14 to 15
pixels high and knobs 120 to 130 across, against 9 and 70 before (Empyrean: 12 and 99 at its default zoom). Normal stays the
default; Pages is kept under a key of its own in the session, so a build without it opens Normal (hosttest checks
that too). A standalone window that comes back taller than its screen is made smaller to fit. `AMBIENT_LAYOUT=3` and `AMBIENT_PAGE=<n>` open it on a page for a picture.

**Maximised, the page fits the screen, on a wide one in three columns** (20.11.2026). "Extremely small and hard to
read when I start it maximised." On a 32:9 screen (7680 x 2160 at 150 %) the page, 1.7 to 1 and with its ratio fixed,
could only be as tall as the screen: it stood in 45 % of the width, 1.2 screen pixels a design pixel, labels 9 pixels
high and knobs 70 across. The maximise button made it worse: the window took the width, the fixed ratio made it 4627
pixels tall on a 2160-pixel screen, and the lower 53 % of the panel -- the morph, the conductor's lower half, the
modulation strip -- was below the edge. Maximised (or in full screen) the window now keeps the screen's shape and the
page fits into it whole, centred; and where the screen is much wider than the page, the tabbed page (Normal and
Compact) stands in three columns -- the voice; the effects, the cosmos and the spectrum; the morph and the conductor --
at about 3 to 1. On that screen: 1.5 screen pixels a design pixel, labels 11 pixels, knobs 88, 82 % of the width in
use, nothing cut off. Expanded fits whole too (it is a tall page and stays small on a wide screen). Back in a window
the page is the one it was, with its ratio; the corner still only zooms. No parameter, preset or sound changed.
`Tools/shoot_gui.ps1` starts the instrument muted and can maximise it (`-Maximize`, `-Restore`), choose the layout
(`-Layout`) and put the user's settings back byte for byte (`-KeepSettings`).

**Pitches, not keys: the rest of it** (20.11.2026). A test now checks the conductors' invariants in Hz over all thirteen
tunings, Free and Chords, two conductors on one root, Blend, Deja Vu, Overlap and a rest after each release: no voice
within 25 cents of one the same conductor sounds, none back inside its rest, no exchange onto the note it lets go, none
on a pitch the other conductor sounds, and no conductor kept to three pitches. It found one more: a voice sounding out
an exchange's Overlap in Chords mode had left its slot, and the other conductor no longer heard it and took its very
pitch (28 of 3549 onsets); the other conductor now hears those voices too. Over the music audit's 200 presets the
onsets on a pitch the other sounded fell from 5 to none and the time with a semitone or tritone across the two from
1.20 % to 1.03 %. Two more places compared keys: at the end of a changeover Free mode let go the voices whose key
stood a multiple of twelve from the old root, which in Bohlen-Pierce (no octave, walked degree by degree) are other
pitches (34 such in 69 changeovers, now 4, those the conductor's own retirements); it now lets go the old root's
pitch class as the tuning plays it. And the rules asked of a deja vu note and a pivot tone read "the root sounds" by key,
where the draws read it by pitch class; now by pitch class too. The foreground's figures (a Sequence's steps, a
Phrase's notes) took a neighbouring key within five cents of the note before as no step; in a just scale the neighbour
mostly stands up to ten cents away, and 122 of 2052 figure notes struck the note before again. Now within 25 cents,
none; ghosts still repeat a step, as they are meant to.

**No second voice on a pitch the conductor holds** (20.11.2026). A conductor barred a candidate by its key and a
second key on the very same pitch within one cent. In a scale whose keys snap the neighbouring key mostly stands 2 to
10 cents beside the degree, and both tests let it through: a new voice ten cents from one still sounding, the two
beating -- the same note struck again (Gate Basin, JI Minor: 295.37 Hz beside 293.67). Now no voice begins within 25
cents of one the same conductor sounds, whatever the key -- the slots, a Blend note about to begin, a voice sounding
out its Overlap -- in Free mode's draw, in Chords mode's choice, from the deja vu ring and for the pivot tone; an octave
stays allowed. Over the music audit's 200 presets, an hour each: 845 such onsets of 10982, now none of 10833 (the
onsets that change the pitch rose from 10137 to 10833); over 120 presets in the scales with the fewest pitches 563 of
6544, now none of 6524; over 120 Chords-mode presets 381 of 6181, now none of 6289. No conductor fell silent or onto
one pitch. Where a conductor is set for clusters (Consonance under a half) the next choice can be the minor second the
setting allows instead of the beating unison: the time with a minor second inside a conductor went from 0.48 % to 0.64 %
over the 200, most of it in such conductors (the second conductors of Chantry Rite, Resin Threshold and Driftwood
Veil, Consonance 0.24 to 0.42).

**An exchange moves to another pitch** (20.11.2026). Chords mode replaces one voice by the note that sits best within
Voice Lead of it, and barred the note being replaced by its key alone. In a scale whose keys snap -- the just scales
play twelve keys on five or seven degrees -- the neighbouring key often plays the same pitch or one 2 to 10 cents from
it, and being the smallest move it won: the old voice sounded out its Overlap while the same note began again beside it
(Gate Basin, JI Minor: keys 74 and 75, ten cents apart, a dozen times an hour). Now no key the tuning plays within 25
cents of the note replaced may replace it, neither in the choice nor from the deja vu ring, as in Empyrean. JI 7-limit
on four roots, the chord moving every eight seconds: 103 of 447 exchanges landed on the pitch let go, now none of 428.
With the exchanges real, one more rub came out: a note a semitone from a voice still sounding out its Overlap -- not the
one it replaced, the one before -- stood beside it for its whole Overlap; such a voice now goes within two seconds too,
as the replaced one does and as Free mode always had it. Over 120 Chords-mode presets of the library, an hour each, the
onsets within 25 cents of a pitch the same conductor still held fell from 1107 to 381, and the onsets that change the
pitch rose from 5220 to 5800 (the time with a semitone or tritone across the two conductors from 1.0 % to 0.5 %); over
the music audit's 200, from 1468 to 845, with 1 % fewer onsets in all (11097 to 10982) and no conductor left silent or
on one pitch. Over 120 presets in the scales with the fewest pitches (Harmonic, Subharmonic, JI Pentatonic, Slendro):
876 to 563, onsets 6653 to 6544. Sounding Dub (JI Pentatonic, Voice Lead 1) changes pitch 26 times an hour instead of
37: within one key of a pentatonic note there was only the same pitch, and its exchanges had walked through it.

**The program says when its library is older than itself** (20.11.2026). Noctuary.exe started by a double-click in
the source tree read the installed packs out of C:\ProgramData\Noctuary\Packs, not the tree's: the program built on
13.11. played the packs of 14.09. for weeks, and nothing anywhere said so. A library now carries a stamp,
`library.stamp` beside the packs -- when they last changed and a hash of them -- which the build keeps current in the
tree and compiles into the program, and the installer copies along. When the loaded library has no stamp or an older
one, the status line under the header begins with OLD LIBRARY in orange, names the folder and both dates, and the
browser's count and About say the same; nothing blocks and nothing sounds. A program started from a source tree's
`bin` folder now reads that tree's Library/Packs, as Tools/play.ps1 had it do; AMBIENT_PACKS, when set, still wins.

**The music audit** (20.11.2026). The faults heard this week -- rubs inside a conductor and between the two, one
doubling the other's note, a pitch struck again soon after it was let go, notes shorter than their own attack -- are
counted by `Tools/library/music_audit.py` over an hour of both conductors per preset, without audio and in cents of
what the tuning plays, and the ctest `music_audit` checks 200 library presets against stored bands. With the rule
against the other conductor's notes switched off for a trial, doublings rose from 7 to 501 and the time with a
semitone or tritone between the two from 1.05 % to 8.97 %, and the test failed. The self test takes `--list` and
`--only` and prints each test's time.

**The foreground's lines keep to the chord** (19.11.2026). A near Sequence drew each of its steps on its own, over two
and a half octaves, against the first conductor's notes only. Under Steel Span with Bowed Line, 62 % of the line's notes
stood a second, a seventh or a tritone from a note the conductors were holding. A Sequence and a Phrase are now figures,
after Empyrean's: they begin and end on a chord tone, move by step more often than by leap, and take no note that rubs
against a sounding one; when the chord moves under a running line, a step that no longer fits goes to the nearest note
that does. The second conductor's notes are part of the chord the near layer listens to. Under Steel Span: 0 % rub, 97 %
are chord tones. The lines keep their sound: ghosts, accents, gates and tempo are as they were.

**The two conductors hear each other** (19.11.2026). They shared a root and nothing else: each chose its notes against
the root and its own voices, and the second's could stand a semitone or a tritone from the first's -- in Gannet Colony
each was clean by itself while 32 % of their pairs were a semitone apart and 30 % a tritone. Each now weighs a
candidate against the other's sounding notes as it weighs the root, to the power its Consonance asks, and a conductor
whose Consonance is at least a half does not take a note a semitone, a major seventh or a tritone (within two octaves)
from one of the other's -- the weight alone was too gentle, since harmonic entropy puts a semitone at 0.10 and a major
third at 0.17, and where the rules left a single candidate it won however it scored (Pedal Line held C# against the
second's D for twenty minutes). Over 200 presets of the library, an hour each, the time with such a pair across the two
fell from 3.6 % (semitones) and 1.3 % (tritones) to 0.8 % and 0.1 %, the presets where it stood more than a tenth of
the time from 28 to none, with as many notes as before and no conductor left silent. A preset without the second
conductor plays exactly as before. `ambient_brain_audit` prints each note's frequency as an eighth field.

**A conductor hears its own notes** (19.11.2026). Free mode, which nearly every preset uses, weighed a candidate against
the root alone; a conductor set strictly consonant still put a note a semitone beside one of its own, and one leading a
single voice by step let the old note sound half a minute beside a successor a semitone away (Leaf Depth, Consonance
1.0: every change of the hour). Now a conductor whose Consonance is at least a half takes no note a minor second or a
minor ninth from a voice that stays -- in Free mode's draw, in Chords mode's choice, against the deja vu ring and for
the pivot tone of a changeover. A major seventh and a tritone stay colours, weighed as before. A step of a minor second
from the voice that leaves is a step of a line and stays allowed, but the old voice no longer waits the whole Overlap
beside it: two seconds at most (from Consonance 0.3, since the night's arc lowers it towards its climax). Over 150
presets without and 200 with a second conductor, an hour each, the time with a minor second or ninth inside a conductor
fell from 3.9 % to 0.3 % and from 3.3 % to 1.2 %, the presets where it stood more than a twentieth of the time from 52
to 4, with as many changes as before (46 to 48 an hour) and no conductor left silent; across the two conductors the
semitones fell further, from 0.8 % to 0.5 %, the tritones from 0.15 % to 0.06 %.

**No conductor doubles the other's note** (20.11.2026). The second conductor plays its own voices, so a pitch the first
holds and the second takes too was a second voice on the same note, its attack swelling over the first -- heard as the
note struck again, which under a pad's attack says nothing. Hearing each other had made it likelier, a unison being the
most consonant choice there is. Now neither takes a pitch the other sounds (within 25 cents, at any Consonance; an
octave stays). Over 300 presets of the library, an hour each: 641 of 16902 onsets (3.8 %) doubled the other's note,
now 8 of 17130; on one root and one register, a third of the onsets did, now none. The soundcheck's Harmonic Hours was
recorded again: its second conductor's first note is the E an octave under the first's instead of the F a major seventh
under it (its draw lost the first's own E), which moves its far plane 5 LU against the mix.

**A pitch rests, not a key** (20.11.2026). Retrigger kept the rest after a release per key. In a just scale whose keys
snap -- JI Pentatonic plays three neighbouring keys as one pitch -- the neighbour of the key just let go is the same
note, and it was free at once (in Empyrean, H-Beta Bell let 66 go and struck 68, both 392 Hz, seven seconds later). The
rest now holds for every key the tuning plays within 25 cents of the one let go, in Free mode, Chords mode and for the
deja vu ring and the pivot. Over 300 presets of the library: a conductor striking a pitch it let go less than thirty
seconds before, 35 times in 16902 onsets before the two changes of today, 13 now, with as many onsets (17068).

**The long loop in the library** (19.11.2026). Robert Rich's sleep-concert loop (Loop, on the Foreground page since
20.10.2026) was in no preset. 3014 of the library's have it now (Tools/library/retrofit_loop.py): three in five in the
sleep concert and the loop and tape packs and the slow unfolding ones, two in five in the slow chords, strings, hymns
and night pieces, one in four in the dark and far packs, none in the processions, drums, machines, rituals, signals,
weather, glass or field recordings; not where the conductor hurries (a chord sooner than every twenty seconds, an
event sooner than every six) or the delays already carry much. Each was played for a minute with its loop and
without: the loop adds 0.12 dB at the median (2.9 at the most, none over the 3 dB at which its Mix would have come
down) and sits 5 to 14 dB under the whole in the probes; master_gain came down by exactly what it adds.

**The near bank: 512 presets.** Built on what Rene heard and liked -- Bowed Line, Bunker Tube, Krell Circuit, Deep
Space Beacon, Number Station, Shortwave Dial, Whistler, Tuned Noise, Drop Sequence, Heartbeat, Machine Pulse, Wind
Chimes, Radio Cut-Up -- and longer rather than shorter. Thirty-four new ideas cross them: the signal sources as lines
(a new family, Signal Lines: Tube, Krell, Beacon, Morse, Dial and Whistler Line, Krell and Tube Pulse), long swelling
notes on the tube, the Krell circuit, the beacon, the dial and the bow, relatives of the heartbeat and the machine
pulse, chime lines and phrases, and cut-ups like Radio Cut-Up from the NASA and Library of Congress folders. Then
variants of all of them, each moving two things the ear tells apart -- register, tempo, place between the planes,
colour, onset, length, density -- and named by them ("Krell Line Slow Cosmic"); Quick only for lines, no single note
under six seconds. Every new preset joins the Near Auto group of the liked preset it comes from, so the auto foreground
draws them where it drew their relative, as often as before in all. Each was measured against four backgrounds
(near_loudness.py, which now also reports how long an event is heard) and set as loud as its liked relative stands
today -- a variant on its parent's gain had lain anywhere from 15 dB under it to 15 dB over; the 26 earlier variants
were measured the same way. Four whistler variants that stayed loud for under two seconds were left out for four more
lines.


**The near bank: two out, twenty-six in.** Seed Pod (the shaker, heard as a noise burst in the foreground) and Geiger
Counter left the bank. Two variants of each of thirteen presets joined it -- Bowed Line, Bunker Tube, Krell Circuit,
Deep Space Beacon, Number Station, Shortwave Dial, Whistler, Tuned Noise, Drop Sequence, Heartbeat, Machine Pulse, Wind
Chimes, Radio Cut-Up -- each with its register, tempo, ring, place or colour moved, and each in its parent's group in
Near Auto, so the packs that drew the parent now draw among three. 132 presets. The variants carry their parent's
measured Gain until they are measured themselves.

**Journeys with stays of their own.** Every step of a journey had the same range, five to ten minutes (eight to fifteen
at night). Now a step stays as long as its preset carries: the four of the twelve that move least by themselves a
minute and a half to three minutes, the four that move most six to ten, the others three to six, never two long or two
short in a row, the fade growing with the stay (at night three to fifteen minutes). A step lasts 4.8 minutes on average
instead of 7.5, 8.3 instead of 11.5 at night. The presets and their order are unchanged.

**MIDI out**: the near events' channel now gets every note's start as well as its end.

**Panic** (11.11.2026). A button in the header (Shift+Esc, and in the search): everything is silent at once -- every
voice, echo, grain, room and hall, a frozen one too -- and stays silent; a journey or a set's playback stops. The
same button, a key played or a preset chosen wakes the instrument: the conductor's chord at once, the piece from its
beginning. The sound's settings, its samples and rooms stay as they are.

**Noctuary Journeys.** A small program beside the instrument (Start menu, NoctuaryJourneys.exe) that renders journeys
into files: the templates beside the packs and your own (Documents/Noctuary/Journeys), each listed with its steps, its
shortest and longest pass and the length of its rendering -- the dwells and fades are drawn with the dice before it
begins, so the length is exact. Rendered as the instrument plays a journey: every step's preset with its clips, its
wavetable and its rooms, brought up on a fresh engine that takes over what the one leaving holds (its clips, its
wavetable, the near layer's clips, its room) and crossfaded in once it is audible, the conductor's chord and the near
layer handed over, the foreground as Auto (or the step) asks; the presets whose arc follows the clock hear the hours of
the rendering, from now or from 23:00; the passes of a cyclic journey, the last twenty seconds faded. Several chosen are rendered one after another, with progress, speed and time left. WAV or FLAC at 24
bits, Ogg Vorbis or MP3 at 320 kbit/s (MP3 through Windows' own encoder). The family's render app (Tools/renderapp,
the same in all six instruments); `--list`, `--render`, and a self-test of every format and the queue (ctest
`renderapp`).

**The tonal balance, corrected** (11.11.2026). The master's Balance had aimed at ranges worked out from the reference
recordings' third-octave curves read two thirds of an octave too high: a sub far under the recordings' (-34 to -20 dB of
the whole where 383 ambient recordings keep -11 to -5), the presence and the air 2 to 4 dB over them. The table now
comes from the tool that measures the recordings (Family/tools/mix_audit.py --balance-ranges). The Floor followed the
same reading: it held the sub 27 dB under the whole, and where a preset carried more sub than that of its own, the
floor's voice in the bass swelled to drown it -- up to 10 dB of bass over everything else. Its aims are the recordings'
now: the bass at about a third of the whole, the sub 6 dB under the bass. As the instrument plays, a preset's sub stands
at a median of -10 dB of the whole (-31 dB before, measured on 40 presets), and the presets the floor had swollen are 2
to 8 dB quieter and no longer boom. The library was measured again with it: 4113 of the 14336 presets in the packs and
53 of the 255 built in got a new gain (0.4 dB more at the median, 22 of them more than 3 dB either way), and the map was
laid out again.

## 2.5.0 (15.10.2026): the ways around the panel

**The ways around the panel** (15.10.2026, the family's Frame.h, from Empyrean): the search (Ctrl+K or the magnifier in
the header) finds any knob -- its tab opens and it lights up; a number after its name sets it --, any preset, tab or
action; the first steps on the first start; the night mode (the moon: the window dim and warm); the split square held
for the preset as it was loaded, and a star beside the Sound box while the knobs have moved from it; the journeys over time (Journey in
the header: the one under way step by step, a click goes there; the one being written, its steps' times and order
changed by hand); a knob's right-click menu with each route's depth to drag and every source to add; the standalone's
window back where it was left (place, size, maximised); ASIO in the standalone's audio settings (Windows).

**The code** (15.10.2026) follows the programming guideline of the CGVR group of the Universität Bremen: its names
(`m_` for members, constants without `k`, enum types with `E`), its comment template for Doxygen (every parameter with
its direction, every return value; the test `doccheck` holds it) and its layout, kept by clang-format; docs/STYLE.md
says where the code deviates and why. Nothing of it changes what is heard: parameter keys, saved sets and presets are
as they were.

## 2.4.0 (03.10.2026): the family plays together

**The family jam** (Settings > Family jam: Off, Lead or Follow; in the plugin and in the standalone). The five
instruments -- Totality, Parhelion, Ephemeris, Phosphene and Noctuary -- play as one band on the local network.
Following, Noctuary's Cluster Brain holds the leader's root (the nearest such note to where it stands) and the voices'
filters close with a quiet section of the leader's and open with a loud one; it keeps its own tuning. Leading, it
gives the others its root and its tuning, and they move to them -- the root at their next bar line, the mode with
their next track. A leader that falls silent for four seconds leaves its followers to themselves.

**Score cues for a visualiser** (Settings > Score cues for a visualiser, off to begin with): the clock's bar line
(/noct/bar), the key the conductor plays in (/noct/key) and a new scene when a preset or a journey's step arrives
(/noct/scene), over OSC to 127.0.0.1:9000. KaleidoscopeEnhanced understands the score cues of all five instruments as
they come (since 02.10.2026) -- Totality's blocks and keys, Parhelion's sections, Ephemeris' phases, Phosphene's
sections and drops, Noctuary's bars, keys and scenes -- and cuts its pictures to them, on a drop at once.

**An Audio Unit on the Mac, an LV2 on Linux.** The macOS zip has the Audio Unit beside the standalone and the VST3
(Logic, GarageBand, MainStage), passed by Apple's `auval -strict` on GitHub's runners; the Linux archive has the LV2
(Ardour, Carla, Reaper, Qtractor), read by lilv there.

**Icons where the action is unambiguous.** The disk and the folder (a preset saved and loaded), the red disc (record),
and the journey's square (stop) and disk (save) are vector glyphs now, sharp at every window size, their words in the
tooltips; everything else keeps its name.

## 2.3.0 (02.10.2026): with a DAW, on a Mac, and heard

**MIDI out.** In a DAW the plugin sends what the conductors play, the moment it sounds: channel 1 the Cluster
Brain, 2 the second brain, 3 the near events. A MIDI track can keep a night's chords, or hand them to another
instrument. The keys you play are not echoed.

**The planes as outputs of their own.** Besides the main output a stereo output each for Near, Far, Cosmos and Room,
off until the DAW switches them on; each carries its plane while the main output plays on.

**Ableton Link** in the standalone (Settings > Ableton Link, off to begin with): with Clock > Source on Host, the
session's tempo, bars and start and stop drive the clock; alone in the session Noctuary offers its own tempo.

**On a Mac.** Every release gets a build for Apple Silicon (macOS 12 or newer) -- the standalone and the VST3 --,
built and tested on GitHub's runners by the workflow `macos` and attached to the release as `Noctuary-<version>-macOS.zip`.
It is signed ad hoc, not notarized (that takes a paid Apple account; README-macOS.txt in the zip says how to open it),
and it has not yet been played on a real Mac.

**Demos.** The release "demos" holds a track per style as an MP3 and one of them as a video with pictures by
[KaleidoscopeEnhanced](https://github.com/reneweller-coding/KaleidoscopeEnhanced), its cuts placed by the track's own
score cues; `Tools/demo/make_demos.py` renders them all again.

**Behind the panel.** A sound check (`Tools/soundcheck.py`, `ctest -L sound`): three presets, a minute each, and their four planes, measured by loudness
(BS.1770) against `Tests/golden/soundcheck.json`, so a change that makes a style louder, quieter or emptier shows up
before anybody listens. A CI run on every push (GitHub Actions: the build and the tests on Windows, the documentation
check on Linux) that nobody waits for. One release script for the family (`Deploy/publish_release.ps1`: the notes from
this file, the checksums, the tag, the release).

**On Linux** (the same evening, attached to the release afterwards): an archive for x86-64 with the
standalone, the VST3 and the renderer, built by the workflow `linux` on GitHub's Ubuntu 22.04 runners
(GCC 12), its quick tests run there, and tried under WSL: the window, and the sound check against the
Windows renders.

## 2.2.0 (01.10.2026): the family's panel and layout

**The family's panel.** Undo, Redo, Help and the settings at the right of the header, as every instrument of the family
has them; the layout, the session recall and About in the settings; the VR controls only while a headset sends.

**One layout for the repositories.** Every instrument of the family builds the same way now: `build.ps1` (msvc, icx,
release, quest) on the presets of `CMakePresets.json`, the build trees under `build\<preset>`, everything that can be
started -- the standalone, the VST3, the renderer -- flat in `bin\msvc` and `bin\icx` (and the Quest APK in
`bin\quest`), the release in `dist\`, local data, renders and logs in `work\` (`cmake/Family.cmake`).

**Every line explained.** Every class, function, variable, macro and table of the sources -- the core, the plugin,
the Quest app, the tools and the tests -- has its Doxygen comment now, and the test `doccheck` (`cmake/Family.cmake`)
fails as soon as one is missing. The scripts that generate tables write the comments into what they generate.

## 2.1.0

**Five analogue filters modelled on their circuits, a production guide built into the engine, and a
conductor held to the harmony of the genre -- and every preset measured again for it.**

### Five circuit filters

The voice filter has five new models behind the same knobs: **Moog** (the transistor ladder),
**SEM** (Oberheim's state-variable filter), **Prophet** and **Juno** (the OTA cascades of the
SSM2040 and the IR3109) and **Diode** (the diode ladder of the EMS and the TB-303). They are the
circuits' differential equations with their nonlinearities where the circuits have them, and the
loop through the resonance is solved exactly every sample -- three Newton-Raphson steps on the
circuit's own Jacobian -- rather than broken by a sample of delay. So the resonance rings on
Cutoff at every setting: after an impulse at 440 Hz all four ladders and cascades ring within
1.4 % of it, and with Key Track at 1 the ringing plays the note. Prophet, Juno and Diode sing on
their own at full Resonance; the Moog stops a hair short and rings out.

**Morph** (Filter section, new) is the SEM's knob: low pass, a notch at 0.5, high pass at 1, and
every blend between -- slowly modulated it moves a drone's colour without the sound of a sweep. On
the five circuits, **Drive** is the level into the circuit, whose own stages saturate.

They run at twice the rate, both channels in one register: a full-scale sine into a fully driven
Moog aliases at -75 dB at the base rate and at -101 dB, the measurement's floor, at twice the rate,
and four times measured no better. They are still the dearest filters in the instrument -- 470 to
730 cycles a stereo sample against 32 for LP 12 -- and cost only where a preset uses one.

**Faster everywhere else.** The oversampler's sums are vector sums now: the four-times round trip
that every Drive, wavefolder, Patina, air and feedback stage uses went from 197 to 96 cycles.

### The library moved to them

3583 presets play a circuit filter now: every one that used the Ladder (to the Moog, its corner and
its feedback where the old ladder had them), seven in ten LP 24 (to a four-pole circuit by the
family: the cold ones to the diode ladder, the deep and ritual ones to the Moog, the luminous and
sleeping ones to the Juno), six in ten Notch and one in two HP 12 (to the SEM's notch and high
pass), and one in five LP 12 (to the SEM). None whose voice filter is not heard -- a Replace
z-plane, or a parallel one at full mix. Cutoff and Resonance were set so that each new filter's
curve lies as close to the old one's as the circuit allows.

Every move but LP 12 to the SEM was rendered on both filters, 1832 presets, and each preset's
level corrected by what it measured. Rendered as the library is measured, 96 of the moved presets
came out at a median of 0.0 dB against their measured loudness, all within 2 dB.

The setup and the portable zip carry the new packs; **Noctuary-2.1.0-Packs.zip** has them on their
own, for updating an installation by copying a folder. They need 2.1.0: an older version does not
know the five filters' names and would play those presets through LP 6.

**The old Ladder was measured wrongly.** Its sample of delay turns the loop positive at Nyquist,
and with its corner pushed near the top by the envelope or key tracking it oscillated at 24 kHz at
full scale. Nobody hears that; the library's measurement did, and fifteen presets had been turned
down for it, "Envelope Hollow" by sixteen decibels. They play at their real loudness now, and the
Ladder, which stays in the menu, can no longer do it.

### The production guide, built in

The guide for dark ambient and drone production is in the engine now, with its numbers as the
defaults, so every preset plays by it without being touched:

* **Depth** (Space): a source loses Range dB between the ear and the horizon (20 by default, where
  it was a fixed 6), its far send waits a Gap (40 ms) at the ear and none on the horizon, and its
  strands fan out to Near Width of their spread at the ear and to all of it on the horizon.
* **The low end**: the sends to the rooms are high-passed (Send Low Cut, 150 Hz), the sub sits two
  octaves down with its second and third harmonics (Harmonics) and an optional slow beat, and it
  has a ceiling of its own (-6 dBFS) before the sum.
* **The rooms in series**: the convolution room feeds the far hall (To Far, 0.15), so the horizon
  sounds like the same place going on; the far return's middle is high-passed from 300 Hz (Mid Low
  Cut) and its sides are not.
* **Ducking in seven bands**: the foreground ducks the background in seven bands an octave apart
  (150 Hz to 4.8 kHz), with a 20 ms attack and a half-second return, and the room is ducked as well.
* **Four times the rate on everything nonlinear**: Drive, the wavefolder, the Patina, the air
  ahead of the far hall and the feedback loop.
* A **correlation meter** in the loudness panel (amber under 0).

### The conductor and the harmony of the genre

A review of the Cluster Brain against modal, just, register-bound drone music found eight places
where a model of major-minor tonality was doing the listening. All of them are changed:
consonance is **harmonic entropy** now; the key is judged by a profile made from the active
**scale** (12-TET keeps Krumhansl-Kessler); Thirds and Seventh set a **prime limit**; **Utonal**
lets undertone sets count as rooted; **Root Targets** chooses where the root steps (Modal by
default, with the whole tone the genre moves by; Mediant; Phrygian; Classic); **Series** draws
chords from the harmonics of one unsounded fundamental (the Harmonic Cloud); scales without an
octave get rules in cents. The packs got these ranges family by family.

### Measured again

Every preset of the library was measured again for the guide and the review: loudness in the
guide's window of -20 to -16 LUFS for 12215 of the pack presets, the correlation between 0.3 and
0.7 for 12487 (4817 before), mono loss of 3 dB or less for 14334 (11534), and the sub three to six
decibels over the low mids for 5792 of the 9043 presets that have one (741). The map, the groups and
the sound search were made again from
that measurement (the filter round above came after it and was not measured into the map).

### Checked

The self test, the host test and the race test in the release configuration (Intel oneAPI);
pluginval at strictness 10 (with fifteen minutes a test: its parameter thread-safety test outlasts
the default thirty seconds on an instrument this size);
the new filter test on every vector path -- as the desktop is built, through the NEON path on the
x86 shim, and scalar -- and compiled for the Quest's arm64. The sample library is that of 2.0.0.

## 2.0.0

The foreground, and a library made anew.

**A near layer.** Everything the instrument had was a plane — a bank, a table, a recording, a
string, all made to be sustained and sent into the far reverb. 2.0 gives it a foreground: a fifth
source of its own, played by a second, small conductor that waits, chooses a degree consonant with
what sounds (a fifth over the highest voice, never inside a critical band of it), plays one thing
close to the ear, and waits again. Its own preset bank (108 presets in twelve families) sits beside
the sound presets and stays while they change under it. The sources were made for it: a blown
flute (a jet-drive waveguide that overblows to its octave when the embouchure shortens the jet), a
singing bowl and creaking ice (friction on modes that come in doublets, so they beat as real bronze
does), water drops (a bubble whose pitch rises as it decays, into a vessel), a murmuring voice on a
radio with its squelch and its Quindar tones, and the signals — a VLF whistler falling through the
magnetosphere, a seed pod, struck bronze, a Geiger tube, a fluorescent tube, the Krell's circuits,
a beacon's data packet, a number station's Morse, a shortwave dial. A Berlin-school sequence kind
with a shift register that mutates, a breathing tempo and a filter that blooms over the run. Events
can arrive out of the horizon or leave into it (Distance and Approach), the near field lifts 120 to
300 Hz as a thing comes close, Dry lets a click past every reverb, and two sends of its own throw a
share of every event into the second delay or into the Cosmos while the bed is left where it is --
a beacon that answers itself across a minute, circuits shifted and smeared into deep space.

**Recordings, played straight.** A Clip source type plays a recording once, unbroken, because a
sentence in grains is not a sentence. The library's archive holds NASA's mission loops and
sonifications, twelve episodes of *Quiet, Please* cut into phrases at their pauses, and seven
hundred spoken clips from the Library of Congress's Citizen DJ packs — every file's source and its
rights statement in `Archive/SOURCES.md`. A preset may name a folder: every event then plays
another phrase, never the same twice running.

**Auto and journeys.** A sound preset from a pack brings its own foreground: a table per artist
says which near presets belong to that music and how often, and the preset's name decides, the
same way every time. Journeys are presets in a row, each held for a while drawn from a range and
crossfaded into the next over a drawn fade, cyclic for an evening that plays itself; 119 come with
the instrument (two per pack, and a crossing per family of artists), and your own are a text file.

**The library, made anew.** 56 artist packs of 256 presets and 256 built-ins, generated from the
material rather than by hand: textures regenerated, a thousand generated rooms, a thousand
wavetables on three shelves, the rule-book conductor with thirty new parameters (register, interval
colour, breathing rate, silence, root steps, home) measured against Rene's rule book by an audit
that reads an hour of the conductor's notes. Every preset balanced, measured over a minute, mapped
and rated.

**Under it:** the room convolver in three partition sizes with the work spread over the block
(sixty seconds of hall for 1.4 % of a core), the cloud and memory expansions, a spectral shifter,
a stereo effect chain where the hall and the early room hear a stereo input, source envelopes of
their own, slot roles (a slot that plays only the lowest, the inner or the highest note), and the
far reverb's return after the foreground has ducked it as a parameter.

**Favourites** are kept by name in `Documents\Noctuary\favourites.txt` -- the same stars in
the standalone and in every DAW, and they survive a library made anew -- and *favourites first*
puts them at the top of the browser's list whatever the sort; the map rings them in gold. The
table pictures (Harmonic, Wavetable) light the cycle between two frames where the sound is,
blended as the engine blends it, and say so as a number.

**Found by the release build's own tests, fixed before it shipped:** a preset change within a
third of a second of the one before it could arrive without its samples; *Freeze* held back
every delayed source, so a preset frozen from its first note with nothing but delayed sources was
silent; and a recording with a small offset, integrated by a forty-second hall, could drive the
Patina's clipper onto its rail and the instrument into silence. The hall now blocks direct
current at its input, a loaded recording loses its offset, and the Patina's clipper has a blocker
ahead of it.

Checked: self test, host test, race test in the release configuration; the near bank measured
preset by preset; the rule-book audit; the full library rated.

**The sample library** — 57 archives, 100 GB: the samples, wavetables, impulse responses and the
archive the presets name — is the release `library-v5`. The installer offers to download it.
