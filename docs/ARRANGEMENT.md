# Arrangement: how a piece, a journey and a night are laid out

State of 31 December 2026. Holds for the three instruments of the family (Noctuary, Empyrean, Zodiacal), whose
conductor is one shared file (`Tools/family/ClusterBrain.h.in`). It says what is built, from what evidence, and what
was left out on purpose.

Two kinds of evidence stand behind it: published studies, analyses and interviews (listed at the end), and a measurement
of our own on albums the owner has at home -- dark ambient, space ambient, drone and ambient; curves of loudness,
brightness, density, width and pitch classes, no audio kept. The figures marked **[own]** are from that measurement:
2,827 pieces of four minutes and more without a beat, and 296 albums. The medians moved little between 131 pieces and all.

## 1. What the references say

**The single arch is one form among many.** [own] The loudness of 30 % of the pieces is level; 21 % set in quickly, stay, and
fall at the end; 20 % rise slowly all the way; 11 % rise over the first quarter and stay; 7 % fade over the last quarter; 5 %
swell to a late height; 5 % are loudest early and wear away. The loudest twelfth lies anywhere: 5 % of the pieces have it in
the first tenth, 22 % in the middle fifth, 10 % in the last tenth. Analyses in print agree: where there is a high point it is
mostly late, and many pieces have none.

**Loudness, brightness, density and width go their own ways.** [own] The curves of brightness, width and onsets do not
follow the loudness (median correlations between -.02 and .01), the number of notes hardly (.14). A form that moves them
all by one hand sounds like a fader.

**Something changes every few minutes, and mostly slowly.** [own] 2.4 boundaries in ten minutes at the median, sections
of 100 seconds (a quarter over 200), the change itself takes 12 seconds at the median and 50 in a quarter of the cases.
As often louder as softer, brighter as darker, denser as thinner; the harmony moves at half of them. In print: one change
of layer every three to five minutes, something audible every 20 to 40 seconds, never more than two minutes without.

**Chords stand long and share most of their tones.** [own] A chord stands 16 seconds at the median (dark ambient), its
neighbour keeps 80 % of the tones, the most frequent bass holds 60 % of the time.

**Between pieces listeners hear seams, not architecture.** A key that returns is not noticed after some 20 seconds; a
sound, a register, a place that returns is. Professionals agree on the opener and on little else. One clear high point is
enough. An order made of nearest neighbours only is nobody's order: steps of about equal size are, with two or three
contrasts. [own] On 296 albums of five to sixteen pieces two neighbours sound only one or two parts in a hundred more
alike than any two pieces of the album, their keys stand to each other as chance would have it, and one album in six is
smoother than nine shuffles in ten (chance: one in ten). What there is of a shape: the opener is a little louder than the
rest, the last piece a little quieter, and it is the longest more often than any other. So the course our journeys
follow is ours, drawn from long sets and sleep concerts, not a law of the albums; what the albums do rule out is the
chain of nearest neighbours they were made of before.

**The bass comes and goes.** [own] Within a piece its share of the whole moves by 5 dB at the median. In our journeys it
moved by 1 (Noctuary) to 3 (Empyrean): it lay there from end to end. In one piece of nine it steps out altogether, 6 dB and more under its
own middle for a minute or longer, a minute and a half at the median.

**A night is not symmetrical.** Deep sleep protects its first hours; the second half is the vulnerable one. Sleep
concerts put the fullest hours early and the emptiest after the middle.

## 2. A piece

Four knobs of the conductor, all the listener's rather than the sound's (a factory preset leaves them alone):

| Knob | What it does |
|---|---|
| Form | how much a piece changes on its way; 0 leaves everything as the preset has it |
| Shape | how it goes. Auto draws another for each piece, never the same twice running |
| Rests | who plays steps out for a while: the second conductor, the bass, the foreground |
| Harmony | what the chords are: Free, Deep, Mystic, Dark, Light, Auto |

**Shapes.** Arch, Level, Growth, Weathering, Waves, Valley, Plateau, Period (three or four breaths of about a minute and
a half that never quite line up with the harmony). The shape is a height between 0 and 1; the light -- the brightness of
the notes that begin -- has a curve of its own. Where the piece stands low there are fewer notes, softer, darker and
farther away; at its height more, and a little louder than the preset. Over a piece the level comes to that of the preset,
and the first piece sets out from the preset as it is. Only notes that begin are touched, never what sounds: no tail is
shortened, nothing is compressed.

**Rests.** The second conductor goes when the height is low and comes back when it rises. In one piece of nine the
bass under 100 Hz rests for one to two and a half minutes and returns at the height: it sinks by 9 dB and does not leave, as
in the measured pieces (until 02.01.2027 it rested in up to two pieces of five, and was gone altogether). Otherwise the
floor swells and recedes on a curve of its own, neither the height's nor the light's, 4 dB under the preset's to 4 dB over
it at the knobs' defaults and never faster than 0.4 dB a second; over a piece it comes to nothing. The near events come in
episodes, where the piece is thin. Never all of them at once.

**Light and width of the whole mix.** The brightness of new notes says nothing to the layers that lie under them, and
nothing moved the width. So the mix itself goes a slow way as well: over 500 Hz up to 4 dB darker and 2 dB brighter on the
light's curve, its sides (over 150 Hz) 1.5 dB narrower and wider on a curve of their own, at the knobs' defaults and
never faster than a tenth of a decibel a second (`PieceTone.h`).

**What returns.** Of the pieces that could take the chords of one at least three before them, six in ten do: about one an
hour. It is the only thing over such a time a listener may know again.

**No silence.** A piece ends by going over into the next: the last chord and the first share the tones they can, the
new root is drawn among those the old chord does not rub against. The first design had a planned breath between pieces; the
owner did not want it, and it is out. The test `testPiecePlan` holds this: in six hours there is no second in which no
note is held.

**The length** follows the room there is: a step of ten minutes takes pieces of the usual length, a longer stay longer
ones (up to 1.6 times), and the last piece of a step ends where the step ends.

## 3. Harmony

* Exactly 29 chords of twelve equal steps hold no semitone, major seventh or minor ninth and cannot be made larger; every
  chord that does not rub is part of one of them (enumerated by a script).
* Of two different triads only the relative pair (C -- Am) and the pair a fifth apart of Dorian and Mixolydian
  (Cm -- F, C -- Gm) may sound together for as long as they like. Every other change needs a hand-over. The conductor
  therefore lets the voices go one after another and holds what both chords share.
* Under 100 Hz there is the root alone, up to 200 Hz its fifth or octave.

The written progressions (29 of them; `ClusterBrain.h.in`, the table before `drawPlan`) are of four kinds: *Deep* (the
root lies, the chord above it changes: added ninths, elevenths, sixths, open fifths, pendulums of two chords), *Mystic*
(chromatic mediants, the Phrygian second, the harmonic minor's colours), *Dark* and *Light*. A progression is taken only
if the scale holds it within 36 cents (15 for the fifth); in a scale of five tones there is one, of the scale's own.
Eight of the list have a semitone inside a chord on purpose, and two a tritone: Natural bloom the harmonic series' own 7:5,
the Ring of fives one in its fourth chord. They are there to be chosen; Auto never takes them.

**What it came to.** [own] Six presets of Noctuary, the same dice, twelve minutes each, through the program before this
round and the one after it: how far each measure moves within eight minutes (its 10th to its 90th percentile, medians),
and how many of a hundred reference pieces move less.

| | before | now | references |
|---|---|---|---|
| loudness | 4.9 dB (38) | 8.0 dB (68) | 6.0 dB |
| width | 0.9 dB (16) | 2.5 dB (58) | 2.1 dB |
| notes heard at once | 3.0 (20) | 3.8 (35) | 4.4 |
| share of the bass | 0.9 dB (7) | 2.3 dB (21) | 5.1 dB |
| brightness | 0.39 octaves (20) | 0.39 octaves (21) | 0.69 octaves |

The brightness is still what moves least: up in four of the six, down in two. Its shelf is kept gentle on purpose, for
bright here soon means hard mids.

## 4. A journey

Written by `Tools/make_journeys.py` of each instrument with the one composer in the family's repository
(`tools/journey_form.py`), from what the presets measure like:

* a path along a curve of energy and brightness with one high point after the middle, in steps of about equal size and two
  or three contrasts, instead of a chain of nearest neighbours;
* an opener that says at once where one is, a long and quiet end, and at the last step the first one's sound in another
  colour;
* neighbours whose scales share most of their tones, whose roots are a fifth, a fourth or a whole tone apart, never a
  tritone; the way ends near the key it began in;
* no jump in loudness: about 1 dB at the most in Noctuary, 3 in Empyrean and Zodiacal;
* every station stands on its bass and is dark enough, **absolutely** (02.01.2027). All of the above are ranks within a
  journey's pool, and the first journeys made this way had lost their foundation without any of these numbers showing it:
  through the published programs the share of the loudness under 160 Hz had gone from 47 to 40 per cent in eight journeys
  drawn at random, and the bass's level down by 1.9 dB. The share is measured as the conductor plays the preset (`Tools/library/played.py`), not from held
  notes: those say little about it (rank correlation .23).

`journey_sound.py` in the family's repository renders a fixed set of journeys with the program a listener runs and holds
their bass, its share, the time without it and the highs against the stored state and the references
(`Tests/golden/journey_sound.config.json`). It is to be run before every release, and after every change to the journeys,
the conductor, a piece's plan, the floor or the master's balance.

Old and new, measured the same way (medians):

| | Noctuary old | new | Empyrean old | new | Zodiacal old | new |
|---|---|---|---|---|---|---|
| step in sound (1 = a random pair) | 1.25 | .57 | .83 | .47 | .89 | .52 |
| last step to the first | 1.35 | .50 | .80 | .44 | 1.03 | .45 |
| tones shared by neighbouring scales | .52 | .81 | .56 | .76 | .49 | .75 |
| jump in loudness, median / 90 %, dB | 1.2 / 3.9 | .2 / 1.0 | 3.4 / 10.2 | 1.2 / 2.9 | 3.3 / 7.8 | 1.2 / 2.7 |

In Empyrean and Zodiacal one engine plays through a journey. Until now the key of a step did not reach the conductor
there, and a new tuning was noticed only at the next piece. Both are repaired: with the tuning the conductor goes to the
step's key.

## 5. A night

The night director (`NightDirector.h`, Noctuary and Empyrean) composes along two curves. Stillness moves in waves of
about ninety minutes, brightness in waves of two and a quarter hours, so the two never keep step. The waves are highest
in the first third and stand at a quarter of that after two thirds of the night: the emptiest part, thin and not silent.
Stays are shorter while one falls asleep and a third longer in the deep. The morning is the last 30 to 45 minutes.

## 6. Left out

* **A planned silence** -- see above.
* **A steady pulse and cadences V -- I**: outside the genre, and the owner does not want them.
* **A fixed ninety-minute wave as a sleep cycle**: a sleeper's cycles are of unequal length and not in phase with a clock.
  The waves are there for the form, not as a promise about sleep.

## 7. Sources

Form and perception: [Smalley 1997](https://www.yorku.ca/vannort/smalley-spectromorphology.pdf),
[Thoresen 2007](http://www.musicandmeaning.net/issues/showArticle.php?artID=4.3),
[Farbood 2012](https://bpb-us-e1.wpmucdn.com/wp.nyu.edu/dist/f/11865/files/2020/08/Farbood_2012_Musical_Tension.pdf),
[Farbood 2016](https://bpb-us-e1.wpmucdn.com/wp.nyu.edu/dist/f/11865/files/2020/08/Farbood_MP_2016_Memory_after_Modulation.pdf),
[Tillmann & Bigand 2004](https://lead.ube.fr/wp-content/uploads/2023/09/000126-the-relative-importance-of-local-and-global-structures-in-music-perception.pdf).

Harmony: [Murphy 2006](https://mtosmt.org/issues/mto.06.12.2/mto.06.12.2.murphy.html),
[Lahdelma & Eerola 2016](https://doi.org/10.1177/2041669516655812),
[Eerola & Lahdelma 2022](https://doi.org/10.3758/s13423-021-02033-5),
[Harrison & Pearce 2020](https://doi.org/10.1037/rev0000169),
[Marjieh et al. 2024](https://pmc.ncbi.nlm.nih.gov/articles/PMC11258268),
[Gebhardt et al. 2016](https://www.mdpi.com/2076-3417/6/5/123).

Order: [Kell & Tzanetakis 2013](https://archives.ismir.net/ismir2013/paper/000210.pdf),
[Bittner et al. 2017](https://archives.ismir.net/ismir2017/paper/000086.pdf),
[Kim et al. 2020](https://ar5iv.labs.arxiv.org/html/2008.10267).

Night: [Rich, sleep concerts](http://www.rrich.com/robertrich/rrfaqsleep1.html),
[Basner et al. 2006](https://doi.org/10.1121/1.2184247), [Busby 1994](https://doi.org/10.1111/j.1469-8986.1994.tb01038.x),
[Cajochen et al. 2024](https://doi.org/10.1016/j.sleh.2023.09.002).
