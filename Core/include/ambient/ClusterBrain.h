/**
 * @file ClusterBrain.h
 * @brief Cluster Brain: the generative "sleep concert" conductor.
 *
 * Slowly starts and stops notes of the current scale around a wandering root,
 * weighted by interval consonance. Emits note events; the engine turns them into
 * voices with their long envelopes. Header-only (templated callbacks), no allocation.
 *
 * Where it sits. The engine owns two conductors (Engine::m_brain for the foreground cluster and
 * m_brain2 for the background one, on the first's root plus an interval) and ticks each of them
 * once per control block from Engine::process, on the audio thread, through ClusterBrain::update;
 * the knobs arrive in a BrainParams the engine fills from the parameters (EngineControl.cpp), and
 * every decision leaves as a BrainEvent that the engine's lambda turns into startNote or stopNote.
 * The crossfade between two presets is the one place the conductor is touched from the message
 * thread: soundingNotes() reads the chord out of the engine that leaves and adopt() hands it to
 * the one that arrives (Engine::adoptCluster).
 *
 * What the file holds, in order: the mode and the partial template the conductor judges timbre
 * with; the psychoacoustic measures it weighs a candidate note by -- Sethares' spectral roughness
 * and the consonance made of it, the scale a timbre asks for (makeTimbreScale, which is also how
 * the engine builds its Timbre scale), Terhardt's harmonicity of a whole chord, the
 * Krumhansl-Kessler key profiles and the key found with them, Tymoczko's evenness; the knobs
 * (BrainParams); the event; and the conductor itself. Every measure is written so that a knob at
 * its default changes nothing, down to the random stream, because the library's presets were
 * rendered and measured before most of the knobs existed. The comments cite the user's rule book
 * of 12.09.2026 by section (R6.1, Anti 2, G3, table 2): those are the rules the conductor was made
 * to keep, and the measurements beside them are what it did before and after.
 *
 * @note One conductor for the family (20.11.2026, plan A1): Noctuary, Empyrean and Zodiacal each check in this file,
 *       generated from the canonical `Tools/family/ClusterBrain.h.in` (home of record: Noctuary's repository) by
 *       `python Tools/family/sync_brain.py --product ambient --out <this file>`. Never edit a copy by hand: edit
 *       the canonical file, run the sync in each repository, commit each; the ctest brain_in_sync fails on a copy
 *       that differs from what the sync writes.
 * @author Rene Weller
 */
#pragma once
#include "Dsp.h"
#include "Tuning.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>   // the timbre scale names itself
#include <initializer_list>

namespace ambient
{

/**
 * @brief How the conductor works.
 *
 * Free is what it has always done: notes start and stop on their own
 * timers, so the cluster breathes but never really moves. Chords keeps the cluster full and
 * exchanges exactly one voice at a time, choosing the new note for how it sits against the ones
 * that stay and for how far that voice has to travel -- which is voice leading, and it is what
 * makes a drone shift into a new chord instead of merely churning.
 *
 * Free is what every preset in the library selects; the same names serve the Autoplay parameter
 * (Params.cpp, BrainModeNames).
 */
enum class BrainModeE : int
{
    FREE = 0,
    CHORDS,
    COUNT
};
/** @var BrainModeE::FREE
 *  @brief Notes start and stop on their own timers; the cluster breathes around its root. */
/** @var BrainModeE::CHORDS
 *  @brief The cluster is kept full and one voice at a time is exchanged for the best-fitting note within its voice-leading allowance. */
/** @var BrainModeE::COUNT
 *  @brief Number of modes, for the tables. */
constexpr int NumBrainModes = static_cast<int>( BrainModeE::COUNT );   ///< entries of BrainModeNames
extern const char *const
    BrainModeNames[NumBrainModes];   ///< "Free", "Chords" -- the choice names of the parameter (Params.cpp)

/**
 * @brief The spectrum the conductor judges intervals with when Timbre is up: the partial template of
 * the voice as it stands -- the same tilt, odd/even weight, brightness window and inharmonic
 * stretch the bank renders with -- as frequency ratios to the fundamental and amplitudes.
 *
 * The engine fills one from the voice parameters whenever they change (EngineControl.cpp,
 * m_brainSpec) and points both conductors' BrainParams::spectrum at it; makeTimbreScale builds the
 * Timbre scale from the same template, and the editor draws it.
 */
struct BrainSpectrum
{
    static constexpr int Max = 12;      ///< the most partials a template holds
    int                  m_count = 0;   ///< partials in use, 0 .. Max; at 0 the conductor falls back to the ratio score
    double               m_ratio[Max] = {};   ///< f_h / f0, including the stiff-string stretch
    double               m_amp
        [Max] = {};   ///< amplitude of each partial, linear and relative to one another; the scale does not matter, spectralConsonance normalises
};

/**
 * @brief Sethares' sensory roughness of two tones that share this partial template.
 *
 * Roughness of two tones with this template at f1 and f2, after Sethares (1993, 2005), which is
 * Plomp and Levelt's curve for a pair of pure tones summed over every pair of partials:
 *     d(x) = a1 a2 (exp(-b1 s x) - exp(-b2 s x)),  s = d* / (s1 min(f) + s2),
 *     b1 = 3.5, b2 = 5.75, d* = 0.24, s1 = 0.021, s2 = 19
 * so that the peak of the roughness sits at about a quarter of a critical bandwidth whatever the
 * register. Pairs more than a few critical bandwidths apart contribute nothing and are skipped.
 * @param[in] f1  fundamental of the first tone, Hz
 * @param[in] f2  fundamental of the second tone, Hz
 * @param[in] sp  the partial template both tones are sounded with
 * @return the summed roughness, non-negative, in the square of the template's amplitude units; not normalised, so
 *         compare only values made with the same template
 */
inline double spectralRoughness( double f1, double f2, const BrainSpectrum &sp )
{
    double d = 0.0;
    for ( int i = 0; i < sp.m_count; ++i )
    {
        const double fa = f1 * sp.m_ratio[i];
        for ( int j = 0; j < sp.m_count; ++j )
        {
            const double fb = f2 * sp.m_ratio[j];
            const double lo = fa < fb ? fa : fb;
            const double x = std::fabs( fb - fa );
            const double s = 0.24 / ( 0.021 * lo + 19.0 );
            const double u = s * x;
            if ( u > 2.0 ) continue;   // exp(-3.5 * 2) is under a thousandth
            d += sp.m_amp[i] * sp.m_amp[j] * ( std::exp( -3.5 * u ) - std::exp( -5.75 * u ) );
        }
    }
    return d;
}

/**
 * @brief The Plomp-Levelt roughness of a spectrum that was measured: n peaks, normalised to describe
 *        the shape of the sound rather than its level.
 *
 * The same curve over a spectrum that was measured rather than one that was assumed: n peaks at
 * f[i] with amplitude a[i]. Normalised by the square of the total amplitude, so it describes the
 * shape of the sound and not how loud it is -- 0 for a single tone or a pure octave, and up where
 * partials sit a few tens of hertz apart and beat. The library's map reads a preset's roughness
 * with it; the conductor uses the template form above, and both are the same Plomp-Levelt curve.
 * @param[in] f  frequencies of the peaks, Hz, in any order
 * @param[in] a  their amplitudes, linear, same length as @p f
 * @param[in] n  how many peaks
 * @return the normalised roughness, 0 for no beating at all; 0 as well when the amplitudes sum to nothing
 */
inline double peakRoughness( const double *f, const double *a, int n )
{
    double d = 0.0, sum = 0.0;
    for ( int i = 0; i < n; ++i ) sum += a[i];
    for ( int i = 0; i < n; ++i )
        for ( int j = i + 1; j < n; ++j )
        {
            const double lo = f[i] < f[j] ? f[i] : f[j];
            const double x = std::fabs( f[j] - f[i] );
            const double u = 0.24 / ( 0.021 * lo + 19.0 ) * x;
            if ( u > 2.0 ) continue;
            d += a[i] * a[j] * ( std::exp( -3.5 * u ) - std::exp( -5.75 * u ) );
        }
    return sum > 1.0e-12 ? 2.0 * d / ( sum * sum ) : 0.0;
}

/**
 * @brief The scale a timbre asks for.
 *
 * This is the central claim of Sethares (Tuning, Timbre, Spectrum, Scale, 2005), and it runs the
 * other way round from how an instrument is normally built. A scale is not a thing you choose and
 * then find a sound for; to a given spectrum there BELONGS a set of intervals at which that
 * spectrum, sounded against a transposed copy of itself, is least rough. Play those intervals and
 * the partials line up; play others and they beat. For a harmonic spectrum those intervals are
 * just intonation -- which is why just intonation exists at all, rather than because the numbers
 * are small. For an inharmonic one they are somewhere else entirely, and the ordinary scales are
 * as arbitrary there as a gamelan's would be on a piano.
 *
 * The curve is the roughness of the timbre against itself transposed, swept across the octave;
 * the scale is where it dips. Nothing here is a table: change the Tilt or the Inharmonic knob and
 * the tuning follows the sound.
 *
 * Measured on this instrument's own spectrum: for the plain harmonic setting the minima land on
 * 5/4, 4/3, 3/2, 8/5, 5/3 and 7/4 to within a cent, and on 7/5 and 10/7 in the tritone. Turn
 * Inharmonic up and only 4/3 survives.
 *
 * Called by the engine on the message thread whenever the template changes (EngineControl.cpp,
 * the Timbre scale slot); four hundred roughness evaluations, no allocation.
 * @param[in]  sp      the partial template to find the scale of
 * @param[out] out     receives the scale: period 2, ratios ascending from 1.0, named "Timbre (n)"; left as an empty
 *                     FixedScale when the function returns false after reaching it
 * @param[in]  want    how many dips to keep at most (the least rough ones), capped at FixedScale::Max - 1
 * @param[in]  baseHz  the fundamental the sweep is made at; the curve depends on the register through the critical
 *                     bandwidth, so middle C is the reference
 * @return true when a scale of at least two degrees (the unison and one dip) was made
 * @pre called on the message thread
 */
inline bool makeTimbreScale( const BrainSpectrum &sp, FixedScale &out, int want = 12,
                             double baseHz = MiddleC )
{
    if ( sp.m_count <= 0 ) return false;
    // Three cents is close enough for finding a dip and cheap enough to do while the sound runs;
    // where a dip is found, three points around it fit a parabola and give the bottom to well
    // under a cent.
    constexpr int Step = 3, Points = 1200 / Step;
    double        d[Points + 2];
    for ( int k = 0; k <= Points; ++k )
        d[k] = spectralRoughness( baseHz, baseHz * std::pow( 2.0, ( k * Step ) / 1200.0 ), sp );

    struct Dip
    {
        double m_cents, m_depth;
    };
    Dip dips[Points];
    int n = 0;
    for ( int k = 1; k < Points; ++k )
    {
        if ( !( d[k] < d[k - 1] && d[k] <= d[k + 1] ) ) continue;
        const double a = d[k - 1], b = d[k], c = d[k + 1];
        const double den = a - 2.0 * b + c;
        const double off = std::fabs( den ) > 1.0e-18 ? clampv( 0.5 * ( a - c ) / den, -0.5, 0.5 ) : 0.0;
        dips[n].m_cents = ( k + off ) * Step;
        dips[n].m_depth = b;
        ++n;
    }
    if ( n < 2 ) return false;   // a spectrum with almost no minima has no scale
    // The least rough dips are the ones worth having. Insertion sort: n is at most a few dozen.
    for ( int i = 1; i < n; ++i )
    {
        const Dip v = dips[i];
        int       j = i - 1;
        while ( j >= 0 && dips[j].m_depth > v.m_depth )
        {
            dips[j + 1] = dips[j];
            --j;
        }
        dips[j + 1] = v;
    }
    int keep = n < want ? n : want;
    if ( keep > FixedScale::Max - 1 ) keep = FixedScale::Max - 1;
    double cents[FixedScale::Max];
    for ( int i = 0; i < keep; ++i ) cents[i] = dips[i].m_cents;
    for ( int i = 1; i < keep; ++i )
    {   // back into pitch order
        const double v = cents[i];
        int          j = i - 1;
        while ( j >= 0 && cents[j] > v )
        {
            cents[j + 1] = cents[j];
            --j;
        }
        cents[j + 1] = v;
    }
    out = FixedScale{};
    out.m_period = 2.0;
    out.m_ratios[0] = 1.0;
    int m = 1;
    for ( int i = 0; i < keep && m < FixedScale::Max; ++i )
    {
        if ( cents[i] < 8.0 || cents[i] > 1192.0 ) continue;   // the unison and the octave are already there
        if ( m > 0 && cents[i] - ( 1200.0 * std::log2( out.m_ratios[m - 1] ) ) < 8.0 )
            continue;   // and no two degrees a hair apart
        out.m_ratios[m++] = std::pow( 2.0, cents[i] / 1200.0 );
    }
    out.m_count = m;
    std::snprintf( out.m_name, sizeof( out.m_name ), "Timbre (%d)", m );
    return m >= 2;
}

/**
 * @brief The spectral roughness turned into a consonance in 0 .. 1, on the scale of intervalConsonance().
 *
 * The roughness turned into a consonance in 0..1 that sits on the same scale as
 * intervalConsonance(): 1 for a tone against itself, about a tenth for a semitone. The semitone
 * is the yardstick because it is the roughest interval a scale contains, and measuring against
 * it rather than against a fixed number keeps the score meaningful for a soft timbre with few
 * partials and for a bright one alike.
 * @param[in] f1  the reference tone, Hz; the semitone yardstick is measured above it
 * @param[in] f2  the tone judged against it, Hz
 * @param[in] sp  the partial template; an empty one answers 1
 * @return consonance 0.05 .. 1 -- floored at 0.05 so that no interval is ever quite impossible
 */
inline double spectralConsonance( double f1, double f2, const BrainSpectrum &sp )
{
    if ( sp.m_count <= 0 ) return 1.0;
    const double d =
        spectralRoughness( f1, f2, sp ) - spectralRoughness( f1, f1, sp );   // less the tone's own roughness
    const double ref = spectralRoughness( f1, f1 * 1.0594630943592953, sp ) - spectralRoughness( f1, f1, sp );
    if ( ref <= 1.0e-12 ) return 1.0;
    const double c = std::exp( -2.3 * ( d > 0.0 ? d : 0.0 ) / ref );
    return c < 0.05 ? 0.05 : c;
}

/**
 * @brief How strongly a set of tones implies ONE virtual root: harmonicity, in the sense of Terhardt's
 *        virtual pitch (1974, 1979) and Parncutt's root support.
 *
 * This is a different question from
 * whether the tones are pairwise consonant, and the difference is not academic.
 *
 * The conductor scores a chord as the MEAN CONSONANCE OVER ALL PAIRS, and measured on the
 * instrument's own function that rule prefers a stack of fifths (4:6:9, mean 0.233) to a just
 * major triad (4:5:6, 0.212) -- and puts a plain segment of the harmonic series (8:9:10:11:12,
 * 0.165) last of all. Adjacent members of one series make complicated ratios pairwise (9/8,
 * 11/10) however perfectly the set as a whole fits together. For a dyad the two measures agree,
 * which is why this went unnoticed; for five voices they invert.
 *
 * The measure: try every fundamental that could hold the set -- the lowest tone divided by one
 * to sixteen -- assign each tone to its nearest harmonic, and score how cleanly it sits there,
 * weighted so that a tone on a low harmonic supports the root far more than one high up.
 *
 * Two rules keep the trivial answers out, and both were put there because the first version gave
 * them. A tone may not share a harmonic number with another: several tones crammed onto one
 * harmonic is a cluster, not a fit. And a candidate root supported by fewer than two tones does
 * not count at all, because every tone is the first harmonic of itself -- without that rule a
 * semitone cluster scored as high as a just major triad, and a bare tritone scored higher than
 * both.
 *
 * Read by both draws of the conductor when Harmonic is up, once per candidate note with the
 * chord it would make, so it is written to be cheap: sixteen roots by n tones, no allocation.
 *
 * The prime limit (25.09.2026, the review against ambient harmony, finding F2a). Weighted by
 * harmonic number alone, the measure pulls every dark family towards the major triad: 4:5:6 is
 * the most harmonic set there is, and the dark families were being asked to find it while their
 * Thirds knob told them to avoid it. So a harmonic whose number holds the prime five (5, 10, 15,
 * 20, 25, 30) counts w5 times as much, and one holding seven (7, 14, 21, 28) w7 times; the
 * conductor sets w5 from Thirds and w7 from Seventh, both one at their defaults.
 * @param[in] freqs  the tones of the chord, Hz, in any order
 * @param[in] n      how many; fewer than two have no root and score 0
 * @param[in] w5     the weight of a harmonic whose number holds the prime five; 1 leaves it as it was
 * @param[in] w7     the weight of one holding the prime seven
 * @return 0 .. 1, the best root's mean fit per tone (about 1 for a low, clean harmonic segment, near 0 for a set no
 *         series can hold); 0 for a non-positive frequency
 */
inline double chordHarmonicity( const double *freqs, int n, double w5 = 1.0, double w7 = 1.0 )
{
    if ( n < 2 ) return 0.0;
    constexpr double Cents = 25.0;   // how far off a harmonic a tone may sit and still support the root
    constexpr int    MaxHarmonic = 32, MaxSub = 16;
    double           fmin = freqs[0];
    for ( int i = 1; i < n; ++i )
        if ( freqs[i] < fmin ) fmin = freqs[i];
    if ( !( fmin > 0.0 ) ) return 0.0;
    double best = 0.0;
    for ( int k = 1; k <= MaxSub; ++k )
    {
        const double f0 = fmin / k;
        double       s = 0.0;
        int          landed = 0;
        unsigned int used = 0;   // a bit per harmonic number, 1..32
        for ( int i = 0; i < n; ++i )
        {
            const int h = static_cast<int>( std::lround( freqs[i] / f0 ) );
            if ( h < 1 || h > MaxHarmonic ) continue;
            const unsigned int bit = 1u << ( h - 1 );
            if ( used & bit ) continue;
            const double cents = std::fabs( 1200.0 * std::log2( freqs[i] / ( h * f0 ) ) );
            const double fit = std::exp( -( cents / Cents ) * ( cents / Cents ) );
            if ( fit < 0.05 ) continue;
            used |= bit;
            ++landed;
            double w = fit / std::log2( 1.0 + h );
            if ( h % 5 == 0 ) w *= w5;
            if ( h % 7 == 0 ) w *= w7;
            s += w;
        }
        if ( landed < 2 ) continue;
        s /= n;
        if ( s > best ) best = s;
    }
    return best;
}

/**
 * @brief How strongly a set of tones implies one common top: utonality, the mirror of chordHarmonicity().
 *
 * The review against ambient harmony (25.09.2026, finding F2b). Harmonicity finds the virtual
 * root under which every tone is an overtone; that measures major and the harmonic series, and a
 * utonal set -- the minor triad as 10:12:15, the subharmonic series 16..8 -- scores low by
 * construction, although it is the sound of the dark families (Lustmord, Inade, Raison d'Etre).
 * This is the same measure turned upside down: every tone an UNDERTONE of a common top f x k,
 * each assigned to its nearest subharmonic number, the same fit, the same weights, the same two
 * rules against the trivial answers. The conductor takes the larger of the two, scaled by Utonal,
 * so a dark family can listen hard for rootedness without being pulled into major.
 * @param[in] freqs  the tones of the chord, Hz, in any order
 * @param[in] n      how many; fewer than two score 0
 * @param[in] w5     the weight of a subharmonic whose number holds the prime five
 * @param[in] w7     the weight of one holding the prime seven
 * @return 0 .. 1, the best top's mean fit per tone; 0 for a non-positive frequency
 */
inline double chordUtonality( const double *freqs, int n, double w5 = 1.0, double w7 = 1.0 )
{
    if ( n < 2 ) return 0.0;
    constexpr double Cents = 25.0;
    constexpr int    MaxSub = 32, MaxTop = 16;
    double           fmax = freqs[0];
    for ( int i = 1; i < n; ++i )
        if ( freqs[i] > fmax ) fmax = freqs[i];
    for ( int i = 0; i < n; ++i )
        if ( !( freqs[i] > 0.0 ) ) return 0.0;
    double best = 0.0;
    for ( int k = 1; k <= MaxTop; ++k )
    {
        const double top = fmax * k;
        double       s = 0.0;
        int          landed = 0;
        unsigned int used = 0;
        for ( int i = 0; i < n; ++i )
        {
            const int u = static_cast<int>( std::lround( top / freqs[i] ) );
            if ( u < 1 || u > MaxSub ) continue;
            const unsigned int bit = 1u << ( u - 1 );
            if ( used & bit ) continue;
            const double cents = std::fabs( 1200.0 * std::log2( freqs[i] / ( top / u ) ) );
            const double fit = std::exp( -( cents / Cents ) * ( cents / Cents ) );
            if ( fit < 0.05 ) continue;
            used |= bit;
            ++landed;
            double w = fit / std::log2( 1.0 + u );
            if ( u % 5 == 0 ) w *= w5;
            if ( u % 7 == 0 ) w *= w7;
            s += w;
        }
        if ( landed < 2 ) continue;
        s /= n;
        if ( s > best ) best = s;
    }
    return best;
}

/**
 * @name One ear instead of many vetoes (plan B1, step 1, 20.11.2026)
 *
 * The conductor weighs an interval by harmonic entropy (intervalConsonance()), whose curve is flat below the fourth --
 * a semitone 0.10, a whole tone 0.13, a major third 0.17 -- and four vetoes with thresholds of their own were added
 * after the fact (againstOther, rubsOwn, stepRubs, the ban on a unison). The functions here are the first step towards
 * one measure in their place: the tension of a note against a set of notes, made of three parts after Harrison and
 * Pearce (Simultaneous consonance in music perception and composition, Psychological Review 127, 2020), whose
 * composite model joins interference between partials, harmonicity and cultural familiarity:
 *   - roughness: Hutchinson and Knopoff (1978) over the voice's own partial template, in the algebraic form of
 *     Bigand, Parncutt and Lerdahl (1996) that Harrison and Pearce use (their best interference model, r = .77): the
 *     critical bandwidth 1.72 f^0.65 at the mean frequency of a pair of partials, g(y) = ((y / 0.25) e^(1 - y / 0.25))^2
 *     for y < 1.2 bandwidths and 0 beyond, summed as a_i a_j g over every pair and divided by the sum of a_i^2;
 *     coinciding partials (within a cent) merge first, so a unison adds nothing. Register dependent by construction;
 *   - harmonicity: chordHarmonicity() of the pair (Terhardt's virtual pitch, Parncutt's root support) at its plain
 *     weights, as the share of an octave's; a unison counts as fully harmonic;
 *   - harmonic entropy: intervalConsonance() as it is. Harrison and Pearce's third part is familiarity, measured on a
 *     corpus of popular music, which this instrument has no corpus for; entropy is a model of how simple a ratio
 *     sounds, of the harmonicity family, so it is weighted at half to count that question less than twice.
 * The weights are not Harrison and Pearce's coefficients (-1.62 and +1.78 on their own scales, which these measures do
 * not share): each part is divided by its standard deviation over the eleven intervals from a minor second to a major
 * seventh at middle C, 12-TET, with the instrument's default template (twelve partials at h^-1.2), so that roughness
 * and harmonicity speak with one voice as in the composite model, entropy with half of one, and the sum is divided by
 * the 2.5 weights: the tension is in those standard deviations. Nothing in the instrument decides with them yet; the
 * conductor reports them through ClusterBrain::M_Ear when a tool asks for it.
 * @{ */
/**
 * @brief The three parts of a tension and the weighted sum, for one pair of tones (pairTension()) or the worst pair of a
 *        set (noteTension()).
 */
struct TensionParts
{
    double m_rough = 0.0;    ///< Hutchinson-Knopoff roughness of the pair less the mean of each tone's own, >= 0
    double m_disharm = 0.0;  ///< 1 - chordHarmonicity of the pair / that of an octave, 0 .. 1; 0 for a unison
    double m_entropy = 0.0;  ///< 1 - intervalConsonance (harmonic entropy, folded into the octave), 0 .. 0.95
    double m_total = 0.0;    ///< the weighted sum, in standard deviations of the middle-C intervals (see above)
};

/**
 * @brief Hutchinson and Knopoff's roughness of a set of partials (1978), in Bigand, Parncutt and Lerdahl's form.
 *
 * Sum over every pair of partials of a_i a_j g(|f_i - f_j| / cbw), cbw = 1.72 ((f_i + f_j) / 2)^0.65 and
 * g(y) = ((y / 0.25) e^(1 - y / 0.25))^2 below 1.2 bandwidths, 0 above, divided by the sum of a_i^2. A pair further
 * apart than 1.2 bandwidths of its upper partial is skipped before the power is taken (the bandwidth at the mean is
 * never wider). Pure arithmetic, no allocation.
 * @param[in] f  frequencies, Hz, any order, positive
 * @param[in] a  amplitudes, linear, same length
 * @param[in] n  how many; at most 4 BrainSpectrum::Max are read
 * @return the roughness, 0 for one partial or none; at most about 0.25 for two pure tones a quarter bandwidth apart
 */
inline double hkRoughness( const double *f, const double *a, int n )
{
    double den = 0.0;
    for ( int i = 0; i < n; ++i ) den += a[i] * a[i];
    if ( den <= 1.0e-24 ) return 0.0;
    constexpr int Most = 4 * BrainSpectrum::Max;   // pairTension() hands in at most two templates
    double        reach[Most];                     // 1.2 critical bandwidths at each partial
    for ( int i = 0; i < n && i < Most; ++i ) reach[i] = 1.2 * 1.72 * std::pow( f[i], 0.65 );
    double num = 0.0;
    for ( int i = 0; i < n && i < Most; ++i )
        for ( int j = i + 1; j < n && j < Most; ++j )
        {
            const double d = std::fabs( f[j] - f[i] );
            if ( d >= ( reach[i] > reach[j] ? reach[i] : reach[j] ) ) continue;
            const double y = d / ( 1.72 * std::pow( 0.5 * ( f[i] + f[j] ), 0.65 ) );
            if ( y >= 1.2 ) continue;
            const double t = y / 0.25, g = t * std::exp( 1.0 - t );
            num += a[i] * a[j] * g * g;
        }
    return num / den;
}

/**
 * @brief The tension of two tones that share a partial template: roughness, harmonicity and harmonic entropy, weighted
 *        (see the group's description).
 *
 * Pure, no allocation: two fixed arrays of 2 BrainSpectrum::Max partials on the stack. An empty template (no voice
 * parameters yet) is taken as a pure tone.
 * @param[in]  fa     one tone, Hz, positive
 * @param[in]  fb     the other, Hz, positive
 * @param[in]  sp     the partial template both are sounded with
 * @param[out] parts  receives the three parts and the sum when not null
 * @return the tension, >= 0, in standard deviations of the middle-C intervals; 0 for a unison, symmetric in fa and fb
 */
inline double pairTension( double fa, double fb, const BrainSpectrum &sp, TensionParts *parts = nullptr )
{
    // Roughness: the pair with coinciding partials merged, less the mean of the two tones by themselves.
    constexpr int M = BrainSpectrum::Max;
    const int     n = sp.m_count > 0 ? ( sp.m_count < M ? sp.m_count : M ) : 1;
    double        f[2 * M], a[2 * M];
    for ( int i = 0; i < n; ++i )
    {
        f[i] = fa * ( sp.m_count > 0 ? sp.m_ratio[i] : 1.0 );
        a[i] = sp.m_count > 0 ? sp.m_amp[i] : 1.0;
    }
    const double ownA = hkRoughness( f, a, n );
    int          m = n;
    double       fbOnly[M], abOnly[M];
    for ( int j = 0; j < n; ++j )
    {
        const double fj = fb * ( sp.m_count > 0 ? sp.m_ratio[j] : 1.0 ), aj = sp.m_count > 0 ? sp.m_amp[j] : 1.0;
        fbOnly[j] = fj;
        abOnly[j] = aj;
        int at = -1;
        for ( int i = 0; i < n && at < 0; ++i )
            if ( std::fabs( fj / f[i] - 1.0 ) < 5.78e-4 ) at = i;   // within a cent: one partial, the amplitudes add
        if ( at >= 0 )
            a[at] += aj;
        else
        {
            f[m] = fj;
            a[m] = aj;
            ++m;
        }
    }
    const double ownB = hkRoughness( fbOnly, abOnly, n );
    double       rough = hkRoughness( f, a, m ) - 0.5 * ( ownA + ownB );
    if ( rough < 0.0 ) rough = 0.0;
    // Harmonicity of the pair, as a share of an octave's (chordHarmonicity of 1:2 is 0.8155); a unison is the most
    // harmonic pair there is, which the chord measure's rule against two tones on one harmonic would score as none.
    const double cents = std::fabs( 1200.0 * std::log2( fb / fa ) );
    double       disharm = 0.0;
    if ( cents >= 25.0 )
    {
        const double pair[2] = { fa, fb };
        disharm = 1.0 - chordHarmonicity( pair, 2 ) / 0.81546487678573;
        if ( disharm < 0.0 ) disharm = 0.0;
    }
    const double entropy = 1.0 - intervalConsonance( fb > fa ? fb / fa : fa / fb );   // the interval, not its inversion
    // Each part in standard deviations of the eleven intervals m2 .. M7 at middle C, 12-TET, default template:
    // roughness 0.1346, disharmony 0.1112, entropy 0.0526 (ambient_brain_audit --ear-calibrate prints them).
    const double total = ( rough / 0.1346 + disharm / 0.1112 + 0.5 * entropy / 0.0526 ) / 2.5;
    if ( parts != nullptr )
    {
        parts->m_rough = rough;
        parts->m_disharm = disharm;
        parts->m_entropy = entropy;
        parts->m_total = total;
    }
    return total;
}

/**
 * @brief The tension of one note against a set of sounding notes: the worst pair.
 *
 * The worst pair rather than the sum, so that one threshold means the same with two voices sounding and with ten --
 * the four vetoes it is to replace each strike a candidate for one pair. Pure, no allocation.
 * @param[in]  fc     the note, Hz, positive
 * @param[in]  set    the sounding notes, Hz; non-positive entries are skipped
 * @param[in]  n      how many; 0 gives 0
 * @param[in]  sp     the partial template
 * @param[out] worst  receives the parts of the worst pair when not null (all 0 for an empty set)
 * @return the largest pairTension() of fc with a member of the set, 0 for an empty set
 */
inline double noteTension( double fc, const double *set, int n, const BrainSpectrum &sp, TensionParts *worst = nullptr )
{
    double best = 0.0;
    if ( worst != nullptr ) *worst = TensionParts{};
    for ( int k = 0; k < n; ++k )
    {
        if ( !( set[k] > 0.0 ) ) continue;
        TensionParts tp;
        const double t = pairTension( fc, set[k], sp, &tp );
        if ( t > best )
        {
            best = t;
            if ( worst != nullptr ) *worst = tp;
        }
    }
    return best;
}
/** @} */

/**
 * @name The tonal hierarchy: how stable each degree of a key feels.
 *
 * Krumhansl and Kessler (1982) measured it. A listener hears a context that establishes a key,
 * then a single probe tone, and rates how well it fits; averaged over listeners the twelve
 * ratings are these two profiles. The tonic stands highest, then the fifth, then the third, then
 * the rest of the scale, then the notes outside it. It is not a rule anybody wrote down -- it is
 * what a set of listeners reported, and it has held up across four decades of replication.
 *
 * The conductor had no notion of a degree at all. It asked how a candidate sounded against what
 * was already sounding, which is a question about intervals, and never how it sat in a key.
 * @{ */
/**
 * @brief The Krumhansl-Kessler profile of a major key.
 * @return twelve ratings on a 1 .. 7 scale, index 0 the tonic and then ascending semitones; a
 *         static table, valid for ever
 */
inline const float *keyProfileMajor()
{
    static const float p[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
    return p;
}
/**
 * @brief The Krumhansl-Kessler profile of a minor key.
 * @return twelve ratings on a 1 .. 7 scale, index 0 the tonic and then ascending semitones (the
 *         minor third at 5.38 is what tells it from the major profile); a static table
 */
inline const float *keyProfileMinor()
{
    static const float p[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };
    return p;
}
/** @} */

/**
 * @brief A tonal hierarchy made from the scale in force rather than from Krumhansl and Kessler.
 *
 * The review against ambient harmony (25.09.2026, finding F1). The Krumhansl-Kessler profiles
 * were measured on major and minor cadences: they put the third third in rank, above the fourth
 * and the second, and they file 11/8, 13/8 and 7/4 as "outside the key". Set on a drone in just
 * intonation that is the wrong context -- the probe-tone studies in drone music (Castellano,
 * Bharucha and Krumhansl 1984; Krumhansl et al. 2000) find the stability following the drone and
 * the scale, not major and minor -- and it pulled the ritual, luminous and space families towards
 * the thirds their own Thirds knob pushed away, and away from the overtone series their scale is.
 *
 * So the profile is made of the scale: each of the twelve semitone bins above the tonic holds the
 * degree of the scale that falls into it, and its stability is that degree's consonance with the
 * tonic (intervalConsonance), mapped so that its spread is the Krumhansl-Kessler one -- the tonic
 * one, the fifth 0.8, the fourth about two thirds, a third about a half, a bin the scale does not
 * reach 0.35. Thirds and Seconds tilt their bins by up to fifteen per cent, so a family that
 * avoids thirds no longer has a key that asks for them. On Harmonic 8-16 the key IS the overtone
 * series; on 12-TET, where major and minor are the right context, the conductor keeps the
 * Krumhansl-Kessler pair.
 */
struct KeyProfile
{
    float m_p[12] = {
        1.0f, 0.35f, 0.35f, 0.35f, 0.35f, 0.35f, 0.35f, 0.35f, 0.35f, 0.35f, 0.35f, 0.35f
    };   ///< stability per semitone above the tonic, the tonic 1
};

/**
 * @brief Whether a scale is twelve-tone equal temperament, where the major and minor profiles are the right context.
 * @param[in] s  the scale
 * @return true for twelve degrees per octave, each within a cent of 2^(i/12)
 */
inline bool isTwelveTet( const FixedScale &s )
{
    if ( s.m_count != 12 || std::fabs( s.m_period - 2.0 ) > 1.0e-9 ) return false;
    for ( int i = 0; i < 12; ++i )
        if ( std::fabs( 1200.0 * std::log2( s.m_ratios[i] ) - 100.0 * i ) > 1.0 ) return false;
    return true;
}

/**
 * @brief Builds the scale's own tonal hierarchy (see KeyProfile).
 * @param[in]  s        the scale in force; its period should be the octave (the conductor does not ask for a key
 *                      otherwise)
 * @param[in]  thirds   the Thirds knob, -1 .. 1: tilts the bins of the thirds and sixths
 * @param[in]  seconds  the Seconds knob, -1 .. 1: tilts the bins of the seconds and sevenths
 * @param[out] out      receives the profile
 */
inline void scaleKeyProfile( const FixedScale &s, float thirds, float seconds, KeyProfile &out )
{
    double best[12];
    for ( double &b : best ) b = -1.0;
    const int n = s.m_count > 0 ? ( s.m_count < FixedScale::Max ? s.m_count : FixedScale::Max ) : 0;
    for ( int d = 0; d < n; ++d )
    {
        const double r = s.m_ratios[d];
        if ( !( r > 0.0 ) ) continue;
        const double cents = 1200.0 * std::log2( r );
        const int    bin = ( ( static_cast<int>( std::lround( cents / 100.0 ) ) % 12 ) + 12 ) % 12;
        const double c = d == 0 ? 1.0 : intervalConsonance( r );
        if ( c > best[bin] ) best[bin] = c;
    }
    for ( int b = 0; b < 12; ++b )
    {
        // The consonance, spread to the Krumhansl-Kessler profile's range: the fifth (0.30) at 0.8,
        // as the listeners put it, and the least consonant degree a scale has (a seventh, 0.12) at
        // 0.45, a power of the consonance in between -- the fourth 0.64, 5/3 0.60, 5/4 0.55, 7/4
        // 0.52, 9/8 0.47 -- and a bin the scale does not reach at 0.35. A first version took
        // 1 + 0.2 ln(c), which left every degree of an eleven-degree scale but the fifth between
        // 0.58 and 0.69: a key with no shape, which Key could not pull towards (measured on
        // JI 7-limit: the key's confidence 0.68 without Key and 0.66 with it).
        float v = best[b] > 0.0 ? static_cast<float>( 0.8 * std::pow( best[b] / 0.302, 0.645 ) ) : 0.35f;
        v = clampv( v, 0.35f, 0.95f );
        if ( b == 3 || b == 4 || b == 8 || b == 9 ) v *= 1.0f + 0.15f * thirds;
        if ( b == 1 || b == 2 || b == 10 || b == 11 ) v *= 1.0f + 0.15f * seconds;
        out.m_p[b] = v;
    }
    out.m_p[0] = 1.0f;
}

/**
 * @brief The pitch class of a frequency, in twelve bins of a hundred cents from an arbitrary anchor.
 *
 * Arbitrary is fine: the key search tries all twelve rotations, so only the intervals matter.
 * Taken from the frequency rather than from the MIDI number because a scale in this instrument
 * need not have twelve degrees -- with consecutive degrees on a nine-tone scale, note % 12 means
 * nothing at all, while cents always mean cents.
 * @param[in] f  frequency in Hz; anything not positive lands in bin 0
 * @return 0 .. 11, bin 0 at middle C (261.63 Hz) and its octaves, rounded to the nearest semitone
 */
inline int pitchClassOf( double f )
{
    if ( !( f > 0.0 ) ) return 0;
    const int semis = static_cast<int>( std::lround( 12.0 * std::log2( f / MiddleC ) ) );
    return ( ( semis % 12 ) + 12 ) % 12;
}

/**
 * @brief How evenly a chord's pitch classes are spread round the octave.
 *
 * Tymoczko (Science, 2006) showed that the chords which can be joined to their transpositions by
 * small voice movements are the nearly even ones -- and that those are, not by coincidence, the
 * chords Western music actually uses. Evenness is therefore not a taste: it is the property that
 * makes a chord able to MOVE. A cluster can only leap.
 *
 * One for a chord whose notes divide the octave equally, zero for one whose notes are all in the
 * same place. Duplicated pitch classes leave a gap of zero, which is exactly right: an octave
 * doubling adds nothing to how the chord is spread.
 * @param[in] freqs  the tones, Hz; non-positive ones are skipped, at most sixteen are counted
 * @param[in] n      how many; fewer than two score 0
 * @return 0 .. 1 as described, with the pitch classes measured in fractional semitones
 */
inline double chordEvenness( const double *freqs, int n )
{
    if ( n < 2 ) return 0.0;
    double pc[16];
    int    m = 0;
    for ( int i = 0; i < n && m < 16; ++i )
    {
        if ( !( freqs[i] > 0.0 ) ) continue;
        double x = std::fmod( 12.0 * std::log2( freqs[i] / MiddleC ), 12.0 );
        if ( x < 0.0 ) x += 12.0;
        pc[m++] = x;
    }
    if ( m < 2 ) return 0.0;
    for ( int i = 1; i < m; ++i )
    {   // insertion sort: m is at most sixteen
        const double v = pc[i];
        int          j = i - 1;
        while ( j >= 0 && pc[j] > v )
        {
            pc[j + 1] = pc[j];
            --j;
        }
        pc[j + 1] = v;
    }
    const double ideal = 12.0 / m;
    double       err = 0.0;
    for ( int i = 0; i < m; ++i )
    {
        const double gap = ( i + 1 < m ) ? pc[i + 1] - pc[i] : 12.0 - pc[m - 1] + pc[0];
        err += std::fabs( gap - ideal );
    }
    const double worst = 24.0 * ( 1.0 - 1.0 / m );   // every note in one place
    return clampv( 1.0 - err / worst, 0.0, 1.0 );
}

/**
 * @brief The key the conductor hears, and how clearly: the answer of findKey().
 *
 * Returned by ClusterBrain::estimatedKey (and Engine::brainKey for the panel) and computed again
 * inside the draws whenever Key is up; the confidence is the correlation itself, so a passage
 * with no key in it reports as much and pulls at nothing (ClusterBrain::keyWeightOf).
 */
struct KeyEstimate
{
    int   m_key = -1;            ///< 0..11 major, 12..23 minor, -1 for nothing heard yet; with modal, 0..11 the tonic
    float m_confidence = 0.0f;   ///< the correlation, -1..1
    bool  m_modal = false;       ///< found against the scale's own profile (KeyProfile) rather than major and minor
    /**
     * @brief Whether the key found is a minor one.
     * @return true for keys 12 .. 23; false for a major key and for none at all
     */
    bool minor() const { return m_key >= 12; }
    /**
     * @brief The tonic of the key found, as a pitch class in pitchClassOf()'s bins.
     * @return 0 .. 11, or -1 while nothing has been heard
     */
    int tonic() const { return m_key < 0 ? -1 : m_key % 12; }
};

/**
 * @brief Which key a distribution of sounding pitch classes is in: the Krumhansl-Schmuckler method.
 *
 * Correlate the distribution against all twenty-four rotated profiles and take the best. The
 * correlation itself is the confidence, and it is worth having: an honest "this is barely a key
 * at all" is exactly what a cluster should report.
 *
 * With a scale's own profile (25.09.2026, see KeyProfile) there are twelve candidates instead of
 * twenty-four: the scale says what the mode is, and only the tonic is looked for.
 * @param[in] weights  twelve weights, one per pitch class in pitchClassOf()'s bins -- the conductor's faded histogram
 *                     of how long each class has been sounding
 * @param[in] modal    the scale's profile, or nullptr for the Krumhansl-Kessler major and minor pair
 * @return the best of the keys with its correlation; key -1 and confidence 0 for silence, or for twelve classes in
 *         perfect balance
 */
inline KeyEstimate findKey( const float *weights, const KeyProfile *modal = nullptr )
{
    double mean = 0.0;
    for ( int i = 0; i < 12; ++i ) mean += weights[i];
    mean /= 12.0;
    double var = 0.0;
    for ( int i = 0; i < 12; ++i ) var += ( weights[i] - mean ) * ( weights[i] - mean );
    KeyEstimate out;
    if ( var < 1.0e-9 ) return out;   // silence, or twelve notes in perfect balance
    const double sd = std::sqrt( var );
    out.m_modal = modal != nullptr;
    for ( int k = 0; k < ( modal != nullptr ? 12 : 24 ); ++k )
    {
        const float *prof = modal != nullptr ? modal->m_p : ( k < 12 ? keyProfileMajor() : keyProfileMinor() );
        const int    rot = k % 12;
        double       pm = 0.0;
        for ( int i = 0; i < 12; ++i ) pm += prof[i];
        pm /= 12.0;
        double pv = 0.0, cov = 0.0;
        for ( int i = 0; i < 12; ++i )
        {
            const double a = weights[( i + rot ) % 12] - mean;
            const double b = prof[i] - pm;
            cov += a * b;
            pv += b * b;
        }
        const double r = cov / ( sd * std::sqrt( pv ) + 1.0e-12 );
        if ( out.m_key < 0 || r > out.m_confidence )
        {
            out.m_key = k;
            out.m_confidence = static_cast<float>( r );
        }
    }
    return out;
}

/**
 * @brief Everything the conductor is told: the knobs of the Cluster Brain and Brain 2 panels, as one
 *        struct handed to ClusterBrain::update on every tick.
 *
 * The engine keeps one per conductor (m_bp and m_bp2), fills it from the parameters on the audio
 * thread (EngineControl.cpp) and passes it by reference; the conductor keeps nothing of it
 * between ticks, so a knob turned is a knob heard at the next decision. Every knob added after the
 * first version is an identity at its default -- the comments say so knob by knob -- because the
 * library's presets were rendered and measured before those knobs existed and must render as they
 * did, down to the random stream. The three small helpers at the end (erbAt, crowding,
 * consonanceOf) are the parts of the scoring that depend on the knobs alone, kept here so that
 * both draws of the conductor ask the same question.
 */
struct BrainParams
{
    bool m_on = true;   ///< the conductor runs; switched off, update() releases every voice once and then does nothing
    BrainModeE m_mode = BrainModeE::FREE;   ///< Free or Chords, see BrainMode
    float      m_voiceLead = 7.0f;          ///< Chords: how far the exchanged voice may move, in semitones
    float      m_chordTension = 0.0f;       ///< 0 = the new note must fit the ones that stay; 1 = anything goes
    float      m_rootMove = 0.0f;           ///< Chords: how often the exchange moves the root as well
    int        m_density = 5;               ///< target number of simultaneous notes
    float      m_rateSeconds = 25.0f;       ///< mean time between events
    /** @brief Hold Min and Hold Max: the shortest and the longest hold a note may draw, in seconds. */
    float
        m_holdMin = 30.0f,
        m_holdMax =
            120.0f;   ///< seconds a note is held in Free mode, drawn between the two (the draw shaped by Spread and Bias, the result scaled by the register role)
    /** @brief Lowest and Highest: the register the conductor may choose from, either order. */
    int   m_low = 36, m_high = 79;   ///< MIDI range for chosen notes
    float m_consonance = 0.7f;       ///< 0 = anything goes (clusters), 1 = strictly consonant
    static constexpr int MaxSrcMul = 6;   ///< entries of m_srcMul
    /// The pitches a note's sources add, as multiples of the note (29.11.2026): a slot an octave up, a fifth over
    /// it. Filled by an engine whose sources may sound off their note (Noctuary); the vetoes weigh each candidate
    /// by all of them (sourcesRub()). Empty: the note alone, as before.
    float m_srcMul[MaxSrcMul] = {};
    int   m_srcMulCount = 0;   ///< how many of m_srcMul are set
    float m_wander = 0.3f;           ///< probability weight for root movement
    /**
     * @brief Timbre: how much of the consonance is judged from the actual spectrum (Sethares) rather
     * than from the ratio alone.
     *
     * 0 is the ratio score the conductor always had.
     */
    float m_timbre = 0.0f;
    /**
     * @brief Even: how strongly the conductor prefers chords whose notes are spread evenly round the
     * octave.
     *
     * Those are the chords that can be joined to their neighbours by small movements
     * rather than leaps (Tymoczko 2006), which is what lets a harmony go somewhere at all.
     * Against Harmonic, which pulls towards low harmonics and octaves, this pulls apart; the two
     * are meant to be set against each other.
     */
    float m_even = 0.0f;
    /**
     * @brief Smooth: which voice moves.
     *
     * The conductor retires the one that has been sounding longest and
     * then looks for its replacement; with this up it tries every voice and keeps the exchange
     * that moves the chord the shortest distance -- the voice-leading distance of Tymoczko's
     * geometry, which for an exchange of one note is exactly the leap that voice makes. In Free
     * mode it reads as the step size of a wandering voice instead: a candidate is weighted by how
     * far it stands from the note chosen before it, so the conductor steps oftener than it leaps.
     */
    float m_smooth = 0.0f;
    /**
     * @brief Blend: how a chord arrives.
     *
     * Rasch (1979) measured the onset asynchrony of ensembles at
     * thirty to fifty milliseconds, and Bregman's rule is that tones starting together are heard
     * as one object while tones starting apart are heard as separate voices. The conductor
     * brings its voices in one at a time, minutes apart, so every voice is its own object. With
     * this up, the notes that fill an empty chord arrive TOGETHER -- within thirty milliseconds
     * at the top, fused into one sound -- rather than one per tick.
     */
    float m_blend = 0.0f;
    /**
     * @brief Cascade: events that cause events.
     *
     * The conductor's clock is a Poisson process -- every
     * gap drawn afresh, nothing remembered -- which is the most even a random clock can be, and
     * nothing in nature is that even: a gust brings gusts, a crack in cooling wood brings more.
     * A Hawkes process (Hawkes 1971) is the model of that: each event lifts the rate by a jump
     * that decays away, so events come in clusters that are caused, not scheduled. The jump is
     * sized so that at full an event breeds 0.65 further events on average (the branching
     * ratio; above 1 the process explodes), which makes the clock fire about three times as
     * often as its base rate. 0 is the clock as it always was.
     */
    float m_cascade = 0.0f;
    /**
     * @name Surprise and Homeostat
     *
     * Surprise and Homeostat: how predictable the music is allowed to become. Predictive-coding
     * accounts of music (Vuust, Koelsch) put listening between two failures: when nothing is
     * ever surprising the ear stops attending, and when everything is it gives up. The
     * conductor keeps a fading histogram of the intervals it has chosen and measures its
     * entropy in bits; Surprise is the entropy it aims for (0 a machine repeating itself, 1 as
     * unpredictable as twelve pitch classes can be), and Homeostat is how hard it leans towards
     * that aim -- when the music has become too predictable the draw is flattened so unlikely
     * notes get their turn, when it has become too random the draw is sharpened towards the
     * best-fitting notes. At Homeostat 0 nothing leans and the conductor is as it always was.
     * @{ */
    float m_surprise = 0.5f;    ///< the interval entropy aimed for, 0 .. 1 of the log2(12) bits twelve classes allow
    float m_homeostat = 0.0f;   ///< how hard the draw leans towards that aim, 0 .. 1; 0 is off
    /** @} */
    /**
     * @name Deja Vu and Loop
     *
     * Deja Vu and Loop: Mutable Instruments' Marbles, in the conductor. A ring of Loop places
     * holds the last notes chosen; each new choice moves one place round it, and with
     * probability Deja Vu the note already there is played again instead of the fresh one --
     * which then does not overwrite it. At 1 the loop plays round and round; below it, new
     * notes seep into the loop at a rate the knob sets, so a figure comes back and slowly
     * mutates. A note the ring offers that is still sounding is passed over for the fresh one.
     * 0 draws nothing from the random stream: the conductor is as it always was.
     * @{ */
    float m_dejavu = 0.0f;   ///< probability, 0 .. 1, that the ring's note is played instead of the fresh one
    int m_loop = 8;   ///< places in the ring, 1 .. ClusterBrain::Ring (16): the length of the figure that can come back
    /** @} */
    /**
     * @name Spread and Bias
     *
     * Spread and Bias: the shape of the conductor's random draws (velocity, how long a note
     * holds), after Marbles again. Spread at 0.5 leaves the draw uniform; towards 0 it gathers
     * round the middle, towards 1 it is pushed to the extremes -- a bimodal draw, so notes are
     * soft or loud and short or long, seldom in between. Bias moves the centre: positive draws
     * higher, negative lower. Both are identities at their defaults.
     * @{ */
    float m_spread = 0.5f;   ///< 0 .. 1, 0.5 uniform, below gathers round the middle, above pushes to the extremes
    float m_bias = 0.0f;     ///< -1 .. 1, moves the centre of the draw up (positive) or down; 0 leaves it
    /** @} */
    /**
     * @brief The draw, shaped.
     *
     * Written so that the default returns u untouched, bit for bit.
     * @param[in] u  a uniform draw in [0, 1) from the conductor's stream
     * @return the draw pushed by Spread towards the middle or the extremes and by Bias up or down, still in 0 .. 1
     */
    float shaped( float u ) const
    {
        if ( m_spread == 0.5f && m_bias == 0.0f ) return u;
        float       v = u - 0.5f;
        const float a = std::fabs( 2.0f * v );
        const float k =
            m_spread < 0.5f ? 1.0f + ( 0.5f - m_spread ) * 6.0f : 1.0f / ( 1.0f + ( m_spread - 0.5f ) * 6.0f );
        v = ( v < 0.0f ? -0.5f : 0.5f ) * std::pow( a, k );
        float w = clampv( v + 0.5f, 0.0f, 1.0f );
        if ( m_bias != 0.0f ) w = std::pow( w, std::pow( 2.0f, -2.0f * m_bias ) );
        return clampv( w, 0.0f, 1.0f );
    }
    /**
     * @brief Key: how strongly the conductor prefers the stable degrees of the key it finds itself in.
     *
     * Nothing sets that key -- it is measured from what has actually been sounding, weighted by
     * how long, which for an instrument whose notes last minutes is the only weighting that means
     * anything. Turn it up and the music acquires a home it keeps returning to; leave it at zero
     * and the conductor hears intervals and no key at all, as it always did.
     */
    float m_key = 0.0f;
    /**
     * @brief Harmonic: how much the choice is judged by how well the WHOLE resulting chord fits one
     * harmonic series, rather than only by how its pairs sound.
     *
     * Listeners' preferences track
     * harmonicity at least as strongly as they track the absence of beating (McDermott, Lehr and
     * Oxenham 2010), and the two models are combined in the current accounts (Harrison and Pearce
     * 2020). 0 is the pairwise judgement the conductor always had.
     */
    float m_harmonic = 0.0f;
    /**
     * @brief Spacing: how strongly the conductor avoids putting a note within a critical band of one
     * that is already sounding.
     *
     * Two tones closer than about an equivalent rectangular bandwidth
     * excite overlapping regions of the cochlea, and the ear fuses them into one rough sound
     * instead of hearing two (Glasberg and Moore 1990; Bregman 1990). Negative values seek that
     * crowding out instead, which is what a cluster is. 0 leaves the choice as it was.
     */
    float m_spacing = 0.0f;
    // ---- the register roles, and the intervals that belong to them (12.09.2026)
    /**
     * @name The register roles, and the intervals that belong to them
     *
     * A conductor that draws a note from one weighted list treats the bottom of its register like
     * the top, and the ear does not: two tones a third apart are a chord at C4 and mud at C2,
     * because the critical band is a fixed fraction of the frequency and therefore an enormous
     * interval down there. These say so. All of them do nothing at their defaults.
     * @{ */
    float m_layers = 0.0f;       ///< 0: the register weight as it was. 1: a voice at the bottom, most
                                 ///< in the body, few on top -- and at most two notes to an octave, one
                                 ///< below MIDI 36.
    float m_bassHold = 1.0f;     ///< multiplies the hold of the lowest sounding voice: the foundation
                                 ///< lies while what stands on it moves.
    float m_topSoft = 0.0f;      ///< velocity falls with height: at 1 the top of the register arrives
                                 ///< at half the velocity of the bottom.
    float m_lowSpacing = 0.0f;   ///< the minimum interval grows as the register falls: an octave below
                                 ///< MIDI 36, a fifth to 47, a minor third to 59, a second to 71.
    int m_thirdFloor = 0;        ///< no third is chosen below this note (0: off). A third in the bass
                                 ///< is the single most reliable way to make a drone muddy.
    float m_leading = 0.0f;      ///< penalises the semitone under a sounding root: it pulls somewhere,
                                 ///< and this music has nowhere to go.
    float m_thirds = 0.0f;       ///< -1 avoids thirds, +1 seeks them. Judged against every sounding
                                 ///< note, not against the root alone -- a tone that is a fifth to the
                                 ///< bass and a second to a middle voice IS a second.
    float m_seconds = 0.0f;      ///< the same knob for seconds and ninths, judged against every sounding note as
                                 ///< the thirds are: -1 avoids them (the minor second and the major seventh at full
                                 ///< weight, the major second at a third of it), +1 seeks them, which counts only
                                 ///< above the third floor and MIDI 60 -- a second is a colour up there and mud below.
    float m_seventh = 0.0f;      ///< lifts the minor seventh, which in a just scale is 7/4: the one
                                 ///< interval that fuses with the root instead of pressing against it.
    /** @} */
    // ---- what the clock may and may not do (12.09.2026)
    /**
     * @name What the clock may and may not do
     *
     * The guards on the conductor's timing (rule book sections 5 and 7): what may begin or end
     * when, and how a change is spread over time. All of them do nothing at their defaults.
     * @{ */
    float m_rateBreath = 0.0f;      ///< the mean gap breathes between half and double on its own curve
    float m_breathPeriod = 10.0f;   ///< minutes for one breath
    float m_overlap = 0.0f;         ///< seconds a voice keeps sounding after the one replacing it began
    bool  m_onsetGuard = false;     ///< two onsets are either inside 30 ms or at least 3 s apart
    float m_releaseGap = 0.0f;      ///< seconds between two note-offs
    /// The sound's release, s (-43 dB after it): how long a note let go is still heard, and weighed against the
    /// candidates (ClusterBrain::tailWeight, 22.12.2026). 0: only the notes held are, as it was.
    float m_tailSeconds = 0.0f;
    float m_retrigger = 0.0f;       ///< seconds a pitch must rest before it may be chosen again
    float m_densitySlew = 0.0f;     ///< minutes a change of density is spread over, one voice at a time
    float m_silence = 0.0f;         ///< chance of an empty pause at a root change
    float m_silenceLen = 20.0f;     ///< its length in seconds, give or take a third
    /** @} */
    // ---- root and long form (12.09.2026)
    /**
     * @name Root and long form
     *
     * Where the root may go, how a change is announced, and the pull back home over the hours
     * (rule book section 6). All of them do nothing at their defaults.
     * @{ */
    int   m_rootSteps = 0;       ///< 0 Any, 1 Fifths, 2 Diatonic (R6.2 priorities), 3 Falling
    float m_rootDown = 0.0f;     ///< the lean of the root's step: + leans the move downwards, - upwards
    float m_pivot = 0.0f;        ///< seconds of the changeover window: common tone, new root, old goes
    float m_home = 0.0f;         ///< pull back towards the root the night began on
    float m_homeTime = 60.0f;    ///< minutes after which that pull is at its strongest
    float m_memory = 0.0f;       ///< minutes in which a chord already heard may not return
    float m_degreeSwap = 0.0f;   ///< chance a root change also exchanges one degree of the supply
    /**
     * @brief Root Every (13.11.2026): the shortest time a root stands, seconds -- R6.1's four minutes by default; the
     *        root must move after three times it (R6.1's twelve). Robert Rich's recordings, measured, change their
     *        harmony every four seconds or so; a sleep concert built on them wants its root to move within a minute
     *        or two, not a quarter of an hour.
     */
    float m_rootEvery = 240.0f;
    /**
     * @brief Frame (25.11.2026): how strictly the notes keep to one chord at a time over a pedal (ClusterBrain::Frame).
     *        0 weighs every note on its own, as before; 1 lets nothing under 100 Hz sound but the centre, nothing
     *        under 200 Hz but the centre and its fifth, and nothing above outside the chord in force.
     */
    float m_frame = 0.0f;
    /**
     * @brief Form (27.11.2026): how far a piece follows its form (ClusterBrain::pieceArc()) -- the events gather where
     *        it stands highest (formPace()), and at its edges up to half of Density's voices go, never under three
     *        (formDensity(); a Density of three or less keeps its voices). At 0 as before.
     */
    float m_form = 0.0f;
    /**
     * @brief Answer (27.11.2026), read by a conductor that follows another's frame: how far it waits for the leader to
     *        speak and then answers, rather than keeping its own clock. 0 as before.
     */
    float m_answer = 0.0f;
    /**
     * @brief Pace (27.11.2026): how often anything begins -- the mean gap between events, the shortest gap, the holds
     *        and the frame's dwell are all divided by it, so as many voices sound as before and they change Pace times
     *        as often. 1 as before. The library's conductors begin a note a minute between them; the pieces' lengths
     *        (minutes, from the albums) stay.
     */
    float m_pace = 1.0f;
    /**
     * @brief Bass Move (27.11.2026): the chance that a pendulum's or a loop's bass goes with its chords' roots rather
     *        than lying on the centre as a pedal -- under 100 Hz still one tone alone and to 200 Hz it and its fifth
     *        (Rene's rule), but the chord's root, not the piece's. 0 as before: a pedal for the whole piece. Measured
     *        against 23 reference pieces the pitch classes over 200 Hz moved as theirs did (0.40 against 0.41 after
     *        thirty seconds), those under it not at all (0.00 against 0.35).
     */
    float m_bassMove = 0.0f;
    /**
     * @brief Harmony (30.12.2026): which kinds of piece the frame plays: 0 as before; 1 Deep, 2 Mystic, 3 Dark, 4 Light
     *        -- every piece is then one of that kind's figures (ClusterBrain::figure()) as far as the tuning holds one,
     *        else as before; 5 Auto (31.12.2026): not quite every second piece is a figure, of a kind that goes with
     *        the scale's mood and without a minor second, a major seventh or a minor ninth in any of its chords.
     */
    int m_pieceKind = 0;
    int m_figure = 0;          ///< only this figure, 1 .. ClusterBrain::Figures, for tests and samples; 0: drawn
    bool m_bassFixed = false;  ///< the engine's foundation has a pedal of its own: no figure whose bass walks
    /**
     * @brief Shape (31.12.2026): how a piece goes from its beginning to its end (ClusterBrain::PieceShapeE). -1 as
     *        before, one arch for every piece; 0 Auto: each piece another shape than the two before it; 1 .. a shape by
     *        its number. In force with Form alone.
     *
     * Why: in recordings of (dark) ambient, space ambient and drone the loudest twelfth lies anywhere; about a quarter
     * are nearly level, a fifth rise and fall, others begin quietly and stay, wear away or grow to the end. Analyses
     * and the artists themselves name about a dozen forms, the single arch one of them (docs/ARRANGEMENT.md).
     */
    int m_shape = -1;
    /**
     * @brief Rests (31.12.2026): how much steps out of a piece and comes back -- the second conductor for a part of it,
     *        the bass under 100 Hz for one to two and a half minutes, the foreground between its episodes. Never all of
     *        them at once and never silence: one piece goes over into the next (the user, 31.12.2026). 0 as before:
     *        whoever plays plays on.
     */
    float  m_rests = 0.0f;
    double m_stay = 0.0;          ///< seconds until this preset leaves (a journey's step); a piece ends there. 0: unknown
    int    m_scaleSerial = 0;     ///< counts the changes of the scale or its key where one engine plays through a journey: the frame reads its tones anew
    /** @} */
    // ---- the review against ambient harmony (25.09.2026)
    /**
     * @name What the review against ambient harmony added
     *
     * The conductor was built from tonal music psychology -- major and minor, twelve equal steps,
     * the octave, interval classes -- and set on modal, just, register-bound drone music. The
     * review of 25.09.2026 found where the two part company; these are the knobs and the facts
     * about the tuning its fixes need.
     * @{ */
    /**
     * @brief Root Targets: which intervals the root's next step is drawn from, and how often.
     *
     * 0 Classic: the six the conductor always drew from, alike -- fifth, fourth, the two thirds,
     * the two sixths; median steps, which are film music and Neo-Romanticism more than drone.
     * 1 Modal: the fifth 40 %, the fourth 30 %, the whole tone up and down 25 % (Roach's Dorian
     * pendulum, I-bVII, the Berlin School), the rest 5 %. 2 Mediant: the luminous family's, the
     * thirds and sixths 30 %. 3 Phrygian: the falling semitone (bII-I) a fifth of the time.
     */
    int   m_rootTargets = 1;
    float m_utonal =
        0.0f;   ///< Utonal: Harmonic also hears undertone sets (chordUtonality), 0 overtone only .. 1 the larger of the two
    float m_series =
        0.0f;   ///< Series: the Harmonic Cloud -- candidates pulled to the harmonics of the root's fundamental, 1/h, the prime limit of Thirds and Seventh
    const FixedScale *m_scale =
        nullptr;   ///< the scale in force (the key profile, the difference tone); null: the Krumhansl-Kessler pair, no check
    double m_scaleRootHz =
        0.0;   ///< the frequency of the scale's first degree, for placing a difference tone in the scale
    bool m_octavePeriodic =
        true;   ///< the scale repeats at the octave; key, even and the memory mean nothing otherwise (F6)
    bool m_consecutive =
        false;   ///< the keyboard walks the scale degree by degree, so a MIDI step is not a semitone and the rules read cents (F6)
    /** @} */
    const BrainSpectrum *m_spectrum =
        nullptr;   ///< the voice's partial template for Timbre, owned by the engine (m_brainSpec); null or empty means the ratio score alone
    const float *m_light =
        nullptr;   ///< Follow Light (Empyrean): per MIDI note a factor on the candidate, from where the landscape is bright (1 leaves it alone); null: none
    /**
     * @name Arrival: no note ends before its attack has brought it in (20.11.2026, plan F1b)
     *
     * Rene: the conductor strikes notes that make no sense under long attack times. Measured over the library (F1):
     * 13591 of 786882 notes ended before their attack was over -- a tone that swells and is gone before it is there.
     * Four paths made almost all of them: Chords' exchange took a young voice (Smooth looks at travel, not at age),
     * Free's retirement when the room is full did the same, the pivot tone of a changeover was let go with the old
     * root's voices at the window's end, and Layers cut the holds of the upper roles below the attack. Each repair is
     * one bit of m_arrive, and every bit is off by default: a library rendered before them renders as it did, down to
     * the random stream. The engine fills m_attack and m_velAttack from the voice's own envelope knobs, so the
     * conductor knows how long each of its voices takes to arrive (attackFor()).
     * @{ */
    static constexpr int ArrivePivot = 1;    ///< Free: the pivot tone is not let go with the old root's voices
    static constexpr int ArriveLayers = 2;   ///< Free: Layers never shortens a hold below the voice's attack
    static constexpr int ArriveChords = 4;   ///< Chords: no exchange of a voice that has not arrived; the decision waits
    static constexpr int ArriveFree = 8;     ///< Free, room full: no voice that has not arrived is retired; it waits
    static constexpr int ArriveAll = 15;     ///< the four repairs together
    static constexpr int ArriveChordsOldest =
        16;   ///< with ArriveChords: when no voice has arrived the oldest goes instead of the decision waiting
    static constexpr int ArriveChordsChangeover =
        32;   ///< Chords, measurement only (not in ArriveAll): the old root's voices are asked to go at a changeover's end
    static constexpr int ArriveChangeoverYoung =
        64;   ///< Free, measurement only (not in ArriveAll): a changeover's end lets no voice go that has not arrived
    int   m_arrive = 0;        ///< which arrival repairs are on, a sum of the Arrive bits; 0 is the conductor as it was
    float m_attack = 0.0f;     ///< the voice's written attack in seconds (Attack, as modulated); 0: unknown, nothing waits
    float m_velAttack = 0.0f;  ///< the voice's Vel to Attack, -1 .. 1: how its velocity scales that attack per note
    /**
     * @brief How long a voice started at this velocity takes to reach its level: the written attack times the factor
     *        Vel to Attack makes of it, as Voice::noteOn computes it (the envelope reaches 1 after that time).
     * @param[in] vel  the velocity the conductor starts the note with, 0 .. 1
     * @return seconds; 0 when the attack is unknown
     */
    double attackFor( float vel ) const
    {
        if ( m_attack <= 0.0f ) return 0.0;
        const float mul = m_velAttack != 0.0f
                              ? std::pow( 4.0f, m_velAttack * ( 0.5f - clampv( vel, 0.0f, 1.0f ) ) * 2.0f )
                              : 1.0f;
        return static_cast<double>( m_attack * mul );
    }
    /**
     * @brief Whether an arrival repair is on and can act: its bit is set and the attack is known.
     * @param[in] bit  one of the Arrive bits
     * @return true when the repair applies
     */
    bool arriving( int bit ) const { return ( m_arrive & bit ) != 0 && m_attack > 0.0f; }
    /** @} */
    /**
     * @brief The equivalent rectangular bandwidth of the auditory filter at f, in hertz
     * (Glasberg and Moore 1990): ERB = 24.7 (0.00437 f + 1).
     * @param[in] f  centre frequency, Hz
     * @return the bandwidth in Hz (about 25 Hz at the bottom, 130 Hz at 1 kHz)
     */
    static double erbAt( double f ) { return 24.7 * ( 0.00437 * f + 1.0 ); }
    /**
     * @brief How much a candidate at fa is discouraged by a sounding tone at fb. 1 leaves it alone.
     * @param[in] fa  the candidate's frequency, Hz
     * @param[in] fb  the sounding tone's frequency, Hz
     * @return a weight to multiply the candidate's by: below 1 (down to 0.05 at the same pitch and Spacing 1) when
     *         Spacing is positive, above 1 when it is negative, exactly 1 at Spacing 0 or more than about one ERB apart
     */
    float crowding( double fa, double fb ) const
    {
        if ( m_spacing == 0.0f ) return 1.0f;
        const double d = std::fabs( fa - fb ) / erbAt( 0.5 * ( fa + fb ) );   // in critical bandwidths
        const double closeness = std::exp( -d * d * 2.0 );                    // 1 at the same pitch, gone past one ERB
        const double s = static_cast<double>( m_spacing );
        return static_cast<float>( s > 0.0 ? ( 1.0 - 0.95 * s * closeness ) : ( 1.0 - s * closeness ) );
    }

    /**
     * @brief The consonance of two frequencies, as this conductor currently hears it.
     *
     * The ratio score of intervalConsonance() blended with spectralConsonance() over the voice's
     * template by Timbre; with Timbre at 0 or no template the ratio score alone, as it always was.
     * @param[in] fa  the candidate, Hz
     * @param[in] fb  the tone it is judged against (the root, or a sounding voice), Hz
     * @return 0 .. 1, 1 for a unison, about a tenth for a semitone on either scale
     */
    double consonanceOf( double fa, double fb ) const
    {
        const double byRatio = intervalConsonance( fa / fb );
        if ( m_timbre <= 0.0f || m_spectrum == nullptr || m_spectrum->m_count <= 0 ) return byRatio;
        const double bySpectrum = spectralConsonance( fb, fa, *m_spectrum );
        return byRatio + ( bySpectrum - byRatio ) * static_cast<double>( m_timbre );
    }
};

/**
 * @brief One decision of the conductor, handed to the engine's emit callback: a note begins or ends.
 *
 * The engine's lambdas (Engine::process for the ticks, Engine::adoptCluster for a crossfade) turn
 * a NoteOn into startNote with the conductor's velocity and the engine's own choice of depth, and
 * a NoteOff into stopNote, which begins the voice's long release. The note is a MIDI number the
 * engine's freqOf maps into the current scale, so a scale of nine degrees is addressed with
 * consecutive numbers like any other.
 */
struct BrainEvent
{
    /** @brief What happened: NoteOn -- the note begins with the event's velocity; NoteOff -- it is let go into its release. */
    enum class TypeE
    {
        NOTE_ON,
        NOTE_OFF
    };
    TypeE m_type;   ///< which of the two
    int   m_note;   ///< MIDI note number, 0 .. 127, within the conductor's range
    float
        m_velocity;   ///< 0 .. 1 for a NoteOn -- nearness rather than loudness (see BrainParams::topSoft); 0 for a NoteOff
};
/** @var BrainEvent::TypeE::NOTE_ON
 *  @brief The note begins, with the event's velocity. */
/** @var BrainEvent::TypeE::NOTE_OFF
 *  @brief The note is let go; velocity is 0. */

/**
 * @brief The conductor itself: one cluster of up to Slots notes, its clock, its root and its memory.
 *
 * The engine owns two (Engine::m_brain for the foreground cluster, m_brain2 for the background one
 * on the first's root plus an interval) and drives each from Engine::process once per control
 * block through update(), on the audio thread; everything else here is either a read-out for the
 * panel and the tests or a request that update() honours at its next tick (requestStep,
 * requestFill, holdOnsets, holdRoot, setRoot). The one exception is the crossfade between two
 * engines, where soundingNotes() and adopt() run on the message thread while the incoming engine
 * is being prepared and has not rendered a block yet.
 *
 * Nothing is allocated: the slots, the rings and the memory are fixed arrays, and the random
 * stream is the conductor's own Rng, seeded by reset(), so a set rendered twice from the same
 * seed is the same set. That is why so many of the comments below insist that a knob at nought
 * "draws nothing from the stream": every feature added after the first version is
 * short-circuited so that the presets which never asked for it render bit for bit as they did.
 *
 * Two modes (BrainMode). In Free mode every note has a hold drawn from Hold Min to Hold Max and
 * leaves when it expires; the clock's decisions add a note while the cluster is under its
 * density and retire one half of the time when it is full. In Chords mode (updateChords) the
 * cluster is kept full and every decision exchanges one voice for the best note chooseNote()
 * finds. Both modes share the clock (tickSeconds, gapDraw, advanceTimer), the root's wandering
 * (wanderRoot), the register and interval rules (ruleWeight), the constellation memory
 * (chordKey, rememberChord, constellationHeard) and the guards of the rule book of 12.09.2026,
 * whose sections the comments cite as R6.1, Anti 2, G3 and table 2.
 */
class ClusterBrain
{
public:
    static constexpr int Slots =
        12;   ///< the most notes a cluster holds, and the length the arrays of soundingNotes() and adopt() must have
    static constexpr int HeardMax =
        32;   ///< the most notes hearAlso() adds to the other conductor's: another instrument's (the family jam's leader)
    static constexpr int OtherMax = 2 * Slots + HeardMax;   ///< the other notes a conductor weighs: listenTo() + hearAlso()

    /**
     * @brief Puts the conductor back to silence with a fresh random stream and a root.
     *
     * Called by the engine at prepare, when the seed changes and when the tuning's root pitch
     * class moves (Engine.cpp, EngineControl.cpp); the second conductor is reset with a stream of
     * its own so that switching it on never moves the first. Emits nothing -- the engine has
     * already silenced or never started the voices. The guard clocks are set so that the first
     * note may begin at once, every pitch counts as long rested, and the exposition (m_settled)
     * starts over.
     * @param[in] seed      seed of the conductor's own Rng, usually forked from the engine's
     * @param[in] rootNote  MIDI note the root and the home root begin on (the engine passes its key root an octave
     *                      down, or 48 plus the pitch class)
     */
    void reset( uint64_t seed, int rootNote )
    {
        m_rng.seed( seed );
        m_stepRequested = false;
        for ( int &r : m_recent ) r = -1;
        m_recentHead = 0;
        m_otherCount = 0;
        m_heardCount = 0;
        for ( auto &s : m_slots )
        {
            s.m_note = -1;
            s.m_remaining = 0.0;
            s.m_startIn = 0.0;
            s.m_age = 0.0;
            s.m_arrival = 0.0;
        }
        m_pivotTone = -1;
        for ( float &w : m_pcWeight ) w = 0.0f;
        m_root = rootNote;
        m_timer = 1.0;
        m_wasOn = false;
        m_excite = 0.0;
        m_lastNote = -1;
        for ( int &r : m_ring ) r = -1;
        m_ringPos = 0;
        m_lastLean = 0.0f;
        for ( float &w : m_ic ) w = 0.0f;
        m_homeRoot = rootNote;
        m_homeCall = false;
        m_age = 0.0;
        m_rootAge = 0.0;
        m_pivotLeft = 0.0;
        m_pivotTo = -1;
        m_pivotOld = -1;
        m_silenceLeft = 0.0;
        m_densityNow = -1.0;
        m_densityTarget = -1.0;
        m_sinceOn = m_sinceOff = 1.0e9;
        m_now = 1.0e6;
        for ( double &t : m_pitchOffAt ) t = 0.0;
        m_tailCount = m_otherTailCount = m_wasCount = 0;
        m_tailWaited = 0.0;
        m_tailAsked = false;
        for ( float &b : m_degreeBias ) b = 1.0f;
        for ( auto &m : m_memo )
        {
            m.m_key = 0;
            m.m_at = -1.0e9;
        }
        m_memoHead = 0;
        m_breathPhase = 0.0;
        m_breathValue = 0.0f;
        for ( auto &l : m_leaving ) l = Leaving{};
        m_pivotTones = 0;
        m_rootMoves = 0;
        m_frame = Frame{};
        m_frameRng.seed( seed ^ 0x6A09E667F3BCC909ull );   // its own stream: the frame's dice move none of the others
        m_answerRng.seed( seed ^ 0xBB67AE8584CAA73Bull );
        m_sectionRng.seed( seed ^ 0x3C6EF372FE94F82Bull );   // M34: no other stream moves
        m_figureRng.seed( seed ^ 0xA54FF53A5F1D36F1ull );    // the figures', likewise
        m_planRng.seed( seed ^ 0x510E527FADE682D1ull );      // the plan's, likewise (31.12.2026)
        m_lastFigure = 0;
        m_lastShape[0] = m_lastShape[1] = 0;
        m_bassPresence = 1.0f;
        m_bassSwell = m_tone = m_wide = 0.0f;
        m_away = false;
        m_kept = 0;
        m_answerSeen = 1.0e9;
        m_settled = false;
        m_ringingOut = false;
        m_bassLeft = 0.0;
        m_threadSerial = m_threadCentre = -1;
        m_threadMode = m_threadChord = 0;
    }

    /**
     * @brief Minutes since the last root change, for the matrix source Root Age.
     * @return the age in seconds, as the name says -- the matrix source divides it by Home Time in
     *         minutes (EngineControl.cpp), so an hour-long night and a three-hour one read the same
     */
    double rootAgeSeconds() const { return m_rootAge; }
    /**
     * @brief A planned silence (R5.6) is running: the foreground keeps out of it too.
     * @return true while the pause begun at a root change has seconds left
     */
    bool inSilence() const { return m_silenceLeft > 0.0; }
    /**
     * @brief Seconds since the conductor last began a note.
     * @return the onset clock the guards read; huge after reset(), before anything has sounded
     */
    double sinceOnset() const { return m_sinceOn; }
    /**
     * @name The foreground's asks
     *
     * The foreground's two asks of the background (13.09.2026). Hold Onsets: no new note begins,
     * but the holds run on, the releases happen, the last voice waits for its replacement as it
     * always does -- a soloist asks the room to stop moving, not to stop breathing. (Stopping the
     * clock outright was tried first: a conductor that stands still for six seconds is heard as a
     * pause button, and it broke the overlap rule.) Hold Root: the root does not move, so a line
     * that transposes with it is not thrown across a changeover.
     *
     * Both are set every control block by the engine's near layer (Engine.h, from stepNear) for
     * both conductors, and read by update() at its next tick.
     * @{ */
    /**
     * @brief Hold Onsets: while set, update() begins no new note (a Chords-mode step asked for by hand still goes
     *        through).
     * @param[in] h  true while a near Note or a Phrase is speaking
     */
    void holdOnsets( bool h ) { m_onsetHold = h; }
    /**
     * @brief Hold Root: while set, the root does not wander (an anchor note from the keyboard still sets it).
     * @param[in] h  true while a sequence is running
     */
    void holdRoot( bool h ) { m_rootHold = h; }
    /** @} */

    /**
     * @name A preset step as on an album (25.12.2026)
     *
     * Two presets stand in the air for the length of a journey's crossfade. What an album does there: the harmony walks
     * on, the old sound rings out, and there is one bass. So the arriving conductor takes the leaving one's thread --
     * the root, the mode and the chord, not the piece they are in -- where its own tuning holds them, follows it until
     * the middle of the fade and leads from there; the leaving one begins nothing after the middle and lets its voices go
     * one by one, the lowest first. The engines call these (Engine::walkWith, Engine::ringOut); a conductor nobody asks
     * plays as before, to the draw.
     * @{ */
    /** @brief Under this only one voice sounds, the piece's bass (Rene's rule): what a step hands from one preset to the other. */
    static constexpr double BassHz = 100.0;
    /** @brief A conductor's harmony as another one can take it up: thread() writes it, takeThread() reads it. */
    struct Thread;
    /** @brief What became of a thread offered to takeThread(). */
    enum class ThreadE
    {
        FOLLOWED,   ///< taken: the root, the mode and the chord are the other's
        REFUSED     ///< this tuning does not hold it, or this preset has no frame: its own harmony goes on
    };
    /**
     * @brief The harmony this conductor is in: its root as it sounds, and the frame.
     * @param[in] freqOf  frequency of a MIDI note in this engine's current scale
     * @return the thread; not valid while no frame is in force
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    Thread thread( FreqFnT &&freqOf ) const
    {
        Thread t;
        t.m_valid = m_frame.m_on;
        t.m_rootHz = freqOf( m_root );
        t.m_rootAge = m_rootAge;
        t.m_frame = m_frame;
        return t;
    }
    /**
     * @brief Takes another conductor's thread up, every control block for as long as this one is to follow.
     *
     * The root is the key that sounds where the other's root sounds, within 15 cents. The two tunings seldom agree on
     * every tone above it -- each is just over its own key -- so while both sound, this conductor plays of the chord in
     * force the tones both have within 15 cents: the root and its fifth, or the root and two more, or the thread is
     * refused (of 139 steps of the library's journeys two thirds hold it, one third the whole chord). leadThread() then
     * opens the mode and the chord as this tuning has them. A change of the other's chord or root is taken as this
     * conductor's own: the voices it left go one after another. The clocks go over with at least a second left, so that
     * nothing falls due here first.
     * @param[in] t       the other's thread
     * @param[in] key     this preset's own root, MIDI: the home it goes to later (Home)
     * @param[in] pIn     the knobs
     * @param[in] freqOf  frequency of a MIDI note in this engine's current scale
     * @return whether it was taken; refused, nothing has changed
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    ThreadE takeThread( const Thread &t, int key, const BrainParams &pIn, FreqFnT &&freqOf )
    {
        BrainParams        guarded;
        const BrainParams &p = guard( pIn, guarded );
        if ( !t.m_valid || !( t.m_rootHz > 0.0 ) || !p.m_on || !( p.m_frame > 0.0f ) || !p.m_octavePeriodic ||
             p.m_consecutive )
            return ThreadE::REFUSED;
        const bool same = m_threadSerial == t.m_frame.m_serial && m_threadCentre == t.m_frame.m_centre && m_frame.m_on;
        if ( !same )
        {
            int    root = -1;
            double off = ThreadCents;
            for ( int k = 0; k < 128; ++k )
            {
                const double f = freqOf( k );
                if ( !( f > 0.0 ) ) continue;
                const double cents = 1200.0 * std::log2( f / t.m_rootHz );
                if ( std::fabs( cents ) <= std::fabs( off ) )
                {
                    off = cents;
                    root = k;
                }
            }
            if ( root < 0 ) return ThreadE::REFUSED;
            float          dev[12];
            const uint16_t avail = frameScaleOf( root, freqOf, dev );
            const uint16_t mode = static_cast<uint16_t>( avail & t.m_frame.m_scale );
            uint16_t       both = 0;   // of it, what the two tunings play as one tone
            for ( int k = 0; k < 12; ++k )
                if ( ( mode >> k & 1u ) != 0u &&
                     std::fabs( off + static_cast<double>( dev[k] - t.m_frame.m_dev[k] ) ) <= ThreadCents )
                    both = static_cast<uint16_t>( both | ( 1u << k ) );
            // a figure's chord off its centre has no root to share, and its high tones are no one else's
            if ( t.m_frame.m_strict && t.m_frame.m_bass != 0 ) return ThreadE::REFUSED;
            const uint16_t whole = static_cast<uint16_t>( ( t.m_frame.m_chord & ~t.m_frame.m_high ) | 1u ), chord = static_cast<uint16_t>( whole & both );
            if ( ( chord & 1u ) == 0u || ( ( chord >> 7 & 1u ) == 0u && bitsOf( chord ) < std::min( 3, bitsOf( whole ) ) ) ||
                 bitsOf( chord ) < std::min( 2, bitsOf( whole ) ) )
                return ThreadE::REFUSED;
            m_root = root;
            m_homeRoot = clampv( key, 0, 127 );
            // the harmony is the other's
            m_frame.m_on = true;
            m_frame.m_centre = root;
            m_frame.m_centreHz = freqOf( root );
            m_frame.m_scaleOf = p.m_scale;
            leaveFigure();
            m_frame.m_scale = m_frame.m_mode = both;
            m_frame.m_avail = avail;
            m_frame.m_chord = chord;
            for ( int k = 0; k < 12; ++k ) m_frame.m_dev[k] = dev[k];
            for ( int k = 0; k < 3; ++k ) m_frame.m_prev[k] = t.m_frame.m_prev[k];
            m_frame.m_root = t.m_frame.m_root;
            m_frame.m_away = t.m_frame.m_away;
            m_frame.m_mood = t.m_frame.m_mood;
            ++m_frame.m_serial;   // a follower of this conductor notices the change
            // The piece is its own, opening at its height as after any reset(). Taken over with the rest, the clock let
            // a preset arrive in the last minute of the piece before: thinned out, and then the chord stood until the
            // root had answered -- half the notes of a step without the thread, and 3 dB quieter (the same day).
            if ( m_frame.m_pieces == 0 ) drawPiece( p );
            m_threadSerial = t.m_frame.m_serial;
            m_threadCentre = t.m_frame.m_centre;
            m_threadMode = mode;
            m_threadChord = static_cast<uint16_t>( whole & mode );
            retireOutOfFrame( p, freqOf );
        }
        m_frame.m_thirds = p.m_thirds;
        m_frame.m_left = std::max( 1.0, t.m_frame.m_left );
        m_frame.m_pieceLeft = std::max( 1.0, m_frame.m_pieceLeft );
        m_frame.m_pieceDue = false;
        m_frame.m_dueFor = 0.0;
        m_rootAge = t.m_rootAge;
        return ThreadE::FOLLOWED;
    }
    /**
     * @brief The other conductor has stopped beginning notes: this one leads, and the harmony goes on as its own tuning
     *        plays it -- the whole chord, and the mode's tones both scales have, whatever their cents. Its own piece's
     *        pendulum or loop sets out from the chord that stands. Nothing when no thread was taken, or when this
     *        conductor has moved on since.
     */
    void leadThread()
    {
        if ( m_threadSerial >= 0 && m_frame.m_on && m_threadMode != 0u )
        {
            m_frame.m_scale = m_frame.m_mode = m_threadMode;
            m_frame.m_chord = m_threadChord;
            const uint16_t field = fieldOf( m_threadMode );
            if ( m_frame.m_grade == PieceField && field != 0u ) m_frame.m_chord = field;
            if ( m_frame.m_grade <= PieceField ) m_frame.m_left = 1.0e9;   // this piece stands on it
            m_frame.m_loopPos = 0;
            if ( m_frame.m_figure == 0 )   // a figure is written out: it begins with its first chord when this one has stood
            {
                m_frame.m_loopFill = m_frame.m_grade >= PiecePendulum ? 1 : 0;
                m_frame.m_loop[0] = m_frame.m_chord;
                m_frame.m_loopRoot[0] = m_frame.m_root;
            }
            ++m_frame.m_serial;
        }
        m_threadSerial = m_threadCentre = -1;
        m_threadMode = m_threadChord = 0;
    }
    /**
     * @brief Lets every voice go, one after another and the lowest first, and begins nothing more until reset(): the
     *        preset on its way out of a step. The releases are the preset's own; none is shortened.
     * @param[in] seconds  over how long
     */
    void ringOut( double seconds )
    {
        if ( m_ringingOut ) return;
        m_ringingOut = true;
        // each voice's place in the row is how many sound under it
        auto each = [this]( auto &&fn )
        {
            for ( auto &s : m_slots )
                if ( s.m_note >= 0 && s.m_startIn <= 0.0 ) fn( s.m_note, s.m_remaining );
            for ( auto &l : m_leaving )
                if ( l.m_note >= 0 ) fn( l.m_note, l.m_in );
        };
        for ( auto &s : m_slots )
            if ( s.m_note >= 0 && s.m_startIn > 0.0 ) s = Slot{};   // chosen, not begun: it does not begin
        int count = 0;
        each( [&]( int, double & ) { ++count; } );
        int row[2 * Slots], n = 0;
        each( [&]( int note, double & ) { row[n++] = note; } );
        each(
            [&]( int note, double &left )
            {
                int under = 0;
                for ( int k = 0; k < n; ++k ) under += row[k] < note ? 1 : 0;
                left = seconds * static_cast<double>( under ) / static_cast<double>( std::max( 1, count ) );
            } );
    }
    /**
     * @brief The bass has changed hands: a voice under BassHz is this conductor's next note, chosen by its own rules.
     *
     * Left to the draw it came when the conductor happened to reach that low again, and the chord it had filled
     * meanwhile left it no room: over a minute without a bass in two of six steps measured, one of them 8 dB quieter
     * for it. Given up after BassWaitSeconds, or as soon as one sounds.
     */
    void askBass()
    {
        m_bassLeft = BassWaitSeconds;
        m_bassTry = 0.0;
    }
    /**
     * @brief How much of the bass a register reaches.
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return its keys under BassHz
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    static int bassRoom( const BrainParams &p, FreqFnT &&freqOf )
    {
        const int low = std::min( p.m_low, p.m_high ), high = std::max( p.m_low, p.m_high );
        int       room = 0;
        while ( low + room <= high && freqOf( low + room ) < BassHz ) ++room;
        return room;
    }
    /** @brief Whether ringOut() was asked for: the foreground keeps out of it too. @return true until reset() */
    bool ringingOut() const { return m_ringingOut; }
    /**
     * @brief The preset's key, from its knob: the root the conductor begins on and comes home to. (Only the root went
     *        with the knob until 25.12.2026, so an engine used again for a journey's step went home to the key of the
     *        preset it had played before.)
     * @param[in] note  the root, MIDI
     */
    void setKey( int note )
    {
        setRoot( note );
        m_homeRoot = m_root;
    }
    /**
     * @brief Another key to come home to, the music where it is: for a conductor that plays on while the preset, and
     *        with it the key, changes under it (Empyrean's and Zodiacal's journeys). The home moves to that pitch
     *        class's nearest key, six semitones at most, so its register stays. Under the frame it goes there with the
     *        next change of ground (31.12.2026): when the new tuning arrives (BrainParams::m_scaleSerial), else when the
     *        piece ends. Until then the home was known and nothing went there -- Home stands at 0 in both -- so a step's
     *        chords stood on another degree of its just scale than the one it was built on.
     * @param[in] pc  the pitch class, 0 .. 11 (C .. B)
     */
    void setHome( int pc )
    {
        const int up = ( ( pc - m_homeRoot ) % 12 + 12 ) % 12;   // 0 .. 11 semitones up to it
        m_homeRoot = clampv( up > 6 ? m_homeRoot + up - 12 : m_homeRoot + up, 0, 127 );
        m_homeCall = ( m_homeRoot - m_root ) % 12 != 0;
    }
    /** @} */

    /**
     * @brief What key the conductor finds itself in, and how sure it is.
     *
     * Measured, never set: the
     * histogram below is what has actually been sounding, weighted by how long.
     *
     * @return findKey() over pitchClassWeights(); key -1 while nothing has sounded yet
     */
    KeyEstimate estimatedKey() const { return m_keyless ? KeyEstimate{} : findKey( m_pcWeight, modalProfile() ); }
    /**
     * @brief The histogram estimatedKey() reads: how long each pitch class has been sounding, faded
     *        over about three minutes (m_pcWeight).
     * @return twelve weights in faded seconds, in pitchClassOf()'s bins; the pointer stays valid
     *         for the conductor's lifetime and the values change at every update()
     */
    const float *pitchClassWeights() const { return m_pcWeight; }

    /**
     * @brief The root the cluster is built around.
     * @return its MIDI note, 0 .. 127; the engine reads it for the second conductor's root, the
     *         body's pitch and the panel
     */
    int root() const { return m_root; }
    /**
     * @brief Moves the root without a changeover: the engine's tuning root changed, or the second
     *        conductor follows the first plus its interval.
     *
     * Unlike the private setRoot(int, const BrainParams&) it neither resets the root's age nor
     * swaps a degree; it is bookkeeping, not a decision.
     * @param[in] note  the new root, clamped to 0 .. 127
     */
    void setRoot( int note ) { m_root = clampv( note, 0, 127 ); }
    /**
     * @brief The conductor whose frame this one keeps to (the second conductor follows the first): its centre and its
     *        chord instead of a frame of its own (25.11.2026).
     * @param[in] leader  the leading conductor; null (or this one): it leads, or there is no other
     */
    void followFrame( const ClusterBrain *leader ) { m_frameLeader = leader == this ? nullptr : leader; }
    /**
     * @brief The chord the frame holds now, as pitch classes above its centre -- for whoever adds a tone to it: without
     *        the high, soft tones of a figure's foreign triad (frameWhole() has them).
     * @return bit k for k semitones above the centre, the pedal (bit 0) included except where a figure's bass has left
     *         it; 0 without a frame
     */
    uint16_t frameChord() const
    {
        return m_frame.m_on ? static_cast<uint16_t>( m_frame.m_chord & ~m_frame.m_high ) : static_cast<uint16_t>( 0 );
    }
    /**
     * @brief The chord in force with all its tones, for the audit and the tests.
     * @return bit k for k semitones above the centre; 0 without a frame
     */
    uint16_t frameWhole() const { return m_frame.m_on ? m_frame.m_chord : static_cast<uint16_t>( 0 ); }
    /**
     * @brief The figure the piece in force plays (30.12.2026, BrainParams::m_pieceKind).
     * @return 1 .. Figures; 0 for an ordinary piece, without a frame, and while another preset's chord still stands
     */
    int pieceFigure() const { return m_frame.m_on && m_frame.m_strict ? m_frame.m_figure : 0; }
    /**
     * @brief Which kind of piece a figure belongs to (BrainParams::m_pieceKind).
     * @param[in] i  1 .. Figures
     * @return 1 Deep, 2 Mystic, 3 Dark, 4 Light; 0 for a number that is no figure
     */
    static int figureKind( int i ) { return i >= 1 && i <= Figures ? figure( i ).m_kind : 0; }
    /**
     * @brief What a figure is called.
     * @param[in] i  1 .. Figures
     * @return its name
     */
    static const char *figureName( int i ) { return figure( i ).m_name; }
    /**
     * @brief Every tone the frame lets sound above 200 Hz: the chord in force and the piece's colour (a dark piece's
     *        minor ninth). What an engine sounds under the conductors -- a floor's fifth, its octave -- asks this, so
     *        that it does not stand a semitone beside one of them.
     * @return bit k for k semitones above the centre; 0 without a frame
     */
    uint16_t frameTones() const
    {
        return m_frame.m_on ? static_cast<uint16_t>( ( m_frame.m_chord & ~m_frame.m_high ) | m_frame.m_colour )
                            : static_cast<uint16_t>( 0 );
    }
    /**
     * @brief The frame's tonal centre.
     * @return the centre, MIDI; -1 without a frame
     */
    int frameCentre() const { return m_frame.m_on ? m_frame.m_centre : -1; }
    /**
     * @brief Where the rule for the bass ends: under it only the frame's centre and its fifth sound.
     * @return Hz
     */
    static constexpr double frameBassTop() { return FrameBassHz; }
    /**
     * @brief How many pieces the frame has begun since reset() (27.11.2026): an engine that casts its sounds anew for
     *        every piece watches this number. A follower reports its leader's.
     * @return the count; 0 without a frame
     */
    int pieceCount() const { return m_frame.m_on ? m_frame.m_pieces : 0; }
    /**
     * @brief How many sections the piece in force has begun (M34, 30.11.2026): an engine that gives one of the piece's
     *        sounds another guest at every section watches this number. A follower reports its leader's.
     * @return the count, 0 at a piece's start; 0 without a frame
     */
    int sectionCount() const { return m_frame.m_on ? m_frame.m_sections : 0; }
    /**
     * @brief How far the piece in force has come.
     * @return 0 at its beginning .. 1 at its end (and while the end waits for the root); 0 without a frame
     */
    double piecePhase() const
    {
        if ( !m_frame.m_on || m_frame.m_pieceLen <= 0.0 ) return 0.0;
        return clampv( 1.0 - m_frame.m_pieceLeft / m_frame.m_pieceLen, 0.0, 1.0 );
    }
    /**
     * @brief The piece's way of moving.
     * @return PieceStill .. PieceLoop; -1 without a frame
     */
    int pieceGrade() const { return m_frame.m_on ? m_frame.m_grade : -1; }
    /**
     * @brief Where the bass stands against the centre (27.11.2026): on the centre, or on the root of the chord in
     *        force where this piece's bass goes with its chords (BrainParams::m_bassMove). An engine's foundation --
     *        whatever it sounds under the conductors' notes -- follows it.
     * @return semitones above the centre's pitch class, 0 .. 11; 0 without a frame
     */
    int frameBassOffset() const { return m_frame.m_on ? frameBass() : 0; }
    /**
     * @brief The piece's form (27.11.2026): it sets out low, stands highest somewhere between 45 and 70 hundredths of
     *        its way (the place comes from the piece's number, no dice) and falls back before the root moves. The
     *        first piece after reset() begins at its height, so that a preset opens as it always did and only then
     *        recedes. What follows the form -- how many voices, how bright, how near -- is the engine's and the
     *        knobs' say.
     * @return 0 at a piece's edges .. 1 at its height; 1 without a frame
     */
    float pieceArc() const
    {
        if ( !m_frame.m_on || m_frame.m_pieces <= 0 ) return 1.0f;
        const double   ph = piecePhase();
        if ( m_frame.m_shape > 0 )
        {
            const float h = shapeCurve( m_frame.m_shape, m_frame.m_peak, static_cast<float>( ph ) );
            // the first piece is there when the preset is: it sets out from where it sounds and then goes its way
            return m_frame.m_pieces == 1 ? std::max( h, 0.85f * ( 1.0f - smooth01( static_cast<float>( ph ) / 0.3f ) ) ) : h;
        }
        const uint32_t h = static_cast<uint32_t>( m_frame.m_pieces ) * 2654435761u;
        const double   peak = 0.45 + 0.25 * static_cast<double>( h >> 8 ) / 16777216.0;
        double         x = ph < peak ? ph / peak : ( 1.0 - ph ) / ( 1.0 - peak );
        if ( m_frame.m_pieces == 1 && ph < peak ) x = 1.0;
        return static_cast<float>( 0.5 - 0.5 * std::cos( PiD * clampv( x, 0.0, 1.0 ) ) );
    }
    /**
     * @brief The shapes a piece can take (31.12.2026). What the numbers of the references and the analyses in
     *        docs/ARRANGEMENT.md name most; the curves are shapeCurve()'s.
     */
    enum PieceShapeE
    {
        SHAPE_BEFORE = 0,   ///< the arch by the piece's number, as until 31.12.2026
        SHAPE_ARCH,         ///< up to one height somewhere between a third and five sixths, and back
        SHAPE_LEVEL,        ///< even; what happens happens by who plays
        SHAPE_GROWTH,       ///< from little to its height shortly before the end
        SHAPE_WEATHERING,   ///< full early, then less and less
        SHAPE_WAVES,        ///< three swells, the last the highest
        SHAPE_VALLEY,       ///< full, thin in the middle, full again
        SHAPE_PLATEAU,      ///< a quiet sixth, a door, a long plain, a door, out
        SHAPE_PERIOD,       ///< few single near tones; from the middle on they are the background they left behind
        SHAPE_COUNT         ///< one past the last
    };
    /**
     * @brief What a shape is called.
     * @param[in] i  PieceShapeE
     * @return its name
     */
    static const char *shapeName( int i )
    {
        static const char *names[SHAPE_COUNT] = { "Arch (before)", "Arch",   "Level",   "Growth", "Weathering",
                                                  "Waves",         "Valley", "Plateau", "Period" };
        return names[clampv( i, 0, SHAPE_COUNT - 1 )];
    }
    /** @brief The shape of the piece in force. @return PieceShapeE; 0 without a frame or a plan */
    int pieceShape() const { return m_frame.m_on ? m_frame.m_shape : 0; }
    /** @brief The seconds the piece in force was drawn to last. @return seconds; 0 without a frame */
    double pieceLength() const { return m_frame.m_on ? m_frame.m_pieceLen : 0.0; }
    /** @brief Whether its chords are an earlier piece's. @return true when they came back */
    bool pieceRecalled() const { return m_frame.m_on && m_frame.m_recalled; }
    /**
     * @brief The piece's light: how bright its new notes are, a curve of its own. Over the references brightness,
     *        density and width do not follow the loudness (correlations of -0.05, 0.17 and 0.02), and a listener hears a
     *        new section by timbre and register before anything else.
     * @return 0 darkest .. 1 as the preset is; pieceArc() for a piece without a plan
     */
    float pieceLight() const
    {
        if ( !m_frame.m_on || m_frame.m_pieces <= 0 || m_frame.m_shape <= 0 ) return pieceArc();
        const float ph = static_cast<float>( piecePhase() );
        return std::max( lightCurve( m_frame.m_light, ph ), 1.0f - settingOut( ph ) );
    }
    /**
     * @brief The first piece is there when the preset is: it sets out from the preset as it was made and measured, and
     *        goes its own way over its first third.
     * @param[in] ph  where the piece stands, 0 .. 1
     * @return 0 the preset .. 1 the piece; always 1 from the second piece on
     */
    float settingOut( float ph ) const { return m_frame.m_pieces == 1 ? smooth01( ph / 0.3f ) : 1.0f; }
    /**
     * @name What Form makes of a piece for a new note: one place for the three engines
     * @{ */
    /** @brief The factor on a new note's brightness. @param[in] form  Form, 0 .. 1. @return 1 as the preset is, never more */
    float formBright( float form ) const
    {
        const float lack = clampv( form, 0.0f, 1.0f ) * ( 1.0f - clampv( pieceLight(), 0.0f, 1.0f ) );
        return 1.0f - ( m_frame.m_shape > 0 ? FormBright : 0.3f ) * lack;
    }
    /** @brief How much farther a new note stands. @param[in] form  Form, 0 .. 1. @return 0 .. 0.2 */
    float formFar( float form ) const
    {
        return 0.2f * clampv( form, 0.0f, 1.0f ) * ( 1.0f - clampv( pieceArc(), 0.0f, 1.0f ) );
    }
    /**
     * @brief How much softer or louder a new note begins; what sounds already keeps its level and its tail. Over a piece
     *        it comes to nothing: the presets are measured and levelled one against the other, and a piece that only
     *        took away stood 2.5 LU under them over eight minutes (31.12.2026). A darker note needs nothing back: at the
     *        darkest light eight presets lost 0.1 LU at the median.
     * @param[in] form  Form, 0 .. 1
     * @return decibels; 0 for a piece without a plan
     */
    float formGainDb( float form ) const
    {
        if ( !m_frame.m_on || m_frame.m_shape <= 0 ) return 0.0f;
        const float f = clampv( form, 0.0f, 1.0f ), out = settingOut( static_cast<float>( piecePhase() ) );
        return f * FormGainDb * out * ( clampv( pieceArc(), 0.0f, 1.0f ) - ArcMean );
    }
    /** @} */
    /**
     * @brief How present the bass under 100 Hz is: an engine multiplies its floor's and its foundation's root by this.
     *        What stands from 100 Hz up stays, or the piece would be thin and not merely light. A bass that rests sinks,
     *        it does not leave (02.01.2027, the user: the foundation was "praktisch verschwunden"): the measured pieces'
     *        stands 6 dB and more under its own middle then, ours had gone altogether.
     * @return 1 there .. BassRestLeast at rest, gliding over BassGlideSeconds
     */
    float bassPresence() const { return 1.0f - ( 1.0f - BassRestLeast ) * ( 1.0f - smooth01( m_bassPresence ) ); }
    /**
     * @brief How far the bass under 100 Hz has sunk: it swells and recedes over a piece, on a curve of its own. Measured
     *        31.12.2026: in 2,827 pieces its share of the whole moves by 5 dB at the median, in our journeys by 1 to 3 --
     *        it lay there from end to end like a hum. Along with the piece's height, as it first went, the share stayed
     *        where it was: both sank together. In the measured pieces it keeps no step with the loudness (correlation .1).
     * @return decibels, over and under 0; 0 without a plan
     */
    float bassSwellDb() const { return m_bassSwell; }
    /**
     * @brief The light of the whole mix (PieceTone.h): a shelf over 500 Hz, on the curve the new notes' brightness goes.
     * @return decibels, over and under 0; 0 without a plan
     */
    float toneDb() const { return m_tone; }
    /**
     * @brief The width of the whole mix (PieceTone.h): the sides' gain, on a curve that is neither the light's nor the bass's.
     * @return decibels, as far over 0 as under it; 0 without a plan
     */
    float wideDb() const { return m_wide; }
    /**
     * @brief Whether the foreground is welcome (Rests): it comes in episodes, stays out of a piece's first seconds, its
     *        last eighth, and leads the first half of a Period.
     * @return 1 in an episode, 0 between two; -1 where the plan has no say
     */
    float pieceNear() const
    {
        if ( !m_frame.m_on || m_frame.m_nearLeft <= 0.0 ) return -1.0f;
        const double ph = piecePhase();
        if ( ph > 0.88 || ph * m_frame.m_pieceLen < 20.0 ) return 0.0f;
        if ( m_frame.m_shape == SHAPE_PERIOD ) return ph < 0.5 ? 1.0f : 0.0f;
        return m_frame.m_nearOn ? 1.0f : 0.0f;
    }
    /**
     * @brief Whether the second conductor rests now (Rests).
     * @return true inside one of the piece's rests
     */
    bool secondAway() const
    {
        if ( !m_frame.m_on || m_frame.m_shape <= 0 ) return false;
        const float ph = static_cast<float>( piecePhase() );
        for ( int i = 0; i < 2; ++i )
            if ( m_frame.m_awayTo[i] > m_frame.m_awayFrom[i] && ph >= m_frame.m_awayFrom[i] && ph < m_frame.m_awayTo[i] )
                return true;
        return false;
    }
    /**
     * @brief A piece's shape: how high it stands along its way -- how many voices, how often, how loud, how near.
     * @param[in] shape  PieceShapeE, 1 ..
     * @param[in] peak   an arch's highest place, 0 .. 1
     * @param[in] ph     how far through the piece, 0 .. 1
     * @return 0 .. 1
     */
    static float shapeCurve( int shape, float peak, float ph )
    {
        // Points and what stands between them. Waves after Niblock's "3 to 7 - 196" (its layers over 25 minutes, from
        // Straebel's figure); Growth, Weathering and Plateau after the kinds the references' loudness falls into;
        // Valley and Period after what Niblock and Coleclough are described to do. None begins or ends near nothing: the
        // pieces go over into each other, and a hole at each seam would be heard as a pause.
        struct Curve
        {
            int   m_n;
            float m_at[10], m_h[10];
        };
        static const Curve curves[SHAPE_COUNT] = {
            { 2, { 0.f, 1.f }, { 1.f, 1.f } },
            { 2, { 0.f, 1.f }, { 1.f, 1.f } },
            { 6, { 0.f, .08f, .35f, .6f, .88f, 1.f }, { .5f, .72f, .62f, .75f, .65f, .45f } },
            { 6, { 0.f, .2f, .45f, .7f, .9f, 1.f }, { .25f, .32f, .5f, .74f, 1.f, .6f } },
            { 8, { 0.f, .12f, .3f, .45f, .6f, .75f, .9f, 1.f }, { .55f, 1.f, .95f, .7f, .78f, .5f, .35f, .28f } },
            { 10, { 0.f, .1f, .2f, .27f, .41f, .52f, .63f, .77f, .88f, 1.f }, { .35f, .55f, .75f, .4f, .78f, .4f, .75f, 1.f, .6f, .35f } },
            { 7, { 0.f, .14f, .3f, .48f, .62f, .82f, 1.f }, { .45f, .9f, .75f, .25f, .3f, .95f, .45f } },
            { 7, { 0.f, .16f, .25f, .5f, .84f, .9f, 1.f }, { .3f, .35f, .78f, .7f, .82f, .5f, .35f } },
            { 6, { 0.f, .1f, .44f, .6f, .82f, 1.f }, { .3f, .28f, .25f, .65f, .8f, .4f } },
        };
        ph = clampv( ph, 0.0f, 1.0f );
        if ( shape <= SHAPE_ARCH || shape >= SHAPE_COUNT )
        {
            const float at = clampv( peak, 0.1f, 0.9f );
            return 0.3f + 0.7f * smooth01( ph < at ? ph / at : ( 1.0f - ph ) / ( 1.0f - at ) );
        }
        const Curve &c = curves[shape];
        for ( int i = 1; i < c.m_n; ++i )
            if ( ph <= c.m_at[i] )
                return c.m_h[i - 1] + ( c.m_h[i] - c.m_h[i - 1] ) * smooth01( ( ph - c.m_at[i - 1] ) / ( c.m_at[i] - c.m_at[i - 1] ) );
        return c.m_h[c.m_n - 1];
    }
    /**
     * @brief A piece's light along its way.
     * @param[in] kind  0 rises, 1 falls, 2 a hump, 3 a valley, 4 two humps
     * @param[in] ph    how far through the piece, 0 .. 1
     * @return 0 darkest .. 1 as the preset is
     */
    static float lightCurve( int kind, float ph )
    {
        ph = clampv( ph, 0.0f, 1.0f );
        switch ( kind )
        {
            case 0: return smooth01( ph / 0.85f );
            case 1: return 1.0f - smooth01( ( ph - 0.1f ) / 0.85f );
            case 2: return smooth01( ph < 0.5f ? ph / 0.5f : ( 1.0f - ph ) / 0.5f );
            case 3: return 1.0f - smooth01( ph < 0.5f ? ph / 0.5f : ( 1.0f - ph ) / 0.5f );
            default: return 0.5f - 0.5f * std::cos( 4.0f * static_cast<float>( PiD ) * ph );
        }
    }
    /**
     * @brief An even way from 0 to 1 that sets out and arrives at rest.
     * @param[in] x  clamped to 0 .. 1
     * @return 0 .. 1
     */
    static float smooth01( float x )
    {
        return 0.5f - 0.5f * std::cos( static_cast<float>( PiD ) * clampv( x, 0.0f, 1.0f ) );
    }
    static constexpr double SeamPull = 2.5;      ///< what a root under which every sounding tone may stay is worth, in semitones off the drawn step
    static constexpr float FormGainDb = 9.0f;    ///< at Form 1 a note at a piece's lowest begins this much under one at its highest
    static constexpr float ArcMean = 0.63f;      ///< where the shapes' curves stand on the average (0.46 .. 0.69)
    static constexpr float FormBright = 0.75f;   ///< at Form 1 and the darkest light a new note's brightness loses this share
    static constexpr float BassGlideSeconds = 12.0f;   ///< the bass goes and comes back over this long
    static constexpr float BassRestLeast = 0.35f;      ///< what a resting bass keeps of itself: 9 dB under where it stood
    static constexpr float BassRestOdds = 0.22f;       ///< how often a piece's bass rests at Rests 1: at 0.5 one in nine, as measured
    static constexpr float BassSwellDb = 16.0f;        ///< from the foot of its curve to the height, at Form 1 and Rests 0.5
    static constexpr float BassSwellMean = 0.5f;       ///< where lightCurve() stands on the average: over a piece the swell takes nothing
    static constexpr float FormToneDb = 12.0f;         ///< the mix over 500 Hz, from a piece's darkest to its brightest at Form 1
    static constexpr float FormWideDb = 6.0f;          ///< the mix's sides, from a piece's narrowest to its widest at Form 1
    static constexpr float FormMixStep = 0.1f;         ///< dB a second at the most for either, across a piece's border as well
    static constexpr float BassSwellStep = 0.4f;       ///< dB a second at the most, across a piece's border as well
    /**
     * @brief How many chords the frame has stood on since reset(), for the tests and the audit.
     * @return the count
     */
    int frameChanges() const { return m_frame.m_serial; }
    /**
     * @brief How many slots hold a note, sounding or about to (Blend), not counting voices sounding out their overlap.
     * @return 0 .. Slots
     */
    int activeCount() const
    {
        int c = 0;
        for ( auto &s : m_slots )
            if ( s.m_note >= 0 ) ++c;
        return c;
    }
    /**
     * @brief Whether a note is in the cluster: in a slot, or exchanged and still sounding out its overlap.
     * @param[in] note  MIDI note
     * @return true while the engine has a voice on it that the conductor started
     */
    bool sounding( int note ) const
    {
        for ( auto &s : m_slots )
            if ( s.m_note == note ) return true;
        for ( auto &l : m_leaving )
            if ( l.m_note == note ) return true;   // exchanged, still sounding out its overlap
        return false;
    }
    /**
     * @brief Whether this conductor already sounds a pitch: one of its voices within 25 cents of it, under whatever
     *        key (20.11.2026).
     *
     * sounding() asks by key, and the draws added a test for a second key on the very same pitch (within one cent).
     * In a scale whose keys snap the neighbouring key mostly plays a pitch 2 to 10 cents beside the degree, not on
     * it, and both tests let it through: a second voice ten cents from one still held, the two beating -- the same
     * note struck again (Gate Basin, JI Minor: 295.37 Hz beside 293.67; over the music audit's 200 presets 845 of
     * 10982 onsets). Every voice counts that the conductor started and that sounds: the slots, a Blend note about to
     * begin, a voice due or sounding out its Overlap, and in Chords mode the one being exchanged. An octave is another
     * pitch, and stays allowed.
     * @param[in] fc      the candidate, Hz
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return true when a voice of this conductor stands within 25 cents of it
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    bool holdsPitch( double fc, FreqFnT &&freqOf ) const
    {
        auto same = [&]( int n ) { return n >= 0 && std::fabs( 1200.0 * std::log2( freqOf( n ) / fc ) ) < 25.0; };
        for ( const auto &s : m_slots )
            if ( same( s.m_note ) ) return true;
        for ( const auto &l : m_leaving )
            if ( same( l.m_note ) ) return true;
        return same( m_extraHeard );
    }
    /**
     * @brief For the tests: how often the root moved, and how many of those changeovers were announced
     * by a tone belonging to both roots.
     *
     * Counting is the only honest answer to "does it happen?".
     * @return root changes made by wanderRoot() since reset(), announced or not
     */
    int rootMoves() const { return m_rootMoves; }
    /**
     * @brief How many of those root changes found a pivot tone -- one belonging to both roots -- to
     *        announce themselves with (for the tests; the self test wants four in five).
     * @return the count since reset(), at most rootMoves()
     */
    int pivotTones() const { return m_pivotTones; }

    /**
     * @brief Ask for one exchange at the next opportunity, whatever the timer says: the button on the
     * panel, a mapped controller, a footswitch.
     *
     * Read and cleared inside update().
     *
     * It is Chords mode that acts on it (updateChords): the exchange happens at the next tick,
     * through Hold Onsets as well. The Free-mode draw does not read the flag. The engine sets it
     * from the Autoplay step (EngineControl.cpp).
     */
    void requestStep() { m_stepRequested = true; }
    /**
     * @brief Whether a step was asked for and not yet taken.
     * @return true between requestStep() and the tick that acts on it
     */
    bool stepPending() const { return m_stepRequested; }

    /**
     * @brief The other conductor's notes, as they sound now, for this one's choices to be weighed against too
     *        (19.11.2026).
     *
     * Two conductors shared a root and nothing else: each chose its notes against the root and its own voices, and
     * the second's could stand a semitone or a tritone from the first's -- each clean by itself, the two together
     * not (Gannet Colony: 32 % of their pairs a semitone, 30 % a tritone). Each note the other sounds weighs on a
     * candidate now as the root does in Free mode, in both modes: its consonance with the candidate to the power the
     * conductor's Consonance asks, so one set for clusters still allows them. Called before update() every block;
     * nullptr (or a silent other) and the conductor draws exactly what it drew alone.
     *
     * Its voices sounding out an exchange's Overlap in Chords mode are heard too (20.11.2026): they had left its slots
     * but not the air, and the other conductor took their very pitch (the pitch invariants of plan A4, over the
     * thirteen tunings: 28 onsets on a pitch the other still sounded, all of them on such a voice).
     * @param[in] other   the other conductor, or nullptr
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void listenTo( const ClusterBrain *other, FreqFnT &&freqOf )
    {
        m_otherCount = 0;
        m_heardCount = 0;
        m_otherTailCount = 0;
        if ( !other ) return;
        for ( int k = 0; k < other->m_tailCount; ++k ) m_otherTails[m_otherTailCount++] = other->m_tails[k];
        for ( const auto &s : other->m_slots )
            if ( s.m_note >= 0 && m_otherCount < 2 * Slots )   // one chosen and about to begin counts: it will sound
                m_otherHz[m_otherCount++] = freqOf( s.m_note );
        for ( const auto &l : other->m_leaving )
            if ( l.m_note >= 0 && m_otherCount < 2 * Slots ) m_otherHz[m_otherCount++] = freqOf( l.m_note );
    }

    /**
     * @brief The seconds two note-offs are kept apart now: the Release Gap, shorter while more than two voices wait.
     *
     * One voice left per gap, whatever came in: where the onsets came as fast as the gap (3.8 s against 3.8 s) the
     * voices due piled up behind it, and a conductor set to four notes stood at eleven to fifteen for good -- a
     * cluster of everything the scale has (Envelope Passage, 22.12.2026; about one preset in seventy). With three
     * waiting the gap is halved, with four a third, so the queue empties; one or two still wait their turn in full.
     * @param[in] p  the knobs
     * @return seconds
     */
    double releaseGap( const BrainParams &p ) const
    {
        int waiting = 0;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 && s.m_remaining < 0.0 ) ++waiting;
        for ( const auto &l : m_leaving )
            if ( l.m_note >= 0 && l.m_in <= 0.0 ) ++waiting;
        return static_cast<double>( p.m_releaseGap ) / std::max( 1, waiting - 1 );
    }

    /**
     * @brief The notes the engine fading out still sounds, while a preset change crossfades (27.11.2026): no close
     *        second against them, under the frame, as against this instrument's own (ruleWeight()). Nothing else weighs
     *        them -- the conductor takes the leaving chord over (adopt()) and goes on from it, and a jam's yielding or
     *        its unisons would undo that. Called with the leaving engine's notes every block of the fade and with
     *        @p n 0 otherwise.
     *
     * Rene in Dream Depth's journey: "kein mir bekannter Akkord ... sehr viele Sekunden". For the length of each
     * crossfade both presets sounded, the arriving conductor chose its chord against its own notes alone, and the
     * leaving one's stood a semitone beside it.
     * @param[in] hz  the notes, Hz (a value that is not a positive finite number is skipped)
     * @param[in] n   how many; at most 2 * Slots are taken
     */
    void hearFading( const double *hz, int n )
    {
        m_fadeCount = 0;
        if ( hz == nullptr ) return;
        for ( int k = 0; k < n && m_fadeCount < 2 * Slots; ++k )
            if ( hz[k] > 0.0 && std::isfinite( hz[k] ) ) m_fadeHz[m_fadeCount++] = hz[k];
    }

    /**
     * @brief The notes the engine holds under this conductor -- its foundation and the octave over it, the ones
     *        sounding and the ones about to -- before update(): no minor second or ninth over them (rubsOwn()).
     *        Nothing else weighs them: an octave, a fifth, a tritone over the floor stay as likely as they were.
     *
     * 24.12.2026. A conductor weighed a candidate against its root and never knew that the root SOUNDS. In Empyrean's
     * Deep-Field Baseline the root went from B to G, where the 7-limit scale on B has no fifth in tune (653 cents);
     * the conductors, who may choose no interval that far off, settled on G# A# C# D#, pure among themselves, and the
     * G# stood a minor ninth over the foundation for forty per cent of nine minutes.
     * @param[in] hz  the notes, Hz (a value that is not a positive finite number is skipped)
     * @param[in] n   how many, 0 for none; at most FloorMax are taken
     */
    void hearFloor( const double *hz, int n )
    {
        m_floorCount = 0;
        if ( hz == nullptr ) return;
        for ( int k = 0; k < n && m_floorCount < FloorMax; ++k )
            if ( hz[k] > 0.0 && std::isfinite( hz[k] ) ) m_floorHz[m_floorCount++] = hz[k];
    }
    static constexpr int FloorMax = 4;   ///< the floor notes hearFloor() takes

    /**
     * @brief Notes another instrument sounds, weighed as the other conductor's are: added to what listenTo() set, until
     *        its next call (plan E3, 20.11.2026).
     *
     * The family jam kept a follower's root on the leader's pitch class and nothing else: the follower chose its notes
     * against its own root and voices, and a semitone to the leader's chord was as likely as a third. A follower that
     * hears the leader (the jam's "Hear leader", off by default) hands the leader's sounding notes here after
     * listenTo() and before update(): from then on they count in the weights, in againstOther()'s vetoes and in the
     * ear's log exactly as the second conductor's notes do. Without a call, or with @p n 0, the conductor draws what
     * it drew before.
     *
     * And the conductor yields to them (yieldToHeard()): the second conductor of the same instrument never moves into
     * this one's notes, because each hears the other; the leader does not hear the follower, and it did. Measured
     * offline over thirteen pairs (plan E3), hearing alone left the follower's own choices clean -- none of the
     * remaining semitones was struck by the follower -- and a quarter to three quarters of the time still rubbing,
     * every second of it a leader's new note against a note the follower held on.
     * @param[in] hz  the notes, Hz (a value that is not a positive finite number is skipped)
     * @param[in] n   how many; at most HeardMax are taken
     */
    void hearAlso( const double *hz, int n )
    {
        if ( hz == nullptr ) return;
        const int limit = std::min( OtherMax, m_otherCount + HeardMax );
        for ( int k = 0; k < n && m_otherCount < limit; ++k )
            if ( hz[k] > 0.0 && std::isfinite( hz[k] ) )
            {
                m_otherHz[m_otherCount++] = hz[k];
                ++m_heardCount;
            }
    }

    /**
     * @brief A note this conductor holds that another instrument's note (hearAlso()) now stands against is let go:
     *        the same pitch, or for a conductor whose Consonance is at least a half a semitone, major seventh or
     *        tritone within two octaves -- what againstOther() keeps it from choosing (plan E3, 20.11.2026).
     *
     * In Free mode the note falls due at once and the next decision is brought forward to half a second, so its
     * replacement -- chosen against the leader's notes -- comes now and not at the clock's own pace; the note goes at
     * once, without the Overlap and the Release Gap (each kept the rub standing for seconds after every move of the
     * leader: 1.9 % of an hour in the worst pair), and even as the last voice (the leader sounds: the room is not
     * empty; held as the last voice waiting for its replacement, Pearl Interval stood a minor ninth against
     * Empyrean's leader for the last half hour of the measurement). In Chords mode it leaves its slot for the voices
     * sounding out, let go at the next tick without the Release Gap, and the slot is filled again as the chord always
     * is. A note chosen but not yet begun is left to begin. Called by update(); nothing happens without notes from
     * hearAlso(), so a conductor that hears no other instrument plays exactly as before.
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void yieldToHeard( const BrainParams &p, FreqFnT &&freqOf )
    {
        if ( m_heardCount <= 0 ) return;
        const int from = m_otherCount - m_heardCount;
        auto      against = [&]( double fc )
        {
            for ( int k = from; k < m_otherCount; ++k )
            {
                const double d = std::fabs( 1200.0 * std::log2( fc / m_otherHz[k] ) );
                if ( d < 25.0 ) return true;
                if ( p.m_consonance < 0.5f || d >= 2400.0 ) continue;
                double c = std::fmod( d, 1200.0 );
                c = std::min( c, 1200.0 - c );
                if ( ( c > 25.0 && c < 150.0 ) || ( c > 550.0 && c < 650.0 ) ) return true;
            }
            return false;
        };
        for ( Slot &s : m_slots )
        {
            if ( s.m_note < 0 || s.m_startIn > 0.0 || !against( freqOf( s.m_note ) ) ) continue;
            if ( p.m_mode == BrainModeE::CHORDS )
            {
                Leaving *free = nullptr;
                for ( auto &x : m_leaving )
                    if ( x.m_note < 0 && free == nullptr ) free = &x;
                if ( free == nullptr ) continue;   // every place holds a voice sounding out: next time
                Leaving &l = *free;
                l.m_note = s.m_note;
                l.m_in = 0.0;
                l.m_why = HeardWhy;
                l.m_age = s.m_remaining;
                s.m_note = -1;
                s.m_remaining = 0.0;
            }
            else if ( s.m_why != HeardWhy )
            {
                s.m_remaining = std::min( s.m_remaining, 0.0 );
                s.m_why = HeardWhy;
                m_timer = std::min( m_timer, 0.5 );
            }
        }
    }
    static constexpr const char *HeardWhy = "heard";   ///< Slot::m_why of a note let go for yieldToHeard()

    /**
     * @brief What another conductor hears of this one: the notes listenTo() would take from it, in its order -- the
     *        slots (one chosen and about to begin counts) and the voices sounding out an exchange's Overlap (plan E3,
     *        20.11.2026). The family jam's leader sends these.
     * @param[out] out     receives the notes, Hz
     * @param[in]  cap     room in @p out
     * @param[in]  freqOf  the pitch a key sounds at as one of this conductor's notes
     * @return how many were written
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    int soundingHz( double *out, int cap, FreqFnT &&freqOf ) const
    {
        int n = 0;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 && n < cap && n < 2 * Slots ) out[n++] = freqOf( s.m_note );
        for ( const auto &l : m_leaving )
            if ( l.m_note >= 0 && n < cap && n < 2 * Slots ) out[n++] = freqOf( l.m_note );
        return n;
    }

    /**
     * @brief Whether a candidate rubs against this conductor's own notes: a minor second or a minor ninth from one of
     *        the voices that stay, for a conductor whose Consonance is at least a half (19.11.2026). A step from the
     *        voice that leaves is allowed; stepRubs() cuts their overlap instead.
     *
     * Free mode weighs a candidate against the root alone, and Smooth makes the nearest step the likeliest: a
     * conductor of one note walked by semitones, each new note beginning while the old one still held, a minor second
     * standing for half a minute at every change (Leaf Depth, Consonance at 1, every overlap of the hour). Chords
     * mode heard its voices but in a mean of harmonic entropy, where a semitone (0.10) is hardly worse than a third
     * (0.17). Only the closest rub is vetoed, the minor second and the minor ninth: a major seventh and a tritone are
     * colours a chord of this music is made of, and stay to the weights. Asked in Free mode's draw, in chooseNote()
     * and against the deja vu ring; a conductor set for clusters (Consonance under a half) keeps them.
     *
     * The engine's floor under the conductor counts as its own (hearFloor(), 24.12.2026).
     * @param[in] fc      the candidate, Hz
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return true when it is out
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    bool rubsOwn( double fc, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        if ( p.m_consonance < 0.5f && !m_frame.m_strict ) return false;   // a figure's chords are written, not clusters
        auto close = [fc]( double f )
        {
            const double d = std::fabs( 1200.0 * std::log2( fc / f ) );
            return ( d > 25.0 && d < 150.0 ) || ( d > 1225.0 && d < 1350.0 );
        };
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 && s.m_remaining >= 0.0 &&
                 ( close( freqOf( s.m_note ) ) || sourcesRub( fc, freqOf( s.m_note ), p, !tritoneWritten() ) ) )
                return true;
        for ( int k = 0; k < m_floorCount; ++k )
            if ( close( m_floorHz[k] ) ) return true;
        return false;
    }

    /**
     * @brief Whether two pitches that sound together rub (29.11.2026): a minor second or ninth, or a tritone or one
     *        an octave wider -- what the vetoes forbid between notes, here between the pitches the sources make.
     *        The major seventh stays, as it does between notes.
     * @param[in] a  Hz
     * @param[in] b  Hz
     * @param[in] tritones  false where a tritone is written: in a figure (30.12.2026), whose whole tones are made of them
     * @return true when they rub
     */
    static bool rubPair( double a, double b, bool tritones = true )
    {
        const double d = std::fabs( 1200.0 * std::log2( a / b ) );
        return ( d > 25.0 && d < 150.0 ) || ( d > 1225.0 && d < 1350.0 ) ||
               ( tritones && ( ( d > 550.0 && d < 650.0 ) || ( d > 1750.0 && d < 1850.0 ) ) );
    }

    /**
     * @brief Whether a candidate and a sounding note rub through their sources (29.11.2026): the note at a slot's
     *        multiple (BrainParams::m_srcMul) against the other one or against its own multiples. The notes alone
     *        are the vetoes' business as before. Measured in Noctuary's library: 55 % of the presets had a source
     *        off the octaves (a fifth, a third, a whole tone over every note), and Far Relay's dominant F was the
     *        fifth over a B flat the conductor held -- pitches no rule had weighed.
     * @param[in] fc  the candidate, Hz
     * @param[in] g   a sounding note, Hz
     * @param[in] p   the knobs (their m_srcMul)
     * @param[in] tritones  false in a figure, see rubPair()
     * @return true when some pair of their pitches rubs
     */
    static bool sourcesRub( double fc, double g, const BrainParams &p, bool tritones = true )
    {
        for ( int i = 0; i < p.m_srcMulCount; ++i )
        {
            const double mi = p.m_srcMul[i];
            if ( rubPair( fc * mi, g, tritones ) || rubPair( fc, g * mi, tritones ) ) return true;
            for ( int j = 0; j < p.m_srcMulCount; ++j )
                if ( j != i && rubPair( fc * mi, g * p.m_srcMul[j], tritones ) ) return true;
        }
        return false;
    }

    /**
     * @brief Whether a new note is a minor second or a minor ninth from the voice it replaces, for a conductor whose
     *        Consonance is at least 0.3: then the step is a step of a line, not a chord, and the old voice does not
     *        stay for the whole Overlap beside it but at most two seconds (19.11.2026). The threshold is lower than
     *        the vetoes' half: the night's arc (Arc Harmony) lowers Consonance towards its climax, and the tension it
     *        means is in the chords, not in a step's leftover -- Grit Passage, set at 0.58, walked by semitones under
     *        the arc with each old note nineteen seconds beside its successor.
     *
     * rubsOwn() at first vetoed the step itself, and a conductor that leads its voices by step (Smooth, a single
     * voice) all but stopped moving -- Leaf Depth from seven changes an hour to one. The step was never the rub; the
     * thirty-five seconds the two notes sounded together were.
     * @param[in] arriving  MIDI
     * @param[in] leaving   MIDI
     * @param[in] p         the knobs
     * @param[in] freqOf    frequency of a MIDI note in the engine's current scale
     * @return true when the overlap is to be cut
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    bool stepRubs( int arriving, int leaving, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        if ( arriving < 0 || leaving < 0 ) return false;
        if ( p.m_consonance < 0.3f )
        {
            if ( M_EarStep ) earStep( arriving, leaving, false, p, freqOf );   // B1 log
            return false;
        }
        const double d = std::fabs( 1200.0 * std::log2( freqOf( arriving ) / freqOf( leaving ) ) );
        const bool   rubs = ( d > 25.0 && d < 150.0 ) || ( d > 1225.0 && d < 1350.0 );
        if ( M_EarStep ) earStep( arriving, leaving, rubs, p, freqOf );   // B1 log
        return rubs;
    }

    /**
     * @brief Whether a pitch is resting after its release (Retrigger): the key's own rest, and that of every key the
     *        tuning plays as the same pitch (20.11.2026).
     *
     * The rest was kept per key. In a just scale whose keys snap -- JI Pentatonic plays 66, 67 and 68 all as 392 Hz --
     * a neighbour of the key just let go is the same note, and it was free at once: H-Beta Bell let 66 go and struck 68
     * seven seconds later, the same 392 Hz under a bell's attack again. Within six keys either way, within 25 cents.
     * @param[in] c       the candidate, MIDI
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return true when it is to rest still
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    bool resting( int c, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        if ( p.m_retrigger <= 0.0f || c < 0 || c > 127 ) return false;
        // Under C5 half the rest (M35, 30.11.2026, the user's choice): over the bass rule's 200 Hz the mode has some ten
        // pitches up to C5, and at twenty onsets a minute with thirty seconds of rest they were soon all resting -- the
        // conductor then went up an octave or stood. With half the rest there the notes stay low and keep coming
        // (Empyrean's sample: middle note G sharp 4 -> E4, onsets 19.7 -> 15.6 a minute, none over C6).
        // And half of it once more when the chord has waited half its time for a tone no tail rubs with (23.12.2026, the
        // user's choice): of 400 notes that still rubbed with a tail, 301 had a tone of the chord free of any rub that
        // only rested. Come back early it stands on its own tail, which is a unison; its neighbour is a semitone. Halved
        // the rubs of 100 presets go from 1.4 to 0.7 % of the time, the pitches back within 30 s from 27 to 31 %.
        const double fc = freqOf( c ), rest = static_cast<double>( p.m_retrigger ) * ( fc < FrameHighHz ? 0.5 : 1.0 ) *
                                              ( m_tailWaited >= 0.5 * tailWaitMost( p ) ? 0.5 : 1.0 );
        for ( int k = std::max( 0, c - 6 ); k <= std::min( 127, c + 6 ); ++k )
            if ( m_now - m_pitchOffAt[static_cast<size_t>( k )] < rest &&
                 ( k == c || std::fabs( 1200.0 * std::log2( freqOf( k ) / fc ) ) < 25.0 ) )
                return true;
        return false;
    }

    /**
     * @brief Whether a candidate rubs against the other conductor: a semitone, a major seventh or a tritone from one of
     *        its notes (listenTo()), within two octaves, for a conductor whose Consonance is at least a half.
     *
     * The weight alone was not enough. Harmonic entropy, which consonanceOf() reads, lies close together below the
     * fourth -- a semitone 0.10, a whole tone 0.13, a major third 0.17 -- so even to the power 2.4 a semitone to the
     * other was only three and a half times less likely than a third, and where the rules left one candidate (one note
     * each, keys snapping in a just scale) it won however poorly it scored: Pedal Line held C# against the second's D
     * for twenty minutes. A veto here, in the draw of Free mode, in chooseNote() and against the deja vu ring; when it
     * empties the field Chords mode widens its allowance as it always did, and Free mode waits for its next decision.
     * A conductor set for clusters (Consonance under a half) keeps the weight only.
     *
     * And at any Consonance, not the pitch the other sounds now (20.11.2026, within 25 cents; an octave stays): the
     * other plays its own voices, so the same pitch taken by both is a second voice on one note, its attack swelling
     * over the first -- the note struck again, which says nothing under a pad's attack. Hearing each other had made it
     * likelier, a unison being the most consonant choice there is: over 300 presets of Noctuary's library 3.8 % of the
     * conductors' onsets doubled the other; on one root, a third.
     * @param[in] fc  the candidate, Hz
     * @param[in] p   the knobs
     * @return true when it is out
     */
    bool againstOther( double fc, const BrainParams &p ) const
    {
        for ( int k = 0; k < m_otherCount; ++k )
            if ( std::fabs( 1200.0 * std::log2( fc / m_otherHz[k] ) ) < 25.0 ) return true;   // the other's pitch
        if ( m_otherCount == 0 || p.m_consonance < 0.5f ) return false;
        for ( int k = 0; k < m_otherCount; ++k )
        {
            const bool tritones = !tritoneWritten() || k >= m_otherCount - m_heardCount;
            if ( sourcesRub( fc, m_otherHz[k], p, tritones ) ) return true;   // through the sources' pitches (29.11.2026)
            const double d = std::fabs( 1200.0 * std::log2( fc / m_otherHz[k] ) );
            if ( d >= 2400.0 ) continue;
            double c = std::fmod( d, 1200.0 );
            c = std::min( c, 1200.0 - c );
            if ( ( c > 25.0 && c < 150.0 ) || ( tritones && c > 550.0 && c < 650.0 ) ) return true;
        }
        return false;
    }

    /**
     * @brief What the conductor is holding, so another one can take it over.
     *
     * Writes at most
     * ClusterBrain::Slots notes -- twelve, NOT the four of ambient::Slots, which is the number of
     * source slots and the trap that stands next to this one: both arrays must be twelve long, or
     * the conductor writes past their end. Returns how many; a slot that has been chosen but has
     * not started yet counts, because it is about to sound.
     *
     * Message thread, from Engine::soundingCluster at the start of a crossfade; adopt() on the
     * arriving engine is its counterpart.
     * @param[out] notes  receives the MIDI notes, at least Slots long
     * @param[out] vels   receives their velocities, at least Slots long
     * @return how many were written, 0 .. Slots
     */
    int soundingNotes( int *notes, float *vels ) const
    {
        int n = 0;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 && n < Slots )
            {
                notes[n] = s.m_note;
                vels[n] = s.m_vel;
                ++n;
            }
        return n;
    }

    /**
     * @brief Take a cluster over from another conductor and carry on from there.
     *
     * A crossfade is meant to change the instrument, not the music. Left to itself the arriving
     * conductor picks its own notes, so what the listener heard was one chord fading out under a
     * different chord fading in -- two pieces of music at once for the length of the fade. Here it
     * inherits the chord instead and goes on with it: what is out of its range or too dense it
     * lets go of over the next few events, the way it would treat any cluster it was given, and
     * what is missing it adds at its own pace. Nothing is forced.
     *
     * Whatever this conductor held is released first (a NoteOff for each), then every inherited
     * note is placed in a slot with a hold of nought -- due at the next tick, so Free mode lets it
     * go through the ordinary path when it does not fit -- and emitted as a NoteOn. Message thread,
     * from Engine::adoptCluster, before the engine has rendered a block; the engine asks for a
     * fill afterwards (requestFill), because this clears the flag.
     * @param[in] notes  the inherited MIDI notes, as soundingNotes() wrote them
     * @param[in] vels   their velocities
     * @param[in] count  how many; at most Slots are taken
     * @param[in] emit   receives the NoteOffs of what was here and the NoteOns of what arrives
     * @pre called on the message thread
     * @tparam EmitFn  callable `void(const BrainEvent&)`
     */
    template <class EmitFnT>
    void adopt( const int *notes, const float *vels, int count, EmitFnT &&emit )
    {
        for ( auto &s : m_slots )
        {
            if ( s.m_note >= 0 )
            {
                traceOff( s.m_note, "off", -1.0 );
                emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, s.m_note, 0.0f } );
            }
            s = Slot{};
        }
        for ( auto &l : m_leaving )
        {
            if ( l.m_note >= 0 )
            {
                traceOff( l.m_note, "off", -1.0 );
                emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, l.m_note, 0.0f } );
            }
            l = Leaving{};
        }
        for ( int i = 0; i < count && i < Slots; ++i )
        {
            m_slots[i].m_note = notes[i];
            m_slots[i].m_vel = vels[i];
            m_slots[i].m_remaining = 0.0;
            m_slots[i].m_startIn = 0.0;
            remember( notes[i] );
            emit( BrainEvent{ BrainEvent::TypeE::NOTE_ON, notes[i], vels[i] } );
        }
        if ( count > 0 ) m_sinceOn = 0.0;
        m_filling = false;
    }

    /**
     * @brief Fill the cluster now rather than at the event rate.
     *
     * An empty chord grows by one note per tick, which is an entrance when the instrument starts
     * cold and is the right thing there. After a crossfade it is not: the preset that is leaving
     * was sounding a full cluster, and the one arriving is heard to fail rather than to enter.
     * With the library's slower conductors the wait is not a few bars. Measured on Interior Bloom,
     * which asks for six voices at an event every 98.8 seconds: two voices after one minute, three
     * after three, four after seven.
     *
     * While this is set the tick is a third of a second instead, so the chord walks in over a
     * second or two rather than landing as a block; it clears itself once the cluster is full.
     * Nothing else changes -- the notes are chosen the way they always are, by the same draw.
     *
     * Also what the conductor asks of itself when a planned silence ends. The standing wait is
     * cancelled so the first note comes at the next tick.
     */
    void requestFill()
    {
        m_filling = true;
        m_topUp = false;
        m_timer = 0.0;
    }
    /**
     * @brief The top-up (28.11.2026): under min(Density, MinVoices) sounding voices the conductor fills at
     *        TopUpSeconds a note, not at its event rate. Density had been a ceiling only -- the number that sounds
     *        settles at Hold over Event Rate, 2.8 voices in the median against a Density of 4 -- and after a journey's
     *        step that carried no common tone the chord grew one note every twenty seconds and more. A pace an ear
     *        follows note by note, not a block.
     * @param[in] density  the density in force
     */
    void topUp( int density )
    {
        if ( m_filling || activeCount() >= std::min( density, MinVoices ) ) return;
        m_filling = true;
        m_topUp = true;
        m_timer = std::min( m_timer, TopUpSeconds );
    }
    /**
     * @brief Whether the cluster is being filled at speed.
     * @return true from requestFill() until the cluster once reaches its density
     */
    bool filling() const { return m_filling; }
    /** @brief Seconds until the next decision (Empyrean's Step shows them running down). @return seconds */
    double untilNext() const { return m_timer; }
    /**
     * @name Read-outs for the panel and the tests
     *
     * How much the homeostat is leaning right now (+ towards more surprise, - towards less), the
     * entropy of the recent interval choices in bits, and the cascade's excitation in multiples
     * of the base rate. For the panel and the tests.
     * @{ */
    /**
     * @brief The homeostat's lean as of the last decision.
     * @return -1 .. 1 times Homeostat: positive flattens the draw towards surprise, negative
     *         sharpens it; 0 with Homeostat off or too little history
     */
    float lean() const { return m_lastLean; }
    /**
     * @brief The entropy of the faded interval histogram the homeostat reads.
     * @return bits, 0 for a conductor repeating one interval up to log2(12) = 3.58 for twelve
     *         classes in balance; 0 before any interval was made
     */
    float entropyBits() const
    {
        float total = 0.0f;
        for ( float w : m_ic ) total += w;
        if ( total <= 0.0f ) return 0.0f;
        double h = 0.0;
        for ( float w : m_ic )
            if ( w > 0.0f )
            {
                const double pr = w / total;
                h -= pr * std::log2( pr );
            }
        return static_cast<float>( h );
    }
    /**
     * @brief The Hawkes clock's excitation.
     * @return how much faster than its base rate the timer runs, 0 at rest; the engine turns it
     *         into a matrix source and the sources' activity read it
     */
    double excitation() const { return m_excite; }
    /**
     * @brief One place of the deja-vu ring, for the panel's picture of the loop.
     * @param[in] i  place, 0 .. Ring - 1
     * @return the MIDI note held there, or -1 for an empty place or an index out of range
     */
    int ringNote( int i ) const { return ( i >= 0 && i < Ring ) ? m_ring[i] : -1; }
    /**
     * @brief Where the deja-vu ring stands.
     * @return the place the last choice was written to, 0 .. Loop - 1
     */
    int ringPos() const { return m_ringPos; }
    /** @} */

    /**
     * @brief Advance `dt` seconds.
     *
     * `freqOf(int note) -> double`, `emit(const BrainEvent&)`.
     * `anchorNote` (>= 0) pins the root to a note the player holds on the keyboard.
     *
     * One tick of the conductor, from Engine::process once per control block on the audio thread
     * (under Quantize once per note value, with the accumulated time). In order: a conductor
     * switched off releases everything it holds, once; an anchor that moves the root may begin a
     * planned silence; the density glide, a changeover in progress and the guard clocks advance;
     * notes held back by Blend are released as their few milliseconds run out; the key histogram
     * fades and grows; then the mode's own decision -- updateChords() in Chords mode, else, below,
     * the hold expiries with their two guards, the memoryless clock with its floor and its guards,
     * the retirement of a voice when the room is full, the weighted draw with the root's wander
     * inside it, the constellation memory, the deja-vu ring, and Blend's extra notes.
     * @param[in] dt          seconds since the last tick: a control block, or the wait Quantize accumulated
     * @param[in] pIn         the knobs as the engine filled them for this block (read through guard())
     * @param[in] anchorNote  the lowest MIDI note held on the keyboard, or -1; while held it is the root and the root
     *                        does not wander
     * @param[in] freqOf      see FreqFn
     * @param[in] emit        see EmitFn
     * @tparam FreqFn  callable `double(int note)`: the frequency of a MIDI note in the engine's current scale
     * @tparam EmitFn  callable `void(const BrainEvent&)`: receives every NoteOn and NoteOff
     */
    template <class FreqFnT, class EmitFnT>
    void update( double dt, const BrainParams &pIn, int anchorNote, FreqFnT &&freqOf, EmitFnT &&emit )
    {
        // What the tuning allows the knobs to mean (25.09.2026, the review's finding F6), and the
        // key profile of the scale in force (F1). Everything below reads p.
        BrainParams        guarded;
        const BrainParams &p = guard( pIn, guarded );
        refreshProfile( p );
        trackTails( dt, p, freqOf );
        if ( !p.m_on )
        {
            if ( m_wasOn )
            {
                for ( auto &s : m_slots )
                    if ( s.m_note >= 0 )
                    {
                        traceOff( s.m_note, "off", -1.0 );
                        emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, s.m_note, 0.0f } );
                        s.m_note = -1;
                    }
                m_wasOn = false;
            }
            return;
        }
        if ( !m_wasOn )
        {
            m_wasOn = true;
            m_timer = 0.5;
        }
        if ( m_ringingOut )
        {   // on its way out of a step (ringOut): the voices go in their row, and nothing begins
            auto go = [&]( int &note, double &left, const char *why )
            {
                if ( note < 0 ) return;
                left -= dt;
                if ( left > 0.0 ) return;
                traceOff( note, why, -1.0 );
                emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, note, 0.0f } );
                note = -1;
            };
            for ( auto &s : m_slots ) go( s.m_note, s.m_remaining, "step" );
            for ( auto &l : m_leaving ) go( l.m_note, l.m_in, "step" );
            return;
        }

        // A planned silence (R5.6). At a root change -- and only there -- the conductor may let
        // everything go and leave the room empty for a few seconds. This is the one exception to
        // "nothing ends in the void": at a section boundary an empty stretch is a breath, anywhere
        // else it is a dropout. The voices are not cut together, which would be Anti 1; each is
        // given a short rest of its own and the ordinary note-off path lets it go, Release Gap and
        // all, so the room empties from one end rather than at a stroke.
        if ( anchorNote >= 0 && anchorNote != m_root && p.m_silence > 0.0f && m_silenceLeft <= 0.0 &&
             m_rng.uniform() < p.m_silence )
        {
            m_silenceLeft =
                static_cast<double>( p.m_silenceLen ) * ( 0.667 + 0.667 * static_cast<double>( m_rng.uniform() ) );
            int n = 0;
            for ( auto &s : m_slots )
                if ( s.m_note >= 0 )
                {
                    const double rest = 0.5 + 1.5 * static_cast<double>( m_rng.uniform() ) + 0.7 * n++;
                    if ( rest < s.m_remaining ) s.m_why = "silence";
                    s.m_remaining = std::min( s.m_remaining, rest );
                }
        }
        if ( anchorNote >= 0 ) m_root = anchorNote;
        yieldToHeard( p, freqOf );   // the family jam's leader, when heard (plan E3): nothing without hearAlso()

        // Density glides (Anti 9). A change of density -- by hand, by a macro, by the Arc -- is
        // carried out one voice at a time over Density Slew minutes instead of at once: five voices
        // appearing together is an edit, not a piece of music. The first tick takes the value as it
        // stands, so nothing ramps in from nowhere when the instrument starts.
        {
            const double tgt = static_cast<double>( formDensity( p ) );
            if ( m_densityNow < 0.0 || p.m_densitySlew <= 0.0f )
            {
                m_densityNow = tgt;
                m_densityTarget = tgt;
            }
            else
            {
                if ( tgt != m_densityTarget )
                {
                    m_densityTarget = tgt;
                    m_densityStep = std::fabs( tgt - m_densityNow ) /
                                    std::max( 1.0, static_cast<double>( p.m_densitySlew ) * 60.0 );
                }
                const double d = m_densityTarget - m_densityNow, s = m_densityStep * dt;
                m_densityNow += ( std::fabs( d ) <= s ) ? d : ( d > 0.0 ? s : -s );
            }
        }

        // A changeover in progress (R6.3). Three things in order: a tone that belongs to both roots
        // begins now, the root itself moves at the middle of the window, and only at its end is
        // whatever still sounds on the old root asked to go. A listener hears the harmony turn
        // rather than switch, which is the whole of the difference.
        if ( m_pivotLeft > 0.0 )
        {
            if ( !m_pivotAnnounced && m_pivotOld >= 0 && m_pivotTo >= 0 )
            {
                m_pivotAnnounced = true;
                const int lo = std::min( p.m_low, p.m_high ), hi = std::max( p.m_low, p.m_high );
                const int span = std::max( 1, hi - lo + 1 );
                const int from = lo + m_rng.below( span );
                // A tone that belongs to both roots: a perfect consonance to each if there is one,
                // else an imperfect one, a third or a sixth. Root, fourth and fifth alone share a
                // tone only when the two roots stand a second, a fourth or a fifth apart, and four
                // of the six steps the root takes are thirds and sixths -- so two changeovers in
                // three found nothing and went unannounced. The tone also has to pass what every
                // other note passes: a pivot a third above the foundation is still a third there.
                int found = -1;
                for ( int tier = 0; tier < 2 && found < 0; ++tier )
                {
                    for ( int i = 0; i < span; ++i )
                    {
                        const int c = lo + ( ( from - lo + i ) % span );
                        if ( c < 0 || c > 127 || sounding( c ) || holdsPitch( freqOf( c ), freqOf ) ) continue;
                        const int  a = icOf( c, m_pivotOld, p, freqOf ), b = icOf( c, m_pivotTo, p, freqOf );
                        const bool fits =
                            tier == 0 ? ( perfectTo( a ) && perfectTo( b ) ) : ( consonantTo( a ) && consonantTo( b ) );
                        // Admissible like any other note -- in range, rested, not a constellation
                        // heard lately, and by the rules -- except that a pivot tone may be the
                        // leading note, which is the one place R4.4 allows it.
                        // And it stands beside the other voices as any chosen note must (19.11.2026): Grit Passage's
                        // pivot was a B flat under a sounding B for nineteen seconds.
                        if ( fits && admissible( c, lo, hi, p, freqOf, true ) && !rubsOwn( freqOf( c ), p, freqOf ) &&
                             !againstOther( freqOf( c ), p ) )
                        {
                            found = c;
                            break;
                        }
                    }
                }
                if ( M_Ear ) earPivot( from, lo, hi, found, p, freqOf );   // B1 log
                if ( found >= 0 )
                {
                    ++m_pivotTones;
                    if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );   // the set that ends here
                    startIn( found, p, emit );
                    m_pivotTone = found;   // read by ArrivePivot alone
                    if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );
                }
            }
            const double was = m_pivotLeft;
            m_pivotLeft -= dt;
            if ( was > 0.5 * static_cast<double>( p.m_pivot ) &&
                 m_pivotLeft <= 0.5 * static_cast<double>( p.m_pivot ) && m_pivotTo >= 0 )
                setRoot( m_pivotTo, p );
            if ( m_pivotLeft <= 0.0 )
            {
                m_pivotLeft = 0.0;
                // In Free mode, on the old root's pitch class as the tuning plays it (20.11.2026): by key, a scale
                // whose keys snap kept a neighbouring key on the old root's very pitch (JI Pentatonic plays 66, 67
                // and 68 as one note), and a scale without an octave (Bohlen-Pierce, walked degree by degree) asked
                // voices twelve keys away, on other pitches, to go instead. Chords mode is left as it was: there
                // `remaining` counts age, and setting it to a second makes a voice the youngest rather than asking
                // it to go -- a fault of its own, not of keys and pitches, noted for Rene (plan A4 port note).
                if ( m_pivotOld >= 0 )
                    for ( auto &s : m_slots )
                        if ( s.m_note >= 0 &&
                             ( p.m_mode == BrainModeE::CHORDS
                                   ? ( ( s.m_note - m_pivotOld ) % 12 + 12 ) % 12 == 0
                                   : pitchClassEqual( freqOf( s.m_note ), freqOf( m_pivotOld ) ) ) )
                        {
                            // Arrival, pivot (20.11.2026, plan F1b): the pivot tone was chosen because it belongs to
                            // both roots, and the search lets it be the old root's own pitch class -- so it was asked
                            // to go with the old harmony it was there to join to the new one, a window plus a second
                            // after it began (1432 of the library's 13591 notes that ended before their attack). It
                            // keeps its hold. Nothing is drawn here, so the stream is untouched until its end moves.
                            if ( s.m_note == m_pivotTone && p.m_mode != BrainModeE::CHORDS &&
                                 ( p.m_arrive & BrainParams::ArrivePivot ) != 0 )
                                continue;
                            // Measurement only (not in ArriveAll): neither does a voice that has not arrived -- most
                            // often one the draw struck on the old root inside the window, before the root moved.
                            if ( p.m_mode != BrainModeE::CHORDS && p.arriving( BrainParams::ArriveChangeoverYoung ) &&
                                 !arrived( s, p ) )
                                continue;
                            // Measurement only (not in ArriveAll): in Chords mode `remaining` is the voice's age, and
                            // the line below makes the old root's voice the youngest instead of asking it to go (plan
                            // A4 port note). This asks it to go within a second, as Free mode does.
                            if ( p.m_mode == BrainModeE::CHORDS && s.m_note != m_pivotTone &&
                                 ( p.m_arrive & BrainParams::ArriveChordsChangeover ) != 0 )
                            {
                                bool parked = false;
                                for ( auto &l : m_leaving )
                                    if ( l.m_note < 0 )
                                    {
                                        l.m_note = s.m_note;
                                        l.m_in = 1.0;
                                        l.m_why = "changeover";
                                        l.m_age = s.m_remaining;
                                        parked = true;
                                        break;
                                    }
                                if ( parked )
                                {
                                    s.m_note = -1;
                                    continue;
                                }
                            }
                            if ( s.m_remaining > 1.0 && p.m_mode != BrainModeE::CHORDS )
                                s.m_why = s.m_note == m_pivotTone ? "changeover_pivot" : "changeover";
                            s.m_remaining = std::min( s.m_remaining, 1.0 );
                        }
                m_pivotTo = m_pivotOld = -1;
                m_pivotTone = -1;
            }
        }

        // The clocks the guards below read: how long since anything began, how long since anything
        // ended, and the running time against which a pitch's own rest is measured. Counted at the
        // control rate, which is where every decision here is made.
        m_sinceOn += dt;
        m_sinceOff += dt;
        m_now += dt;
        m_age += dt;
        m_rootAge += dt;
        if ( p.m_rateBreath > 0.0f )
        {
            m_breathPhase += dt / std::max( 10.0, static_cast<double>( p.m_breathPeriod ) * 60.0 );
            if ( m_breathPhase > 1.0e6 ) m_breathPhase -= 1.0e6;
            const double tau = TwoPiD;
            m_breathValue = static_cast<float>(
                ( std::sin( tau * m_breathPhase ) + 0.5 * std::sin( tau * m_breathPhase * 1.6180339887 ) ) / 1.5 );
        }

        // Notes chosen a moment ago and held back so that they arrive together (Blend).
        for ( auto &s : m_slots )
        {
            if ( s.m_note < 0 || s.m_startIn <= 0.0 ) continue;
            s.m_startIn -= dt;
            if ( s.m_startIn <= 0.0 )
            {
                s.m_startIn = 0.0;
                m_sinceOn = 0.0;
                emit( BrainEvent{ BrainEvent::TypeE::NOTE_ON, s.m_note, s.m_vel } );
            }
        }

        // What has been sounding, and for how long. A note held for four minutes tells more about
        // where the music is than one that passed through in twenty seconds, and on this
        // instrument that is the difference between almost every pair of notes. The memory fades
        // over about three minutes, so the key can drift when the music does instead of being
        // anchored for ever to whatever it opened with.
        {
            const double fade = std::exp( -dt / 180.0 );
            for ( float &w : m_pcWeight ) w = static_cast<float>( w * fade );
            for ( const auto &s : m_slots )
                if ( s.m_note >= 0 ) m_pcWeight[pitchClassOf( freqOf( s.m_note ) )] += static_cast<float>( dt );
        }
        stepFrame( dt, p, freqOf );   // the chord in force and its changes (25.11.2026)
        answerClock( p );             // a follower answers its leader (27.11.2026)
        if ( m_frameLeader == nullptr )
        {
            const float step = static_cast<float>( dt ) / BassGlideSeconds;
            m_bassPresence = clampv( m_bassPresence + ( m_frame.m_on && m_frame.m_bassAway ? -step : step ), 0.0f, 1.0f );
            const float deep = BassSwellDb * clampv( p.m_form, 0.0f, 1.0f ) * clampv( 2.0f * p.m_rests, 0.0f, 1.0f );
            const float ph = static_cast<float>( piecePhase() );
            const float want = m_frame.m_on && m_frame.m_shape > 0 ? deep * settingOut( ph ) * ( lightCurve( m_frame.m_low, ph ) - BassSwellMean ) : 0.0f;
            const float most = BassSwellStep * static_cast<float>( dt );
            m_bassSwell += clampv( want - m_bassSwell, -most, most );
            // the light and the width of the whole mix; more dark than bright: hard mids are no light
            const float mix = m_frame.m_on && m_frame.m_shape > 0 ? clampv( p.m_form, 0.0f, 1.0f ) * settingOut( ph ) : 0.0f;
            const float slow = FormMixStep * static_cast<float>( dt );
            m_tone += clampv( FormToneDb * mix * ( lightCurve( m_frame.m_light, ph ) - 0.7f ) - m_tone, -slow, slow );
            m_wide += clampv( FormWideDb * mix * ( lightCurve( m_frame.m_width, ph ) - 0.5f ) - m_wide, -slow, slow );
        }
        else if ( const bool away = secondAway(); away != m_away )
        {   // The second conductor steps out: its voices go one after another, eight seconds apart, and it begins nothing
            // until its rest is over; then it comes back at a top-up's pace.
            m_away = away;
            if ( away )
            {
                int k = 0;
                for ( auto &s : m_slots )
                    if ( s.m_note >= 0 ) letGo( s, std::max( 8.0 * ++k, arrivesIn( s, p ) ), p, "rest" );
            }
            else if ( m_silenceLeft <= 0.0 )
                m_filling = m_topUp = true;
        }
        const bool steppedOut = m_frameLeader != nullptr && m_away;   // the first conductor plays on under it
        if ( m_bassLeft > 0.0 ) beginBass( dt, p, freqOf, emit );   // (25.12.2026)
        if ( p.m_mode == BrainModeE::CHORDS )
        {
            updateChords( dt, p, freqOf, emit );
            return;
        }

        bool lastVoiceDue = false;
        for ( auto &s : m_slots )
        {
            if ( s.m_note < 0 ) continue;
            // While the foreground speaks (holdOnsets) the background stands still under it, its holds as well as its
            // onsets (29.11.2026): at Rich's pace -- holds of 6 .. 10 s -- a near Phrase of fifteen seconds and the ten
            // after it had let every voice go, and the soloist played into silence (Zodiacal's audit: 11 times the
            // silence). Chords mode exchanges only on its clock, which the hold stops already.
            if ( !m_onsetHold ) s.m_remaining -= dt;
            s.m_age += dt;
            if ( s.m_remaining > 0.0 ) continue;
            // Two guards on letting go. Overlap keeps a voice sounding until the one that replaces
            // it has been in the air for its seconds, so no change ever lands on an empty chord;
            // Release Gap keeps two note-offs apart, so a cluster never collapses at once. Both
            // only postpone: the note goes as soon as the condition is met. And nothing ends in
            // the void (G3): the LAST voice does not go at all until its replacement is in -- it
            // used to, when it was alone, and an hour under the rules at full had 115 seconds of
            // silence in it and sixteen changes that landed on nothing.
            if ( p.m_overlap > 0.0f )
            {
                const bool heard = s.m_why == HeardWhy;   // yieldToHeard(): another instrument stands against it
                // (in the second conductor's rest its last one goes too: the first conductor's chord is there)
                if ( activeCount() <= 1 && !heard && !steppedOut )
                {
                    lastVoiceDue = true;
                    continue;
                }
                const double wait = heard || steppedOut ? 0.0
                                    : stepRubs( m_lastNote, s.m_note, p, freqOf )
                                        ? std::min( static_cast<double>( p.m_overlap ), 2.0 )
                                        : static_cast<double>( p.m_overlap );
                if ( m_sinceOn < wait ) continue;
            }
            if ( p.m_releaseGap > 0.0f && m_sinceOff < releaseGap( p ) && s.m_why != HeardWhy )
                continue;
            if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );   // the constellation that ends here
            traceOff( s.m_note, s.m_why, -1.0 );
            emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, s.m_note, 0.0f } );
            if ( s.m_note >= 0 && s.m_note < 128 ) m_pitchOffAt[static_cast<size_t>( s.m_note )] = m_now;
            m_sinceOff = 0.0;
            s.m_note = -1;
        }
        // The last voice, due, simply lies until the clock's next decision brings its replacement,
        // and goes once the newcomer has sounded its Overlap. Asking for the replacement at once
        // was tried: where the holds are shorter than the rate, the decisions then followed the
        // holds -- a pulse, with a coefficient of variation of 0.09 in the gaps, which is the one
        // thing G2 forbids. The clock is the clock; the voice waits for it.
        (void)lastVoiceDue;

        // While the pause runs nothing new begins. When it ends the cluster walks back in rather
        // than waiting out a draw made before it: a minute of nothing after the silence would read
        // as a fault, not as a rest.
        if ( m_silenceLeft > 0.0 )
        {
            m_silenceLeft -= dt;
            if ( m_silenceLeft <= 0.0 )
            {
                m_silenceLeft = 0.0;
                requestFill();
            }
            return;
        }
        if ( steppedOut ) return;

        const double mean = tickSeconds( p );
        m_lastLean = leanOf( p );
        // A wait already begun was drawn against the rate that began it. Turn Event Rate down
        // from a hundred seconds to five and nothing happened for the rest of the old interval:
        // minutes of a knob that looked broken. The same thing kept the cluster thin -- when a
        // note leaves and the conductor switches to its filling pace, the wait still standing
        // was drawn at the slow one. Capping it was not enough; it is RESCALED, so the wait is
        // always measured in units of the rate that applies now and the shape of the draw is
        // kept. No preset modulates brain_rate, so nothing rendered before renders differently.
        if ( m_timerMean > 0.0 && mean != m_timerMean ) m_timer *= mean / m_timerMean;
        m_timerMean = mean;
        advanceTimer( dt, p, mean );
        topUp( clampv( static_cast<int>( std::lround( m_densityNow ) ), 1, Slots ) );   // (28.11.2026)
        if ( m_onsetHold )
        {
            m_timer = std::max( m_timer, 0.2 );
            return;
        }   // the foreground is speaking: no new onset
        if ( m_timer > 0.0 ) return;
        // A memoryless draw, with a floor: no change faster than every twenty seconds (Anti 2),
        // which an exponential alone would give a quarter of the time at a mean of a minute. At
        // fast rates the floor is half the mean, so a conductor asked for two seconds still gets
        // them; the rule book's own rates begin at twenty.
        m_timer = clampv( gapDraw( mean ), std::min( 20.0, 0.5 * mean ), mean * 4.0 );
        m_timerMean = mean;

        // Two onsets belong either inside the window in which the ear fuses them into one sound,
        // or far enough apart to be two voices. In between they are heard as one chord played
        // inaccurately, which is the sound of a machine and not of an instrument. An event that
        // falls there waits for the far side rather than being dropped. The entrance is exempt: a
        // cluster walking in at a third of a second would otherwise never assemble at all.
        // The far side moves in with the pace (29.11.2026): three seconds, or three quarters of the mean gap where
        // that is shorter, never under 1.2 s -- at Rich's pace (notes of 6 .. 10 s, a gap of two) a fixed three
        // seconds had held four voices to under three.
        const double apart = clampv( 0.75 * mean, 1.2, 3.0 );
        // (A top-up keeps the guard, 29.11.2026: only the entrance -- requestFill's walk-in -- is exempt; a top-up's note
        // had come half a second after the last one.)
        if ( p.m_onsetGuard && !( m_filling && !m_topUp ) && m_sinceOn > 0.03 && m_sinceOn < apart )
        {
            m_timer = apart - m_sinceOn;
            return;
        }
        // And no decision inside twenty seconds of the last one (Anti 2) -- the floor the timer's
        // draw has, made a guard, so that neither the breath, a rescaled wait nor a last voice
        // asking for its replacement can get under it. Half the rate where the rate is faster.
        // A gust (Cascade, R5.5) is the one thing allowed under it: while the excitation is up
        // the floor comes down with it, so events can breed events as the rule intends.
        {
            const double least = std::min( 20.0, 0.5 * static_cast<double>( p.m_rateSeconds ) * formPace( p ) ) /
                                 ( ( 1.0 + m_excite ) * paceOf( p ) );
            if ( !m_filling && m_sinceOn > 0.03 && m_sinceOn < least )
            {
                m_timer = least - m_sinceOn;
                return;
            }
        }

        const int low = std::min( p.m_low, p.m_high ), high = std::max( p.m_low, p.m_high );
        const int density = clampv( static_cast<int>( std::lround( m_densityNow ) ), 1, Slots );
        if ( m_filling && activeCount() >= density ) m_filling = false;
        const KeyEstimate key = p.m_key > 0.0f ? findKey( m_pcWeight, modalProfile() ) : KeyEstimate{};
        int    retired = -1;        // the voice this exchange lets go, and the seconds it had left: given back where the
        double retiredHold = 0.0;   // newcomer has to wait for a tail (tailForbids())

        if ( activeCount() >= density )
        {
            // One over the target already: an exchange is under way, its retiring voice sounding
            // out the overlap. Nothing else changes until it has gone.
            if ( p.m_overlap > 0.0f && activeCount() > density ) return;
            // Room is full: half of the time retire a note, else wait.
            if ( m_rng.uniform() >= 0.5f ) return;
            int         best = -1;
            const char *why = "retire";   // for M_OffWhy only
            // Arrival, Free (20.11.2026, plan F1b): neither way of choosing asked how long the voice had been
            // sounding, and the one that would end soonest was often one Layers had just given a short hold -- 3699 of
            // the library's notes went before their attack was over. With the bit on, only a voice that has arrived
            // (or is due anyway) may be retired; when none has, the decision waits until the first one arrives. Above
            // the target too (31.12.2026): that shedding had been left as it was while Density seldom came down, but a
            // piece's shape thins the chord many times an hour, and the notes let go before their attack had doubled.
            const bool spare = p.arriving( BrainParams::ArriveFree );
            auto       may = [&]( const Slot &s ) { return !spare || s.m_remaining <= 0.0 || arrived( s, p ); };
            // Which one leaves is half the question. By the clock alone -- the note that would end
            // soonest -- whatever the additions gained in harmonicity is given back one voice at a
            // time, and the chord never settles anywhere. With Harmonic up, the voice that goes is
            // the one whose leaving does the rest of the chord the most good. The draw is
            // short-circuited at zero, so a conductor that has not been asked for this behaves
            // exactly as it always did, down to the random stream.
            if ( p.m_harmonic > 0.0f && m_rng.uniform() < p.m_harmonic )
            {
                why = "retire_harmonic";
                double bestH = -1.0;
                for ( int i = 0; i < Slots; ++i )
                {
                    if ( m_slots[i].m_note < 0 || !may( m_slots[i] ) ) continue;
                    double rest[Slots];
                    int    m = 0;
                    for ( int j = 0; j < Slots; ++j )
                        if ( j != i && m_slots[j].m_note >= 0 && m < Slots ) rest[m++] = freqOf( m_slots[j].m_note );
                    const double h = m >= 2 ? harmonicityOf( rest, m, p ) : 0.0;
                    if ( h > bestH )
                    {
                        bestH = h;
                        best = i;
                    }
                }
            }
            else
            {
                double rem = 1e12;
                for ( int i = 0; i < Slots; ++i )
                    if ( m_slots[i].m_note >= 0 && m_slots[i].m_remaining < rem && may( m_slots[i] ) )
                    {
                        rem = m_slots[i].m_remaining;
                        best = i;
                    }
            }
            if ( best < 0 && spare )
            {
                m_timer = std::min( m_timer, untilArrival( p ) );   // the decision waits for the first arrival
                return;
            }
            if ( best < 0 ) return;
            if ( p.m_overlap > 0.0f && activeCount() == density )
            {
                // The exchange in the rule's order (R5.4, G3): the newcomer first, below, and
                // the voice it replaces goes once the newcomer has sounded for Overlap seconds --
                // through the expiry above, which is where that wait is kept. It used to be the
                // other way round, note-off and note-on on one tick, so every change landed on a
                // chord one voice thinner than the one the listener had been hearing.
                if ( m_slots[best].m_remaining > -1.0e-9 ) m_slots[best].m_why = why;
                retired = best;
                retiredHold = m_slots[best].m_remaining;
                m_slots[best].m_remaining = -1.0e-9;   // due, and already "on its way out" to chordKey()
            }
            else
            {
                // A note retired because the room is full is a note-off like any other, and the two
                // clocks that guard note-offs apply to it: it waits its turn rather than slipping past.
                if ( p.m_releaseGap > 0.0f && m_sinceOff < releaseGap( p ) ) return;
                if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );
                if ( M_OffWhy )   // a voice already due goes for its own reason
                    traceOff( m_slots[best].m_note,
                              m_slots[best].m_remaining <= 0.0 ? m_slots[best].m_why
                                                               : ( activeCount() > density ? "density" : why ),
                              -1.0 );
                emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, m_slots[best].m_note, 0.0f } );
                if ( m_slots[best].m_note >= 0 && m_slots[best].m_note < 128 )
                    m_pitchOffAt[static_cast<size_t>( m_slots[best].m_note )] = m_now;
                m_sinceOff = 0.0;
                m_slots[best].m_note = -1;
                // At the target this is an exchange: one note leaves, one arrives below, and the
                // cluster stays the size it was. ABOVE the target it must not be -- Density had been
                // turned down, and refilling here is what made the cluster ignore that. Measured over
                // ninety-second stretches before this line existed: asked for two voices while ten
                // were sounding, it held 9.99; asked for one, 7.79. Now it sheds one per tick until
                // it is where it was asked to be.
                if ( activeCount() >= density ) return;
            }
        }

        // Weighted choice of the next note. Weighed BEFORE the root is allowed to wander (below):
        // a draw that found no candidate used to have moved the root all the same, and under the
        // rules at full, where the vetoes empty the field now and then, that was more root
        // changes than decisions -- sixteen an hour for sixty. If the root does move, the field
        // is weighed again against the root that now stands.
        const double mid = 0.5 * ( low + high ), half = std::max( 1.0, 0.5 * ( high - low ) );
        const float  lean = m_lastLean;
        float        weights[128] = {};
        float        total = 0.0f;
        bool         wandered = false, waits = false;
        int          top = high;   // the field's top; under the frame an octave over the register when it held nothing
    weigh:
        std::fill( std::begin( weights ), std::end( weights ), 0.0f );
        total = 0.0f;
        waits = false;
        const double rootFreq = freqOf( m_root );
        bool         rootSounding = false;
        for ( auto &s : m_slots )
            if ( s.m_note >= 0 && pitchClassEqual( freqOf( s.m_note ), rootFreq ) ) rootSounding = true;
        for ( int c = low; c <= top && c < 128; ++c )
        {
            if ( sounding( c ) ) continue;
            // A pitch that has only just been let go is not a new note, it is the same note again --
            // which is the one repetition this music notices. It rests for its seconds first.
            if ( resting( c, p, freqOf ) ) continue;
            const double fc = freqOf( c );
            if ( againstOther( fc, p ) ) continue;      // the other conductor's notes (listenTo())
            if ( rubsOwn( fc, p, freqOf ) ) continue;   // its own, a minor second or ninth
            if ( holdsPitch( fc, freqOf ) ) continue;   // its own pitch under another key, which snapped keys give
            if ( tailForbids( fc, p ) )                 // a neighbour of what still sounds out
            {
                waits = true;
                continue;
            }
            const float w = freeWeight( c, fc, rootFreq, rootSounding, mid, half, lean, key, low, high, p, freqOf );
            if ( w < 0.0f ) continue;   // a veto: the candidate is out, and weights[c] stays at nought
            weights[c] = w;
            total += w;
        }
        if ( total <= 0.0f )
        {
            if ( waits )
            {   // The chord stands a while longer: the voice that was to go stays, and the draw is made again in a second.
                if ( retired >= 0 ) m_slots[retired].m_remaining = std::max( retiredHold, 2.0 );
                m_timer = 1.0;
                return;
            }
            // The frame (26.11.2026, Rene: the conductors sounded thin): what the bass may not hold goes over it. A second
            // conductor low in the register found its bass vetoed by the rule of thumb and its upper notes taken by the
            // first conductor, drew nothing and stayed a voice short -- 0.93 voices sounding became 0.69. It looks an
            // octave higher instead.
            if ( m_frame.m_on && p.m_frame > 0.0f && top == high && high < 127 )
            {
                top = std::min( 127, high + 12 );
                goto weigh;
            }
            if ( M_Ear ) earFree( -1, rootSounding, mid, half, lean, key, low, high, p, freqOf );   // B1 log
            return;
        }
        // The root wanders on Wander, and on Root Move, which until 12.09.2026 did nothing in this
        // mode: it was read only in Chords, and Free is what every preset in the library selects.
        // One draw from the stream, once a decision, and only once the field has proved to hold a
        // candidate -- see above.
        // Not during the exposition, though: the root stays where the night began until the
        // cluster has once stood at its density, or for four minutes at the least (R6.5's first
        // section has one root; R6.1 has the first change at four minutes at the earliest). A
        // changeover announced five milliseconds after the first note was the alternative.
        if ( !m_settled && ( activeCount() >= density || m_age > 240.0 ) ) m_settled = true;
        if ( !wandered && m_settled )
        {
            wandered = true;
            // The way home (R6.4) also asks for the moves that get there: away from home and ripe,
            // the root moves oftener, so a piece two steps out at the fiftieth minute is not left
            // waiting for a chance that comes once in ten minutes.
            // R6.1's upper bound, as a certainty rather than a chance: past twelve minutes the
            // next decision ASKS whether the root should move, however the dice fall. Left to the
            // dice alone, two hours in eight had two root changes where section 11 wants three to
            // ten -- and a conductor whose root does not move keeps one pitch class sounding for
            // a third of the hour, which is the last line of that table. The draw is made either
            // way, so a conductor with Wander and Root Move at nought is untouched, down to the
            // last bit of its random stream.
            const float chance = moveChanceOf( p );
            const float u = m_rng.uniform();
            // Under the frame the root moves where a piece ends and nowhere else (27.11.2026): no piece in Rene's 56
            // albums modulates, and from piece to piece the centre moved 85 times in a hundred.
            const bool ask = framePieces( p ) ? m_frame.m_pieceDue : ( u < chance || m_rootAge > 3.0 * p.m_rootEvery );
            if ( anchorNote < 0 && chance > 0.0f && ask )
            {
                const int was = m_root;
                if ( !m_rootHold ) wanderRoot( low, high, freqOf, p );
                if ( m_root != was ) goto weigh;
            }
        }
        // The draw, and then the one thing the draw cannot see: whether this exact chord has been
        // heard before. A pitch may return, a constellation may not (R6.6) -- so a candidate that
        // would rebuild a chord from the last few minutes is struck out and the draw repeated, at
        // most a few times, because a conductor that refuses everything plays nothing.
        int chosen = -1;
        for ( int attempt = 0; attempt < 4 && total > 0.0f; ++attempt )
        {
            float r = m_rng.uniform() * total;
            chosen = -1;
            for ( int c = low; c <= top && c < 128; ++c )
            {
                r -= weights[c];
                if ( r <= 0.0f && weights[c] > 0.0f )
                {
                    chosen = c;
                    break;
                }
            }
            if ( chosen < 0 )
                for ( int c = std::min( top, 127 ); c >= low; --c )
                    if ( weights[c] > 0.0f )
                    {
                        chosen = c;
                        break;
                    }
            if ( chosen < 0 ) break;
            if ( !constellationHeard( chosen, p, freqOf ) ) break;
            total -= weights[chosen];
            weights[chosen] = 0.0f;
            chosen = -1;
        }
        if ( M_Ear ) earFree( chosen, rootSounding, mid, half, lean, key, low, high, p, freqOf );   // B1 log
        if ( chosen < 0 ) return;
        chosen = viaDejaVu( chosen, p, -1, low, high, freqOf );
        // Three constellations are stamped here, and the first of them is the one that was missing:
        // the set that is ENDING. A constellation ends either because a voice goes -- stamped on
        // the note-off paths -- or because one ARRIVES, and that second way was stamped only at the
        // set's birth. Measured: a chord that had sounded until minute 48 was remembered as of
        // minute 42, and came back at minute 57, nine minutes after it was last heard rather than
        // fifteen. Then the set the new note makes, and the set it leaves behind once whatever is
        // sounding out its overlap has gone.
        if ( p.m_memory > 0.0f )
        {
            rememberChord( chordKey( -1, freqOf ) );
            rememberChord( chordKey( chosen, freqOf ) );
            rememberChord( chordKey( chosen, freqOf, true ) );
        }

        for ( auto &s : m_slots )
        {
            if ( s.m_note >= 0 ) continue;
            s.m_note = chosen;
            s.m_remaining = holdFor( chosen, low, high, p, isLowest( chosen ) );
            s.m_why = m_holdWhy;
            const float vel = velocityFor( chosen, low, high, p );   // nearness, not loudness (Top Soft)
            s.m_vel = vel;
            s.m_age = 0.0;
            s.m_arrival = p.attackFor( vel );
            s.m_remaining = keepArrival( s.m_remaining, vel, p );
            s.m_why = m_holdWhy;
            m_sinceOn = 0.0;
            emit( BrainEvent{ BrainEvent::TypeE::NOTE_ON, chosen, vel } );
            kick( p );
            remember( chosen );
            break;
        }

        // Blend: the rest of the chord comes with it. Each further note is chosen against the
        // ones already committed -- the slot is taken at once, so the next choice sees it -- and
        // released a few milliseconds later, all of them inside the window in which the ear
        // fuses onsets into one event. Short-circuited at zero, so a conductor that has not been
        // asked for this draws nothing extra from its random stream. Not from silence, though:
        // the sound builds from below, one voice first (R2.3), and a chord that lands whole on an
        // empty room is an edit -- so the entrance, and the return after a rest, is a single note,
        // and Blend fills what is added to a chord already there.
        if ( p.m_blend > 0.0f && activeCount() > 1 )
        {
            const int missing = density - activeCount();
            const int extra = static_cast<int>( std::lround( static_cast<double>( p.m_blend ) * missing ) );
            // Never past thirty milliseconds. It used to widen to fifty as Blend came down, and
            // between thirty milliseconds and three seconds is exactly the zone R5.3 forbids: a
            // second note forty milliseconds late is a chord played inaccurately, not a chord.
            const double window = 0.029;
            for ( int k = 0; k < extra; ++k )
            {
                const int next = chooseNote( -1, low, high, p, freqOf );
                if ( next < 0 ) break;
                remember( next );
                if ( p.m_memory > 0.0f )
                {
                    rememberChord( chordKey( -1, freqOf ) );
                    rememberChord( chordKey( next, freqOf ) );
                }
                bool placed = false;
                for ( auto &s : m_slots )
                {
                    if ( s.m_note >= 0 ) continue;
                    s.m_note = next;
                    s.m_remaining = holdFor( next, low, high, p, isLowest( next ) );
                    s.m_why = m_holdWhy;
                    s.m_startIn = 0.001 + m_rng.uniform() * window;
                    s.m_vel = velocityFor( next, low, high, p );
                    s.m_age = 0.0;
                    s.m_arrival = p.attackFor( s.m_vel );
                    s.m_remaining = keepArrival( s.m_remaining, s.m_vel, p );
                    s.m_why = m_holdWhy;
                    placed = true;
                    break;
                }
                if ( !placed ) break;
            }
        }
    }

private:
    /**
     * @brief One voice of the cluster: the note it holds, how it stands in time, and the velocity it was
     *        started with.
     *
     * startIn > 0: chosen, not yet sounding
     */
    struct Slot
    {
        int m_note = -1;   ///< MIDI note held, or -1 for an empty slot
        /** @brief Free mode: seconds of hold left, negative once due and "on its way out"; Chords mode: seconds the
         *         voice has been sounding (its age). */
        double m_remaining = 0.0;
        /** @brief Seconds until the NoteOn is emitted, for a Blend note held back so the chord arrives together; 0
         *         once it sounds. */
        double m_startIn = 0.0;
        float  m_vel = 0.7f;   ///< the velocity it was, or will be, started with
        const char *m_why = "hold";   ///< Free mode: what last set its end, for M_OffWhy only
        double      m_age = 0.0;      ///< Free mode: seconds since the note was placed (Chords mode counts it in remaining)
        double m_arrival = 0.0;   ///< seconds the voice's attack takes at its velocity (BrainParams::attackFor); 0: unknown
    };

    // ---------------------------------------------------------------- chords
    /**
     * @brief Chords mode's tick: the cluster is kept full and one voice at a time is exchanged.
     *
     * The cluster is kept at `density` notes. Every `rateSeconds` -- or the moment someone asks --
     * one voice is exchanged: the one that has been sounding longest goes, and the note that takes
     * its place is scored for three things at once. How well it sits against the voices that stay
     * (the mean consonance with each of them, which is what makes it a chord rather than a heap),
     * how far it has to travel from the note it replaces (near is better: that is voice leading,
     * and it is why the change is heard as a shift and not as a cut), and a little dislike of
     * doubling a pitch class that is already there. Tension loosens the first of the three, so a
     * progression can be made to lean without becoming random.
     *
     * Called from update() after the bookkeeping the modes share, in its place. In order: the
     * voices sounding out their overlap are let go when they may; an empty or thin chord is filled
     * one note per tick (with Blend's extras); then, when the clock or a request says so, the
     * oldest voice -- or with Smooth the one whose exchange travels least for what it gains -- is
     * exchanged for chooseNote()'s pick, the allowance doubling until a note is found, and the root
     * may travel with the chord. Chords mode has no holds: `remaining` counts age here.
     * @param[in] dt      seconds since the last tick
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @param[in] emit    receives the NoteOns and NoteOffs
     * @tparam FreqFn  callable `double(int note)`
     * @tparam EmitFn  callable `void(const BrainEvent&)`
     */
    template <class FreqFnT, class EmitFnT>
    void updateChords( double dt, const BrainParams &p, FreqFnT &&freqOf, EmitFnT &&emit )
    {
        const int low = std::min( p.m_low, p.m_high ), high = std::max( p.m_low, p.m_high );
        const int density = formDensity( p );
        for ( auto &s : m_slots )
            if ( s.m_note >= 0 ) s.m_remaining += dt;   // in this mode it counts age, not time left

        // Voices already exchanged, sounding out their overlap before they are let go (R5.4), and
        // the release gap between note-offs applies to them as to any other.
        for ( auto &l : m_leaving )
        {
            if ( l.m_note < 0 ) continue;
            l.m_in -= dt;
            if ( l.m_in > 0.0 ) continue;
            if ( p.m_releaseGap > 0.0f && m_sinceOff < releaseGap( p ) && l.m_why != HeardWhy )
                continue;
            if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );   // the constellation that ends here
            traceOff( l.m_note, l.m_why, l.m_age );
            emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, l.m_note, 0.0f } );
            if ( l.m_note < 128 ) m_pitchOffAt[static_cast<size_t>( l.m_note )] = m_now;
            m_sinceOff = 0.0;
            l.m_note = -1;
        }

        if ( m_frameLeader != nullptr && m_away ) return;   // the second conductor's rest

        // Fill an empty chord one note per tick, so the first bars are an entrance and not a chord.
        int sounding = activeCount();
        m_lastLean = leanOf( p );
        if ( m_filling && sounding >= density ) m_filling = false;
        topUp( density );   // under min(Density, 4) voices: the next note within seconds (28.11.2026)
        advanceTimer( dt, p, tickSeconds( p ) );
        const bool asked = m_stepRequested;
        if ( m_onsetHold && !asked )
        {
            m_timer = std::max( m_timer, 0.2 );
            return;
        }   // the foreground is speaking
        if ( sounding < density )
        {
            if ( m_timer > 0.0 && !asked && sounding > 0 ) return;
            m_stepRequested = false;
            m_timer = tickSeconds( p );
            int add = chooseNote( -1, low, high, p, freqOf );
            for ( int relax = 1; add < 0 && relax <= 2; ++relax )
            {   // nothing to add: relaxed, as an exchange that finds nothing (m_relax, 29.11.2026)
                m_relax = relax;
                add = chooseNote( -1, low, high, p, freqOf );
                m_relax = 0;
            }
            // Nothing to add, even relaxed (30.11.2026): the chord moves as a full one does, an exchange now. Kept
            // filling, a conductor whose Density the frame cannot hold tried for a note at every tick and never
            // exchanged one: with the frame a veto at every step, 49 of 497 presets of Empyrean's bank stood on their
            // first four notes for five minutes (Apsidal Chancel: 44 onsets a minute, then none). Not inside a
            // changeover: there the pivot decides which voices go, and an exchange would take one more with them.
            const bool stuck = add < 0 && sounding > 0 && !( m_pivotLeft > 0.0 );
            if ( add >= 0 )
            {
                kick( p );
                remember( add );
                if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );   // the set that ends here
                startIn( add, p, emit );
                cutRubbingOverlaps( add, p, freqOf );
                if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );
            }
            // As in Free mode: a Blend fills what is added to a chord already there; the entrance
            // from silence is one voice (R2.3). Four at once was what "Hush Field" opened with.
            if ( p.m_blend > 0.0f && activeCount() > 1 )
            {
                const int    missing = density - activeCount();
                const int    extra = static_cast<int>( std::lround( static_cast<double>( p.m_blend ) * missing ) );
                const double window = 0.029;   // inside the thirty milliseconds the ear fuses (R5.3)
                for ( int k = 0; k < extra; ++k )
                {
                    const int next = chooseNote( -1, low, high, p, freqOf );
                    if ( next < 0 ) break;
                    remember( next );
                    if ( p.m_memory > 0.0f )
                    {
                        rememberChord( chordKey( -1, freqOf ) );
                        rememberChord( chordKey( next, freqOf ) );
                    }
                    bool placed = false;
                    for ( auto &s : m_slots )
                    {
                        if ( s.m_note >= 0 ) continue;
                        s.m_note = next;
                        s.m_remaining = 0.0;
                        s.m_startIn = 0.001 + m_rng.uniform() * window;
                        s.m_vel = velocityFor( next, low, high, p );
                        s.m_arrival = p.attackFor( s.m_vel );
                        placed = true;
                        break;
                    }
                    if ( !placed ) break;
                }
            }
            if ( !stuck ) return;
            m_timer = 0.0;
        }
        if ( m_timer > 0.0 && !asked ) return;
        m_stepRequested = false;
        // Memoryless, as Free mode's clock and as G2 asks -- it was a fixed interval, which
        // measured as a pulse: a coefficient of variation of 0.05 in the gaps, and the density
        // periodic at the rate. The same floor, and the same breath in the mean.
        {
            const double mean = tickSeconds( p );
            m_timer = clampv( gapDraw( mean ), std::min( 20.0, 0.5 * mean ), mean * 4.0 );
        }

        {   // Anti 2, as in Free mode: no decision inside twenty seconds of the last one.
            const double least = std::min( 20.0, 0.5 * static_cast<double>( p.m_rateSeconds ) * formPace( p ) ) /
                                 ( ( 1.0 + m_excite ) * paceOf( p ) );
            if ( !m_filling && m_sinceOn > 0.03 && m_sinceOn < least )
            {
                m_timer = least - m_sinceOn;
                return;
            }
        }
        // Which voice goes. By default the one that has been sounding longest, which is a rule
        // about time and knows nothing about where the chord would land.
        int    oldest = -1;
        double age = -1.0;
        for ( int i = 0; i < Slots; ++i )
            if ( m_slots[i].m_note >= 0 && m_slots[i].m_remaining > age )
            {
                age = m_slots[i].m_remaining;
                oldest = i;
            }
        if ( oldest < 0 ) return;
        // Above the target -- a changeover's tone took a slot, or Density came down -- the exchange
        // sheds a voice without bringing one in, through the overlap like any other, until the
        // chord is the size it was asked to be. Chords mode has no holds, so left alone every
        // pivot tone stayed for good: ten to thirteen voices after an hour at a density of five.
        if ( activeCount() > density )
        {
            const int leaving = m_slots[oldest].m_note;
            bool      parked = false;
            if ( p.m_overlap > 0.0f )
                for ( auto &l : m_leaving )
                    if ( l.m_note < 0 )
                    {
                        l.m_note = leaving;
                        l.m_in = static_cast<double>( p.m_overlap );
                        l.m_why = "shed";
                        l.m_age = m_slots[oldest].m_remaining;
                        parked = true;
                        break;
                    }
            if ( !parked )
            {
                if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );
                traceOff( leaving, "shed", m_slots[oldest].m_remaining );
                emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, leaving, 0.0f } );
                if ( leaving >= 0 && leaving < 128 ) m_pitchOffAt[static_cast<size_t>( leaving )] = m_now;
                m_sinceOff = 0.0;
            }
            m_slots[oldest].m_note = -1;
            return;
        }
        // Arrival, Chords (20.11.2026, plan F1b): Smooth tries every voice and keeps the exchange that travels least,
        // whatever the voice's age, so a voice that came ten to twenty-five seconds ago went under an attack of fifty
        // (5389 of the library's 13591 notes that ended before their attack, the Overlap cut beside a semitone
        // included). With the bit on only a voice that has arrived may be exchanged -- without Smooth, the oldest of
        // those. When none has, the decision waits for the first one (or, with ArriveChordsOldest, the oldest goes as
        // it always did). Decided before the dice of the root, so a decision that waits draws nothing.
        bool onlyArrived = false;
        if ( p.arriving( BrainParams::ArriveChords ) )
        {
            int    first = -1;
            double firstAge = -1.0;
            for ( int i = 0; i < Slots; ++i )
                if ( m_slots[i].m_note >= 0 && arrived( m_slots[i], p ) && m_slots[i].m_remaining > firstAge )
                {
                    firstAge = m_slots[i].m_remaining;
                    first = i;
                }
            if ( first >= 0 )
            {
                oldest = first;   // the oldest of the voices that have arrived
                onlyArrived = true;
            }
            else if ( ( p.m_arrive & BrainParams::ArriveChordsOldest ) == 0 )
            {
                m_timer = std::min( m_timer, untilArrival( p ) );
                return;
            }
        }
        // The frame (25.11.2026): after a change of chord the voices it left go first, the oldest of them that has
        // arrived (Empyrean's music audit: 22 notes went before their attack, 86 when any of them could), and Smooth
        // does not choose among the others until they have gone -- one chord dissolves into the next.
        int outOfFrame = -1;
        if ( m_frame.m_on )
        {
            double a = -1.0;
            for ( int i = 0; i < Slots; ++i )
                if ( m_slots[i].m_note >= 0 && arrived( m_slots[i], p ) &&   // never before its attack is over
                     !frameHolds( m_slots[i].m_note, p, freqOf ) && m_slots[i].m_remaining > a )
                {
                    a = m_slots[i].m_remaining;
                    outOfFrame = i;
                }
            if ( outOfFrame >= 0 ) oldest = outOfFrame;
        }
        // The root may travel with the chord, which is what turns a voicing change into a
        // progression; without it the harmony circles one centre for ever. The same chance as
        // Free mode's, Wander included -- Chords read Root Move alone, and at the rule book's
        // values that was two changes an hour -- and the same exposition and the same way home.
        if ( !m_settled && ( activeCount() >= density || m_age > 240.0 ) ) m_settled = true;
        {   // as in Free mode: the dice, or twelve minutes (R6.1), and the draw made either way
            const float chance = moveChanceOf( p );
            const float u = m_rng.uniform();
            const bool  ask = framePieces( p ) ? m_frame.m_pieceDue : ( u < chance || m_rootAge > 3.0 * p.m_rootEvery );
            if ( m_settled && !m_rootHold && chance > 0.0f && ask ) wanderRoot( low, high, freqOf, p );
        }

        int        moving = oldest, arriving = -1;
        const bool oldestGoes = p.arriving( BrainParams::ArriveChords ) && !onlyArrived;   // none arrived, Oldest
        if ( p.m_smooth > 0.0f && !oldestGoes && outOfFrame < 0 )
        {
            // Try them all and keep the exchange that moves the chord least for what it gains.
            // The distance a chord travels is the sum of what its voices move under the cheapest
            // pairing of the two chords; when one note is exchanged that sum is exactly the leap
            // that one voice makes, which is worth stating because it means the number already in
            // this function is the right one and needs no correcting -- checked over four thousand
            // random exchanges, the two agree exactly.
            double bestQ = -1.0;
            for ( int i = 0; i < Slots; ++i )
            {
                if ( m_slots[i].m_note < 0 || ( onlyArrived && !arrived( m_slots[i], p ) ) ) continue;
                const int was = m_slots[i].m_note;
                // Out of its slot so that it does not vote on its successor -- but still heard by
                // the rules, since it sounds for the overlap beside whatever replaces it. Unheard,
                // the replacement could stand a third under it for ten seconds (measured: five an
                // hour at the rule book's values, and thirty pairs closer than the register allows).
                m_slots[i].m_note = -1;
                m_extraHeard = was;
                double    sc = 0.0;
                const int cand = chooseNote( was, low, high, p, freqOf, &sc );
                m_extraHeard = -1;
                m_slots[i].m_note = was;
                if ( cand < 0 || cand == was ) continue;
                const double travel = std::fabs( static_cast<double>( cand - was ) ) / 12.0;
                const double q = sc / ( 1.0 + static_cast<double>( p.m_smooth ) * travel );
                if ( q > bestQ )
                {
                    bestQ = q;
                    moving = i;
                    arriving = cand;
                }
            }
            // None found: on to the widening and the relaxation below with the oldest voice, as without Smooth
            // (29.11.2026) -- returning here kept some presets' first chord for minutes.
            if ( arriving < 0 ) moving = oldest;
        }
        else
        {
            const int was = m_slots[oldest].m_note;
            m_slots[oldest].m_note = -1;   // it must not vote on its own replacement
            m_extraHeard = was;            // but the rules still hear it (see above)
            arriving = chooseNote( was, low, high, p, freqOf );
            m_extraHeard = -1;
            m_slots[oldest].m_note = was;
        }
        int leaving = m_slots[moving].m_note;   // (moves with `moving` below, 29.11.2026)
        // No candidate inside the voice-leading allowance -- the rules at full leave few notes a
        // fifth from the one that goes -- used to mean no exchange at all, and another draw of the
        // clock before the next try: fifteen minutes without a decision, measured, then a run of
        // them. A leap is better than a silence of the harmony: the allowance doubles until a
        // note is found, up to the whole range.
        for ( float lead = p.m_voiceLead * 2.0f; arriving < 0 && lead < 128.0f; lead *= 2.0f )
        {
            BrainParams wider = p;
            wider.m_voiceLead = lead;
            m_slots[moving].m_note = -1;
            m_extraHeard = leaving;
            arriving = chooseNote( leaving, low, high, wider, freqOf );
            m_extraHeard = -1;
            m_slots[moving].m_note = leaving;
        }
        // And when the whole range found nothing (29.11.2026): the constellation memory waived (never the rests, never
        // the frame: see m_relax).
        // Every voice that may go is tried, the chosen one first: the top voice of a narrow register can have no
        // successor where another has (Crimson Giant's G4, 73 times in two minutes).
        // At the last step a narrow register (under two octaves) opens an octave upward: a chord full in it (Crimson
        // Giant: brain_high G4, both conductors and the frame) had nothing left to move to (29.11.2026). A wide one
        // does not (M35, 30.11.2026): with the frame a veto and the rest of thirty seconds the exchanges came to that
        // step so often that 26 % of the first conductor's notes in Empyrean's sample stood over the register's top
        // -- the conductors' notes round A4 over the floor's bass, "die Auswahl der Noten eher hoehenlastig" -- unless
        // nothing has begun for OpenAfterSeconds: a register whose part over the bass rule's 200 Hz is narrow (Arriving
        // Glissando, F2 .. C5) found nothing there after its first chord and stood for minutes.
        for ( int relax = 1; arriving < 0 && relax <= 3; ++relax )
            for ( int k = -1; arriving < 0 && k < Slots; ++k )
            {
                const int i = k < 0 ? moving : k;
                if ( ( k >= 0 && i == moving ) || m_slots[i].m_note < 0 || ( onlyArrived && !arrived( m_slots[i], p ) ) )
                    continue;
                const int   was = m_slots[i].m_note;
                BrainParams wider = p;
                wider.m_voiceLead = 128.0f;
                m_relax = std::min( relax, 2 );
                m_slots[i].m_note = -1;
                m_extraHeard = was;
                arriving = chooseNote( was, low,
                                       relax >= 3 && ( high - low < 24 || m_sinceOn > OpenAfterSeconds )
                                           ? std::min( high + 12, 108 )
                                           : high,
                                       wider, freqOf );
                m_extraHeard = -1;
                m_slots[i].m_note = was;
                m_relax = 0;
                if ( arriving >= 0 ) moving = i;
            }
        leaving = m_slots[moving].m_note;
        arriving = viaDejaVu( arriving, p, leaving, low, high, freqOf );
        const int oldestKeep = oldest;
        (void)oldestKeep;
        if ( arriving < 0 || arriving == leaving ) return;
        // The set that is ending, stamped before anything moves: a constellation ends either
        // because a voice goes or because one arrives, and the second way used to be remembered
        // only from its birth.
        if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );
        // The voice that goes is let go only once the one replacing it has been sounding for
        // Overlap seconds (R5.4), so the change is heard inside a chord that is still there. Its
        // note-off used to fall on the same tick as the note-on. Without Overlap it still does.
        bool parked = false;
        if ( p.m_overlap > 0.0f )
            for ( auto &l : m_leaving )
                if ( l.m_note < 0 )
                {
                    l.m_note = leaving;
                    const bool rubs = stepRubs( arriving, leaving, p, freqOf );
                    l.m_in = rubs ? std::min( static_cast<double>( p.m_overlap ), 2.0 )
                                  : static_cast<double>( p.m_overlap );
                    l.m_why = rubs && p.m_overlap > 2.0f ? "steprub"
                                                          : ( moving == oldest ? "exchange" : "exchange_smooth" );
                    l.m_age = m_slots[moving].m_remaining;
                    parked = true;
                    break;
                }
        if ( !parked )
        {
            traceOff( leaving, moving == oldest ? "exchange" : "exchange_smooth", m_slots[moving].m_remaining );
            emit( BrainEvent{ BrainEvent::TypeE::NOTE_OFF, leaving, 0.0f } );
            if ( leaving >= 0 && leaving < 128 ) m_pitchOffAt[static_cast<size_t>( leaving )] = m_now;
            m_sinceOff = 0.0;
        }
        cutRubbingOverlaps( arriving, p, freqOf );
        m_recent[m_recentHead] = leaving;   // it has had its turn
        m_recentHead = ( m_recentHead + 1 ) % Recent;
        m_slots[moving].m_note = arriving;
        m_slots[moving].m_remaining = 0.0;
        kick( p );
        remember( arriving );
        // The set with the leaving voice still in it, and the one that remains once it has gone.
        if ( p.m_memory > 0.0f )
        {
            rememberChord( chordKey( -1, freqOf ) );
            rememberChord( chordKey( -1, freqOf, true ) );
        }
        m_sinceOn = 0.0;
        const float vel = velocityFor( arriving, low, high, p );
        m_slots[moving].m_arrival = p.attackFor( vel );   // its m_vel is left as it was: a crossfade adopts that
        emit( BrainEvent{ BrainEvent::TypeE::NOTE_ON, arriving, vel } );
        // The frame (25.11.2026): while voices of the last chord still sound, the next exchange comes after a quarter
        // of the rate, not after a whole draw -- at an exchange every two or three minutes the new chord took ten --,
        // but not before such a voice has arrived.
        frameSoon( p, freqOf );
    }

    /**
     * @brief Starts a note in the first free slot at once: the pivot tone of a changeover, or the note
     *        Chords mode adds to a thin chord.
     *
     * Draws the hold (Free mode) and the velocity from the stream, resets the onset clock and emits
     * the NoteOn itself; the callers stamp the constellation memory around it. Nothing happens
     * when every slot is taken.
     * @param[in] note  MIDI note to start, already passed admissible() or chooseNote()
     * @param[in] p     the knobs: the mode decides what `remaining` means, the register and roles the hold and velocity
     * @param[in] emit  receives the NoteOn
     * @tparam EmitFn  callable `void(const BrainEvent&)`
     */
    template <class EmitFnT>
    void startIn( int note, const BrainParams &p, EmitFnT &&emit )
    {
        const int lo = std::min( p.m_low, p.m_high ), hi = std::max( p.m_low, p.m_high );
        for ( auto &s : m_slots )
            if ( s.m_note < 0 )
            {
                s.m_note = note;
                // In Chords mode `remaining` counts age; in Free mode it is the hold, and a tone started
                // here -- the pivot tone of a changeover -- is a voice like any other. At nought it
                // expired at once and went ten seconds later: every changeover ended with a note-off.
                s.m_remaining = p.m_mode == BrainModeE::CHORDS ? 0.0 : holdFor( note, lo, hi, p, isLowest( note ) );
                s.m_why = m_holdWhy;
                m_sinceOn = 0.0;
                s.m_vel = velocityFor( note, lo, hi, p );
                s.m_age = 0.0;
                s.m_arrival = p.attackFor( s.m_vel );
                if ( p.m_mode != BrainModeE::CHORDS )
                {
                    s.m_remaining = keepArrival( s.m_remaining, s.m_vel, p );
                    s.m_why = m_holdWhy;
                }
                emit( BrainEvent{ BrainEvent::TypeE::NOTE_ON, note, s.m_vel } );
                return;
            }
    }

    /**
     * @brief The bass askBass() wants: one voice under BassHz, once a second looked for and begun as any other note.
     * @param[in] dt      seconds since the last call
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @param[in] emit    receives the NoteOn
     * @tparam FreqFn  callable `double(int note)`
     * @tparam EmitFn  callable `void(const BrainEvent&)`
     */
    template <class FreqFnT, class EmitFnT>
    void beginBass( double dt, const BrainParams &p, FreqFnT &&freqOf, EmitFnT &&emit )
    {
        m_bassLeft -= dt;
        m_bassTry -= dt;
        // the foreground speaks, a planned rest, or an onset a moment ago: later
        if ( m_bassTry > 0.0 || m_onsetHold || m_silenceLeft > 0.0 || ( m_sinceOn > 0.03 && m_sinceOn < 1.2 ) ) return;
        m_bassTry = 1.0;
        bool sounds = false;
        for ( const auto &s : m_slots ) sounds = sounds || ( s.m_note >= 0 && freqOf( s.m_note ) < BassHz );
        for ( int i = 0; i < m_otherCount; ++i ) sounds = sounds || ( m_otherHz[i] > 0.0 && m_otherHz[i] < BassHz );
        const int room = bassRoom( p, freqOf );
        if ( sounds || room == 0 )
        {
            m_bassLeft = 0.0;
            return;
        }
        const int low = std::min( p.m_low, p.m_high ), note = chooseNote( -1, low, low + room - 1, p, freqOf );
        if ( note < 0 ) return;   // nothing its rules allow there now
        m_bassLeft = 0.0;
        remember( note );
        if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );
        startIn( note, p, emit );
        if ( p.m_memory > 0.0f ) rememberChord( chordKey( -1, freqOf ) );
    }

    /**
     * @brief Chords mode: every voice still sounding out its Overlap that stands a minor second or ninth from a note
     *        just begun goes within two seconds, as the voice that note replaced does (stepRubs(); 20.11.2026).
     *
     * Only the voice replaced was asked. An exchange inside another's Overlap could bring a note a semitone from the
     * voice before that, still sounding out its thirty seconds: Free mode compares every voice due with the newest note
     * and Chords mode did not. It came out once exchanges stopped landing on the pitch they replaced (a voice beside a
     * successor a semitone away for 5.7 s, testConductorOwnVoices).
     * @param[in] arriving  the note just begun, MIDI
     * @param[in] p         the knobs
     * @param[in] freqOf    frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void cutRubbingOverlaps( int arriving, const BrainParams &p, FreqFnT &&freqOf )
    {
        for ( auto &l : m_leaving )
            if ( l.m_note >= 0 && stepRubs( arriving, l.m_note, p, freqOf ) )
            {
                if ( l.m_in > 2.0 ) l.m_why = "cutrub";   // for M_OffWhy only
                l.m_in = std::min( l.m_in, 2.0 );
            }
    }

    /**
     * @brief The wait until the next decision: memoryless (G2), and never under the floor (Anti 2) -- but
     * SHIFTED past the floor rather than clipped to it.
     *
     * Clipped, every draw that fell under twenty
     * seconds landed on twenty exactly, and in Chords mode, where every expiry of the clock is an
     * exchange, that was a third of all gaps: a pulse at the floor, and the density periodic at
     * twenty seconds (measured, 0.5 at lag 20). The mean is what the rate says either way.
     *
     * One draw from the stream.
     * @param[in] mean  the mean gap in seconds, as tickSeconds() gives it
     * @return seconds to wait: the floor (twenty seconds, or half the mean where that is less) plus an exponential draw
     *         whose mean makes the whole average out to @p mean
     */
    double gapDraw( double mean )
    {
        const double floor = std::min( 20.0, 0.5 * mean );
        const double u = -std::log( 1.0 - static_cast<double>( m_rng.uniform() ) + 1e-9 );
        return floor + u * std::max( mean - floor, 0.25 * mean );
    }

    /**
     * @brief How likely a decision is to move the root as well: Wander, Root Move, and -- away from home
     * and ripe -- the way home (R6.4), which asks for the moves that get there, so a piece two
     * steps out at the fiftieth minute is not left waiting for a chance that comes once in ten
     * minutes.
     *
     * One formula for both modes.
     * @param[in] p  the knobs: Wander, Root Move, Home and Home Time
     * @return a probability 0 .. 1 that the decision at hand asks wanderRoot() to move
     */
    float moveChanceOf( const BrainParams &p ) const
    {
        const float homing =
            p.m_home > 0.0f && m_root != m_homeRoot
                ? p.m_home * static_cast<float>( clampv(
                                 m_age / std::max( 60.0, static_cast<double>( p.m_homeTime ) * 60.0 ), 0.0, 1.0 ) )
                : 0.0f;
        return clampv( p.m_wander * 0.35f + p.m_rootMove * 0.5f + homing * homing * 0.4f, 0.0f, 1.0f );
    }

    /**
     * @brief Whether `note`, already in its slot, is the lowest voice sounding.
     * @param[in] note  the MIDI note asked about
     * @return true when no slot holds a lower note -- the voice Bass Hold applies to
     */
    bool isLowest( int note ) const
    {
        for ( const auto &o : m_slots )
            if ( o.m_note >= 0 && o.m_note < note ) return false;
        return true;
    }

    /**
     * @brief The register and interval rules of the rule book, as one weight on a candidate; nought is a veto.
     *
     * The register and interval rules of the rule book (sections 2 to 4, 12.09.2026), as one weight
     * on a candidate: the register roles and their ceiling per octave, the minimum interval by
     * register, the floor under which no third may stand, the leading note against a sounding
     * root, the interval colours, and the one degree a root change may have swapped. Nought is a
     * veto. Both draws consult it -- the weighted draw of Free mode, and chooseNote(), which scores
     * the exchanges of Chords mode and the extra notes of a Blend. Until it was shared, chooseNote()
     * had none of them: every note a Blend added to a chord, and every note Chords mode chose, was
     * placed without roles, without the spacing floor, with thirds in the bass and the leading note
     * under a sounding root. All of it on MIDI numbers, which is what the rules are written in.
     *
     * Since 25.09.2026 (the review against ambient harmony, findings F4 and F6) the rules read
     * DISTANCES rather than interval classes where the ear does: the tritone veto is for the close
     * tritone (and the one an octave up in the bass), not for every tritone two octaves apart; the
     * colour of a second or a seventh fades by half with every octave between the two notes; the
     * ceiling of two notes to an octave is a window of twelve semitones, not a MIDI octave bin, so
     * B2 and C3 are no longer in two different octaves. And on a keyboard that walks the scale
     * degree by degree (19-EDO, Bohlen-Pierce) a MIDI step is not a semitone: there every
     * distance is read from the frequencies, in semitones of a hundred cents.
     * @param[in] c             the candidate MIDI note
     * @param[in] low           bottom of the register, MIDI
     * @param[in] high          top of the register, MIDI (the roles are placed between the two)
     * @param[in] rootSounding  whether the root's pitch class is in the cluster, for the leading-note rule
     * @param[in] p             the knobs of the register roles section
     * @param[in] freqOf        frequency of a MIDI note in the engine's current scale
     * @param[in] pivotal       true for the pivot tone of a changeover, which may be the leading note
     * @return a weight to multiply the candidate's by, 0 for a veto, 1 with every knob at its default
     * @tparam FreqFn       callable `double(int note)`
     */
    template <class FreqFnT>
    float ruleWeight( int c, int low, int high, bool rootSounding, const BrainParams &p, FreqFnT &&freqOf,
                      bool pivotal = false ) const
    {
        float w = 1.0f;
        // Everything that sounds: the slots, and in Chords mode the voices sounding out their
        // overlap on the leaving list -- which the rules did not see, so a new note could stand a
        // third under one of them for ten seconds (five an hour at the rule book's values).
        int heard[2 * Slots + 1];
        int n = 0;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 ) heard[n++] = s.m_note;
        for ( const auto &l : m_leaving )
            if ( l.m_note >= 0 ) heard[n++] = l.m_note;
        if ( m_extraHeard >= 0 )
            heard[n++] = m_extraHeard;   // Chords: the voice being exchanged, out of its slot but still sounding
        // In tune (30.11.2026): no interval more than DetunedCents off an equal-tempered one between the candidate and
        // the voices that stay -- its own and the other conductor's. The rules below read where a note stands in
        // semitones and never saw a just scale's wolf: in Empyrean's 7-limit on A a C chord's G is 7/4 over A and
        // stands 653 cents over the C, 47 flat of its fifth; over its bank 13 % of the time two notes sounded such an
        // interval in the harmonic and otonal scales (11/8, 13/8 over each other), 1 % in the 7-limit ("verstimmt").
        // Not against the voice leaving nor those sounding out their release: a voice out of tune with every
        // candidate could then never be replaced, and the chord stood (eight of 497 presets for five minutes).
        {
            const double fc = freqOf( c );
            for ( const auto &s : m_slots )
                if ( s.m_note >= 0 && detuned( fc, freqOf( s.m_note ) ) ) return 0.0f;
            for ( int k = 0; k < m_otherCount; ++k )
                if ( detuned( fc, m_otherHz[k] ) ) return 0.0f;
        }
        // Where each note stands, in semitones on the MIDI scale: the note itself when the keys snap
        // to the scale, its frequency's place when they walk it degree by degree (F6).
        const double pc = posOf( c, p, freqOf );
        double       ph[2 * Slots + 1];
        for ( int i = 0; i < n; ++i ) ph[i] = posOf( heard[i], p, freqOf );
        auto dist = [&]( int i ) { return static_cast<int>( std::lround( std::fabs( pc - ph[i] ) ) ); };
        auto lowerOf = [&]( int i ) { return static_cast<int>( std::lround( std::min( pc, ph[i] ) ) ); };
        // The register roles. The share each part of the register wants, and the ceiling on how
        // many notes an octave may hold -- two, and one below MIDI 36, where the critical band
        // is wider than a fifth and a second note only makes the first one rough.
        if ( p.m_layers > 0.0f )
        {
            const double t = high > low ? static_cast<double>( c - low ) / static_cast<double>( high - low ) : 0.5;
            const double want = t < 0.15 ? 0.5 : ( t < 0.55 ? 1.6 : ( t < 0.85 ? 1.0 : 0.35 ) );
            w *= static_cast<float>( 1.0 + static_cast<double>( p.m_layers ) * ( want - 1.0 ) );
            // The foundation is the root (table 2: one voice, its octave at most): a fifth lying
            // there for twenty minutes was the one pitch class over a quarter of the hour that the
            // last check of section 11 forbids.
            if ( t < 0.15 && icOf( c, m_root, p, freqOf ) != 0 ) w *= 1.0f - 0.7f * p.m_layers;
            // At most two to an octave and one below 36 (R2.2): a veto at 1, where it left a
            // tenth -- which was a third note in some octave for 195 seconds of an hour. The octave
            // is any span of twelve semitones that holds the candidate (F4): counted in MIDI bins,
            // B2 and C3 stood in two octaves and three notes could crowd a ninth.
            // Three from middle C up (30.11.2026, M35): a close triad there is clear, and at two to an octave five
            // or six voices over the bass had to spread over three octaves -- the conductors' notes stood at C4 .. C6
            // over a bass that only the floor held ("die Auswahl der Noten eher hoehenlastig").
            const int limit = pc < 36.0 ? 1 : ( pc >= 60.0 ? 3 : 2 );
            for ( int s = 0; s < 12; ++s )
            {
                const double from = pc - 11.0 + s;   // the window [from, from + 11] holds the candidate
                int          inside = 0;
                for ( int i = 0; i < n; ++i )
                    if ( ph[i] > from - 0.5 && ph[i] < from + 11.5 ) ++inside;
                if ( inside >= limit )
                {
                    w *= std::max( 0.0f, 1.0f - p.m_layers );
                    break;
                }
            }
        }
        // The minimum interval, by register -- the register of the LOWER note of the pair, since
        // the critical band is a matter of the lower frequency; judged on the candidate alone, a
        // C3 over a sounding B2 was a second in the bass that passed (measured: 8 of 356 pairs
        // under the rules at full). Below 36 an octave, to 47 a fifth, to 59 a minor third, to 71
        // a second; above that a semitone is a colour and this says nothing.
        if ( p.m_lowSpacing > 0.0f )
        {
            for ( int i = 0; i < n; ++i )
            {
                const int d = dist( i );
                const int lower = lowerOf( i );
                const int least = lower < 36 ? 12 : ( lower < 48 ? 7 : ( lower < 60 ? 3 : ( lower < 72 ? 2 : 1 ) ) );
                // At 1 this is a veto, not a penalty: the rule says only octaves below 36 and
                // only fifths and fourths below 48, and a five-per-cent survivor is still a
                // second in the bass every tenth note.
                if ( d > 0 && d < least ) w *= std::max( 0.0f, 1.0f - p.m_lowSpacing );
                // The tritone (R3.2): out below 55 and rare above it, the one interval the rule
                // book's table weights at a hundredth. It had no rule of its own -- consonance
                // made it rare, and Harmonic and Key let it back in: nine in an hour, all low.
                // The CLOSE tritone, since 25.09.2026 (F4), and the one an octave up in the bass:
                // spread over two octaves it is past the critical band, rough nowhere, and it is
                // the dark families' chief means of "dark without mud" (Lustmord, Koner, Inade).
                if ( d == 6 || ( d == 18 && lower < 36 ) )
                    w *= lower < 55 ? std::max( 0.0f, 1.0f - p.m_lowSpacing ) : 1.0f - 0.75f * p.m_lowSpacing;
            }
            // The difference tone (the review's section 4). Two loud low voices sound their
            // difference f2 - f1 as well: at 3/2 an octave under the lower one, which is the
            // foundation's own; at 5/4 two octaves under the third, often under 20 Hz or off the
            // scale. So the two lowest voices under MIDI 48 must make a difference tone of at least
            // 25 Hz, and one that stands on a degree of the scale.
            int below = 0;
            for ( int i = 0; i < n; ++i )
                if ( ph[i] < pc ) ++below;
            if ( pc < 48.0 && below <= 1 )
            {
                const double fc = freqOf( c );
                for ( int i = 0; i < n; ++i )
                {
                    if ( ph[i] >= 48.0 ) continue;
                    // The pair of the two lowest: the candidate with the lowest voice when it is
                    // second, with the voice it goes under when it is lowest.
                    bool lowestPair = true;
                    for ( int j = 0; j < n; ++j )
                        if ( j != i && ph[j] < std::max( pc, ph[i] ) && ph[j] != pc ) lowestPair = false;
                    if ( !lowestPair ) continue;
                    const double diff = std::fabs( fc - freqOf( heard[i] ) );
                    if ( diff < 1.0e-6 ) continue;
                    if ( diff < 25.0 )
                        w *= std::max( 0.0f, 1.0f - p.m_lowSpacing );
                    else if ( !onScale( diff, p ) )
                        w *= 1.0f - 0.5f * p.m_lowSpacing;
                }
            }
        }
        // No third under the floor (R3.1), and a floor is a floor: a veto, not the two per cent
        // that stood here. It is the LOWER note of the pair that has to clear it -- judged on the
        // candidate alone, a C3 over a sounding A2 was a minor third whose bass note stood under
        // the floor, and it passed. And it is the CLOSE third that is mud, three or four semitones:
        // a tenth is the open voicing that avoids it, and counting pitch classes forbade that too.
        if ( p.m_thirdFloor > 0 )
            for ( int i = 0; i < n; ++i )
            {
                const int d = dist( i );
                if ( ( d == 3 || d == 4 ) && lowerOf( i ) < p.m_thirdFloor ) return 0.0f;
            }
        // The leading note (R4.4, Anti 6): penalised while the root sounds, and at 1 excluded
        // whether it sounds or not -- a root entering over a sounding leading note is the same
        // simultaneity from the other side, and it happened twice an hour under the rules at
        // full. The pivot tone of a changeover is the one exception the rule makes.
        if ( p.m_leading > 0.0f && !pivotal && icOf( c, m_root, p, freqOf ) == 11 )
            w *= rootSounding ? 1.0f - p.m_leading : 1.0f - p.m_leading * p.m_leading;
        // Interval colour, against everything that sounds.
        if ( p.m_thirds != 0.0f || p.m_seconds != 0.0f || p.m_seventh > 0.0f )
        {
            for ( int i = 0; i < n; ++i )
            {
                const int d = dist( i );
                const int ic = d % 12;
                // A second or a seventh is a colour where its two notes stand close; two octaves
                // apart it is neither rough nor coloured, and the knob fades by half with every
                // octave between them (F4) -- a minor ninth used to be punished like a minor second.
                const float octaveFade = std::max( 0.0f, 1.0f - 0.5f * static_cast<float>( d / 12 ) );
                if ( ( ic == 3 || ic == 4 ) && p.m_thirds != 0.0f )
                    w *= p.m_thirds >= 0.0f ? ( 1.0f + 1.5f * p.m_thirds ) : ( 1.0f + 0.95f * p.m_thirds );
                // Seconds are a colour up top and mud down below, so seeking them only counts
                // above the floor; avoiding them counts everywhere. The major seventh belongs
                // here: it is a minor second turned upside down, the one interval class the rule
                // book's table of weights has no line for at all, and the conductor made it a
                // tenth of what it played -- because harmonicity likes it (the fifteenth harmonic
                // is a major seventh), which is a disagreement between two of the document's own
                // instructions rather than a fault. Avoiding seconds now avoids it too.
                // ...and not all seconds alike: the table has the minor second at 0.03 and the
                // major at 0.11, nearly four times as much, so one knob pulling both down equally
                // put the major second under its share while it took the minor one out. A third of
                // the amount for the major second, the whole of it for the minor and for the major
                // seventh, which the table does not have at all.
                // Avoided, the amount fades with the octaves between the two notes (F4). Sought, it
                // counts close only up top, where a second is a colour -- and spread over an octave
                // or more anywhere: the minor ninth, the major seventh over two octaves, dissonance by
                // separating registers, which is what the dark families seek (the review's section 4).
                if ( ( ic == 1 || ic == 2 || ic == 11 ) && p.m_seconds != 0.0f )
                {
                    float amount = p.m_seconds * ( ic == 2 ? 0.33f : 1.0f );
                    bool  counts;
                    if ( p.m_seconds < 0.0f )
                    {
                        amount *= octaveFade;
                        counts = amount != 0.0f;
                    }
                    else   // under the frame only the spread one, the ninth (27.11.2026): a close second is a rub there
                        counts = d >= 12 || ( !( m_frame.m_on && p.m_frame > 0.0f ) && ic != 11 &&
                                              pc >= static_cast<double>( std::max( p.m_thirdFloor, 60 ) ) );
                    if ( counts ) w *= amount >= 0.0f ? ( 1.0f + 1.5f * amount ) : ( 1.0f + 0.95f * amount );
                }
                if ( ic == 10 && p.m_seventh > 0.0f ) w *= 1.0f + 1.5f * p.m_seventh;
            }
        }
        // The frame (25.11.2026): the bass on the pedal, the chord in force above it, no close second under middle C.
        // At Frame 1 the first two are vetoes; the pivot tone of a changeover joins two chords and may stand outside
        // the one in force, though not in the bass (under 200 Hz).
        if ( m_frame.m_on && p.m_frame > 0.0f )
        {
            const float  k = clampv( p.m_frame, 0.0f, 1.0f );
            const int    rel = framePc( c, freqOf );
            const double hz = freqOf( c );
            if ( !frameAllows( rel, hz ) && ( hz < FrameBassHz || !pivotal ) )
                w *= 1.0f - k;   // relaxed or not (30.11.2026, see m_relax)
            // Under 100 Hz one voice, from 100 to 200 Hz two (Rene's rule of thumb), both conductors counted; the rest
            // goes up to where the chord's colours may sound. With the register's middle in the bass (Obelisk Descent,
            // 24 .. 70) the cluster had been all roots and fifths.
            if ( hz < FrameBassHz )
            {
                int  sub = 0, bass = 0;
                auto count = [&]( double f )
                {
                    if ( f > 0.0 && f < FrameSubHz )
                        ++sub;
                    else if ( f >= FrameSubHz && f < FrameBassHz )
                        ++bass;
                };
                for ( const auto &sl : m_slots )
                    if ( sl.m_note >= 0 ) count( freqOf( sl.m_note ) );
                for ( int i = 0; i < m_otherCount; ++i ) count( m_otherHz[i] );
                if ( hz < FrameSubHz ? sub >= 1 : bass >= 2 ) w *= 1.0f - k;
                // The body (27.11.2026, the user: "es fehlt der Basskoerper zwischen 100 und 200 Hz nahezu
                // vollstaendig"): from 100 to 200 Hz the rule lets the centre and its fifth sound, but nothing drew a
                // voice there while the colours over 200 Hz were six times as welcome -- the chord stood over 200 Hz
                // and the band 125 .. 400 Hz lay 10 to 15 dB under Robert Rich's. Where nothing sounds there yet, a
                // tone the rule allows is as welcome as a colour above.
                else if ( hz >= FrameSubHz && bass == 0 && frameAllows( rel, hz ) )
                    w *= 1.0f + 5.0f * k;
            }
            // Voiced, not doubled: above the bass a tone of the chord that nothing sounds yet -- its third, its ninth,
            // its seventh -- is welcome six times over, one already sounding a quarter as much. Consonance alone filled
            // the chord with roots and fifths: Steel Span's add9 sounded as F sharp and C sharp for four minutes.
            else if ( hz >= FrameBassHz && frameAllows( rel, hz ) )
            {
                uint32_t have = 0;
                for ( int i = 0; i < n; ++i ) have |= 1u << framePc( heard[i], freqOf );
                for ( int i = 0; i < m_otherCount; ++i ) have |= 1u << framePcOfHz( m_otherHz[i], freqOf );
                // The chord's third five times as welcome as its other tones, unless the Thirds knob avoids them (27.11.2026): over the bass a third sounded 17 % of
                // the time, against 63 % in the 407 pieces Rene measured -- with two or three voices the ninth, the
                // seventh and the third were equally welcome, and the third came last. A colour tone (a dark piece's
                // minor ninth) is let in, not asked for.
                const int  fromRoot = ( rel - m_frame.m_root + 12 ) % 12;
                const bool third = ( ( m_frame.m_chord >> rel ) & 1u ) != 0u &&
                                   ( rel == 3 || rel == 4 || fromRoot == 3 || fromRoot == 4 );
                const bool colour = ( ( m_frame.m_chord >> rel ) & 1u ) == 0u;
                w *= ( ( have >> rel ) & 1u ) != 0u ? 1.0f - 0.75f * k
                     : colour                       ? 1.0f + 2.0f * k
                                                    : ( 1.0f + 5.0f * k ) *
                                                          ( third ? 1.0f + 4.0f * k *
                                                                            clampv( 1.0f + ( p.m_thirds < -0.3f ? p.m_thirds : 0.0f ),
                                                                                    0.0f, 1.0f )
                                                                  : 1.0f );
                // The tenor (27.11.2026, the user's choice "Tenor fuellen"): from 200 to 400 Hz nothing drew a voice
                // either -- the colours were as welcome an octave higher, and the low register's spacing kept them up;
                // with the body under it the band lay 10 to 15 dB under Robert Rich's. Where nothing sounds there yet,
                // a tone of the chord there is six times as welcome again.
                // Two voices wanted there since M35 (30.11.2026): with one the chord's other tones still went up.
                if ( hz < FrameTenorHz )
                {
                    int tenor = 0;
                    for ( const auto &sl : m_slots )
                        if ( sl.m_note >= 0 )
                        {
                            const double f = freqOf( sl.m_note );
                            tenor += f >= FrameBassHz && f < FrameTenorHz;
                        }
                    for ( int i = 0; i < m_otherCount; ++i )
                        tenor += m_otherHz[i] >= FrameBassHz && m_otherHz[i] < FrameTenorHz;
                    if ( tenor < 2 ) w *= 1.0f + 5.0f * k;
                }
                // And above C5 a tone is half as welcome every octave higher (M35, 30.11.2026): in Empyrean's Starfield
                // journey the conductors' notes stood 41 % of the time in C4 .. C5 and 24 % in C5 .. C6, 4 % under
                // C3, while the floor alone held the bass -- the user: "die Auswahl der Noten immer noch eher
                // hoehenlastig", in Noctuary too. Under 200 Hz the bass rule stands as it was.
                if ( hz > FrameHighHz ) w *= static_cast<float>( std::pow( FrameHighHz / hz, static_cast<double>( k ) ) );
            }
            // By the pitches the tuning plays (keys that snap to a scale can stand five apart and sound a third), against
            // both conductors. A second or a third whose lower note is under 200 Hz is mud, whichever of the two is the
            // candidate: a bass note at 185 Hz with a chord tone a minor third above it (Steel Span, 23 % of the time).
            // And a close second is a rub, not a colour, under C6 (27.11.2026): the chord's ninth sounds as a ninth,
            // its major seventh as a seventh. Above C5 a whole tone is as rough as anywhere (the critical band grows
            // with the pitch there), and with C5 as the line Trance Descent stood on C sharp, E flat, F a fifth of
            // the time.
            // Rene in Dream Depth: "sehr viele Sekunden ... keinesfalls Harmonie"; G4-A4 had sounded a third of Mirage
            // Bed's ten minutes, C sharp 4 and D4 three of Undertow Night's. The cluster rule that stood here took a
            // second down to a twentieth only under middle C and only against the conductor's own notes, and the
            // welcome of a chord tone not yet sounding (six) with the Seconds knob (up to 1.85) won it back.
            auto rubs = [&]( double fi )
            {
                const double st = fi > 0.0 && hz > 0.0 ? std::fabs( 12.0 * std::log2( hz / fi ) ) : 12.0;
                if ( st < 0.5 || st > 4.5 ) return false;
                const double lower = std::min( hz, fi );
                if ( lower < FrameBassHz ) return true;
                return st <= 2.5 && lower < FrameSecondHz;
            };
            // The lowest voice on the centre or its fifth (27.11.2026): with two voices the third went under the root --
            // E major over G sharp, the bass a third and the third over the bass gone. Rene's measured pieces stand on
            // the root (53 %) or the fifth (14 %); a tone of the chord that would be the lowest is let in at a tenth.
            if ( const int low = ( ( rel - frameBass() ) % 12 + 12 ) % 12; low != 0 && low != 7 && hz >= FrameBassHz )
            {
                bool lowest = true;
                for ( int i = 0; i < n && lowest; ++i ) lowest = freqOf( heard[i] ) > hz * 1.01;
                for ( int i = 0; i < m_otherCount && lowest; ++i ) lowest = m_otherHz[i] > hz * 1.01;
                if ( lowest ) w *= 1.0f - 0.9f * k;
            }
            bool rub = false;
            for ( int i = 0; i < n && !rub; ++i ) rub = rubs( freqOf( heard[i] ) );
            for ( int i = 0; i < m_otherCount && !rub; ++i ) rub = rubs( m_otherHz[i] );
            for ( int i = 0; i < m_fadeCount && !rub; ++i ) rub = rubs( m_fadeHz[i] );   // a crossfade's leaving notes
            if ( rub ) w *= 1.0f - k;
        }
        // The one degree a root change may have exchanged (Degree Swap). Nothing at all until a
        // change has actually swapped one, and then only that pair.
        w *= m_degreeBias[static_cast<size_t>( icOf( c, m_root, p, freqOf ) )];
        return w * tailWeight( freqOf( c ), p );
    }

    /** @brief A note let go that still sounds: its pitch and the seconds since. */
    struct Tail
    {
        double m_hz = 0.0;    ///< the pitch it had, Hz
        double m_age = 0.0;   ///< seconds since it was let go
    };

    /**
     * @brief Keeps the notes let go while they are heard (22.12.2026): a note held at the last tick and not at this one
     *        begins to sound out, and is dropped once it has fallen TailDb -- at the sound's release, which is what
     *        BrainParams::m_tailSeconds says. A note taken up again is no tail.
     * @param[in] dt      seconds since the last tick
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void trackTails( double dt, const BrainParams &p, FreqFnT &&freqOf )
    {
        if ( m_sinceOn <= 0.0 )
        {   // a note has begun: the next exchange waits anew
            m_tailWaited = 0.0;
            m_tailAsked = false;
        }
        else if ( m_tailAsked )
            m_tailWaited += dt;
        const double heard = p.m_tailSeconds * TailDb / 43.0;
        int          n = 0;
        for ( int k = 0; k < m_tailCount; ++k )
        {
            m_tails[k].m_age += dt;
            if ( m_tails[k].m_age < heard ) m_tails[n++] = m_tails[k];
        }
        m_tailCount = n;
        int now[2 * Slots], count = 0;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 ) now[count++] = s.m_note;
        for ( const auto &l : m_leaving )
            if ( l.m_note >= 0 && count < 2 * Slots ) now[count++] = l.m_note;
        for ( int k = 0; k < m_wasCount && heard > 0.0; ++k )
        {
            bool still = false;
            for ( int i = 0; i < count; ++i ) still = still || now[i] == m_was[k].m_note;
            if ( still ) continue;
            if ( m_tailCount == MaxTails )
            {   // the oldest is the quietest
                for ( int i = 1; i < MaxTails; ++i ) m_tails[i - 1] = m_tails[i];
                --m_tailCount;
            }
            m_tails[m_tailCount++] = Tail{ m_was[k].m_hz, 0.0 };
        }
        m_wasCount = count;
        for ( int i = 0; i < count; ++i ) m_was[i] = Was{ now[i], freqOf( now[i] ) };
    }

    /**
     * @brief Whether a sounding note is on its way out: due and waiting for the overlap or the Release Gap, or the one
     *        an exchange in Chords mode is choosing a successor for (out of its slot meanwhile, m_extraHeard).
     * @param[in] note  the note, MIDI
     * @return true when no voice that stays plays it
     */
    bool leaves( int note ) const
    {
        if ( note >= 0 && note == m_extraHeard ) return true;
        for ( const auto &s : m_slots )
            if ( s.m_note == note ) return s.m_remaining < 0.0;
        for ( const auto &l : m_leaving )
            if ( l.m_note == note ) return true;
        return false;
    }

    /**
     * @brief A candidate against the notes that sound out, both conductors' (22.12.2026).
     *
     * The choice was made against the notes held; the ones let go went on for their release, half a minute in
     * Noctuary's median preset, and a semitone, a major seventh or a minor ninth stood between two notes 20 % of the
     * time where the held ones alone said 2 %. The tail is half of this music, so it is not the tail that gives way: the
     * next note is chosen to suit it. A rub -- a mistuned unison, a semitone, a minor ninth -- takes nearly all of the
     * candidate's weight while the tail is fresh, a second under C6, a third under 200 Hz or a major seventh about
     * two thirds, and both give it back as the tail fades. Never a veto: a chord whose every tone rubs with
     * something old must still be able to arrive. But it may wait: a pitch let go rests (Retrigger), and what is left
     * of a narrow register is then often its neighbours alone. So such a candidate is out (tailForbids()) until the
     * chord has waited TailWait seconds for a better one, half of that while a voice is missing; then it is the weight
     * alone that speaks.
     * @param[in] fc  the candidate, Hz
     * @param[in] p   the knobs
     * @return a factor on its weight, over 0, 1 when no tail minds
     */
    float tailWeight( double fc, const BrainParams &p ) const
    {
        if ( !( p.m_tailSeconds > 0.0f ) || !( fc > 0.0 ) ) return 1.0f;
        float w = 1.0f;
        const auto against = [&]( const Tail &t )
        {
            const double gone = t.m_age * 43.0 / ( p.m_tailSeconds * TailDb );   // 0 just let go .. 1 not heard
            if ( gone >= 1.0 || !( t.m_hz > 0.0 ) ) return;
            const double lower = std::min( fc, t.m_hz ), cents = 1200.0 * std::log2( std::max( fc, t.m_hz ) / lower );
            const bool   hard = ( cents >= 15.0 && cents <= 150.0 ) || ( cents >= 1225.0 && cents <= 1350.0 );
            const bool   soft = !hard && cents >= 15.0 &&
                              ( ( cents <= 250.0 && lower < FrameSecondHz ) || ( cents <= 450.0 && lower < FrameBassHz ) ||
                                ( cents >= 1050.0 && cents <= 1175.0 ) );
            if ( hard ) w *= static_cast<float>( 0.001 + 0.999 * gone * gone * gone );
            if ( soft ) w *= static_cast<float>( 0.3 + 0.7 * gone );
        };
        for ( int k = 0; k < m_tailCount; ++k ) against( m_tails[k] );
        for ( int k = 0; k < m_otherTailCount; ++k ) against( m_otherTails[k] );
        // The voice on its way out is the freshest tail of all (23.12.2026). rubsOwn() lets a step from it pass, for
        // stepRubs() cuts the overlap -- but then it sounds out for its whole release beside the newcomer: of the
        // semitones and minor ninths left, two in three were these.
        for ( int i = 0; i < m_wasCount; ++i )
            if ( leaves( m_was[i].m_note ) ) against( Tail{ m_was[i].m_hz, 0.0 } );
        return std::max( w, 1.0e-6f );
    }

    /**
     * @brief How long the chord waits at most for a tone no tail rubs with (tailForbids()).
     * @param[in] p  the knobs
     * @return seconds: TailWait for a full chord, half of it while a voice is missing
     */
    double tailWaitMost( const BrainParams &p ) const
    {
        return activeCount() >= formDensity( p ) ? TailWait : 0.5 * TailWait;
    }

    /**
     * @brief Whether a candidate rubs with a tail still fresh and the chord can wait for a better one (tailWeight()).
     *        Every path that sets a note asks it: the draws, the fills and the ring of Deja Vu.
     * @param[in] fc  the candidate, Hz
     * @param[in] p   the knobs
     * @return true while it is not to be played
     */
    bool tailForbids( double fc, const BrainParams &p ) const
    {
        if ( m_tailWaited >= tailWaitMost( p ) || tailWeight( fc, p ) >= 0.12f ) return false;
        m_tailAsked = true;   // the wait runs from the first candidate refused, not from the last onset
        return true;
    }

    /**
     * @brief Where a note stands, in semitones on the MIDI scale (F6).
     *
     * The note number itself when the keys snap to the scale -- which is what every rule was
     * written in -- and the place of its frequency, 69 + 12 log2(f / 440), when the keyboard walks
     * the scale degree by degree and a MIDI step is whatever the scale's step is (19-EDO, Bohlen-Pierce).
     * @param[in] note    the MIDI note
     * @param[in] p       the knobs: whether the mapping is consecutive
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return the position in semitones
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    static double posOf( int note, const BrainParams &p, FreqFnT &&freqOf )
    {
        if ( !p.m_consecutive ) return static_cast<double>( note );
        const double f = freqOf( note );
        return f > 0.0 ? 69.0 + 12.0 * std::log2( f / ConcertA ) : static_cast<double>( note );
    }
    /**
     * @brief The interval class from one note up to another, 0 .. 11 semitones, read like posOf() reads.
     * @param[in] a       the upper end
     * @param[in] b       the reference
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return (a - b) in whole semitones, folded into one octave
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    static int icOf( int a, int b, const BrainParams &p, FreqFnT &&freqOf )
    {
        const int d = static_cast<int>( std::lround( posOf( a, p, freqOf ) - posOf( b, p, freqOf ) ) );
        return ( ( d % 12 ) + 12 ) % 12;
    }
    /**
     * @brief Whether a frequency stands on a degree of the scale, in any of its periods, within 25 cents.
     * @param[in] f  the frequency, Hz (a difference tone)
     * @param[in] p  the knobs: the scale and the frequency of its first degree; without them every frequency is on it
     * @return true when a degree is within 25 cents
     */
    static bool onScale( double f, const BrainParams &p )
    {
        if ( p.m_scale == nullptr || !( p.m_scaleRootHz > 0.0 ) || !( f > 0.0 ) || !( p.m_scale->m_period > 1.0 ) )
            return true;
        const double per = std::log2( p.m_scale->m_period );
        double       x = std::log2( f / p.m_scaleRootHz ) / per;   // in periods above the first degree
        x -= std::floor( x );
        for ( int d = 0; d <= p.m_scale->m_count && d < FixedScale::Max; ++d )
        {
            const double r = d < p.m_scale->m_count ? std::log2( p.m_scale->m_ratios[d] ) / per : 1.0;
            if ( std::fabs( x - r ) * per * 1200.0 < 25.0 ) return true;
        }
        return false;
    }
    /**
     * @brief The knobs as the tuning lets them mean something (F6), and Series' claim on Key and Even.
     *
     * On a scale that does not repeat at the octave -- Bohlen-Pierce, at the tritave -- Key, Even and
     * the constellation memory all count pitch classes modulo twelve, and the numbers they come up
     * with mean nothing: a key of a scale that has none, evenness round an octave that is not its
     * period. They are switched off there. And the Harmonic Cloud asks for harmonics of one
     * fundamental, which Key and Even pull away from; Series takes its share of them.
     * @param[in]     in       the knobs as the engine filled them
     * @param[in,out] scratch  where a modified copy is made, when one is needed
     * @return `in` itself, or `scratch` holding the guarded copy
     */
    static const BrainParams &guard( const BrainParams &in, BrainParams &scratch )
    {
        if ( in.m_octavePeriodic && in.m_series <= 0.0f ) return in;
        scratch = in;
        if ( !in.m_octavePeriodic )
        {
            scratch.m_key = 0.0f;
            scratch.m_even = 0.0f;
            scratch.m_memory = 0.0f;
        }
        if ( in.m_series > 0.0f )
        {
            const float keep = 1.0f - clampv( in.m_series, 0.0f, 1.0f );
            scratch.m_key *= keep;
            scratch.m_even *= keep;
        }
        return scratch;
    }
    /**
     * @brief Brings the scale's own key profile up to date (F1): the Krumhansl-Kessler pair on
     *        12-TET and without a scale, the scale's own hierarchy otherwise.
     * @param[in] p  the knobs: the scale, Thirds and Seconds
     */
    void refreshProfile( const BrainParams &p )
    {
        m_keyless =
            !p.m_octavePeriodic;   // no key on a scale that does not repeat at the octave, not even for the panel
        m_profileModal = p.m_scale != nullptr && p.m_octavePeriodic && !isTwelveTet( *p.m_scale );
        if ( m_profileModal ) scaleKeyProfile( *p.m_scale, p.m_thirds, p.m_seconds, m_profile );
    }
    /**
     * @brief The profile a key is found against, as refreshProfile() left it.
     * @return the scale's own profile, or nullptr for the Krumhansl-Kessler pair
     */
    const KeyProfile *modalProfile() const { return m_profileModal ? &m_profile : nullptr; }
    /**
     * @brief Harmonic's measure of a set: its harmonicity under the prime limit Thirds and Seventh
     *        set (F2a), and with Utonal up the larger of that and its utonality (F2b).
     * @param[in] set  the tones, Hz
     * @param[in] m    how many
     * @param[in] p    the knobs: Thirds (the weight of the prime five), Seventh (seven), Utonal
     * @return 0 .. 1
     */
    static double harmonicityOf( const double *set, int m, const BrainParams &p )
    {
        const double w5 = p.m_thirds < 0.0f ? 1.0 + 0.8 * static_cast<double>( p.m_thirds ) : 1.0;
        const double w7 = 1.0 + 0.5 * static_cast<double>( p.m_seventh );
        const double oto = chordHarmonicity( set, m, w5, w7 );
        if ( p.m_utonal <= 0.0f ) return oto;
        return std::max( oto, static_cast<double>( p.m_utonal ) * chordUtonality( set, m, w5, w7 ) );
    }
    /**
     * @brief The Harmonic Cloud's weight on a candidate (the review's section 4): how well it sits on the
     *        harmonic series of the root's fundamental.
     *
     * Rich, La Monte Young, Radigue and Stearns draw chords as harmonics four to sixteen of one
     * fundamental that does not itself sound, and the Harmonic 8-16 scale only approximates that.
     * The fundamental is the root's pitch class under 40 Hz; a candidate is scored by how close it
     * lies to a harmonic (25 cents), by 1 / sqrt(h) above the eighth, and by the prime limit
     * Thirds and Seventh set -- the eleventh and thirteenth at six tenths of the seventh.
     * @param[in] fc        the candidate, Hz
     * @param[in] rootFreq  the root, Hz
     * @param[in] p         the knobs: Series, Thirds, Seventh
     * @return a weight to multiply the candidate's by; 1 at Series 0
     */
    static double seriesWeight( double fc, double rootFreq, const BrainParams &p )
    {
        if ( p.m_series <= 0.0f || !( rootFreq > 0.0 ) || !( fc > 0.0 ) ) return 1.0;
        double f0 = rootFreq;
        while ( f0 >= 40.0 ) f0 *= 0.5;
        const double h = fc / f0;
        const long   H = std::max( 1L, std::lround( h ) );
        const double cents = 1200.0 * std::log2( h / static_cast<double>( H ) );
        const double fit = std::exp( -( cents / 25.0 ) * ( cents / 25.0 ) );
        const double w5 = p.m_thirds < 0.0f ? 1.0 + 0.8 * static_cast<double>( p.m_thirds ) : 1.0;
        const double w7 = 1.0 + 0.5 * static_cast<double>( p.m_seventh );
        double       prime = 1.0;
        long         rest = H;
        while ( rest % 2 == 0 ) rest /= 2;
        while ( rest % 3 == 0 ) rest /= 3;
        if ( rest % 5 == 0 )
        {
            prime *= w5;
            while ( rest % 5 == 0 ) rest /= 5;
        }
        if ( rest % 7 == 0 )
        {
            prime *= w7;
            while ( rest % 7 == 0 ) rest /= 7;
        }
        if ( rest > 1 ) prime *= 0.6 * w7;
        const double sw = std::max( fit * prime * std::sqrt( 8.0 / std::max( static_cast<double>( H ), 8.0 ) ), 0.01 );
        return std::pow( sw, 2.0 * static_cast<double>( p.m_series ) );
    }
    /**
     * @brief Draws the interval the root's next step aims at (F8), from the table Root Targets names.
     *
     * Classic draws from the six the conductor always had, alike and exactly as it always drew them
     * (one m_rng.below(6)). The others draw one uniform number against a weighted table. The whole
     * tone is 9/8 up and 16/9 (a whole tone down, folded into the octave); the falling semitone is
     * 15/8, a semitone under the root folded up -- the step size in wanderRoot() keeps it the near
     * one rather than a seventh up.
     * @param[in] targets  Root Targets: 0 Classic, 1 Modal, 2 Mediant, 3 Phrygian
     * @return the target ratio, folded into one octave
     */
    double drawRootTarget( int targets )
    {
        if ( targets <= 0 )
        {
            static const double Classic[] = { 1.5, 4.0 / 3.0, 1.25, 1.2, 5.0 / 3.0, 1.6 };
            return Classic[m_rng.below( 6 )];
        }
        struct T
        {
            double m_r;
            float  m_w;
        };
        // fifth, fourth, whole tone up, whole tone down, major third, minor third, major sixth, minor sixth, falling semitone
        static const T Modal[] = { { 1.5, 40.f },         { 4.0 / 3.0, 30.f }, { 9.0 / 8.0, 12.5f },
                                   { 16.0 / 9.0, 12.5f }, { 1.25, 1.f },       { 1.2, 1.f },
                                   { 5.0 / 3.0, 1.f },    { 1.6, 1.f },        { 15.0 / 8.0, 1.f } };
        static const T Mediant[] = { { 1.5, 25.f },        { 4.0 / 3.0, 20.f }, { 9.0 / 8.0, 10.f },
                                     { 16.0 / 9.0, 10.f }, { 1.25, 7.5f },      { 1.2, 7.5f },
                                     { 5.0 / 3.0, 7.5f },  { 1.6, 7.5f },       { 15.0 / 8.0, 5.f } };
        static const T Phrygian[] = { { 1.5, 30.f },        { 4.0 / 3.0, 25.f }, { 9.0 / 8.0, 5.f },
                                      { 16.0 / 9.0, 10.f }, { 1.25, 2.5f },      { 1.2, 2.5f },
                                      { 5.0 / 3.0, 2.5f },  { 1.6, 2.5f },       { 15.0 / 8.0, 20.f } };
        const T       *t = targets == 2 ? Mediant : ( targets == 3 ? Phrygian : Modal );
        constexpr int  N = 9;
        float          total = 0.0f;
        for ( int i = 0; i < N; ++i ) total += t[i].m_w;
        float u = m_rng.uniform() * total;
        for ( int i = 0; i < N; ++i )
        {
            u -= t[i].m_w;
            if ( u <= 0.0f ) return t[i].m_r;
        }
        return t[N - 1].m_r;
    }

    /**
     * @brief Velocity as nearness rather than as loudness: the air is far and quiet, the foundation near
     * and steady (Rene's table of roles).
     *
     * One draw from the stream, the same one every path made.
     * @param[in] note  the MIDI note being started
     * @param[in] low   bottom of the register, MIDI
     * @param[in] high  top of the register, MIDI; the fall of velocity with height runs between the two
     * @param[in] p     the knobs: Spread and Bias shape the draw, Top Soft narrows it and tilts it
     * @return velocity 0 .. 1; 0.5 .. 0.9 uniform with Top Soft at nought
     */
    float velocityFor( int note, int low, int high, const BrainParams &p )
    {
        const float u = p.shaped( m_rng.uniform() );
        // Within a role velocity varies by twelve at most (R7.2), so the spread narrows with Top
        // Soft: from the 0.5..0.9 the conductor always drew to 0.67 +- 0.095 at 1, which is 85 +-
        // 12 for the foundation and, at forty per cent at the top, 34 +- 5 for the air -- table
        // 2's numbers (70..100 down to 20..45). At nought the draw is exactly what it was.
        const float soft = clampv( p.m_topSoft, 0.0f, 1.0f );
        float       vel = soft > 0.0f ? 0.67f + ( 0.2f - 0.105f * soft ) * ( 2.0f * u - 1.0f ) : 0.5f + 0.4f * u;
        if ( soft > 0.0f && high > low )
            vel *= 1.0f - 0.6f * soft * static_cast<float>( clampv( note, low, high ) - low ) /
                              static_cast<float>( high - low );
        // a figure's foreign triad hangs far over its fifth, very quiet (30.12.2026)
        if ( m_frame.m_strict && m_frame.m_high != 0u && m_frame.m_highFrom > 0.0 && m_frame.m_centreHz > 0.0 &&
             static_cast<double>( note - m_frame.m_centre ) > 12.0 * std::log2( m_frame.m_highFrom / m_frame.m_centreHz ) - 0.5 )
            vel *= HighSoft;
        return vel;
    }

    /**
     * @brief The hold a new note is given: Hold Min to Hold Max, shaped, and under Layers scaled to its
     * role (table 2) -- the colour holds half as long as the body, the air a quarter.
     *
     * The
     * foundation's multiple is Bass Hold's, applied by the caller, which knows which voice is
     * lowest. One draw from the stream, the same one as before.
     * @param[in] note    the MIDI note being started
     * @param[in] low     bottom of the register, MIDI
     * @param[in] high    top of the register, MIDI; the roles are placed between the two
     * @param[in] p       the knobs: Hold Min, Hold Max, Spread, Bias, Layers, Bass Hold
     * @param[in] lowest  whether this note is the lowest voice (isLowest), which Bass Hold multiplies
     * @return seconds the note holds before it is due
     */
    double holdFor( int note, int low, int high, const BrainParams &p, bool lowest )
    {
        const float pace = static_cast<float>( paceOf( p ) );
        const float hmin = std::min( p.m_holdMin, p.m_holdMax ) / pace, hmax = std::max( p.m_holdMin, p.m_holdMax ) / pace;
        double      hold = hmin + p.shaped( m_rng.uniform() ) * ( hmax - hmin );
        m_holdWhy = "hold";   // for M_OffWhy only
        m_holdDrawn = hold;   // for keepArrival(): the hold before Layers scaled it
        // The foundation lies while what stands on it moves: the lowest voice keeps its note for
        // Bass Hold times everyone else's, which at 6 is table 2's three to twenty minutes. The
        // other roles have their own times under Layers -- a second foundation voice four times
        // the draw, the body once, the colour half, the air a quarter.
        // ... and so does every note under about 200 Hz (29.11.2026): there the frame allows the root and its fifth
        // only, and at notes of six to ten seconds a register that low (Deep Earth: 37 .. 208 Hz) ran out of what it
        // may play while its last notes rested -- seventy seconds without a new note. A bass stands, what is above moves.
        if ( ( lowest || note < 55 ) && p.m_bassHold > 1.0f )
            hold *= static_cast<double>( p.m_bassHold );
        else if ( p.m_layers > 0.0f && high > low )
        {
            const double t = static_cast<double>( clampv( note, low, high ) - low ) / static_cast<double>( high - low );
            const double role = t < 0.15 ? 4.0 : ( t < 0.55 ? 1.0 : ( t < 0.85 ? 0.5 : 0.25 ) );
            hold *= 1.0 + static_cast<double>( p.m_layers ) * ( role - 1.0 );
            if ( role < 1.0 ) m_holdWhy = "hold_layers";
        }
        return hold;
    }

    /**
     * @brief Arrival (BrainParams::ArriveLayers): a note holds at least its attack and ArriveSustain more -- it blooms
     *        and stands at its height before it goes (29.11.2026). Until then only a hold Layers had shortened was kept
     *        up to the attack; at Rich's pace (holds 6 .. 10 s) against Noctuary's attacks (a median 18.5 s) every note
     *        was let go while it still swelled, and Deep Earth all but vanished.
     *
     * Called where a Free-mode note is placed, once its velocity (and so its attack) is known, right after holdFor().
     * Draws nothing: with the bit off, or where the hold is long enough, it returns the hold unchanged. A hold it
     * lengthens is labelled "hold" for M_OffWhy (the caller copies m_holdWhy after it).
     * @param[in] hold  the hold holdFor() returned
     * @param[in] vel   the velocity the note starts with
     * @param[in] p     the knobs: Arrive, Attack, Vel to Attack
     * @return the hold to use, seconds
     */
    double keepArrival( double hold, float vel, const BrainParams &p )
    {
        if ( !p.arriving( BrainParams::ArriveLayers ) ) return hold;
        const double bloom = static_cast<double>( p.attackFor( vel ) ) + ArriveSustain;
        if ( hold >= bloom ) return hold;
        m_holdWhy = "hold";   // for M_OffWhy only
        return bloom;
    }
    /// What a note stands at its height after its attack, at least (keepArrival(), arrived(); 29.11.2026), seconds.
    static constexpr double ArriveSustain = 4.0;

    /**
     * @brief Whether a voice has arrived: it has sounded at least as long as its attack takes (Slot::m_arrival) and
     *        ArriveSustain more (29.11.2026: Chords mode at Rich's pace exchanged voices that had not yet swelled).
     * @param[in] s  the slot, sounding
     * @param[in] p  the knobs: the mode says where the slot keeps its age
     * @return true once its attack is over and it has stood a moment, or when its attack is unknown
     */
    static bool arrived( const Slot &s, const BrainParams &p )
    {
        return ( p.m_mode == BrainModeE::CHORDS ? s.m_remaining : s.m_age ) >=
               s.m_arrival + ( s.m_arrival > 0.0 && ( p.arriving( BrainParams::ArriveChords ) ||
                                                      p.arriving( BrainParams::ArriveFree ) )
                                   ? ArriveSustain
                                   : 0.0 );   // the repairs off (mask 0): as it was
    }

    /**
     * @brief Seconds until the first sounding voice that has not arrived will have: when a decision that waits for an
     *        arrival can be made.
     * @param[in] p  the knobs: the mode says where the slots keep their age
     * @return seconds, at least a hundredth; a large number when nothing sounds
     */
    double untilArrival( const BrainParams &p ) const
    {
        double soonest = 1.0e9;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 )
                soonest = std::min( soonest, s.m_arrival - ( p.m_mode == BrainModeE::CHORDS ? s.m_remaining : s.m_age ) );
        return std::max( soonest, 0.01 );
    }

    /**
     * @brief Free mode's weight of a candidate that passed the vetoes: its consonance with the root and the other
     *        conductor's notes, the register, doubling, Spacing, Smooth, the rules, Harmonic, Series, Follow Light, Key,
     *        Even, the foundation and the homeostat's lean -- the draw of update(), moved here unchanged (plan B1) so that
     *        the ear's log (M_Ear) can ask what a candidate a veto struck would have weighed.
     *
     * Pure: reads the slots and the knobs, draws nothing from the stream.
     * @param[in] c             the candidate, MIDI
     * @param[in] fc            its frequency, Hz
     * @param[in] rootFreq      the root's frequency, Hz
     * @param[in] rootSounding  a voice sounds the root's pitch class
     * @param[in] mid           the middle of the register, MIDI
     * @param[in] half          half its width, at least 1
     * @param[in] lean          the homeostat's lean as of the last decision
     * @param[in] key           the key found (Key), or none
     * @param[in] low           bottom of the register, MIDI
     * @param[in] high          top of the register, MIDI
     * @param[in] p             the knobs
     * @param[in] freqOf        frequency of a MIDI note in the engine's current scale
     * @return the weight, >= 0; -1 when the register and interval rules veto the candidate
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    float freeWeight( int c, double fc, double rootFreq, bool rootSounding, double mid, double half, float lean,
                      const KeyEstimate &key, int low, int high, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        const double cons = p.consonanceOf( fc, rootFreq );
        const float  pull = framePull( p );   // the frame has chosen the chord already (25.11.2026)
        float        w = static_cast<float>( std::pow( cons, p.m_consonance * 3.0f * pull ) );
        // the other conductor's notes, weighed as the root is (listenTo())
        for ( int k = 0; k < m_otherCount; ++k )
            w *= static_cast<float>( std::pow( p.consonanceOf( fc, m_otherHz[k] ), p.m_consonance * 3.0f * pull ) );
        // a note over the register -- the frame's octave above it (26.11.2026) -- weighs as the register's top
        w *= 0.6f + 0.4f * static_cast<float>( 1.0 - std::fabs( std::min( c, high ) - mid ) / half );
        // Octave doubling is rare -- but the two rules disagree here, and the disagreement is
        // real rather than a wrinkle to be smoothed over. "A doubling is not a new colour" is a
        // matter of taste; harmonicity says an octave is the strongest relation two tones can
        // have, harmonics one and two of the same series. Harmonic is what settles it: at zero
        // the old taste rule stands untouched, and as it rises the veto softens to a
        // preference.
        {
            float doubling = 0.15f + 0.6f * clampv( p.m_harmonic, 0.0f, 1.0f );
            // Under Layers the taste rule yields to the rule book, whose table has the octave
            // and the unison at 0.18, "always allowed, low as well"; the ceiling per octave
            // and the spacing keep them in check. Without it the octave came out at 0.06.
            doubling += ( 1.0f - doubling ) * clampv( p.m_layers, 0.0f, 1.0f );
            for ( auto &s : m_slots )
                if ( s.m_note >= 0 && pitchClassEqual( freqOf( s.m_note ), fc ) ) w *= doubling;
        }
        if ( p.m_spacing != 0.0f )
            for ( auto &s : m_slots )
                if ( s.m_note >= 0 ) w *= p.crowding( fc, freqOf( s.m_note ) );
        // How far this note may stand from the one chosen before it. In Chords mode Smooth is
        // the voice-leading distance of an exchange; in Free mode -- the mode nearly every
        // preset uses -- it did nothing at all, although the same idea is what a line is made
        // of: a voice that wanders steps far more often than it leaps. A weight rather than a
        // rule, so a leap stays possible, and short-circuited at zero so a conductor that was
        // never asked for it draws exactly what it always drew. At 0.5 a neighbour is about
        // ten times as likely as a note an octave away.
        if ( p.m_smooth > 0.0f && m_lastNote >= 0 )
        {
            const double steps = std::fabs( posOf( c, p, freqOf ) - posOf( m_lastNote, p, freqOf ) );
            w *= static_cast<float>(
                std::pow( 1.0 / ( 1.0 + steps / 3.0 ), 3.0 * static_cast<double>( p.m_smooth ) ) );
        }
        // The register and interval rules -- roles, spacing, the third floor, the leading note,
        // the interval colours, a swapped degree -- as one weight, shared with chooseNote().
        w *= ruleWeight( c, low, high, rootSounding, p, freqOf );
        if ( w <= 0.0f ) return -1.0f;   // a veto: the candidate is out, and weights[c] stays at nought
        // Free mode weighs a candidate against the ROOT alone, which is a weaker test than
        // the chord mode's: a note can sit well on the root and still pull the chord away
        // from having one. Harmonic is where that is caught, and it belongs here at least as
        // much as it belongs there -- this is the mode nearly every preset uses.
        if ( p.m_harmonic > 0.0f )
        {
            double set[Slots + 1];
            int    m = 0;
            for ( const auto &s : m_slots )
                if ( s.m_note >= 0 && m < Slots ) set[m++] = freqOf( s.m_note );
            set[m++] = fc;
            if ( m >= 2 )
                w *= static_cast<float>( std::pow( std::max( harmonicityOf( set, m, p ), 1.0e-4 ),
                                                   5.0 * static_cast<double>( p.m_harmonic * pull ) ) );
        }
        if ( p.m_series > 0.0f ) w *= static_cast<float>( seriesWeight( fc, rootFreq, p ) );
        if ( p.m_light != nullptr ) w *= p.m_light[c];   // Follow Light: where the landscape is bright
        if ( p.m_key > 0.0f ) w *= static_cast<float>( keyWeightOf( fc, key, p.m_key, modalProfile() ) );
        if ( p.m_even > 0.0f )
        {
            double set[Slots + 1];
            int    m = 0;
            for ( const auto &s : m_slots )
                if ( s.m_note >= 0 && m < Slots ) set[m++] = freqOf( s.m_note );
            set[m++] = fc;
            w *= static_cast<float>(
                std::pow( std::max( chordEvenness( set, m ), 1.0e-3 ), 5.0 * static_cast<double>( p.m_even ) ) );
        }
        if ( pitchClassEqual( fc, rootFreq ) ) w *= rootSounding ? 0.25f : 3.0f;   // keep a foundation
        // Sharpening needs far more than flattening: the untouched draw is already within
        // two per cent of the maximum entropy twelve interval classes allow (measured:
        // 3.52 of 3.58 bits), so there is almost nowhere to go upwards and a long way down.
        if ( lean != 0.0f ) w = std::pow( w, lean > 0.0f ? 1.0f / ( 1.0f + 2.0f * lean ) : 1.0f - 6.0f * lean );
        return w;
    }

    /**
     * @brief chooseNote()'s score of a candidate that passed the vetoes, before the little life of its noise: the mean
     *        consonance with the root and the voices that stay, raised by Tension; the other conductor's notes; the
     *        travel; the recent notes; Key, Even, Harmonic, Series, Follow Light; doublings, the root, the rules and the
     *        lean -- moved here unchanged (plan B1) so that the ear's log (M_Ear) can score a candidate a veto struck.
     *
     * Pure: reads the slots and the knobs, draws nothing from the stream.
     * @param[in] c         the candidate, MIDI
     * @param[in] fc        its frequency, Hz
     * @param[in] from      the note being replaced, or -1
     * @param[in] rootFreq  the root's frequency, Hz
     * @param[in] key       the key found (Key), or none
     * @param[in] lead      the voice-leading allowance in semitones, at least 0.5
     * @param[in] lean      the homeostat's lean
     * @param[in] rule      ruleWeight() of the candidate, > 0
     * @param[in] p         the knobs
     * @param[in] freqOf    frequency of a MIDI note in the engine's current scale
     * @return the score, >= 0; -1 when the candidate lies beyond the allowance
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    double chordScore( int c, double fc, int from, double rootFreq, const KeyEstimate &key, float lead, float lean,
                       float rule, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        // How it sits against the voices that stay, and against the root.
        double fit = p.consonanceOf( fc, rootFreq );
        int    n = 1;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 )
            {
                fit += p.consonanceOf( fc, freqOf( s.m_note ) );
                ++n;
            }
        fit /= n;
        const double pull = framePull( p );   // the frame has chosen the chord already (25.11.2026)
        double       score = std::pow( fit, ( 1.0 + 2.5 * ( 1.0 - clampv( p.m_chordTension, 0.0f, 1.0f ) ) ) * pull );
        // the other conductor's notes, weighed as Free mode weighs the root (listenTo()): each by itself, not in the
        // mean, where a semitone to one of them counted half against a consonance to the root
        for ( int k = 0; k < m_otherCount; ++k )
            score *= std::pow( p.consonanceOf( fc, m_otherHz[k] ), static_cast<double>( p.m_consonance ) * 3.0 * pull );
        // Voice leading: the further this voice has to travel, the worse, and beyond the
        // allowance it is not considered at all.
        if ( from >= 0 )
        {
            // In semitones -- which a MIDI step is only when the keys snap to the scale (F6).
            const double steps = std::fabs( posOf( c, p, freqOf ) - posOf( from, p, freqOf ) );
            if ( steps > lead ) return -1.0;
            score *= 1.0 - 0.75 * ( steps / lead );
        }
        // What left recently is worth less. Without this the harmony keeps picking up the note
        // it has just put down -- it is the nearest candidate and it fitted a moment ago, so
        // it wins again -- and a run with little room to move (a pinned root and a narrow
        // allowance) circles a handful of chords for ever instead of going somewhere. The
        // penalty fades with age, so nothing is banned, only postponed.
        for ( int i = 0; i < Recent; ++i )
            if ( m_recent[i] == c )
            {
                const int age = ( m_recentHead - 1 - i + 2 * Recent ) % Recent;   // 0 = just left
                score *= 0.12 + 0.11 * static_cast<double>( age );
            }
        if ( p.m_key > 0.0f ) score *= keyWeightOf( fc, key, p.m_key, modalProfile() );
        if ( p.m_even > 0.0f )
        {
            double set[Slots + 1];
            int    m = 0;
            for ( const auto &s : m_slots )
                if ( s.m_note >= 0 && m < Slots ) set[m++] = freqOf( s.m_note );
            set[m++] = fc;
            score *= std::pow( std::max( chordEvenness( set, m ), 1.0e-3 ), 5.0 * static_cast<double>( p.m_even ) );
        }
        // And how the WHOLE chord would sit, if the conductor has been told to listen for it.
        // The pairwise score above cannot hear this: it asks how each pair sounds, never
        // whether the set has one root.
        if ( p.m_harmonic > 0.0f )
        {
            double set[Slots + 1];
            int    m = 0;
            for ( const auto &s : m_slots )
                if ( s.m_note >= 0 && m < Slots ) set[m++] = freqOf( s.m_note );
            set[m++] = fc;
            const double h = harmonicityOf( set, m, p );
            score *= std::pow( std::max( h, 1.0e-4 ), 5.0 * static_cast<double>( p.m_harmonic ) * pull );
        }
        if ( p.m_series > 0.0f ) score *= seriesWeight( fc, rootFreq, p );
        if ( p.m_light != nullptr ) score *= p.m_light[c];   // Follow Light: where the landscape is bright
        // An octave of something already sounding is a doubling, not a new colour.
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 && pitchClassEqual( freqOf( s.m_note ), fc ) ) score *= 0.2;
        if ( pitchClassEqual( fc, rootFreq ) ) score *= 0.5;
        score *= rule;
        if ( lean < 0.0f ) score = std::pow( score, 1.0 - 6.0 * static_cast<double>( lean ) );
        return score;
    }

    /**
     * @brief The best note to bring in, given the ones that stay.
     *
     * `from` is the note being replaced, or
     * -1 when the chord is still filling up.
     *
     * The scoring draw of Chords mode and of Blend's extra notes (Free mode's own draw is the
     * weighted one in update(); the two share ruleWeight, the retrigger rest, the constellation
     * memory, Key, Even and Harmonic). Every candidate in the register that is free, rested and
     * not vetoed is scored -- mean consonance with the root and the voices that stay, raised by
     * Tension; the travel from `from` within the voice-leading allowance; a fading penalty on
     * notes that left recently; Key, Even, Harmonic; a dislike of doublings -- and a little noise
     * is added so the best is not always the same; the highest score wins. Draws from the stream
     * once per candidate.
     * @param[in]  from      the note being replaced, or -1 when adding to the chord
     * @param[in]  low       bottom of the register, MIDI
     * @param[in]  high      top of the register, MIDI
     * @param[in]  p         the knobs
     * @param[in]  freqOf    frequency of a MIDI note in the engine's current scale
     * @param[out] outScore  receives the winner's score (0 when none was found) when not null; Smooth compares
     *                       exchanges by it
     * @return the MIDI note to bring in, or -1 when no candidate survived
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    int chooseNote( int from, int low, int high, const BrainParams &p, FreqFnT &&freqOf,
                    double *outScore = nullptr ) const
    {
        const double      rootFreq = freqOf( m_root );
        const KeyEstimate key = p.m_key > 0.0f ? findKey( m_pcWeight, modalProfile() ) : KeyEstimate{};
        const float       lead = std::max( p.m_voiceLead, 0.5f );
        const float       lean = leanOf( p );
        bool              rootSounding = false;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 && pitchClassEqual( freqOf( s.m_note ), rootFreq ) ) rootSounding = true;
        int    best = -1;
        double bestScore = -1e9;
        for ( int c = low; c <= high && c < 128; ++c )
        {
            if ( sounding( c ) ) continue;
            // The note being replaced cannot replace itself. Its slot is emptied before this runs
            // so that it does not vote on its own successor -- which also left it in the running,
            // and being at zero distance it always won: the chord never moved once until this
            // line existed. The self test found it, the descriptors never would have.
            if ( from >= 0 && c == from ) continue;
            // Nor may a key the tuning plays as the same pitch (20.11.2026): in a just scale whose keys snap the
            // neighbouring key can stand two cents from the note replaced (JI 7-limit on C#: 49 at 138.59 Hz, 50 at
            // 138.75), and being the smallest move it won -- the old voice let go and the same note struck again,
            // 103 of 447 exchanges in that scale (testChordsExchangeMoves).
            if ( from >= 0 && std::fabs( 1200.0 * std::log2( freqOf( c ) / freqOf( from ) ) ) < 25.0 ) continue;
            // What Free mode asks of every candidate, asked here too: a pitch is resting after its
            // release (R7.4), a constellation was heard lately (R6.6), and the register and interval
            // rules as one weight -- a veto ends the candidate.
            // The rest holds even where an exchange relaxes (29.11.2026, afternoon): waived, the pitch just let go came
            // straight back -- Empyrean's audit 79 % of the onsets a restrike within 30 s, Zodiacal's selftest red.
            if ( resting( c, p, freqOf ) ) continue;
            if ( m_relax < 1 && constellationHeard( c, p, freqOf ) ) continue;   // (m_relax: found nothing, 29.11.2026)
            if ( tailForbids( freqOf( c ), p ) ) continue;   // a neighbour of what still sounds out
            const float rule = ruleWeight( c, low, high, rootSounding, p, freqOf );
            if ( rule <= 0.0f ) continue;
            const double fc = freqOf( c );
            if ( againstOther( fc, p ) ) continue;      // the other conductor's notes (listenTo())
            if ( rubsOwn( fc, p, freqOf ) ) continue;   // its own, a minor second or ninth
            if ( holdsPitch( fc, freqOf ) ) continue;   // its own pitch under another key, which snapped keys give
            double score = chordScore( c, fc, from, rootFreq, key, lead, lean, rule, p, freqOf );
            if ( score < 0.0 ) continue;   // beyond the voice-leading allowance
            score *= lean > 0.0f ? ( 0.85 - 0.7 * static_cast<double>( lean ) ) +
                                       ( 0.3 + 1.4 * static_cast<double>( lean ) ) * m_rng.uniform()
                                 : 0.85 + 0.3 * m_rng.uniform();   // a little life, so it is not a machine
            if ( score > bestScore )
            {
                bestScore = score;
                best = c;
            }
        }
        if ( M_Ear ) earChoose( from, best, bestScore, outScore != nullptr, low, high, p, freqOf );   // B1 log
        if ( outScore != nullptr ) *outScore = best >= 0 ? bestScore : 0.0;
        return best;
    }

    /**
     * @brief How stable a frequency is as a degree of the key that was found, on the Krumhansl-Kessler
     * profile: 1 for the tonic, about a third for a note outside the scale.
     *
     * Weighted by the
     * confidence of the key estimate, so an uncertain key pulls gently and a clear one pulls
     * hard -- and a passage with no key in it at all is left alone.
     * @param[in] f       the candidate's frequency, Hz
     * @param[in] k       the key as findKey() found it; no key, or no confidence, answers 1
     * @param[in] amount  the Key knob, 0 .. 1; 0 answers 1
     * @param[in] modal   the scale's own profile the key was found against, or nullptr for major and minor (a modal key
     *                    without its profile reads as major)
     * @return a weight to multiply the candidate's by, the profile's stability raised by amount and confidence; 1 for
     *         the tonic whatever the amount
     */
    static double keyWeightOf( double f, const KeyEstimate &k, float amount, const KeyProfile *modal = nullptr )
    {
        if ( amount <= 0.0f || k.m_key < 0 || k.m_confidence <= 0.0f ) return 1.0;
        const int degree = ( ( pitchClassOf( f ) - k.tonic() ) % 12 + 12 ) % 12;
        double    stability;
        if ( k.m_modal && modal != nullptr )
            stability = static_cast<double>( modal->m_p[degree] ) / static_cast<double>( modal->m_p[0] );
        else
        {
            const float *prof = k.minor() ? keyProfileMinor() : keyProfileMajor();
            stability = static_cast<double>( prof[degree] ) / 6.35;
        }
        return std::pow( stability, 2.5 * static_cast<double>( amount ) * static_cast<double>( k.m_confidence ) );
    }

    /**
     * @brief Interval classes a pivot tone may stand at to a root: the perfect consonances, and the
     * imperfect ones the second tier falls back to.
     *
     * This is the first tier: unison, fourth and fifth (the octave is the unison's class).
     * @param[in] ic  interval class in semitones, 0 .. 11, from the root up to the tone
     * @return true for 0, 5 and 7
     */
    static bool perfectTo( int ic ) { return ic == 0 || ic == 5 || ic == 7; }
    /**
     * @brief The second tier of the pivot tone's search: the perfect consonances and the imperfect
     *        ones, thirds and sixths, major and minor.
     * @param[in] ic  interval class in semitones, 0 .. 11, from the root up to the tone
     * @return true for 0, 3, 4, 5, 7, 8 and 9
     */
    static bool consonantTo( int ic )
    {
        return ic == 0 || ic == 3 || ic == 4 || ic == 5 || ic == 7 || ic == 8 || ic == 9;
    }

    /**
     * @brief Whether two frequencies are the same pitch class: within ten cents of a unison or an
     *        octave, once folded into one octave.
     *
     * Asked of frequencies rather than MIDI numbers because the scale need not have twelve degrees,
     * and used for the doubling rule, the "root is sounding" test and the foundation weight.
     * @param[in] fa  one frequency, Hz
     * @param[in] fb  the other, Hz
     * @return true when they are octaves of one another; false, not a hang, for a zero or infinite ratio
     */
    static bool pitchClassEqual( double fa, double fb )
    {
        double r = fa / fb;
        // The same guard intervalConsonance has, and for the same reason: these two loops
        // halve and double until the ratio is inside an octave, and neither of them ends for
        // a ratio of zero or infinity. A Scala file with a degree of zero -- which the tuning
        // code answers with a frequency of zero, by design -- would have hung the audio thread
        // here for ever.
        if ( !( r > 0.0 ) || !( r < 1.0e30 ) ) return false;
        while ( r >= 2.0 ) r *= 0.5;
        while ( r < 1.0 ) r *= 2.0;
        return std::fabs( std::log2( r ) ) * 1200.0 < 10.0 || std::fabs( std::log2( r ) - 1.0 ) * 1200.0 < 10.0;
    }

    /**
     * @brief Chooses the root's next home and moves there -- at once, or through a changeover when Pivot is up.
     *
     * Called by both modes when a decision's dice (moveChanceOf) or the twelve-minute bound say the
     * root should move. Keeps R6.1's floor of four minutes between moves unless the way home
     * overrides it; then scores every note of the register as a candidate root -- the interval the
     * dice drew from the six just steps, the size and the direction of the step, the key that was
     * found, the leading-note simultaneity it would make, and the pull home -- and takes the best
     * when it is worth having. Counts the move in m_rootMoves. Draws from the stream once for the
     * target interval.
     * @param[in] low     bottom of the register, MIDI: the roots considered
     * @param[in] high    top of the register, MIDI
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @param[in] p       the knobs of the root and long form section, and Key and Leading
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    void wanderRoot( int low, int high, FreqFnT &&freqOf, const BrainParams &p )
    {
        // R6.1: every four to twelve minutes. The lower bound is a rule as much as the upper one,
        // and without it the way home -- which asks for more moves the later it gets -- ran to
        // fifteen an hour where section 11 wants three to ten. R6.4 overrides it: late and away
        // from where the night began, the music may take the step home whenever it finds it, and
        // with the floor in force it could not, four hours in eight.
        {
            const double ripeNow =
                p.m_home > 0.0f
                    ? clampv( m_age / std::max( 60.0, static_cast<double>( p.m_homeTime ) * 60.0 ), 0.0, 1.0 )
                    : 0.0;
            const bool goingHome = p.m_home > 0.0f && m_root != m_homeRoot && ripeNow > 0.55;
            // Under the frame a piece's end is the floor (27.11.2026): its length is drawn from the measured pieces,
            // three minutes at the shortest.
            if ( m_rootAge < p.m_rootEvery && !goingHome && !framePieces( p ) ) return;
        }
        m_rootAsked = true;   // a piece's end has its answer, a move or none (27.11.2026)
        if ( m_homeCall && framePieces( p ) )
        {   // a journey's step has brought its key: that is where this piece leads (31.12.2026)
            m_homeCall = false;
            if ( ( m_homeRoot - m_root ) % 12 != 0 )
            {
                moveRoot( m_homeRoot, p );
                return;
            }
        }
        const float  keyAmount = p.m_key;
        const double target = drawRootTarget( p.m_rootTargets );
        const double rootFreq = freqOf( m_root );
        // The root and the key are two different things, and this is where they are told about
        // each other: a root that lands on a stable degree of the key the music is already in is
        // what a modulation is, while a root that ignores it is a second conductor disagreeing
        // with the first. It should be said that this is an argument, not a measurement. Measured
        // over three minutes it makes no difference to how clearly the music sits in a key -- 0.90
        // against 0.91 with the root left key-blind -- and what it does buy is one more pitch
        // class in play, nine against eight. It is kept because it is right, not because the
        // number moved.
        const KeyEstimate key = keyAmount > 0.0f ? findKey( m_pcWeight, modalProfile() ) : KeyEstimate{};
        int               best = m_root;
        double            bestScore = 1e9;
        for ( int c = low; c <= high; ++c )
        {
            if ( c == m_root ) continue;
            // Which steps the root may take at all (R6.2). Any is what it always did; the others
            // judge the step itself -- its size and its direction -- before anything else is
            // weighed. The ascending semitone goes out under every one of them, Any included
            // (Anti 8): it is heard as a lift, and this music has nothing to lift towards. It
            // stood inside the gate below until 12.09.2026, so Any still allowed it. In semitones,
            // which a MIDI step is only when the keys snap to the scale (F6).
            const int step = static_cast<int>( std::lround( posOf( c, p, freqOf ) - posOf( m_root, p, freqOf ) ) );
            const int a = std::abs( step ) % 12;
            if ( step > 0 && a == 1 ) continue;
            if ( p.m_rootSteps != 0 )
            {
                if ( p.m_rootSteps == 1 && a != 0 && a != 5 && a != 7 ) continue;   // fifths and fourths
                if ( p.m_rootSteps == 2 && a != 5 && a != 7 && a != 3 && a != 2 && !( step < 0 && a == 1 ) ) continue;
                if ( p.m_rootSteps == 3 && step > 0 ) continue;   // downwards only
            }
            double r = freqOf( c ) / rootFreq;
            while ( r >= 2.0 ) r *= 0.5;
            while ( r < 1.0 ) r *= 2.0;
            // The interval the dice drew, and the size of the step. As the night ripens (Home)
            // the interval matters less and less: the way home is whatever step leads there,
            // not whatever the dice had in mind -- with the target in force to the end, the
            // music came within a step of home and stayed there, six hours in eight.
            const double homing =
                p.m_home > 0.0f
                    ? static_cast<double>( p.m_home ) *
                          clampv( m_age / std::max( 60.0, static_cast<double>( p.m_homeTime ) * 60.0 ), 0.0, 1.0 )
                    : 0.0;
            double score = std::fabs( std::log2( r / target ) ) * 12.0 * ( 1.0 - homing ) +
                           std::fabs( static_cast<double>( step ) ) / 12.0;
            // A penalty, not a veto: the wander is what keeps the harmony moving at all.
            if ( keyAmount > 0.0f )
                score += 2.0 * static_cast<double>( keyAmount ) *
                         ( 1.0 - keyWeightOf( freqOf( c ), key, 1.0f, modalProfile() ) );
            // A fifth down and a fifth up are one interval to the scoring above, and they are not
            // one move: downwards the music settles, upwards it climbs.
            if ( p.m_rootDown != 0.0f ) score += ( step > 0 ? 1.5 : -1.5 ) * static_cast<double>( p.m_rootDown );
            // A root that turns a sounding note into its own leading note breaks Anti 6 the moment
            // it arrives, and nothing can be done about it afterwards: R4.7 forbids retuning what
            // already sounds. So it is decided here, where there is still a choice. Measured: two
            // or three such simultaneities an hour, all of them just after a root change.
            if ( p.m_leading > 0.0f )
                for ( const auto &s : m_slots )
                    if ( s.m_note >= 0 && icOf( s.m_note, c, p, freqOf ) == 11 )
                    {
                        score += 2.0 * static_cast<double>( p.m_leading );
                        break;
                    }
            // The seam between two planned pieces (31.12.2026): a new root under tones that go on -- each voice that
            // is consonant with it speaks for it, one that rubs or stands a tritone from it against it. The
            // references keep three quarters of their tones over a change of chord, and between two pieces listeners
            // preferred the key with the least roughness to the one that matched by name (Gebhardt et al. 2016).
            if ( m_frame.m_shape > 0 && framePieces( p ) )
            {
                if ( a == 0 ) continue;   // an octave away is the same ground
                double carried = 0.0;
                int    heard = 0;
                for ( const auto &s : m_slots )
                {
                    if ( s.m_note < 0 ) continue;
                    const int ic = icOf( s.m_note, c, p, freqOf );
                    carried += ic == 3 || ic == 4 || ic == 8 || ic == 9 ? 1.0 : ic == 0 || ic == 5 || ic == 7 ? 0.9 : ic == 2 || ic == 10 ? 0.2 : -1.0;
                    ++heard;
                }
                if ( heard > 0 ) score -= SeamPull * carried / static_cast<double>( heard );
            }
            // The way home (R6.4). It grows with the hours since the night began and with how far
            // the root has travelled, so a piece left running returns to where it started without
            // ever being told to -- and a piece switched off after ten minutes never notices.
            if ( p.m_home > 0.0f )
            {
                const double ripe =
                    clampv( m_age / std::max( 60.0, static_cast<double>( p.m_homeTime ) * 60.0 ), 0.0, 1.0 );
                const double away = std::fabs( static_cast<double>( m_root - m_homeRoot ) ) / 12.0;
                const double closer = ( std::fabs( static_cast<double>( c - m_homeRoot ) ) -
                                        std::fabs( static_cast<double>( m_root - m_homeRoot ) ) ) /
                                      12.0;
                score += static_cast<double>( p.m_home ) * ripe * ( 1.0 + away ) * closer * 3.0;
                // And the home root itself, ripe, outranks any interval the dice have in mind: the
                // pull alone brought the music CLOSER and left it a step off home at the hour's end
                // six times in eight, because home was seldom the interval that had been drawn.
                // Once home and ripe, it stays: leaving again at the fifty-fifth minute is what
                // happened next, four times in eight.
                if ( c == m_homeRoot ) score -= static_cast<double>( p.m_home ) * ripe * 6.0;
                // Once home and ripe, it stays -- against any step, not only a wide one: a penalty
                // that grew with the distance let a semitone slip out at the fifty-eighth minute.
                // Cubed, so that the first half of the night is not nailed to its root.
                if ( away <= 0.0 ) score += static_cast<double>( p.m_home ) * ripe * ripe * 12.0;
            }
            if ( score < bestScore )
            {
                bestScore = score;
                best = c;
            }
        }
        // A move has to be worth making -- but the threshold is on a score that Home, Key and Root
        // Down all add penalties to, and with the three of them up every candidate can stand above
        // it: measured, an hour at the rule book's own values in which the root never moved once.
        // R6.1 wants it every four to twelve minutes, so past twelve the best candidate goes
        // through whatever it scores. A conductor whose Wander and Root Move are nought never asks
        // this question at all, and the profiles that want a fixed root keep it.
        // A move has to be worth making, and past twelve minutes the best candidate goes through
        // whatever it scores (R6.1's upper bound) -- except at home and late, where that release
        // was what let the root wander off again after it had come back: one hour in eight ended a
        // step away from where the night began, having been home at minute 33.
        {
            const double ripeNow =
                p.m_home > 0.0f
                    ? clampv( m_age / std::max( 60.0, static_cast<double>( p.m_homeTime ) * 60.0 ), 0.0, 1.0 )
                    : 0.0;
            const bool restingAtHome = p.m_home > 0.0f && m_root == m_homeRoot && ripeNow > 0.55;
            const bool pieceEnds = framePieces( p ) && m_frame.m_pieceDue;   // asks as the twelve-minute bound does
            if ( ( bestScore >= 3.5 && ( ( m_rootAge < 3.0 * p.m_rootEvery && !pieceEnds ) || restingAtHome ) ) ||
                 best == m_root )
                return;
        }
        moveRoot( best, p );
    }

    /**
     * @brief The changeover (R6.3). Without Pivot the root simply moves, as it always did. With it the new root is
     *        announced rather than declared: a tone belonging to both is started at once, the root itself follows
     *        halfway through the window, and the voice on the old root is let go only at the end of it.
     * @param[in] to  the new root, MIDI
     * @param[in] p   the knobs: Pivot, Degree Swap
     */
    void moveRoot( int to, const BrainParams &p )
    {
        ++m_rootMoves;
        if ( p.m_pivot > 0.0f )
        {
            m_pivotTo = to;
            m_pivotOld = m_root;
            m_pivotLeft = static_cast<double>( p.m_pivot );
            m_pivotAnnounced = false;
            m_pivotTone = -1;
            return;
        }
        setRoot( to, p );
    }

    /**
     * @brief Take the new root, and with it what the change is allowed to carry: a single exchanged degree
     * of the supply, so the mode wanders instead of being swapped (R4.1).
     *
     * The root's age starts over. With Degree Swap the dice may turn a major third or sixth into
     * the minor one or back (m_degreeBias), which ruleWeight() applies from then on. One draw from
     * the stream when Degree Swap is up, two when it strikes.
     * @param[in] note  the new root, MIDI (a candidate wanderRoot() chose, or the destination of a changeover)
     * @param[in] p     the knobs: Degree Swap
     */
    void setRoot( int note, const BrainParams &p )
    {
        m_root = note;
        m_rootAge = 0.0;
        if ( p.m_degreeSwap > 0.0f && m_rng.uniform() < p.m_degreeSwap )
        {
            const bool sixth = m_rng.uniform() < 0.5f;
            const int  lo = sixth ? 8 : 3, hi = sixth ? 9 : 4;   // minor/major sixth, minor/major third
            const bool toMajor = m_degreeBias[lo] >= m_degreeBias[hi];
            m_degreeBias[lo] = toMajor ? 0.25f : 1.6f;
            m_degreeBias[hi] = toMajor ? 1.6f : 0.25f;
        }
    }

    /**
     * @brief What a chord is, for the purpose of not hearing it twice: the pitch classes that sound,
     * together with the octave the bottom of it sits in.
     *
     * Two voicings of the same set in the same
     * register are the same chord; the same set an octave apart is not. `extra` is added if given. For a candidate (`forNew`) a voice that is on its way out -- exchanged, and
     * sounding out its overlap, which in Free mode is a negative `remaining` -- is left out: it
     * will not be in the constellation the candidate makes. Counted in, the memory judged a
     * four-note chord that lasted ten seconds and never the three-note one that followed, and a
     * voice could go A, B, A, B between two notes for an hour (Glacier Bloom, measured).
     * @param[in] extra   a MIDI note to count in as if it sounded (the candidate), or -1
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @param[in] forNew  true for the constellation a candidate would make, which leaves out the voices on their way
     *                    out; false for the one sounding now, which counts them in
     * @return bits 0 .. 11 the pitch classes, bits 12 and up the octave (MIDI / 12) of the lowest note
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    uint32_t chordKey( int extra, FreqFnT &&freqOf, bool forNew = false ) const
    {
        uint32_t mask = 0;
        int      lowest = 127;
        for ( const auto &s : m_slots )
        {
            if ( s.m_note < 0 || ( forNew && s.m_remaining < 0.0 ) ) continue;
            mask |= 1u << pitchClassOf( freqOf( s.m_note ) );
            lowest = std::min( lowest, s.m_note );
        }
        // Chords mode's exchanged voices, sounding out their overlap: in the constellation heard
        // now, not in the one a candidate will leave behind.
        if ( !forNew )
        {
            for ( const auto &l : m_leaving )
                if ( l.m_note >= 0 )
                {
                    mask |= 1u << pitchClassOf( freqOf( l.m_note ) );
                    lowest = std::min( lowest, l.m_note );
                }
            if ( m_extraHeard >= 0 )
            {
                mask |= 1u << pitchClassOf( freqOf( m_extraHeard ) );
                lowest = std::min( lowest, m_extraHeard );
            }
        }
        if ( extra >= 0 )
        {
            mask |= 1u << pitchClassOf( freqOf( extra ) );
            lowest = std::min( lowest, extra );
        }
        return mask | ( static_cast<uint32_t>( clampv( lowest, 0, 127 ) / 12 ) << 12 );
    }
    /**
     * @brief Whether a constellation was stamped in the memory within the last Memory minutes.
     * @param[in] k  a chordKey()
     * @param[in] p  the knobs: Memory, in minutes
     * @return true when an entry with that key is younger than the memory
     */
    bool heardLately( uint32_t k, const BrainParams &p ) const
    {
        const double within = static_cast<double>( p.m_memory ) * 60.0;
        for ( const auto &m : m_memo )
            if ( m.m_key == k && m_now - m.m_at < within ) return true;
        return false;
    }
    /**
     * @brief Whether adding `c` would rebuild a constellation heard within the memory.
     *
     * A note that adds no
     * pitch class and lowers nothing -- an octave or a unison of what sounds -- makes no new
     * constellation, it thickens the one there is, and R6.6 is about constellations; asked of it,
     * the memory forbade every doubling, and the octave the rule book's table has at 0.18 came out
     * at 0.06.
     *
     * Reports its verdict to the trace hook when one is set.
     * @param[in] c       the candidate MIDI note
     * @param[in] p       the knobs: Memory; at 0 nothing is ever heard lately
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return true to strike the candidate out
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    bool constellationHeard( int c, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        if ( p.m_memory <= 0.0f ) return false;
        // Under the frame a chord comes back on purpose -- the pendulum, the way home (25.11.2026).
        if ( m_frame.m_on && p.m_frame >= 0.5f ) return false;
        const uint32_t k = chordKey( c, freqOf, true );
        if ( k == chordKey( -1, freqOf, true ) ) return false;
        // Both the constellation the candidate makes and the one it makes for the ten seconds
        // an exchanged voice is still sounding: the listener hears that one too.
        const uint32_t during = chordKey( c, freqOf, false );
        const bool     heard = heardLately( k, p ) || ( during != k && heardLately( during, p ) );
        if ( M_Trace ) M_Trace( heard ? "veto" : "pass", c, k );
        return heard;
    }
    /**
     * @brief Stamps a constellation in the memory as sounding now.
     *
     * A constellation is remembered from the last moment it sounded, not from the moment it was
     * made: stamped when it is created and again whenever a note leaves it, so the ten minutes of
     * R6.6 run from its end. Stamped at creation only, a chord that had lasted eleven minutes
     * could come straight back.
     *
     * An entry already there is re-stamped in place; a new one takes the oldest place of the ring.
     * @param[in] k  a chordKey()
     */
    void rememberChord( uint32_t k )
    {
        if ( M_Trace ) M_Trace( "stamp", -1, k );
        for ( auto &m : m_memo )
            if ( m.m_key == k )
            {
                m.m_at = m_now;
                return;
            }
        m_memo[m_memoHead] = Memo{ k, m_now };
        m_memoHead = ( m_memoHead + 1 ) % MemoSize;
    }

public:
    /**
     * @brief A hook for the audit tool: every stamp of the memory and every verdict it gives, so that a
     * constellation that comes back can be traced to the check that let it.
     *
     * Off unless set.
     *
     * Tools/render/brain_audit.cpp sets it. `what` is "stamp" (rememberChord), "veto" or "pass"
     * (constellationHeard); `note` is the candidate, or -1 for a stamp; `key` is the chordKey().
     * One pointer for every conductor in the process.
     */
    static inline void ( *M_Trace )( const char *what, int note, uint32_t key ) = nullptr;
    /**
     * @brief A hook for the audit tool: why a note ended, given just before its NoteOff is emitted (20.11.2026, plan
     *        F1, the notes that end before their attack has swelled in).
     *
     * Off unless set; nothing in the instrument sets it, and the reasons are kept whether or not it is, a pointer
     * written where a note's end is decided, so the conductor plays the same either way. `why` names the path that
     * decided the end: "hold" (its hold ran out), "hold_layers" (a hold that Layers shortened for its role), "silence"
     * (a planned silence), "changeover" (the end of a changeover asked it to go; "changeover_pivot" when it was the
     * changeover's own pivot tone), "retire" and "retire_harmonic" (the
     * room was full: the voice ending soonest, or the one whose leaving helps the chord most), "density" (Density
     * came down), "exchange" (Chords: the oldest voice exchanged), "exchange_smooth" (Smooth chose it), "shed" (Chords:
     * above the density), "steprub" and "cutrub" (its Overlap cut to two seconds beside a note a minor second or
     * ninth away, at its exchange or later), "off" (the conductor switched off, or a crossfade's adopt()). `age` is
     * the seconds it had sounded when the voice left its slot (Chords; -1 in Free mode, where the hold is the clock).
     * Tools/render/brain_audit.cpp prints it under AMBIENT_BRAIN_OFFWHY. One pointer for every conductor.
     */
    static inline void ( *M_OffWhy )( int note, const char *why, double age ) = nullptr;

    /**
     * @name The ear's log (plan B1, step 1, 20.11.2026)
     *
     * Every decision the conductor takes about a note, reported with both verdicts: which candidates today's vetoes
     * struck and by which rule, and the tension of each candidate against what sounds (noteTension()), so the two can
     * be compared over the library before the vetoes are replaced by one threshold. Off unless M_Ear is set; nothing in
     * the instrument sets it. The report recomputes what it needs with the pure helpers the draws use (freeWeight(),
     * chordScore(), the vetoes themselves) and changes nothing, so a conductor plays the same with it as without, down
     * to the random stream. Tools/render/brain_audit.cpp prints it under AMBIENT_BRAIN_EAR.
     * @{ */
    static constexpr unsigned EarSounding = 1;        ///< sounding(): a voice of this conductor holds the key
    static constexpr unsigned EarResting = 2;         ///< resting(): the pitch rests after its release (Retrigger)
    static constexpr unsigned EarOtherUnison = 4;     ///< againstOther(): the other conductor's pitch, within 25 cents
    static constexpr unsigned EarOtherRub = 8;        ///< againstOther(): a semitone, major seventh or tritone to it
    static constexpr unsigned EarOwnRub = 16;         ///< rubsOwn(): a minor second or ninth from a voice that stays
    static constexpr unsigned EarOwnPitch = 32;       ///< holdsPitch(): its own pitch under another key
    static constexpr unsigned EarRules = 64;          ///< the register and interval rules veto it (ruleWeight, admissible)
    static constexpr unsigned EarHeard = 128;         ///< Chords: the constellation was heard lately
    static constexpr unsigned EarFromPitch = 256;     ///< Chords: the note replaced, or its pitch under another key
    static constexpr unsigned EarLead = 512;          ///< Chords: beyond the voice-leading allowance
    static constexpr unsigned EarPerfect = 1024;      ///< pivot: a perfect consonance to both roots (the first tier)
    static constexpr unsigned EarConsonant = 2048;    ///< pivot: a consonance to both roots (the second tier)
    /** @brief Which decision a report is about. */
    enum class EarKindE : int
    {
        FREE_DRAW = 0,
        CHOOSE,
        TRIAL,
        PIVOT,
        DEJAVU
    };
    /** @var EarKindE::FREE_DRAW
     *  @brief Free mode's weighted draw (update()); weight is the draw's weight. */
    /** @var EarKindE::CHOOSE
     *  @brief chooseNote(): Chords' exchange or fill, a Blend note; weight is the score before its noise. */
    /** @var EarKindE::TRIAL
     *  @brief chooseNote() asked by Smooth for one voice of several; the exchange made is one of them. */
    /** @var EarKindE::PIVOT
     *  @brief The pivot tone of a changeover: the first candidate in search order that fits; weight unused. */
    /** @var EarKindE::DEJAVU
     *  @brief The deja vu ring offers a past note: one candidate, taken or not. */
    /** @brief One candidate of a decision, with both verdicts. */
    struct EarCandidate
    {
        int          m_note = -1;     ///< MIDI
        double       m_hz = 0.0;      ///< as the tuning plays it
        unsigned     m_struck = 0;    ///< the Ear* bits of every rule that strikes it, each asked by itself
        double       m_weight = 0.0;  ///< its weight (Free) or score before noise (Chords) as the decision had it, 0 when struck
        double       m_would = 0.0;   ///< the same as if none of the bits EarOtherUnison .. EarOwnPitch had struck it
        double       m_own = 0.0;     ///< noteTension() against this conductor's voices that stay
        double       m_left = 0.0;    ///< against its voices on their way out (due, Overlap, the one being exchanged)
        double       m_other = 0.0;   ///< against the other conductor's notes (listenTo())
        TensionParts m_worst;         ///< the parts of the worst pair, staying voices and the other's together
        int          m_order = 0;     ///< pivot: the place in the search, from 0
        double       m_ownAt = 0.0;   ///< the staying voice m_own was measured against, Hz; 0 when none sounds
        double       m_otherAt = 0.0; ///< the other conductor's note m_other was measured against, Hz; 0 when none
    };
    /** @brief The decision a run of EarCandidate reports belongs to. */
    struct EarDecision
    {
        const ClusterBrain *m_who = nullptr;           ///< which conductor
        EarKindE            m_kind = EarKindE::FREE_DRAW;   ///< which decision
        const BrainParams  *m_params = nullptr;        ///< the knobs it was taken under
        int                 m_from = -1;               ///< the note replaced (Chords), avoided (deja vu), or -1
        int                 m_chosen = -1;             ///< what the decision chose, -1 for nothing
        double              m_best = 0.0;              ///< Chords: the winner's score with its noise
        int                 m_root = -1;               ///< the root, MIDI
        int                 m_ownCount = 0;            ///< voices that stay
        int                 m_leftCount = 0;           ///< voices on their way out
        int                 m_otherCount = 0;          ///< the other conductor's notes
        double              m_own[Slots] = {};         ///< their frequencies, Hz
        double              m_left[2 * Slots + 1] = {};   ///< Hz
        double              m_other[OtherMax] = {};    ///< Hz
    };
    /**
     * @brief The ear's log: called once with a decision and no candidate, then once per candidate of it.
     *
     * Single-threaded tools only; one pointer for every conductor.
     */
    static inline void ( *M_Ear )( const EarDecision &d, const EarCandidate *c ) = nullptr;
    /**
     * @brief The ear's log of stepRubs(): every time a new note and the voice it follows are compared, the verdict and
     *        the tension of the pair (Free mode asks once per tick while the voice waits; a reader keeps the first).
     */
    static inline void ( *M_EarStep )( const ClusterBrain *who, int arriving, int leaving, bool rubs,
                                       const TensionParts &t ) = nullptr;
    /** @} */

private:
    /**
     * @brief Tells M_OffWhy why a note ends, when it is set.
     * @param[in] note  the MIDI note whose NoteOff follows
     * @param[in] why   the path that decided it (see M_OffWhy)
     * @param[in] age   seconds it had sounded when it left its slot, or -1
     */
    static void traceOff( int note, const char *why, double age )
    {
        if ( M_OffWhy ) M_OffWhy( note, why, age );
    }

    /**
     * @name The ear's log, the reporting side (see M_Ear)
     * @{ */
    /**
     * @brief Fills a decision's header: who, the knobs, the root and the three sets of what sounds.
     * @param[out] d       the decision
     * @param[in]  kind    which decision
     * @param[in]  p       the knobs
     * @param[in]  freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void earHeader( EarDecision &d, EarKindE kind, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        d.m_who = this;
        d.m_kind = kind;
        d.m_params = &p;
        d.m_root = m_root;
        for ( const auto &s : m_slots )
        {
            if ( s.m_note < 0 ) continue;
            if ( s.m_remaining >= 0.0 )
                d.m_own[d.m_ownCount++] = freqOf( s.m_note );   // the set rubsOwn() reads
            else
                d.m_left[d.m_leftCount++] = freqOf( s.m_note );   // Free: due, on its way out
        }
        for ( const auto &l : m_leaving )
            if ( l.m_note >= 0 ) d.m_left[d.m_leftCount++] = freqOf( l.m_note );
        if ( m_extraHeard >= 0 ) d.m_left[d.m_leftCount++] = freqOf( m_extraHeard );
        for ( int k = 0; k < m_otherCount; ++k ) d.m_other[d.m_otherCount++] = m_otherHz[k];
    }
    /**
     * @brief The candidate's verdicts under the vetoes that every decision shares, and its tensions.
     * @param[out] e       the candidate; m_note set by the caller
     * @param[in]  d       its decision, header filled
     * @param[in]  p       the knobs
     * @param[in]  freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void earJudge( EarCandidate &e, const EarDecision &d, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        const int c = e.m_note;
        e.m_hz = freqOf( c );
        if ( sounding( c ) ) e.m_struck |= EarSounding;
        if ( resting( c, p, freqOf ) ) e.m_struck |= EarResting;
        bool unison = false;
        for ( int k = 0; k < m_otherCount; ++k )
            if ( std::fabs( 1200.0 * std::log2( e.m_hz / m_otherHz[k] ) ) < 25.0 ) unison = true;
        if ( unison ) e.m_struck |= EarOtherUnison;
        if ( !unison && againstOther( e.m_hz, p ) ) e.m_struck |= EarOtherRub;
        if ( rubsOwn( e.m_hz, p, freqOf ) ) e.m_struck |= EarOwnRub;
        if ( holdsPitch( e.m_hz, freqOf ) ) e.m_struck |= EarOwnPitch;
        const BrainSpectrum pure;
        const BrainSpectrum &sp = p.m_spectrum != nullptr ? *p.m_spectrum : pure;
        TensionParts         a, b;
        // noteTension() by hand, to know which note the worst pair is with
        auto worstOf = [&]( const double *set, int n, TensionParts &parts, double &at )
        {
            double best = 0.0;
            parts = TensionParts{};
            at = 0.0;
            for ( int k = 0; k < n; ++k )
            {
                TensionParts tp;
                const double t = pairTension( e.m_hz, set[k], sp, &tp );
                if ( at == 0.0 || t > best )
                {
                    best = t;
                    parts = tp;
                    at = set[k];
                }
            }
            return best;
        };
        e.m_own = worstOf( d.m_own, d.m_ownCount, a, e.m_ownAt );
        e.m_left = noteTension( e.m_hz, d.m_left, d.m_leftCount, sp );
        e.m_other = worstOf( d.m_other, d.m_otherCount, b, e.m_otherAt );
        e.m_worst = e.m_other > e.m_own ? b : a;
    }
    /**
     * @brief Reports Free mode's draw (M_Ear): every key of the register with its verdicts and weights.
     * @param[in] chosen        the draw's note before the deja vu ring, -1 when it found none
     * @param[in] rootSounding  as the draw had it
     * @param[in] mid           the middle of the register, MIDI
     * @param[in] half          half its width
     * @param[in] lean          the homeostat's lean
     * @param[in] key           the key found, or none
     * @param[in] low           bottom of the register, MIDI
     * @param[in] high          top of the register, MIDI
     * @param[in] p             the knobs
     * @param[in] freqOf        frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void earFree( int chosen, bool rootSounding, double mid, double half, float lean, const KeyEstimate &key, int low,
                  int high, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        EarDecision d;
        earHeader( d, EarKindE::FREE_DRAW, p, freqOf );
        d.m_chosen = chosen;
        M_Ear( d, nullptr );
        const double rootFreq = freqOf( m_root );
        for ( int c = low; c <= high && c < 128; ++c )
        {
            EarCandidate e;
            e.m_note = c;
            earJudge( e, d, p, freqOf );
            const float w = freeWeight( c, e.m_hz, rootFreq, rootSounding, mid, half, lean, key, low, high, p, freqOf );
            if ( w < 0.0f ) e.m_struck |= EarRules;
            e.m_would = w > 0.0f ? static_cast<double>( w ) : 0.0;
            e.m_weight = ( e.m_struck & ( EarSounding | EarResting | EarOtherUnison | EarOtherRub | EarOwnRub | EarOwnPitch |
                                          EarRules ) ) == 0
                             ? e.m_would
                             : 0.0;
            M_Ear( d, &e );
        }
    }
    /**
     * @brief Reports a chooseNote() (M_Ear): every key of the register with its verdicts and scores before noise.
     * @param[in] from    the note being replaced, or -1
     * @param[in] best    the winner, or -1
     * @param[in] score   the winner's score with its noise
     * @param[in] trial   asked by Smooth for one voice of several
     * @param[in] low     bottom of the register, MIDI
     * @param[in] high    top of the register, MIDI
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void earChoose( int from, int best, double score, bool trial, int low, int high, const BrainParams &p,
                    FreqFnT &&freqOf ) const
    {
        EarDecision d;
        earHeader( d, trial ? EarKindE::TRIAL : EarKindE::CHOOSE, p, freqOf );
        d.m_from = from;
        d.m_chosen = best;
        d.m_best = best >= 0 ? score : 0.0;
        M_Ear( d, nullptr );
        const double      rootFreq = freqOf( m_root );
        const KeyEstimate key = p.m_key > 0.0f ? findKey( m_pcWeight, modalProfile() ) : KeyEstimate{};
        const float       lead = std::max( p.m_voiceLead, 0.5f );
        const float       lean = leanOf( p );
        bool              rootSounding = false;
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 && pitchClassEqual( freqOf( s.m_note ), rootFreq ) ) rootSounding = true;
        for ( int c = low; c <= high && c < 128; ++c )
        {
            EarCandidate e;
            e.m_note = c;
            earJudge( e, d, p, freqOf );
            if ( from >= 0 && ( c == from || std::fabs( 1200.0 * std::log2( e.m_hz / freqOf( from ) ) ) < 25.0 ) )
                e.m_struck |= EarFromPitch;
            if ( constellationHeard( c, p, freqOf ) ) e.m_struck |= EarHeard;
            const float rule = ruleWeight( c, low, high, rootSounding, p, freqOf );
            if ( rule <= 0.0f || tailForbids( freqOf( c ), p ) )
                e.m_struck |= EarRules;
            else
            {
                const double sc = chordScore( c, e.m_hz, from, rootFreq, key, lead, lean, rule, p, freqOf );
                if ( sc < 0.0 ) e.m_struck |= EarLead;
                e.m_would = sc > 0.0 ? sc : 0.0;
            }
            e.m_weight = ( e.m_struck & ( EarSounding | EarResting | EarOtherUnison | EarOtherRub | EarOwnRub | EarOwnPitch |
                                          EarRules | EarHeard | EarFromPitch | EarLead ) ) == 0
                             ? e.m_would
                             : 0.0;
            M_Ear( d, &e );
        }
    }
    /**
     * @brief Reports the pivot tone's search (M_Ear): every key of the register in search order, with the tiers it fits.
     * @param[in] from    where the search began, MIDI
     * @param[in] lo      bottom of the register, MIDI
     * @param[in] hi      top of the register, MIDI
     * @param[in] found   the pivot tone found, or -1
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void earPivot( int from, int lo, int hi, int found, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        EarDecision d;
        earHeader( d, EarKindE::PIVOT, p, freqOf );
        d.m_chosen = found;
        M_Ear( d, nullptr );
        const int span = std::max( 1, hi - lo + 1 );
        for ( int i = 0; i < span; ++i )
        {
            const int c = lo + ( ( from - lo + i ) % span );
            if ( c < 0 || c > 127 ) continue;
            EarCandidate e;
            e.m_note = c;
            e.m_order = i;
            earJudge( e, d, p, freqOf );
            const int a = icOf( c, m_pivotOld, p, freqOf ), b = icOf( c, m_pivotTo, p, freqOf );
            if ( perfectTo( a ) && perfectTo( b ) ) e.m_struck |= EarPerfect;
            if ( consonantTo( a ) && consonantTo( b ) ) e.m_struck |= EarConsonant;
            if ( !admissible( c, lo, hi, p, freqOf, true ) ) e.m_struck |= EarRules;
            M_Ear( d, &e );
        }
    }
    /**
     * @brief Reports the deja vu ring's offer (M_Ear): one candidate, the past note, taken or not.
     * @param[in] old     the note the ring offered, MIDI
     * @param[in] avoid   the note being replaced, or -1
     * @param[in] out     what the ring returns: old when taken
     * @param[in] low     one end of the register
     * @param[in] high    the other end
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void earDejavu( int old, int avoid, int out, int low, int high, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        EarDecision d;
        earHeader( d, EarKindE::DEJAVU, p, freqOf );
        d.m_from = avoid;
        d.m_chosen = out;
        M_Ear( d, nullptr );
        EarCandidate e;
        e.m_note = old;
        earJudge( e, d, p, freqOf );
        if ( avoid >= 0 && ( old == avoid || std::fabs( 1200.0 * std::log2( e.m_hz / freqOf( avoid ) ) ) < 25.0 ) )
            e.m_struck |= EarFromPitch;
        if ( !admissible( old, low, high, p, freqOf ) ) e.m_struck |= EarRules;
        M_Ear( d, &e );
    }
    /**
     * @brief Reports stepRubs()'s verdict (M_EarStep) with the tension of the pair.
     * @param[in] arriving  the new note, MIDI
     * @param[in] leaving   the voice it follows, MIDI
     * @param[in] rubs      stepRubs()'s verdict
     * @param[in] p         the knobs
     * @param[in] freqOf    frequency of a MIDI note in the engine's current scale
     * @tparam FreqFnT  callable `double(int note)`
     */
    template <class FreqFnT>
    void earStep( int arriving, int leaving, bool rubs, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        const BrainSpectrum  pure;
        const BrainSpectrum &sp = p.m_spectrum != nullptr ? *p.m_spectrum : pure;
        TensionParts         t;
        pairTension( freqOf( arriving ), freqOf( leaving ), sp, &t );
        M_EarStep( this, arriving, leaving, rubs, t );
    }
    /** @} */
    /**
     * @brief How long until the next event.
     *
     * The conductor's own rate, unless the cluster is being
     * filled on request (see requestFill), in which case it is short enough to arrive as music.
     * @param[in] p  the knobs: Event Rate, Rate Breath
     * @return the mean gap in seconds the next wait is drawn against: 0.35 while filling, else the rate (at least half
     *         a second) swung by the breath
     */
    double tickSeconds( const BrainParams &p ) const
    {
        // Density is read as a CEILING here, not as a target: the cluster grows by one note an
        // event and loses notes to their own Hold, so the number that sounds settles at
        // Hold / Event Rate. Measured over the 7514 presets with a conductor that equilibrium
        // is a median of 2.8 voices against a median Density of 4, and 4529 of them -- sixty
        // per cent -- can never reach the number they ask for. Filling faster while short was
        // tried and does work, but it costs Even most of its effect (0.664 -> 0.768 became
        // 0.685 -> 0.694): with the chord always full, notes are only ever chosen at an
        // exchange, and that is where Even has least to decide. Left as it is until the two
        // can be had together.
        if ( m_filling && !m_topUp ) return 0.35;
        // The mean gap breathes. A constant mean is the one thing a Poisson clock cannot hide: the
        // density is then the same at minute three and at minute fifty, and the piece has no
        // shape. At 1 the mean swings between half and double over its period, which for the
        // library's rates is a slow tide rather than a change of tempo.
        double mean = std::max( 0.5, static_cast<double>( p.m_rateSeconds ) );
        if ( p.m_rateBreath > 0.0f ) mean *= std::pow( 2.0, static_cast<double>( p.m_rateBreath * m_breathValue ) );
        mean *= formPace( p ) / paceOf( p );
        // A top-up is never slower than the clock itself (29.11.2026, afternoon): at Rich's pace -- a decision every
        // two seconds -- TopUpSeconds had made the cold start and every fill twice as slow as the conductor plays.
        return m_filling ? std::min( TopUpSeconds, mean ) : mean;
    }

    /**
     * @name The Hawkes clock
     *
     * The Hawkes clock. Time runs faster for the timer while the excitation is up: an
     * inhomogeneous Poisson process is a homogeneous one in rescaled time, so the gap is drawn
     * exactly as before and only consumed faster. The excitation decays with a time constant of
     * half the mean gap, and each event adds enough that at full Cascade one event breeds 0.65
     * further ones on average (kick = branching * mean / tau = 0.65 * 2). Short-circuited at
     * zero and at rest, so a conductor without Cascade subtracts dt as it always did.
     * @{ */
    /**
     * @brief Runs the timer down by `dt`, faster while the excitation is up, and lets the excitation decay.
     * @param[in] dt    seconds since the last tick
     * @param[in] p     the knobs: Cascade
     * @param[in] mean  the mean gap in seconds, whose half is the excitation's time constant
     */
    void advanceTimer( double dt, const BrainParams &p, double mean )
    {
        if ( p.m_cascade > 0.0f || m_excite > 0.0 )
        {
            m_excite *= std::exp( -dt / ( 0.5 * mean ) );
            if ( m_excite < 1.0e-4 ) m_excite = 0.0;
            m_timer -= dt * ( 1.0 + m_excite );
        }
        else
            m_timer -= dt;
    }
    /**
     * @brief An event happened: lifts the excitation by 1.3 times Cascade, the jump that gives the branching ratio of
     *        0.65 at full.
     * @param[in] p  the knobs: Cascade; nothing happens at 0
     */
    void kick( const BrainParams &p )
    {
        if ( p.m_cascade > 0.0f ) m_excite += 1.3 * static_cast<double>( p.m_cascade );
    }
    /** @} */

    /**
     * @brief The interval histogram the homeostat reads: which of the twelve interval classes the
     * last choice made against the one before it.
     *
     * It fades by 0.92 per event, so it remembers
     * the last dozen or so.
     *
     * Called with every note the conductor chooses or inherits; the first note after reset()
     * only sets the reference.
     * @param[in] note  the MIDI note just chosen
     */
    void remember( int note )
    {
        if ( m_lastNote >= 0 )
        {
            for ( float &w : m_ic ) w *= 0.92f;
            m_ic[( ( note - m_lastNote ) % 12 + 12 ) % 12] += 1.0f;
        }
        m_lastNote = note;
    }
    /**
     * @brief Where the homeostat leans: + when the music is more predictable than Surprise asks for, - when it is less, scaled by Homeostat.
     *
     * Needs a few events of history to say anything.
     * @param[in] p  the knobs: Surprise, Homeostat
     * @return -1 .. 1 times Homeostat; 0 with Homeostat off or fewer than three events of history
     */
    float leanOf( const BrainParams &p ) const
    {
        if ( p.m_homeostat <= 0.0f ) return 0.0f;
        float total = 0.0f;
        for ( float w : m_ic ) total += w;
        if ( total < 3.0f ) return 0.0f;
        const double h = entropyBits() / std::log2( 12.0 );
        return clampv( static_cast<float>( ( p.m_surprise - h ) * 2.0 ), -1.0f, 1.0f ) * p.m_homeostat;
    }

    /**
     * @brief Whether a note may sound at all under the rules that every draw applies: in range, not
     * resting after its release (R7.4), not rebuilding a constellation heard lately (R6.6), and
     * not vetoed by the register and interval rules.
     *
     * For the paths that do not draw -- the ring
     * of Deja Vu offers a PAST note, and until this was asked of it the offer went past every
     * rule: a second in the bass, a leading note under a sounding root, a pitch inside its rest.
     * @param[in] c        the note offered, MIDI
     * @param[in] low      one end of the register, MIDI (either order)
     * @param[in] high     the other end
     * @param[in] p        the knobs
     * @param[in] freqOf   frequency of a MIDI note in the engine's current scale
     * @param[in] pivotal  true for the pivot tone of a changeover, which may be the leading note
     * @return true when the note may be started
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    bool admissible( int c, int low, int high, const BrainParams &p, FreqFnT &&freqOf, bool pivotal = false ) const
    {
        if ( c < std::min( low, high ) || c > std::max( low, high ) || c < 0 || c > 127 ) return false;
        if ( resting( c, p, freqOf ) ) return false;
        if ( constellationHeard( c, p, freqOf ) ) return false;
        if ( tailForbids( freqOf( c ), p ) ) return false;
        // Whether the root sounds, as the draws ask it: by the pitch class the tuning plays, not by key (20.11.2026).
        bool         rootSounding = false;
        const double rootFreq = freqOf( m_root );
        for ( const auto &s : m_slots )
            if ( s.m_note >= 0 && pitchClassEqual( freqOf( s.m_note ), rootFreq ) ) rootSounding = true;
        return ruleWeight( c, std::min( low, high ), std::max( low, high ), rootSounding, p, freqOf, pivotal ) > 0.0f;
    }

    /**
     * @brief The deja-vu ring.
     *
     * Moves one place per choice; offers what it holds with probability
     * Deja Vu, and keeps it when it was taken. Nothing is drawn at zero.
     *
     * Every path that chooses a note passes its choice through here last. The ring is Loop places
     * long (at most Ring); the offered note must be free, admissible and not the one being
     * replaced, else the fresh note plays and is written into the ring in its stead. One draw from
     * the stream when Deja Vu is up.
     * @param[in] fresh   the note the draw chose, MIDI, or -1 (returned unchanged)
     * @param[in] p       the knobs: Deja Vu and Loop
     * @param[in] avoid   Chords: the note being replaced, which the ring may not offer back, nor any key the tuning
     *                    plays within 25 cents of it; -1 in Free mode
     * @param[in] low     one end of the register, for admissible()
     * @param[in] high    the other end
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return the note to play: the ring's when it was offered and allowed, else `fresh`
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    int viaDejaVu( int fresh, const BrainParams &p, int avoid, int low, int high, FreqFnT &&freqOf )
    {
        if ( p.m_dejavu <= 0.0f || fresh < 0 ) return fresh;
        const int len = clampv( p.m_loop, 1, Ring );
        m_ringPos = ( m_ringPos + 1 ) % len;
        int out = fresh;
        if ( m_ring[m_ringPos] >= 0 && m_rng.uniform() < p.m_dejavu )
        {
            const int old = m_ring[m_ringPos];
            const bool again =   // the pitch of the note being replaced, under another key
                avoid >= 0 && std::fabs( 1200.0 * std::log2( freqOf( old ) / freqOf( avoid ) ) ) < 25.0;
            if ( old != avoid && !again && !sounding( old ) && !holdsPitch( freqOf( old ), freqOf ) &&
                 admissible( old, low, high, p, freqOf ) &&
                 !againstOther( freqOf( old ), p ) && !rubsOwn( freqOf( old ), p, freqOf ) )
                out = old;
            if ( M_Ear ) earDejavu( old, avoid, out, low, high, p, freqOf );   // B1 log
        }
        m_ring[m_ringPos] = out;
        return out;
    }

    // ---- the harmonic frame (25.11.2026)
    static constexpr int LoopMost = 6;   ///< a loop's chords at the most: a figure's; the frame's own have four

    /**
     * @brief The harmonic frame: the chord the conductor keeps to, and how it moves on (25.11.2026).
     *
     * Rene, 25.11.2026: the chords the conductors make, and the slow way from one to the next, do not fit. Measured on
     * Steel Span, every note had been weighed on its own against the root, so the cluster held no chord at all: the
     * second conductor, a fifth up, laid the second degree under the root for two minutes. The frame is what ambient
     * practice asks of harmony instead (Rene's notes of 25.11.2026; Persichetti, Twentieth-Century Harmony, on pedal
     * points and modal chords; Tymoczko, A Geometry of Music, on moving as few voices as little as possible; the
     * Neo-Riemannian moves, one tone a step):
     *   - a pedal (Rene's rule of thumb for the bass): under 100 Hz the centre -- the leading conductor's root --
     *     alone, one voice; to 200 Hz the centre and its fifth or octave, two voices; the thirds, sevenths and
     *     ninths from 200 Hz, where they give warmth instead of mud;
     *   - one chord at a time on the scale's own degrees, of the kinds that float: sus2, sus4, add9, minor add9,
     *     major and minor sevenths and ninths, 6/9, quartal stacks, stacked fifths, a bare fifth -- never a dominant
     *     seventh, at most five pitch classes with the pedal;
     *   - the chord stands four to eight units of time, the unit a third of the event rate, so the lengths are
     *     uneven; then one or two of its tones move by one or two semitones; it comes home to the centre's own degree
     *     now and then, and three centres in ten swing between two chords;
     *   - the change is additive: the tones that left the chord go one at a time, a few seconds apart, and the new
     *     ones come in on the conductor's own clock, so one chord dissolves into the next.
     * The scale above the centre chooses the kinds: a major third without the minor one is bright (add9, maj7, 6/9,
     * maj7#11), a minor third with a minor second or a minor sixth and no major sixth is dark (minor add9, m(b6), the
     * fifth with a minor ninth, which only a dark scale may lay over the pedal). A scale that does not repeat at the
     * octave, or whose keys walk it degree by degree, has no frame; neither has Frame at 0. The second conductor keeps
     * to the first one's frame (followFrame()). The frame draws from a stream of its own.
     */
    struct Frame
    {
        bool        m_on = false;          ///< a frame is in force
        int         m_centre = -1;         ///< the tonal centre, MIDI: the leading conductor's root
        const void *m_scaleOf = nullptr;   ///< the scale it was read from (BrainParams::m_scale), to notice a new one
        int         m_scaleSerial = 0;     ///< and BrainParams::m_scaleSerial then: the same scale object, other tones in it
        uint16_t    m_scale = 0;           ///< the scale's pitch classes above the centre, bit k for k semitones
        float       m_dev[12] = {};        ///< each pitch class's distance from equal temperament, cents (7/4: -31)
        uint16_t    m_chord = 0;           ///< the chord in force above the centre, the pedal (bit 0) included
        uint16_t    m_prev[3] = {};        ///< the chords before it, the last first
        double      m_left = 0.0;          ///< seconds the chord still stands
        int         m_serial = 0;          ///< counts the chords, so that a follower notices a change
        int         m_away = 0;            ///< chords since the last one on the centre's own degree
        int         m_mood = 0;            ///< -1 dark, 0 neither, 1 bright: the scale above the centre
        bool        m_pendulum = false;    ///< this centre swings between two chords (unused since the pieces)
        int         m_grade = 2;           ///< the piece's way of moving (27.11.2026): PieceStill .. PieceLoop
        double      m_pieceLeft = 0.0;     ///< seconds the piece still has
        double      m_pieceLen = 0.0;      ///< seconds it was drawn to last (piecePhase())
        int         m_pieces = 0;          ///< pieces begun since reset() (pieceCount())
        int         m_sections = 0;        ///< sections begun in the piece in force (M34, sectionCount())
        double      m_secLeft = 0.0;       ///< seconds the section in force still has
        bool        m_pieceDue = false;    ///< the piece is over: the root is asked to move
        double      m_dueFor = 0.0;        ///< seconds it has been over
        uint16_t    m_loop[LoopMost] = {};       ///< a pendulum's or a loop's chords as they were first drawn
        int         m_loopRoot[LoopMost] = {};   ///< their roots, semitones above the centre
        int         m_loopLen = 0;         ///< how many (2 a pendulum, 3 or 4 a loop)
        int         m_loopFill = 0;        ///< how many are drawn yet
        int         m_loopPos = 0;         ///< the next to play once all are drawn
        uint16_t    m_colour = 0;          ///< a tone allowed beside the chord: a dark piece's minor ninth over the pedal
        bool        m_bassWalks = false;   ///< this piece's bass goes with its chords' roots (BrainParams::m_bassMove)
        float       m_thirds = 0.0f;       ///< the Thirds knob, for the chords' kinds (frameChordWeight())
        int         m_root = 0;            ///< the chord in force's root, semitones above the centre (26.11.2026)
        uint16_t    m_avail = 0;           ///< every pitch class the tuning has over the centre, before a mode is drawn
        uint16_t    m_mode = 0;            ///< the mode in force outside the figures (m_scale is the figure's in one)
        double      m_centreHz = 0.0;      ///< the centre as the tuning plays it
        int         m_figure = 0;          ///< the piece's figure, 1 .. Figures (30.12.2026); 0: an ordinary piece
        bool        m_strict = false;      ///< a figure's chord is in force: its tones alone sound, no mode beside them
        int         m_bass = 0;            ///< the bass under a figure's chord, semitones above the centre
        uint16_t    m_high = 0;            ///< the tones of it that sound only from m_highFrom up, and softly
        double      m_highFrom = 0.0;      ///< Hz: an octave and a half over the fifth under 200 Hz
        uint16_t    m_heard = 0;           ///< the tones of a figure's chord that have sounded since it came in
        double      m_waited = 0.0;        ///< seconds a figure's chord has stood over its time for the rest of them
        // ---- the piece's plan (31.12.2026), drawn before its first note
        int    m_shape = 0;                ///< PieceShapeE; 0: the one arch of before
        float  m_peak = 0.0f;              ///< where an arch stands highest, 0 .. 1 of the piece
        int    m_light = 0;                ///< the way its brightness goes (lightCurve()), of its own
        int    m_low = 0;                  ///< and the way its bass swells and recedes, neither the light's nor the height's
        int    m_width = 0;                ///< and its width, neither the light's nor the bass's
        float  m_awayFrom[2] = {};         ///< the second conductor rests from here ..
        float  m_awayTo[2] = {};           ///< .. to here, 0 .. 1 of the piece; equal: no such rest
        float  m_bassFrom = 0.0f;          ///< the bass under FrameSubHz rests from here ..
        float  m_bassTo = 0.0f;            ///< .. to here; equal: it does not
        bool   m_bassAway = false;         ///< it rests now
        bool   m_nearOn = true;            ///< an episode of the foreground is on
        double m_nearLeft = 0.0;           ///< seconds until that changes
        bool   m_recalled = false;         ///< its chords are an earlier piece's
    };
    /** @brief How far a tone may sound from another preset's and still be the same one, cents (takeThread). */
    static constexpr double ThreadCents = 15.0;

public:
    /** @brief A conductor's harmony as another one can take it up (thread, takeThread). */
    struct Thread
    {
        bool   m_valid = false;   ///< a frame is in force there
        double m_rootHz = 0.0;    ///< its root as it sounds
        double m_rootAge = 0.0;   ///< seconds since that root last moved
        Frame  m_frame;           ///< the mode, the chord, the piece and their clocks
    };

private:
    /** @brief One kind of chord the frame may use: its tones above its own root, and how welcome it is per mood. */
    struct FrameKind
    {
        uint16_t m_bits;     ///< the tones above the chord's root, bit k for k semitones
        float    m_dark;     ///< its weight above a dark scale
        float    m_plain;    ///< above a scale that is neither
        float    m_bright;   ///< above a bright one
    };
    static constexpr int    FrameKinds = 19;       ///< the kinds frameKind() knows
    static constexpr double FrameSubHz = BassHz;   ///< under it the frame lets the centre alone sound, one voice
    /// How far an interval may stand from an equal-tempered one (30.11.2026): a harmonic seventh (31 cents flat) and a
    /// septimal minor third (33) stay, a wolf fifth (47), the eleventh harmonic (49) and the thirteenth (41) do not.
    static constexpr double DetunedCents = 40.0;
    /**
     * @brief Whether two pitches sound an interval more than DetunedCents off an equal-tempered one (30.11.2026).
     * @param[in] a  Hz
     * @param[in] b  Hz
     * @return true when they are out of tune with each other
     */
    static bool detuned( double a, double b )
    {
        if ( !( a > 0.0 ) || !( b > 0.0 ) ) return false;
        const double d = std::fabs( 1200.0 * std::log2( a / b ) );
        return std::fabs( d - 100.0 * std::round( d / 100.0 ) ) > DetunedCents;
    }
    static constexpr double FrameBassHz = 200.0;   ///< under it the centre and its fifth or octave, two voices at most
    static constexpr double StandingMinSeconds = 180.0;   ///< a still or field piece: 1 .. 2 times this long (M36)
    static constexpr double OpenAfterSeconds = 20.0;   ///< a wide register opens upward only after this long silent (M35)
    static constexpr double FrameHighHz = 523.25;  ///< C5: above it a chord tone is half as welcome an octave (M35)
    static constexpr double FrameTenorHz = 400.0;  ///< 200 .. 400 Hz: the tenor, one voice wanted there (27.11.2026)
    static constexpr double FrameSecondHz = 1046.5;   ///< C6: under it no second stands close (27.11.2026)
    static constexpr int    PieceStill = 0;       ///< a piece on one chord: only the voicing breathes
    static constexpr int    PieceField = 1;       ///< a piece on the mode's tones, coming and going one by one
    static constexpr int    PiecePendulum = 2;    ///< a piece swinging between two chords
    static constexpr int    PieceLoop = 3;        ///< a piece going round three or four chords

    /**
     * @brief The kinds of chord the frame uses: sus2, sus4, add9, minor add9, maj7, maj9, m7, m9, 6/9, 7sus4, two
     *        quartal stacks, stacked fifths, maj7#11, m(b6), the bare fifth, the fifth with a minor ninth, and on a just
     *        scale whose seventh is the harmonic one the otonal 4:5:6:7 and 4:5:6:7:9 (La Monte Young's and Partch's
     *        chord).
     * @param[in] i  0 .. FrameKinds - 1
     * @return the kind
     */
    static const FrameKind &frameKind( int i )
    {
        static const FrameKind kinds[FrameKinds] = {
            { 0x085, 0.25f, 0.3f, 0.3f },   // sus2        0 2 7 (0.7 .. 0.8 until 27.11.2026: a third of the time sus2)
            { 0x0A1, 0.4f, 0.35f, 0.3f },   // sus4        0 5 7
            { 0x095, 0.2f, 0.9f, 1.4f },   // add9        0 2 4 7
            { 0x08D, 1.4f, 1.2f, 0.4f },   // minor add9  0 2 3 7
            { 0x891, 0.3f, 0.9f, 1.3f },   // maj7        0 4 7 11
            { 0x895, 0.2f, 0.8f, 1.2f },   // maj9        0 2 4 7 11
            { 0x489, 1.1f, 1.2f, 0.7f },   // m7          0 3 7 10
            { 0x48D, 1.2f, 1.3f, 0.7f },   // m9          0 2 3 7 10
            { 0x295, 0.1f, 0.6f, 0.9f },   // 6/9         0 2 4 7 9
            { 0x4A1, 0.4f, 0.45f, 0.35f },   // 7sus4       0 5 7 10
            { 0x421, 0.4f, 0.35f, 0.2f },   // quartal     0 5 10
            { 0x429, 0.5f, 0.5f, 0.3f },   // quartal     0 3 5 10
            { 0x285, 0.2f, 0.3f, 0.3f },   // fifths      0 2 7 9 (C G D A)
            { 0x8D1, 0.0f, 0.2f, 0.7f },   // maj7#11     0 4 6 7 11
            { 0x189, 1.0f, 0.3f, 0.0f },   // m(b6)       0 3 7 8
            { 0x081, 0.35f, 0.15f, 0.1f },   // fifth       0 7
            { 0x083, 0.5f, 0.0f, 0.0f },   // fifth, b9   0 1 7
            { 0x491, 0.2f, 0.9f, 1.1f },   // 4:5:6:7     0 4 7 10, only where the seventh is the harmonic one
            { 0x495, 0.2f, 0.8f, 1.0f },   // 4:5:6:7:9   0 2 4 7 10, likewise
        };
        return kinds[clampv( i, 0, FrameKinds - 1 )];
    }
    /**
     * @brief A figure (30.12.2026): a piece written out as two to four chords that go round, one the frame's own rules
     *        would not find. Rene's two lists of that day, for deep and for mystic pieces, measured against 533 hours of
     *        the conductors' logs: the pedal, the open fifths and the one or two voices a step were there, the turns
     *        were not -- D/C is a dominant seventh to dominantIn(), A flat over C asks for a tone that comes from one
     *        that stays, and augmented, whole-tone and foreign triads had no kind. So they are named instead of the
     *        rules being loosened: within a figure its chord's tones alone sound, and the vetoes on close seconds,
     *        ninths and the bass stand as they were.
     */
    struct Figure
    {
        const char *m_name;       ///< what it is called
        int         m_kind;       ///< 1 Deep, 2 Mystic, 3 Dark, 4 Light (BrainParams::m_pieceKind)
        int         m_len;        ///< its chords, 2 .. LoopMost
        uint16_t    m_chord[LoopMost];   ///< their tones above the centre, bit k for k semitones
        int         m_root[LoopMost];    ///< their roots, semitones above the centre
        int         m_bass[LoopMost];    ///< what the bass stands on; 0 the pedal
        uint16_t    m_high[LoopMost];    ///< the tones that sound high and softly only (a triad foreign to the fifth under it)
        bool        m_seventh = false;   ///< its tone on 10 has to be the harmonic seventh, 7/4 (a tempered one asks to resolve)
    };
    /**
     * @brief A set of pitch classes written as semitones.
     * @param[in] tones  0 .. 11 each
     * @return bit k for k semitones
     */
    static constexpr uint16_t pcs( std::initializer_list<int> tones )
    {
        uint32_t m = 0;
        for ( const int t : tones ) m |= 1u << t;
        return static_cast<uint16_t>( m );
    }

public:
    static constexpr int Figures = 29;   ///< the figures figure() knows
    static constexpr int KindAuto = 5;   ///< BrainParams::m_pieceKind: by the scale's mood, not every piece

private:
    static constexpr double LongStaySeconds = 600.0;   ///< a step that stays longer than this begins with longer pieces
    static constexpr float  FigureShare = 0.45f;  ///< Auto: this share of the pieces is a figure; the rest finds its own way
    static constexpr double FigureLeast = 30.0;   ///< a figure's chord stands this long at least, seconds: it is to be heard whole
    static constexpr double FigureMost = 90.0;    ///< and this long at most by its own time
    static constexpr double FigureWait = 60.0;    ///< over that it waits this long at most, and no longer than its own time again, until all its tones have sounded
    static constexpr double FigureWhole = 12.0;   ///< and once they have it stands this long at least
    static constexpr float  HighSoft = 0.35f;     ///< the velocity of a figure's high tones against the others'
    /**
     * @brief The figures: over C, what each one plays.
     * @param[in] i  1 .. Figures
     * @return the figure
     */
    static const Figure &figure( int i )
    {
        static const Figure list[Figures] = {
            // Deep. Cmaj7 - D/C: the Lydian second degree over the pedal
            { "Lydian I-II", 1, 2, { pcs( { 0, 4, 7, 11 } ), pcs( { 0, 2, 6, 9 } ) }, { 0, 2 }, {}, {} },
            // Cm9 - F13/C: the Dorian fourth degree
            { "Dorian i-IV", 1, 2, { pcs( { 0, 2, 3, 7, 10 } ), pcs( { 0, 2, 3, 5, 9 } ) }, { 0, 5 }, {}, {} },
            // G - F - Bb - Eb over C, and the same with the minor triad on the fifth where the mode has no leading note
            { "Triads over a pedal", 1, 4,
              { pcs( { 0, 2, 7, 11 } ), pcs( { 0, 5, 9 } ), pcs( { 0, 2, 5, 10 } ), pcs( { 0, 3, 7, 10 } ) },
              { 7, 5, 10, 3 }, {}, {} },
            { "Modal triads over a pedal", 1, 4,
              { pcs( { 0, 2, 7, 10 } ), pcs( { 0, 5, 9 } ), pcs( { 0, 2, 5, 10 } ), pcs( { 0, 3, 7, 10 } ) },
              { 7, 5, 10, 3 }, {}, {} },
            // C G D A, the whole stack a minor third up and back: neither major nor minor
            { "Stacked fifths", 1, 2, { pcs( { 0, 2, 7, 9 } ), pcs( { 0, 3, 5, 10 } ) }, { 0, 3 }, {}, {} },
            // Cm(add9) - Abmaj7/C - Fm9/C: one or two tones a step
            { "Common tones", 1, 3, { pcs( { 0, 2, 3, 7 } ), pcs( { 0, 3, 7, 8 } ), pcs( { 0, 3, 5, 7, 8 } ) }, { 0, 8, 5 }, {}, {} },
            // Mystic. Cmaj7 - Cmaj7#5 - Am(maj7)/C
            { "Lydian augmented", 2, 3, { pcs( { 0, 4, 7, 11 } ), pcs( { 0, 4, 8, 11 } ), pcs( { 0, 4, 8, 9 } ) }, { 0, 0, 9 }, {}, {} },
            // C - G low, and far over it, softly, E major and F sharp major
            { "Distant triads", 2, 2, { pcs( { 0, 4, 7, 8, 11 } ), pcs( { 0, 1, 6, 7, 10 } ) }, { 4, 6 }, {},
              { pcs( { 4, 8, 11 } ), pcs( { 1, 6, 10 } ) } },
            // Cm - Ebm - Gbm - Am, the bass with them: one tone stays each time
            { "Chromatic mediants", 2, 4,
              { pcs( { 0, 3, 7 } ), pcs( { 3, 6, 10 } ), pcs( { 6, 9, 1 } ), pcs( { 9, 0, 4 } ) },
              { 0, 3, 6, 9 }, { 0, 3, 6, 9 }, {} },
            // Cm - Ab/C - Db/C
            { "Phrygian pedal", 2, 3, { pcs( { 0, 3, 7 } ), pcs( { 0, 3, 8 } ), pcs( { 0, 1, 5, 8 } ) }, { 0, 8, 1 }, {}, {} },
            // C(add9) - Fm/C - Bb/C: Mixolydian with a minor sixth
            { "Mixolydian flat six", 2, 3, { pcs( { 0, 2, 4, 7 } ), pcs( { 0, 5, 8 } ), pcs( { 0, 2, 5, 10 } ) }, { 0, 5, 10 }, {}, {} },
            // C E F# Bb and its neighbours a whole tone up
            { "Whole tones", 2, 3, { pcs( { 0, 4, 6, 10 } ), pcs( { 0, 2, 6, 8 } ), pcs( { 0, 2, 4, 8, 10 } ) }, { 0, 2, 4 }, {}, {} },
            // Deep again: G - F - Am over C, for the scales that have the major mode's seven tones and no more
            { "Major triads over a pedal", 1, 3, { pcs( { 0, 2, 7, 11 } ), pcs( { 0, 5, 9 } ), pcs( { 0, 4, 7, 9 } ) }, { 7, 5, 9 }, {}, {} },
            // From here (31.12.2026, docs/ARRANGEMENT.md) no chord holds a minor second, a major seventh or a minor
            // ninth, its pedal included; what a voice left sounding a semitone beside the next chord's tone goes first
            // (tailForbids()). Deep: the harmonic series opens and closes over its own fundamental, 4:5:6:7:9
            { "Natural bloom", 1, 4, { pcs( { 0, 7 } ), pcs( { 0, 4, 7 } ), pcs( { 0, 2, 4, 7, 10 } ), pcs( { 0, 4, 7, 10 } ) }, {}, {}, {}, true },
            // C - Gm/C: one of the two pairs of triads that may sound into each other for as long as they like
            { "Fifth minor over a pedal", 1, 2, { pcs( { 0, 4, 7 } ), pcs( { 0, 2, 7, 10 } ) }, { 0, 7 }, {}, {} },
            // three open chords along the circle of fifths, two tones staying each time
            { "Open fifths", 1, 3, { pcs( { 0, 2, 7 } ), pcs( { 0, 5, 7 } ), pcs( { 0, 5, 10 } ) }, { 0, 5, 10 }, {}, {} },
            // Eno's five of the seven white notes, the only four sets of them without a semitone: a ring, one voice a step
            { "Ring of fives", 1, 4,
              { pcs( { 0, 3, 5, 7, 10 } ), pcs( { 0, 2, 5, 7, 10 } ), pcs( { 0, 2, 5, 7, 9 } ), pcs( { 0, 3, 5, 7, 9 } ) },
              { 0, 0, 0, 0 }, {}, {} },
            // the same tones over a new low root (Radigue's Kailasha: D flat major, B flat minor seventh)
            { "New ground", 1, 2, { pcs( { 0, 4, 7 } ), pcs( { 0, 4, 7, 9 } ) }, { 0, 9 }, { 0, 9 }, {} },
            // Dark. Cm7 - Ab(add9)/C: one voice moves, by a semitone
            { "Minor and its sixth", 3, 2, { pcs( { 0, 3, 7, 10 } ), pcs( { 0, 3, 8, 10 } ) }, { 0, 8 }, {}, {} },
            // Cm - Ab/C - Fm/C, the dark half of the wheel round one tone
            { "Dark turn", 3, 3, { pcs( { 0, 3, 7 } ), pcs( { 0, 3, 8 } ), pcs( { 0, 5, 8 } ) }, { 0, 8, 5 }, {}, {} },
            // five tones of which one goes a semitone up and the whole darker, twice; the first has no third
            { "Darkening ladder", 3, 3,
              { pcs( { 0, 2, 5, 7, 10 } ), pcs( { 0, 3, 5, 7, 10 } ), pcs( { 0, 3, 5, 8, 10 } ) }, { 0, 0, 0 }, {}, {} },
            // Cm - Bb/C - Ab/C, and the way up again
            { "Aeolian fall", 3, 3, { pcs( { 0, 3, 7 } ), pcs( { 0, 2, 5, 10 } ), pcs( { 0, 3, 8 } ) }, { 0, 10, 8 }, {}, {} },
            { "Aeolian rise", 3, 3, { pcs( { 0, 3, 8 } ), pcs( { 0, 2, 5, 10 } ), pcs( { 0, 3, 7 } ) }, { 8, 10, 0 }, {}, {} },
            // Am - Fm over the tone they share
            { "Two minors, one tone", 3, 2, { pcs( { 0, 4, 9 } ), pcs( { 0, 5, 8 } ) }, { 9, 5 }, {}, {} },
            // Light. C - Cm - Ab - Fm - F - Am over C: every triad that has the pedal in it, one voice a step, all of it
            // pure over the pedal and without a comma's drift
            { "Wheel round one tone", 4, 6,
              { pcs( { 0, 4, 7 } ), pcs( { 0, 3, 7 } ), pcs( { 0, 3, 8 } ), pcs( { 0, 5, 8 } ), pcs( { 0, 5, 9 } ), pcs( { 0, 4, 9 } ) },
              { 0, 0, 8, 5, 5, 9 }, {}, {} },
            // F - C - G over G ("An Ending (Ascent)"): the pedal is the last one's root
            { "Ascent", 4, 3, { pcs( { 0, 2, 5, 10 } ), pcs( { 0, 5, 9 } ), pcs( { 0, 4, 7 } ) }, { 10, 5, 0 }, {}, {} },
            // F - Am7 - G over G ("Rhubarb")
            { "Remembering", 4, 3, { pcs( { 0, 2, 5, 10 } ), pcs( { 0, 2, 5, 9 } ), pcs( { 0, 4, 7 } ) }, { 10, 2, 0 }, {}, {} },
            // C - Am over C, the other pair that may blur; and with the fourth between
            { "Double tonic", 4, 2, { pcs( { 0, 4, 7 } ), pcs( { 0, 4, 9 } ) }, { 0, 9 }, {}, {} },
            { "Major turn", 4, 3, { pcs( { 0, 4, 7 } ), pcs( { 0, 5, 9 } ), pcs( { 0, 4, 9 } ) }, { 0, 5, 9 }, {}, {} },
        };
        return list[clampv( i, 1, Figures ) - 1];
    }
    /**
     * @brief Whether the tuning, the register and the engine's bass can play a figure over this centre: every tone is
     *        there, no two of a chord stand more than 36 cents from their tempered interval nor a fifth more than 15
     *        (a wolf), the register reaches each of them over the bass's 200 Hz and has most of an octave for the high
     *        ones, and the bass may go where it goes.
     * @param[in] f  the figure
     * @param[in] p  the knobs: the register, m_bassFixed
     * @return true when it may be played
     */
    bool figureFits( const Figure &f, const BrainParams &p ) const
    {
        if ( f.m_seventh && 1000.0f + m_frame.m_dev[10] > 985.0f ) return false;
        const double top = m_frame.m_centreHz * std::exp2( static_cast<double>( std::max( p.m_low, p.m_high ) - m_frame.m_centre ) / 12.0 );
        for ( int i = 0; i < f.m_len; ++i )
        {
            const uint32_t c = f.m_chord[i];
            if ( ( c & ~static_cast<uint32_t>( m_frame.m_avail ) ) != 0u || ( f.m_bass[i] != 0 && p.m_bassFixed ) ) return false;
            for ( int a = 0; a < 12; ++a )
            {
                // its lowest place over the bass
                double hz = m_frame.m_centreHz * std::exp2( ( static_cast<double>( a ) + 0.01 * static_cast<double>( m_frame.m_dev[a] ) ) / 12.0 );
                if ( !( hz > 0.0 ) ) return false;
                while ( hz >= 2.0 * FrameBassHz ) hz *= 0.5;
                while ( hz < FrameBassHz ) hz *= 2.0;
                if ( ( ( c >> a ) & 1u ) != 0u && a != f.m_bass[i] && hz > 1.01 * top ) return false;
                for ( int k = 1; k < 12; ++k )
                {
                    const int t = ( a + k ) % 12;
                    if ( ( ( c >> a ) & 1u ) == 0u || ( ( c >> t ) & 1u ) == 0u ) continue;
                    // (36: the harmonic series' own 9:7 lies 35.1 cents from four steps)
                    if ( std::fabs( m_frame.m_dev[t] - m_frame.m_dev[a] ) > ( k == 7 ? 15.0f : 36.0f ) ) return false;
                }
            }
            if ( f.m_high[i] != 0u && !( top >= 1.75 * highFrom() ) ) return false;
        }
        return true;
    }
    /**
     * @brief Where a triad foreign to the fifth under it may begin: an octave and a half over that fifth, which stands
     *        between 100 and 200 Hz.
     * @return Hz
     */
    double highFrom() const
    {
        double f = m_frame.m_centreHz * std::exp2( ( 7.0 + 0.01 * static_cast<double>( m_frame.m_dev[7] ) ) / 12.0 );
        if ( !( f > 0.0 ) ) return 0.0;
        while ( f >= FrameBassHz ) f *= 0.5;
        while ( f < 0.5 * FrameBassHz ) f *= 2.0;
        return f * std::exp2( 1.5 );
    }
    /**
     * @brief The piece's figure, where the knobs ask for one (drawPiece()): among those the tuning holds, not the last
     *        one again while there is another; its chords fill the loop. From a stream of its own: without a kind
     *        nothing is drawn and nothing moves.
     * @param[in] p  the knobs: m_pieceKind, m_figure
     */
    void drawFigure( const BrainParams &p )
    {
        m_frame.m_figure = 0;
        if ( p.m_pieceKind <= 0 && p.m_figure <= 0 ) return;
        const bool mixed = p.m_figure <= 0 && p.m_pieceKind >= KindAuto;
        if ( mixed && !( m_figureRng.uniform() < FigureShare ) ) return;
        int fit[Figures], n = 0;
        for ( int i = 1; i <= Figures; ++i )
        {
            const Figure &f = figure( i );
            bool          asked = p.m_figure > 0 ? i == p.m_figure : f.m_kind == p.m_pieceKind;
            if ( mixed )   // Deep goes with every mood; Dark over a dark scale or one that is neither, Light the same way
                asked = ( f.m_kind == 1 || ( f.m_kind == 3 && m_frame.m_mood <= 0 ) || ( f.m_kind == 4 && m_frame.m_mood >= 0 ) ) &&
                        rubFree( f );
            if ( asked && figureFits( f, p ) ) fit[n++] = i;
        }
        if ( n > 1 ) n = static_cast<int>( std::remove( fit, fit + n, m_lastFigure ) - fit );
        if ( n == 0 ) return;
        const int     pick = fit[m_figureRng.below( n )];
        const Figure &f = figure( pick );
        m_lastFigure = pick;
        m_frame.m_figure = pick;
        m_frame.m_grade = f.m_len == 2 ? PiecePendulum : PieceLoop;
        m_frame.m_loopLen = m_frame.m_loopFill = f.m_len;
        m_frame.m_loopPos = 0;
        for ( int i = 0; i < f.m_len; ++i )
        {
            m_frame.m_loop[i] = f.m_chord[i];
            m_frame.m_loopRoot[i] = f.m_root[i];
        }
        m_frame.m_colour = 0;
        m_frame.m_bassWalks = false;
        // round once and home again at the least; a wheel of six its half
        m_frame.m_pieceLeft = std::max( m_frame.m_pieceLeft, figureStand( p ) * static_cast<double>( std::min( f.m_len, 4 ) + 1 ) );
        m_frame.m_pieceLen = m_frame.m_pieceLeft;
    }
    /**
     * @brief Whether the chord in force is a figure's that holds a tritone itself: only then may the voices stand in one.
     *        Under any figure they might (30.12.2026), and a tone the last chord had left sounding stood a tritone from
     *        the next one's between the conductors, half a hundredth of the time.
     * @return true while such a chord is in force
     */
    bool tritoneWritten() const
    {
        const uint16_t c = static_cast<uint16_t>( m_frame.m_chord );
        return m_frame.m_strict && ( c & rotated( c, 6 ) ) != 0u;
    }
    /**
     * @brief Whether no chord of a figure holds two tones a semitone or a tritone apart in any octave: what Auto may
     *        draw. The two conductors share a chord between them, and each keeps clear of the other's tritone as of its
     *        semitone (againstOther()) except where the chord is written so -- the harmonic series' 7:5 in Natural bloom,
     *        the fourth of the Ring of fives. Those are for whoever asks for Deep; Auto had brought the 7:5 between the
     *        conductors into 1.9 % of their time over 200 of Zodiacal's presets, which had none before.
     * @param[in] f  the figure
     * @return true without a minor second, a major seventh, a minor ninth and a tritone
     */
    static bool rubFree( const Figure &f )
    {
        for ( int i = 0; i < f.m_len; ++i )
        {
            const uint16_t c = static_cast<uint16_t>( f.m_chord[i] | ( 1u << f.m_bass[i] ) );
            if ( ( c & ( rotated( c, 1 ) | rotated( c, 6 ) ) ) != 0u || f.m_high[i] != 0u ) return false;
        }
        return true;
    }
    /**
     * @brief How long a figure's chord stands in the mean: half as long again as an ordinary one's four units, within
     *        FigureLeast .. FigureMost -- an ordinary chord has gone before its third voice arrived.
     * @param[in] p  the knobs: the event rate, Pace
     * @return seconds
     */
    static double figureStand( const BrainParams &p )
    {
        return clampv( 6.0 * clampv( static_cast<double>( p.m_rateSeconds ) / 3.0, 4.0, 20.0 ) / paceOf( p ), FigureLeast, FigureMost );
    }
    /**
     * @brief Puts a figure's chord in force: its tones alone, its bass, what of it sounds high.
     * @param[in] i  which of the figure's chords
     * @param[in] p  the knobs
     */
    void setFigureChord( int i, const BrainParams &p )
    {
        const Figure &f = figure( m_frame.m_figure );
        uint32_t      all = 0;
        for ( int k = 0; k < f.m_len; ++k ) all |= f.m_chord[k];
        m_frame.m_scale = static_cast<uint16_t>( all );
        m_frame.m_strict = true;
        m_frame.m_bass = f.m_bass[i];
        m_frame.m_high = f.m_high[i];
        m_frame.m_highFrom = highFrom();
        setFrameChord( f.m_chord[i], f.m_root[i], p );
        m_frame.m_left = figureStand( p ) * ( 0.85 + 0.3 * static_cast<double>( m_figureRng.uniform() ) );
        // The plan (31.12.2026): slower at the piece's edges, and home stands longer than the chords it goes out to
        if ( m_frame.m_shape > 0 )
            m_frame.m_left = clampv( m_frame.m_left * formPace( p ) * ( f.m_root[i] == 0 ? 1.25 : 0.9 ), FigureLeast * 0.8, FigureMost * 1.5 );
        m_frame.m_heard = 0;
        m_frame.m_waited = 0.0;
    }
    /**
     * @brief Whether a figure's chord whose time is up waits: until each of its tones has sounded, for FigureWait at
     *        most. Over 60 hours of the library's presets a chord had been whole in 20 to 57 of a hundred cases when the
     *        next one came, and a turn no one hears is none. Where every voice is taken, the one that doubles a tone
     *        -- else the one that has sounded longest -- makes room, one at a time.
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFn  callable `double(int note)`
     * @return true while it waits; m_left says until when
     */
    template <class FreqFnT>
    bool figureWaits( const BrainParams &p, FreqFnT &&freqOf )
    {
        const uint32_t missing = m_frame.m_chord & ~static_cast<uint32_t>( m_frame.m_heard );
        const double   gap = std::max( 2.0, 0.16 * tickSeconds( p ) );
        if ( missing == 0u || m_frame.m_waited >= std::min( FigureWait, figureStand( p ) ) ) return false;
        m_frame.m_left = 2.0 * gap;
        m_frame.m_waited += m_frame.m_left;
        m_timer = std::min( m_timer, gap );
        if ( p.m_mode == BrainModeE::CHORDS ) return true;   // there the exchange makes the room
        Slot  *room = nullptr;
        double best = -1.0;
        for ( auto &a : m_slots )
        {
            if ( a.m_note < 0 || a.m_remaining <= gap || a.m_age < a.m_arrival || freqOf( a.m_note ) < FrameBassHz ) continue;
            const int pc = framePc( a.m_note, freqOf );
            bool      twice = false;
            for ( const auto &b : m_slots ) twice = twice || ( &b != &a && b.m_note >= 0 && framePc( b.m_note, freqOf ) == pc );
            for ( int i = 0; i < m_otherCount; ++i ) twice = twice || framePcOfHz( m_otherHz[i], freqOf ) == pc;
            const double score = a.m_age + ( twice ? 1.0e6 : 0.0 );
            if ( score > best )
            {
                best = score;
                room = &a;
            }
        }
        if ( room != nullptr )
        {
            room->m_remaining = gap;
            room->m_why = "frame";
        }
        return true;
    }
    /**
     * @brief Notes which tones of a figure's chord sound; when the last of them has come it stands FigureWhole more at
     *        the least.
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    void hearFigure( FreqFnT &&freqOf )
    {
        const uint32_t before = m_frame.m_heard & m_frame.m_chord;
        if ( before == m_frame.m_chord ) return;
        uint32_t now = before;
        for ( const auto &sl : m_slots )
            if ( sl.m_note >= 0 ) now |= 1u << framePc( sl.m_note, freqOf );
        for ( int i = 0; i < m_otherCount; ++i ) now |= 1u << framePcOfHz( m_otherHz[i], freqOf );
        m_frame.m_heard = static_cast<uint16_t>( now & m_frame.m_chord );
        if ( m_frame.m_heard == m_frame.m_chord ) m_frame.m_left = std::max( m_frame.m_left, FigureWhole );
    }
    /** @brief Out of a figure: the mode is the centre's again, the bass the pedal. */
    void leaveFigure()
    {
        if ( m_frame.m_strict ) m_frame.m_scale = m_frame.m_mode;
        m_frame.m_strict = false;
        m_frame.m_bass = 0;
        m_frame.m_high = 0;
    }
    /**
     * @brief How many pitch classes a set holds.
     * @param[in] m  bit k for pitch class k
     * @return the count
     */
    static int bitsOf( uint32_t m )
    {
        int n = 0;
        for ( ; m != 0u; m &= m - 1u ) ++n;
        return n;
    }
    /**
     * @brief A set of pitch classes moved up.
     * @param[in] bits  bit k for pitch class k
     * @param[in] by    semitones, 0 .. 11
     * @return the set, each class moved up by `by`, folded into the octave
     */
    static uint16_t rotated( uint16_t bits, int by )
    {
        const uint32_t b = bits & 0xFFFu;
        return static_cast<uint16_t>( ( ( b << by ) | ( b >> ( 12 - by ) ) ) & 0xFFFu );
    }
    /**
     * @brief Whether a set holds a dominant seventh's frame: a tone with its major third and its minor seventh, the
     *        tritone between them asking to resolve -- which ambient harmony leaves out; a harmonic seventh is none.
     * @param[in] c  bit k for pitch class k
     * @return true when some tone has both and the seventh is not the harmonic one
     */
    bool dominantIn( uint16_t c ) const
    {
        for ( int x = 0; x < 12; ++x )
            if ( ( ( c >> x ) & 1 ) && ( ( c >> ( ( x + 4 ) % 12 ) ) & 1 ) && ( ( c >> ( ( x + 10 ) % 12 ) ) & 1 ) )
            {
                // The harmonic seventh, 7/4, is no dominant: a just scale's seventh fifteen cents or more under
                // equal temperament fuses with its root instead of asking to resolve (Rene's notes on just intonation).
                const float seventh = 1000.0f + m_frame.m_dev[( x + 10 ) % 12] - m_frame.m_dev[x];
                if ( seventh > 985.0f ) return true;
            }
        return false;
    }
    /**
     * @brief The pitch class of a note above the frame's centre, from the frequencies the tuning plays (snapped keys
     *        give their degree's pitch, not their own).
     * @param[in] c       the MIDI note
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return 0 .. 11 semitones above the centre's pitch class
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    int framePc( int c, FreqFnT &&freqOf ) const
    {
        return framePcOfHz( freqOf( c ), freqOf );
    }
    /**
     * @brief The pitch class of a frequency above the frame's centre (another conductor's note, heard as Hz).
     * @param[in] fc      the frequency, Hz
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale, for the centre's
     * @return 0 .. 11 semitones above the centre's pitch class
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    int framePcOfHz( double fc, FreqFnT &&freqOf ) const
    {
        const double f0 = freqOf( m_frame.m_centre );
        if ( !( fc > 0.0 ) || !( f0 > 0.0 ) ) return 0;
        const int d = static_cast<int>( std::lround( 12.0 * std::log2( fc / f0 ) ) );
        return ( ( d % 12 ) + 12 ) % 12;
    }
    /**
     * @brief The pitch class the bass stands on: the centre, or the root of the chord in force where this piece's
     *        bass goes with its chords (BrainParams::m_bassMove) and that root is the centre's fourth or fifth -- the
     *        bass of one chord still sounds under the next for its release, and a second or a third between two
     *        tones under 200 Hz is what the rule keeps out; under a chord on another degree the bass stays a pedal.
     * @return semitones above the centre's pitch class, 0 .. 11
     */
    int frameBass() const
    {
        if ( m_frame.m_strict ) return m_frame.m_bass;   // a figure says it itself
        const int r = ( ( m_frame.m_root % 12 ) + 12 ) % 12;
        return m_frame.m_bassWalks && ( r == 5 || r == 7 ) ? r : 0;
    }
    /**
     * @brief Whether the frame lets a pitch class sound at a height (Rene's rule of thumb for the bass, 25.11.2026):
     *        under 100 Hz the bass tone alone (frameBass(): the centre, or the chord's root); to 200 Hz it and its
     *        fifth, where the chord holds the fifth or -- outside a figure -- has no tone a semitone beside it; from 200 Hz the chord in
     *        force -- its thirds, sevenths and ninths -- and the mode's other tones beside it (29.11.2026).
     *
     * The mode's tones: measured against Robert Rich's arhythmic recordings, Empyrean's conductors sounded three to
     * five pitch classes in seven minutes, root and fifth always among them, and the harmony moved 0.2 .. 2.6 times a
     * minute where his moves 7.5 .. 15 (Lunar Hall 5.6 before the frame, 0 .. 1.4 since). Over 200 Hz the mode's
     * tones now come and go as in a field piece -- not its minor second or major seventh over the centre, which rub
     * with the pedal in every octave -- while the chord's own tones are still asked for first (the candidates' weights);
     * Rene's word, 29.11.2026. The bass rule and the veto on a close second under C6 stand.
     * @param[in] rel  semitones above the centre's pitch class, 0 .. 11
     * @param[in] hz   the note's frequency as the tuning plays it
     * @return true when it may sound
     */
    bool frameAllows( int rel, double hz ) const
    {
        const uint32_t chord = m_frame.m_chord;
        const int      base = frameBass();   // the centre, or the chord's root where the bass walks
        const int      low = ( ( rel - base ) % 12 + 12 ) % 12;
        if ( hz < FrameSubHz ) return low == 0 && !m_frame.m_bassAway;   // the bass may rest (Rests, 31.12.2026)
        if ( hz < FrameBassHz )
            return low == 0 || ( low == 7 && ( ( ( chord >> ( ( base + 7 ) % 12 ) ) & 1u ) != 0u ||
                                               ( !m_frame.m_strict && ( ( chord >> ( ( base + 6 ) % 12 ) ) & 1u ) +
                                                       ( ( chord >> ( ( base + 8 ) % 12 ) ) & 1u ) ==
                                                   0u ) ) );
        if ( m_frame.m_strict )
        {   // a figure: its chord alone; a foreign triad high up only, and nothing of the fifth under it there
            if ( m_frame.m_high != 0u ) return ( ( m_frame.m_high >> clampv( rel, 0, 11 ) ) & 1u ) != 0u && hz >= m_frame.m_highFrom;
            return ( ( chord >> clampv( rel, 0, 11 ) ) & 1u ) != 0u;
        }
        const uint32_t mode = m_frame.m_scale & ~( ( 1u << 1 ) | ( 1u << 11 ) );
        return ( ( ( chord | m_frame.m_colour | mode ) >> clampv( rel, 0, 11 ) ) & 1u ) != 0u;
    }
    /**
     * @brief How strongly consonance and harmonicity still pull toward the root's octaves: 1 without a frame, a
     *        quarter at Frame 1, where the chord has been chosen already and its third and ninth are wanted.
     * @param[in] p  the knobs
     * @return the factor on the exponents of the consonance and harmonicity weights
     */
    float framePull( const BrainParams &p ) const
    {
        return m_frame.m_on ? 1.0f - 0.75f * clampv( p.m_frame, 0.0f, 1.0f ) : 1.0f;
    }
    /**
     * @brief Whether a sounding note still belongs to the frame.
     * @param[in] note    the MIDI note
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @return true without a frame, or when frameAllows() it
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    bool frameHolds( int note, const BrainParams &p, FreqFnT &&freqOf ) const
    {
        (void)p;
        return !m_frame.m_on || frameAllows( framePc( note, freqOf ), freqOf( note ) );
    }
    /**
     * @brief The scale above a centre: the pitch classes the twelve keys from it play, each the nearest semitone (a
     *        just third, the harmonic seventh, the eleventh harmonic half a semitone off); a key that snaps gives its
     *        degree's.
     * @param[in]  centre  the centre, MIDI
     * @param[in]  freqOf  frequency of a MIDI note in the engine's current scale
     * @param[out] dev     twelve floats: each pitch class's distance from equal temperament, cents
     * @return bit k for k semitones above the centre
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    static uint16_t frameScaleOf( int centre, FreqFnT &&freqOf, float *dev )
    {   // (a degree more than DetunedCents off its semitone over the centre is left out, 30.11.2026: a wolf, not a tone
        // of the scale over this centre)
        const int    base = centre + 11 > 127 ? centre - 12 : centre;
        const double f0 = freqOf( base );
        uint32_t     s = 0;
        for ( int k = 0; k < 12; ++k ) dev[k] = 0.0f;
        if ( !( f0 > 0.0 ) || base < 0 ) return 0;
        for ( int k = 0; k < 12; ++k )
        {
            const double f = freqOf( base + k );
            if ( !( f > 0.0 ) ) continue;
            double cents = 1200.0 * std::log2( f / f0 );
            cents -= 1200.0 * std::floor( cents / 1200.0 );
            const int    step = static_cast<int>( std::lround( cents / 100.0 ) ) % 12;
            const double off = cents - 100.0 * std::lround( cents / 100.0 );
            if ( k != 0 && std::fabs( off ) > DetunedCents ) continue;
            s |= 1u << step;
            dev[step] = static_cast<float>( off );
        }
        return static_cast<uint16_t>( s );
    }
    /**
     * @brief A chord the frame might use, and how welcome it is: its tones on the scale, no dominant seventh in it,
     *        at most five pitch classes with the pedal, a minor ninth over the pedal only above a dark scale; then the
     *        kind's weight for the scale's mood.
     * @param[in]  root  the chord's root, semitones above the centre
     * @param[in]  kind  index into frameKind()
     * @param[out] out   the chord with the pedal, above the centre
     * @return the weight; 0 for a chord the frame does not use
     */
    float frameChordWeight( int root, int kind, uint16_t &out ) const
    {
        const FrameKind &k = frameKind( kind );
        const uint16_t   c = rotated( k.m_bits, root );
        out = static_cast<uint16_t>( c | 1u );
        if ( ( c & ~m_frame.m_scale & 0xFFFu ) != 0u ) return 0.0f;   // a tone off the scale
        if ( dominantIn( out ) || bitsOf( out ) > 5 ) return 0.0f;
        if ( kind >= 17 && 1000.0f + m_frame.m_dev[( root + 10 ) % 12] - m_frame.m_dev[root] > 985.0f ) return 0.0f;
        if ( ( out & 2u ) != 0u && m_frame.m_mood >= 0 )
            return 0.0f;   // a minor ninth over the pedal: dark scales only
        // The Thirds knob chooses the kinds too (27.11.2026): a preset that avoids thirds -- four in ten of the library,
        // as a third of Rene's measured pieces have none -- is given the open chords, one that seeks them the chords
        // with a third. The frame had drawn a third for such a preset and the voicing had left it out: the chord had
        // one 70 % of the time, the music 17 %.
        const bool  third = ( ( k.m_bits >> 3 ) & 1u ) != 0u || ( ( k.m_bits >> 4 ) & 1u ) != 0u;
        const float t = m_frame.m_thirds < -0.3f ? m_frame.m_thirds : std::max( 0.0f, m_frame.m_thirds );   // a little is none
        const float byThirds = third ? clampv( 1.0f + t, 0.1f, 1.6f ) : clampv( 1.0f - 0.8f * t, 0.2f, 1.8f );
        return byThirds * ( m_frame.m_mood < 0 ? k.m_dark : ( m_frame.m_mood > 0 ? k.m_bright : k.m_plain ) );
    }
    /**
     * @brief The frame's next chord. The first on a centre stands on the centre's own degree. After it: one or two
     *        tones change, each new one a semitone or two from one that leaves (or from the chord, when none leaves);
     *        two tones that move and a chord on another degree are liked best (26.11.2026: one voice a step was, and
     *        the changes were not heard), the last three chords are avoided unless the centre swings between two,
     *        and the longer the music stays away from the centre's degree the more a chord on it is welcome. When
     *        nothing passes, up to three tones may change by any step; when still nothing, the opening again.
     * @param[in]  opening  the first chord on a new centre
     * @param[out] rootOut  the chosen chord's root, semitones above the centre
     * @return the chord with the pedal, above the centre; 0 when the scale has none
     */
    uint16_t nextFrameChord( bool opening, int &rootOut )
    {
        uint16_t       cand[12 * FrameKinds];
        float          wt[12 * FrameKinds];
        int            root[12 * FrameKinds];
        const uint16_t cur = m_frame.m_chord;
        for ( int pass = 0; pass < 3; ++pass )
        {
            const bool first = opening || pass == 2;
            int        nc = 0;
            float      total = 0.0f;
            for ( int r = 0; r < 12; ++r )
            {
                if ( ( ( m_frame.m_scale >> r ) & 1u ) == 0u || ( first && r != 0 ) ) continue;
                for ( int kind = 0; kind < FrameKinds; ++kind )
                {
                    uint16_t ch = 0;
                    float    w = frameChordWeight( r, kind, ch );
                    if ( w <= 0.0f ) continue;
                    if ( !first )
                    {
                        if ( ch == cur ) continue;
                        const uint16_t gone = static_cast<uint16_t>( cur & ~ch ),
                                       come = static_cast<uint16_t>( ch & ~cur );
                        if ( std::max( bitsOf( gone ), bitsOf( come ) ) > ( pass == 0 ? 2 : 3 ) ) continue;
                        if ( pass == 0 )
                        {
                            const uint16_t from = gone != 0u ? gone : cur;
                            bool           steps = true;
                            for ( int t = 0; t < 12 && steps; ++t )
                            {
                                if ( ( ( come >> t ) & 1u ) == 0u ) continue;
                                bool near = false;
                                for ( int d = 1; d <= 2; ++d )
                                    near = near || ( ( from >> ( ( t + d ) % 12 ) ) & 1u ) ||
                                           ( ( from >> ( ( t + 12 - d ) % 12 ) ) & 1u );
                                steps = near;
                            }
                            if ( !steps ) continue;
                        }
                        // Heard as a change (26.11.2026, Rene: "deutlichere Akkordwechsel"): two tones that move rather
                        // than one, and a chord on another degree of the scale -- the pedal stays, the harmony over it
                        // goes somewhere. One voice a step was liked best before, and a change was a colour, not a chord.
                        if ( std::max( bitsOf( gone ), bitsOf( come ) ) >= 2 ) w *= 1.8f;
                        if ( r != m_frame.m_root ) w *= 1.5f;
                        // where this piece's bass goes with its chords, a chord on the fourth or the fifth is the one
                        // that moves it (27.11.2026, Bass Move): three times as welcome; nothing changes without it
                        if ( m_frame.m_bassWalks && ( r == 5 || r == 7 ) ) w *= 3.0f;
                        for ( int i = 0; i < 3; ++i )
                            if ( ch == m_frame.m_prev[i] ) w *= ( i == 0 && m_frame.m_pendulum ) ? 6.0f : 0.2f;
                        if ( r == 0 && m_frame.m_away >= 3 )
                            w *= 1.0f + 0.4f * static_cast<float>( m_frame.m_away - 2 );
                    }
                    cand[nc] = ch;
                    wt[nc] = w;
                    root[nc] = r;
                    total += w;
                    ++nc;
                }
            }
            if ( nc == 0 ) continue;
            float u = m_frameRng.uniform() * total;
            int   pick = nc - 1;
            for ( int i = 0; i < nc; ++i )
            {
                u -= wt[i];
                if ( u < 0.0f )
                {
                    pick = i;
                    break;
                }
            }
            rootOut = root[pick];
            return cand[pick];
        }
        rootOut = 0;
        return 0;
    }
    /**
     * @brief Puts a chord in force: the last ones move down the list, it stands three to five units (a third of the
     *        event rate, 4 to 20 s; dark scales 1.25 times as long; four to eight and 1.4 until 26.11.2026), and the
     *        serial counts it.
     * @param[in] chord  the chord with the pedal, above the centre
     * @param[in] root   its root, semitones above the centre
     * @param[in] p      the knobs: the event rate
     */
    void setFrameChord( uint16_t chord, int root, const BrainParams &p )
    {
        m_frame.m_prev[2] = m_frame.m_prev[1];
        m_frame.m_prev[1] = m_frame.m_prev[0];
        m_frame.m_prev[0] = m_frame.m_chord;
        m_frame.m_chord = chord;
        m_frame.m_away = root == 0 ? 0 : m_frame.m_away + 1;
        m_frame.m_root = root;
        // Pace divides what the limits leave (25.12.2026): inside them it had moved the chords only where a third of the
        // rate lay between 4 and 20 s -- the notes went twice as fast and the chords stood as long as before.
        const double unit = clampv( static_cast<double>( p.m_rateSeconds ) / 3.0, 4.0, 20.0 ) / paceOf( p );
        m_frame.m_left = unit * static_cast<double>( 3 + m_frameRng.below( 3 ) ) * ( m_frame.m_mood < 0 ? 1.25 : 1.0 );
        if ( m_frame.m_shape > 0 ) m_frame.m_left *= formPace( p );   // the harmony moves with the piece, slower at its edges
        ++m_frame.m_serial;
    }
    /**
     * @brief The plan's clock (31.12.2026), the leader's: the bass goes and comes back, the foreground's episodes, a new
     *        section where the second conductor comes back in.
     * @param[in] dt      seconds since the last tick
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    void stepPlan( double dt, const BrainParams &p, FreqFnT &&freqOf )
    {
        const float ph = static_cast<float>( piecePhase() );
        const bool  bass = m_frame.m_bassTo > m_frame.m_bassFrom && ph >= m_frame.m_bassFrom && ph < m_frame.m_bassTo;
        if ( bass != m_frame.m_bassAway )
        {
            m_frame.m_bassAway = bass;
            if ( bass )
                retireOutOfFrame( p, freqOf );   // one after another, as a chord's voices go
            else if ( bassRoom( p, freqOf ) > 0 )
                askBass();   // it comes back as an event: the next note is one of its own
        }
        const bool away = secondAway();
        if ( away != m_away )
        {
            m_away = away;
            if ( !away && m_frame.m_pieceLeft > 45.0 )
            {   // it comes back with another guest: two things a listener hears a new section by
                ++m_frame.m_sections;
                m_frame.m_secLeft = 75.0 + 135.0 * static_cast<double>( m_sectionRng.uniform() );
            }
        }
        if ( m_frame.m_nearLeft > 0.0 && ( m_frame.m_nearLeft -= dt ) <= 0.0 )
        {
            m_frame.m_nearOn = !m_frame.m_nearOn;
            const double u = static_cast<double>( m_planRng.uniform() );
            m_frame.m_nearLeft = m_frame.m_nearOn ? 60.0 + 120.0 * u : 75.0 + 165.0 * u;
        }
    }
    /**
     * @brief A voice is to go in so many seconds, whatever the mode counts: Free cuts its hold, Chords puts it among
     *        those sounding out.
     * @param[in] s        the voice
     * @param[in] seconds  until its note-off, at the most
     * @param[in] p        the knobs: the mode
     * @param[in] why      for M_OffWhy
     */
    void letGo( Slot &s, double seconds, const BrainParams &p, const char *why )
    {
        if ( s.m_note < 0 ) return;
        if ( s.m_startIn > 0.0 )
        {   // chosen, not begun: it does not begin
            s = Slot{};
            return;
        }
        if ( p.m_mode != BrainModeE::CHORDS )
        {
            if ( seconds < s.m_remaining )
            {
                s.m_remaining = seconds;
                s.m_why = why;
            }
            return;
        }
        for ( auto &l : m_leaving )
            if ( l.m_note < 0 )
            {
                l.m_note = s.m_note;
                l.m_in = seconds;
                l.m_why = why;
                l.m_age = s.m_remaining;
                s.m_note = -1;
                return;
            }
    }
    /**
     * @brief Seconds until a voice's attack has brought it in, half a second more: none goes before that.
     * @param[in] s  the voice
     * @param[in] p  the knobs: the mode, whose slots count age or time left
     * @return seconds, 0.5 for one that has arrived
     */
    static double arrivesIn( const Slot &s, const BrainParams &p )
    {
        return std::max( 0.0, s.m_arrival - ( p.m_mode == BrainModeE::CHORDS ? s.m_remaining : s.m_age ) ) + 0.5;
    }
    /**
     * @brief After a change of chord, the voices it left go one at a time: in Free mode their holds are cut to a few
     *        seconds apart, soonest first; Chords mode exchanges them first (updateChords()). Either way the next
     *        decision comes soon, so the new chord's first tone does not wait out a long draw.
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    void retireOutOfFrame( const BrainParams &p, FreqFnT &&freqOf )
    {
        // a sixth of the rate between two departures (a quarter until 26.11.2026: a change took minutes to be complete)
        const double gap = std::max( 2.0, 0.16 * tickSeconds( p ) );
        if ( p.m_mode == BrainModeE::CHORDS )
        {
            frameSoon( p, freqOf );
            return;
        }
        m_timer = std::min( m_timer, gap );
        int order[Slots];
        int n = 0;
        for ( int i = 0; i < Slots; ++i )
            if ( m_slots[i].m_note >= 0 && m_slots[i].m_remaining > 0.0 && !frameHolds( m_slots[i].m_note, p, freqOf ) )
                order[n++] = i;
        // Not before its attack (the arrival repairs, 20.11.2026): a voice that has not arrived goes when it has.
        std::sort( order, order + n, [&]( int a, int b ) { return m_slots[a].m_remaining < m_slots[b].m_remaining; } );
        for ( int k = 0; k < n; ++k )
        {
            Slot        &s = m_slots[order[k]];
            const double t = std::max( gap * static_cast<double>( k + 1 ) *
                                           ( 0.75 + 0.5 * static_cast<double>( m_frameRng.uniform() ) ),
                                       s.m_arrival - s.m_age + 0.5 );
            if ( t < s.m_remaining )
            {
                s.m_remaining = t;
                s.m_why = "frame";
            }
        }
    }
    /**
     * @brief Chords mode under the frame: while a voice the chord left still sounds, the next decision comes after a
     *        sixth of the rate (at least 2 s; a quarter and 3 s until 26.11.2026), and not before the first such voice
     *        has arrived -- the exchange takes only voices that have.
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    void frameSoon( const BrainParams &p, FreqFnT &&freqOf )
    {
        if ( !m_frame.m_on ) return;
        double soonest = -1.0;
        for ( const auto &sl : m_slots )
            if ( sl.m_note >= 0 && !frameHolds( sl.m_note, p, freqOf ) )
            {
                const double wait = std::max( 0.0, sl.m_arrival - sl.m_remaining );   // Chords: remaining is age
                soonest = soonest < 0.0 ? wait : std::min( soonest, wait );
            }
        if ( soonest < 0.0 ) return;
        m_timer = std::min( m_timer, std::max( std::max( 2.0, 0.16 * tickSeconds( p ) ), soonest + 0.1 ) );
    }
    /**
     * @brief The frame's tick: switched off, it lets go; following, it takes the leader's frame and retires what a
     *        change left behind; leading, a new centre or a new scale opens a new frame on the centre's degree, and
     *        a chord that has stood its time gives way to the next -- not inside a changeover.
     * @param[in] dt      seconds since the last tick
     * @param[in] p       the knobs
     * @param[in] freqOf  frequency of a MIDI note in the engine's current scale
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    void stepFrame( double dt, const BrainParams &p, FreqFnT &&freqOf )
    {
        if ( !( p.m_frame > 0.0f ) || !p.m_octavePeriodic || p.m_consecutive )
        {
            m_frame.m_on = false;
            m_frame.m_centre = -1;
            m_frame.m_pieces = 0;   // a frame that comes back opens anew (the shorter opening piece, its height)
            return;
        }
        if ( m_frameLeader != nullptr )
        {
            const Frame &f = m_frameLeader->m_frame;
            const bool   changed =
                f.m_on && ( f.m_serial != m_frame.m_serial || f.m_centre != m_frame.m_centre || !m_frame.m_on );
            const bool bass = f.m_bassAway != m_frame.m_bassAway;
            m_frame = f;
            m_bassPresence = m_frameLeader->m_bassPresence;
            m_bassSwell = m_frameLeader->m_bassSwell;
            m_tone = m_frameLeader->m_tone;
            m_wide = m_frameLeader->m_wide;
            if ( changed || ( bass && f.m_bassAway ) ) retireOutOfFrame( p, freqOf );
            return;
        }
        m_frame.m_thirds = p.m_thirds;
        const bool retuned = p.m_scaleSerial != m_frame.m_scaleSerial;
        if ( retuned && m_homeCall && !m_rootHold )
        {   // the tuning under the music is another now: onto the key it is built on, with it and not a piece later
            m_homeCall = false;
            m_pivotLeft = 0.0;
            m_pivotTo = m_pivotOld = -1;
            m_pivotAnnounced = false;
            m_pivotTone = -1;
            if ( m_root != m_homeRoot ) ++m_rootMoves;
            m_root = m_homeRoot;
            m_rootAge = 0.0;
        }
        if ( m_root != m_frame.m_centre || p.m_scale != m_frame.m_scaleOf || retuned )
        {
            m_frame.m_scaleSerial = p.m_scaleSerial;
            m_frame.m_centre = m_root;
            m_frame.m_scaleOf = p.m_scale;
            leaveFigure();
            m_frame.m_scale = m_frame.m_avail = frameScaleOf( m_root, freqOf, m_frame.m_dev );
            m_frame.m_centreHz = freqOf( m_root );
            // A scale of more than seven pitch classes (twelve-tone, Pythagorean) is given a mode for this centre --
            // modality rather than functional harmony: Dorian, Aeolian, Lydian, Ionian or Mixolydian, the dark families
            // (Seconds sought) Phrygian or Aeolian.
            if ( bitsOf( m_frame.m_scale ) > 7 )
            {
                static const uint16_t modes[7] = {
                    0x6AD,   // Dorian      0 2 3 5 7 9 10
                    0x5AD,   // Aeolian     0 2 3 5 7 8 10
                    0xAD5,   // Lydian      0 2 4 6 7 9 11
                    0xAB5,   // Ionian      0 2 4 5 7 9 11
                    0x6B5,   // Mixolydian  0 2 4 5 7 9 10
                    0x5AB,   // Phrygian    0 1 3 5 7 8 10
                    0x5AD,   // Aeolian, for the dark draw
                };
                // Mixolydian most, Lydian least (27.11.2026): Mixolydian is the mode of Eno's list that comes back most,
                // Lydian is in none of the pieces Rene's paper names; minor and major about even, as in its albums.
                static const float weights[7] = { 0.15f, 0.25f, 0.1f, 0.2f, 0.3f, 0.0f, 0.0f };
                int                pick = 0;
                if ( p.m_seconds > 0.25f )
                    pick = m_frameRng.uniform() < 0.5f ? 5 : 6;
                else
                {
                    float u = m_frameRng.uniform();
                    for ( pick = 0; pick < 4 && u >= weights[pick]; ++pick ) u -= weights[pick];
                }
                const uint16_t mode = static_cast<uint16_t>( m_frame.m_scale & modes[pick] );
                if ( bitsOf( mode ) >= 5 ) m_frame.m_scale = mode;
            }
            m_frame.m_mode = m_frame.m_scale;
            const uint32_t sc = m_frame.m_scale;
            const bool     m3 = ( ( sc >> 3 ) & 1u ) != 0u, M3 = ( ( sc >> 4 ) & 1u ) != 0u,
                           b2 = ( ( sc >> 1 ) & 1u ) != 0u, b6 = ( ( sc >> 8 ) & 1u ) != 0u,
                           M6 = ( ( sc >> 9 ) & 1u ) != 0u;
            // Dark: a minor second over the centre (Phrygian, the undertone scales), or a minor third with a minor
            // sixth and no major one (Aeolian), or a preset that seeks seconds; bright: a major third alone.
            m_frame.m_mood = ( b2 || ( m3 && !M3 && b6 && !M6 ) || p.m_seconds > 0.25f ) ? -1 : ( M3 && !m3 ? 1 : 0 );
            m_frame.m_prev[0] = m_frame.m_prev[1] = m_frame.m_prev[2] = 0;
            m_frame.m_pendulum = false;
            m_frame.m_chord = 0;
            m_frame.m_away = 0;
            m_frame.m_on = ( sc & 1u ) != 0u && bitsOf( sc ) >= 3;
            if ( !m_frame.m_on ) return;
            beginPiece( true, p, freqOf );
            return;
        }
        if ( !m_frame.m_on ) return;
        // The piece's clock (27.11.2026): when it runs out the root is asked to move (see the dice in update()); once
        // it has answered -- or could not, held or under its floor -- and the centre stayed, a new piece begins on it.
        m_frame.m_pieceLeft -= dt;
        // Sections (M34, 30.11.2026): a piece goes through sections of 75 .. 210 s -- not in its last 75 s, where it
        // recedes towards the next -- and the engines give one of its two sounds another guest at each (the cast).
        // What the conductors play does not change with them. Why: over two and five minutes the timbre of
        // Empyrean's journeys moved less than the references' first quartile (Eno, Roach, Rich, Stars of the Lid) in
        // seven of eight, Noctuary's in three; a slow walk of brightness, width, far level and register (M33) and
        // sections of their own register top and density changed nothing measurable, the latter at a sixth of the
        // notes (Empyrean's audit, ten minutes: onsets 20.5 -> 17.2 a minute). The references change over minutes by
        // who plays.
        m_frame.m_secLeft -= dt;
        if ( m_frame.m_secLeft <= 0.0 && m_frame.m_pieceLeft > 75.0 )
        {
            ++m_frame.m_sections;
            m_frame.m_secLeft = 75.0 + 135.0 * static_cast<double>( m_sectionRng.uniform() );
        }
        if ( m_frame.m_shape > 0 ) stepPlan( dt, p, freqOf );
        if ( m_frame.m_pieceLeft <= 0.0 && !m_frame.m_pieceDue )
        {
            // the measured albums kept the centre from one piece to the next 15 times in a hundred
            if ( m_frameRng.uniform() < 0.15f )
            {
                beginPiece( false, p, freqOf );
                return;
            }
            m_frame.m_pieceDue = true;
            m_frame.m_dueFor = 0.0;
            m_rootAsked = false;
        }
        if ( m_frame.m_pieceDue )
        {
            m_frame.m_dueFor += dt;
            const double wait = std::max( 60.0, 2.0 * tickSeconds( p ) );   // two decisions to answer in
            // asked and answered (a root on its way, a changeover running, opens the next piece itself), or no answer
            if ( ( m_rootAsked && m_pivotLeft <= 0.0 ) || m_frame.m_dueFor > wait )
            {
                beginPiece( false, p, freqOf );
                return;
            }
        }
        if ( m_frame.m_strict ) hearFigure( freqOf );
        m_frame.m_left -= dt;
        if ( m_frame.m_left > 0.0 || m_pivotLeft > 0.0 ) return;
        if ( m_frame.m_figure > 0 )
        {
            if ( m_frame.m_strict && figureWaits( p, freqOf ) ) return;
            setFigureChord( m_frame.m_loopPos++ % m_frame.m_loopLen, p );
            retireOutOfFrame( p, freqOf );
            return;
        }
        int      r = 0;
        uint16_t next = 0;
        if ( m_frame.m_grade >= PiecePendulum && m_frame.m_loopFill >= m_frame.m_loopLen && m_frame.m_loopLen > 0 )
        {   // the pendulum or the loop, round again
            const int i = m_frame.m_loopPos++ % m_frame.m_loopLen;
            next = m_frame.m_loop[i];
            r = m_frame.m_loopRoot[i];
        }
        else
        {
            next = nextFrameChord( false, r );
            if ( next != 0u && m_frame.m_grade >= PiecePendulum && m_frame.m_loopFill < m_frame.m_loopLen )
            {
                m_frame.m_loop[m_frame.m_loopFill] = next;
                m_frame.m_loopRoot[m_frame.m_loopFill] = r;
                ++m_frame.m_loopFill;
            }
        }
        if ( next == 0u )
        {
            m_frame.m_left = 10.0;
            return;
        }
        setFrameChord( next, r, p );
        if ( m_frame.m_grade <= PieceField ) m_frame.m_left = 1.0e9;
        retireOutOfFrame( p, freqOf );
    }
    /**
     * @brief Form (27.11.2026): the density a piece asks for where it stands -- Density at its height; at its edges
     *        Form times half of it fewer, but never under three voices (a chord with its third: thinned to two, sixty
     *        pieces in a hundred had no third, fifty-six without). The clock does the rest (formPace()). A follower
     *        reads its leader's piece: both conductors thin out and fill together.
     * @param[in] p  the knobs: Density, Form, Frame
     * @return the number of voices to aim at, 1 .. Slots
     */
    int formDensity( const BrainParams &p ) const
    {
        const int d = clampv( p.m_density, 1, Slots );
        if ( p.m_form <= 0.0f || !m_frame.m_on || p.m_frame <= 0.0f ) return d;
        const float cut = clampv( p.m_form, 0.0f, 1.0f ) * ( 1.0f - pieceArc() ) * std::max( 1.2f, 0.5f * static_cast<float>( d ) );
        return clampv( d - static_cast<int>( std::lround( cut ) ), std::min( d, 3 ), d );
    }
    /**
     * @brief Pace within its range.
     * @param[in] p  the knobs: Pace
     * @return 0.5 .. 4; 1 as before
     */
    static double paceOf( const BrainParams &p ) { return static_cast<double>( clampv( p.m_pace, 0.5f, 4.0f ) ); }
    /**
     * @brief Form's say over the clock (27.11.2026): the events gather where the piece stands highest -- at Form 1 the
     *        mean gap is half itself there and double at the piece's edges (Rate Breath's range), and since the number
     *        of voices settles at Hold over the gap, the piece fills and thins with it. The shortest gap between two
     *        decisions follows, or the height could not be had.
     * @param[in] p  the knobs: Form, Frame
     * @return the factor on the mean gap, 0.5 .. 2; 1 without Form or a frame
     */
    double formPace( const BrainParams &p ) const
    {
        if ( p.m_form <= 0.0f || !m_frame.m_on || p.m_frame <= 0.0f ) return 1.0;
        return std::pow( 2.0, static_cast<double>( clampv( p.m_form, 0.0f, 1.0f ) * ( 1.0f - 2.0f * pieceArc() ) ) );
    }
    /**
     * @brief Answer (27.11.2026): a conductor that follows another's frame answers its leader -- call and answer. When
     *        the leader's note begins, the follower's next decision is drawn in (Answer is the chance) to half its
     *        attack and two to eight seconds behind it. Drawn in only, never put off: a decision already nearer stays
     *        where it is (the frame's own hurry after a change of chord among them), so a leader that speaks often
     *        cannot silence its follower, and one that rests leaves the follower its own clock. Its dice are its own:
     *        at 0 nothing is drawn and nothing moves. (A second half, putting a decision off while the leader is
     *        silent, was written and never ran -- the timer is never at zero where this is called -- and is gone.)
     * @param[in] p  the knobs: Answer
     */
    void answerClock( const BrainParams &p )
    {
        if ( m_frameLeader == nullptr ) return;
        const double since = m_frameLeader->sinceOnset();
        if ( p.m_answer > 0.0f && since < m_answerSeen && m_answerRng.uniform() < p.m_answer )   // it has just spoken
        {
            const double least = 0.5 * static_cast<double>( p.attackFor( 0.7f ) ) + 2.0;   // the call has begun to swell
            m_timer = std::min( m_timer, std::min( 0.5 * tickSeconds( p ),
                                                   least + 6.0 * static_cast<double>( m_answerRng.uniform() ) ) );
        }
        m_answerSeen = since;   // kept while Answer is off too: turning it on answers the next call, not an old one
    }
    /**
     * @brief Whether the frame plays pieces: it is in force and leads (the follower takes the leader's).
     * @param[in] p  the knobs
     * @return true when the root moves only where a piece ends
     */
    bool framePieces( const BrainParams &p ) const
    {
        return m_frame.m_on && p.m_frame > 0.0f && m_frameLeader == nullptr;
    }
    /**
     * @brief A piece begins (27.11.2026, Rene's "Harmonik im (Dark) Ambient", measured on 56 albums whose pieces run
     *        into each other): its length drawn from theirs (a median of seven minutes, a quarter under five, a tenth
     *        over seventeen), its way of moving from theirs (a fifth stood still, a quarter moved little, the rest
     *        swung or went round) -- still on one chord, a field of the mode's tones (no leading note, no minor
     *        second over the pedal), a pendulum of two chords, a loop of three or four -- and in a dark piece whose
     *        scale has it, one time in two, the minor ninth over the pedal as a colour.
     * @param[in] opening  a new centre (its first chord on the centre's degree), or a new piece on the same one
     * @param[in] p        the knobs
     * @param[in] freqOf   frequency of a MIDI note in the engine's current scale
     * @tparam FreqFn  callable `double(int note)`
     */
    template <class FreqFnT>
    void beginPiece( bool opening, const BrainParams &p, FreqFnT &&freqOf )
    {
        drawPiece( p );
        if ( m_frame.m_figure > 0 )
        {
            setFigureChord( m_frame.m_loopPos++, p );
            retireOutOfFrame( p, freqOf );
            return;
        }
        int      r = 0;
        uint16_t chord = 0;
        if ( m_frame.m_grade == PieceField )
            chord = fieldOf( m_frame.m_scale );
        else if ( opening || m_frame.m_chord == 0u )
            chord = nextFrameChord( true, r );
        else if ( m_frame.m_grade >= PiecePendulum )
        {   // a new pendulum or loop sets out from the chord that stands
            chord = m_frame.m_chord;
            r = m_frame.m_root;
        }
        else
            chord = nextFrameChord( false, r );   // still: a new chord marks the new piece, then stands
        if ( chord == 0u ) chord = nextFrameChord( true, r );
        if ( chord == 0u )
        {
            m_frame.m_left = 10.0;
            return;
        }
        if ( m_frame.m_recalled )
        {   // an earlier piece's chords, from their first
            chord = m_frame.m_loop[0];
            r = m_frame.m_loopRoot[0];
            m_frame.m_loopPos = 1;
        }
        else if ( m_frame.m_grade >= PiecePendulum )
        {
            m_frame.m_loop[0] = chord;
            m_frame.m_loopRoot[0] = r;
            m_frame.m_loopFill = 1;
        }
        setFrameChord( chord, r, p );   // the same chord again too: its dwell starts afresh
        if ( m_frame.m_grade <= PieceField ) m_frame.m_left = 1.0e9;
        retireOutOfFrame( p, freqOf );
    }
    /**
     * @brief The chord of a piece that is a field: the mode's tones without its leading note and its minor second.
     * @param[in] scale  the mode, bit k for k semitones above the centre
     * @return the tones, the pedal among them; 0 where fewer than three are left
     */
    static uint16_t fieldOf( uint16_t scale )
    {
        const uint16_t tones = static_cast<uint16_t>( ( scale & ~( ( 1u << 11 ) | ( 1u << 1 ) ) ) | 1u );
        return bitsOf( tones ) < 3 ? static_cast<uint16_t>( 0 ) : tones;
    }
    /**
     * @brief What a piece is, drawn before its first chord: its length, its sections, its way of moving, its colour and
     *        its bass (beginPiece(), and takeThread(), whose chord is another conductor's).
     * @param[in] p  the knobs
     */
    void drawPiece( const BrainParams &p )
    {
        if ( p.m_shape >= 0 ) keepLoop();
        leaveFigure();
        static const double at[7] = { 0.0, 0.1, 0.25, 0.5, 0.75, 0.9, 1.0 };
        static const double len[7] = { 180.0, 216.0, 312.0, 426.0, 660.0, 1026.0, 1320.0 };
        // The opening piece is one of the shorter ones (27.11.2026): three to seven minutes, the lower half of the
        // albums' lengths. Drawn like any other it stood a median of fourteen minutes before the root first moved
        // (thirty-six library presets: 618 / 838 / 1042 s, six of them not within the hour), so a journey's step never
        // saw a second piece, nor did a listener trying a preset, nor a cast its second cast.
        const double u = static_cast<double>( m_frameRng.uniform() ) * ( m_frame.m_pieces == 0 ? 0.5 : 1.0 );
        int                 i = 1;
        while ( i < 6 && u > at[i] ) ++i;
        m_frame.m_pieceLeft = len[i - 1] + ( len[i] - len[i - 1] ) * ( u - at[i - 1] ) / ( at[i] - at[i - 1] );
        m_frame.m_pieceLen = m_frame.m_pieceLeft;
        ++m_frame.m_pieces;
        m_frame.m_sections = 0;   // M34
        m_frame.m_secLeft = 75.0 + 135.0 * static_cast<double>( m_sectionRng.uniform() );
        m_frame.m_pieceDue = false;
        m_frame.m_dueFor = 0.0;
        m_rootAsked = false;
        const float g = m_frameRng.uniform();
        // 27.11.2026, later: a tenth still, a fifth a field (they were a fifth and a quarter, as the albums' flux
        // read) -- an album's standing piece still moves in its sound, ours stood in both: "sehr, sehr statisch".
        m_frame.m_grade = g < 0.1f ? PieceStill : g < 0.3f ? PieceField : g < 0.65f ? PiecePendulum : PieceLoop;
        // A piece on one chord lasts three to six minutes at the most (M36, 30.11.2026): drawn like the others it stood
        // up to twenty-two -- the user, on a field piece: "Das klingt jetzt schon seit Minuten so." Its length from
        // the sections' dice, so the frame's own stream draws as before.
        if ( m_frame.m_grade <= PieceField )
        {
            const double most = StandingMinSeconds * ( 1.0 + static_cast<double>( m_sectionRng.uniform() ) );
            m_frame.m_pieceLeft = std::min( m_frame.m_pieceLeft, most );
            m_frame.m_pieceLen = m_frame.m_pieceLeft;
        }
        m_frame.m_loopLen =
            m_frame.m_grade == PiecePendulum ? 2 : m_frame.m_grade == PieceLoop ? 3 + static_cast<int>( m_frameRng.below( 2 ) ) : 0;
        m_frame.m_loopFill = 0;
        m_frame.m_loopPos = 0;
        m_frame.m_colour = 0;
        m_frame.m_bassWalks =
            p.m_bassMove > 0.0f && m_frame.m_grade >= PiecePendulum && m_frameRng.uniform() < p.m_bassMove;
        if ( m_frame.m_mood < 0 && ( ( m_frame.m_scale >> 1 ) & 1u ) != 0u && m_frameRng.uniform() < 0.5f )
            m_frame.m_colour = 2u;
        // a colour is the minor ninth over the CENTRE: over a bass on the fifth it would be a tritone, so such a
        // piece keeps its pedal (nothing is drawn for this)
        if ( m_frame.m_colour != 0u ) m_frame.m_bassWalks = false;
        drawFigure( p );
        drawPlan( p );
    }
    /**
     * @brief Keeps the chords of the piece that ends, for a later one to come back to them (recall()).
     */
    void keepLoop()
    {
        if ( !m_frame.m_on || m_frame.m_figure > 0 || m_frame.m_pieces <= 0 || m_frame.m_loopLen < 2 ||
             m_frame.m_loopFill < m_frame.m_loopLen )
            return;
        const int len = m_frame.m_loopLen;
        for ( auto &k : m_keep )
            if ( k.m_len == len && std::equal( k.m_chord, k.m_chord + len, m_frame.m_loop ) )
            {
                k.m_piece = m_frame.m_pieces;   // it has just been back
                return;
            }
        Kept &k = m_keep[m_kept++ % KeptMost];
        k = Kept{};
        k.m_len = len;
        k.m_piece = m_frame.m_pieces;
        for ( int i = 0; i < len; ++i )
        {
            k.m_chord[i] = m_frame.m_loop[i];
            k.m_root[i] = m_frame.m_loopRoot[i];
        }
    }
    /**
     * @brief One piece in three that swings or goes round takes an earlier one's chords, not the last two pieces', where
     *        this mode has all their tones. Four fifths of the songs that were counted hold a third of new material or
     *        less; a machine that only ever goes on is heard to wander.
     */
    void recall()
    {
        m_frame.m_recalled = false;
        if ( m_frame.m_grade < PiecePendulum || m_frame.m_figure > 0 || m_kept == 0 ) return;
        if ( !( m_planRng.uniform() < RecallShare ) ) return;
        int fit[KeptMost], n = 0;
        for ( int i = 0; i < std::min( m_kept, KeptMost ); ++i )
        {
            const Kept &k = m_keep[i];
            uint32_t    all = 0;
            for ( int c = 0; c < k.m_len; ++c ) all |= k.m_chord[c];
            if ( k.m_len >= 2 && k.m_piece + 2 < m_frame.m_pieces && ( all & ~static_cast<uint32_t>( m_frame.m_scale ) ) == 0u )
                fit[n++] = i;
        }
        if ( n == 0 ) return;
        const Kept &k = m_keep[fit[m_planRng.below( n )]];
        m_frame.m_loopLen = m_frame.m_loopFill = k.m_len;
        m_frame.m_grade = k.m_len == 2 ? PiecePendulum : PieceLoop;
        for ( int c = 0; c < k.m_len; ++c )
        {
            m_frame.m_loop[c] = k.m_chord[c];
            m_frame.m_loopRoot[c] = k.m_root[c];
        }
        m_frame.m_recalled = true;
    }
    /**
     * @brief The piece's plan (31.12.2026), drawn before its first note and known to everything that plays: its shape,
     *        its light, who steps out of it and when, how it ends. From a stream of its own; without Form or with
     *        BrainParams::m_shape at -1 nothing is drawn and a piece is as it was.
     * @param[in] p  the knobs: Form, Shape, Rests, the register, the stay
     */
    void drawPlan( const BrainParams &p )
    {
        m_frame.m_shape = 0;
        m_frame.m_awayFrom[0] = m_frame.m_awayTo[0] = m_frame.m_awayFrom[1] = m_frame.m_awayTo[1] = 0.0f;
        m_frame.m_bassFrom = m_frame.m_bassTo = 0.0f;
        m_frame.m_bassAway = m_frame.m_recalled = false;
        m_frame.m_nearLeft = 0.0;
        m_frame.m_nearOn = true;
        if ( p.m_shape < 0 || p.m_form <= 0.0f ) return;
        auto between = [this]( float lo, float hi ) { return lo + ( hi - lo ) * m_planRng.uniform(); };
        // ---- how long. A step's last piece ends where the step does; a rest of under three minutes is no piece.
        if ( p.m_stay > 0.0 )
        {
            m_frame.m_pieceLen *= clampv( std::sqrt( p.m_stay / LongStaySeconds ), 1.0, 1.6 );   // a night's are longer
            const double least = StandingMinSeconds;
            if ( p.m_stay < 2.0 * least || m_frame.m_pieceLen > p.m_stay - 0.5 * least )
                m_frame.m_pieceLen = std::max( 60.0, p.m_stay );
            else if ( p.m_stay - m_frame.m_pieceLen < least )
                m_frame.m_pieceLen = p.m_stay - least;
        }
        m_frame.m_pieceLeft = m_frame.m_pieceLen;
        const double len = m_frame.m_pieceLen;
        const bool   opening = m_frame.m_pieces == 1;
        // ---- which shape
        if ( p.m_shape > 0 )
            m_frame.m_shape = std::min( p.m_shape, SHAPE_COUNT - 1 );
        else
        {
            //                                  -     arch  level grow  weath waves valley plat  period
            static const float w[SHAPE_COUNT] = { 0.0f, 0.22f, 0.13f, 0.14f, 0.15f, 0.13f, 0.07f, 0.12f, 0.04f };
            float              wt[SHAPE_COUNT], total = 0.0f;
            for ( int i = 1; i < SHAPE_COUNT; ++i )
            {
                wt[i] = i == m_lastShape[0] || i == m_lastShape[1] ? 0.0f : w[i];
                if ( len < 300.0 && ( i == SHAPE_WAVES || i == SHAPE_VALLEY || i == SHAPE_PLATEAU ) ) wt[i] = 0.0f;
                if ( i == SHAPE_PERIOD ) wt[i] *= m_frame.m_grade <= PieceField ? 3.0f : 0.6f;   // it wants one ground
                if ( opening && ( i == SHAPE_GROWTH || i == SHAPE_PLATEAU || i == SHAPE_PERIOD ) ) wt[i] = 0.0f;
                total += wt[i];
            }
            float u = m_planRng.uniform() * total;
            int   pick = SHAPE_ARCH;
            for ( int i = 1; i < SHAPE_COUNT; ++i )
                if ( wt[i] > 0.0f )
                {
                    pick = i;
                    if ( ( u -= wt[i] ) < 0.0f ) break;
                }
            m_frame.m_shape = pick;
        }
        m_lastShape[1] = m_lastShape[0];
        m_lastShape[0] = m_frame.m_shape;
        m_frame.m_peak = between( 0.35f, 0.85f );
        // Its light goes another way than its height: not the hump under an arch, not the fall of a weathering.
        m_frame.m_light = m_planRng.below( 5 );
        if ( ( m_frame.m_shape == SHAPE_ARCH && m_frame.m_light == 2 ) || ( m_frame.m_shape == SHAPE_WEATHERING && m_frame.m_light == 1 ) ||
             ( m_frame.m_shape == SHAPE_GROWTH && m_frame.m_light == 0 ) || ( m_frame.m_shape == SHAPE_VALLEY && m_frame.m_light == 3 ) )
            m_frame.m_light = 4;
        // Its bass a third way. Nothing is drawn for it: the notes are the same with it and without.
        for ( int k = 0; k < 4; ++k )
        {
            const int low = ( m_frame.m_light + 1 + ( m_frame.m_pieces + k ) % 4 ) % 5;
            const bool same = ( m_frame.m_shape == SHAPE_ARCH && low == 2 ) || ( m_frame.m_shape == SHAPE_WEATHERING && low == 1 ) ||
                              ( m_frame.m_shape == SHAPE_GROWTH && low == 0 ) || ( m_frame.m_shape == SHAPE_VALLEY && low == 3 ) ||
                              ( m_frame.m_shape == SHAPE_WAVES && low == 4 );
            m_frame.m_low = low;
            if ( !same ) break;
        }
        m_frame.m_width = ( m_frame.m_low + 1 + m_frame.m_pieces % 4 ) % 5;
        if ( m_frame.m_width == m_frame.m_light ) m_frame.m_width = ( m_frame.m_width + 1 ) % 5;
        if ( m_frame.m_width == m_frame.m_low ) m_frame.m_width = ( m_frame.m_width + 1 ) % 5;
        recall();
        // ---- who steps out
        const float rests = clampv( p.m_rests, 0.0f, 1.0f );
        if ( rests <= 0.0f ) return;
        const bool gone = m_away;   // the piece before ended without it: then it is back soon, or both edges were bare
        auto       rest = [&]( int i, float from, float to )
        {   // three quarters of a minute at the least, or no one hears that someone was gone
            if ( gone && from <= 0.0f ) to *= 0.4f;
            if ( static_cast<double>( to - from ) * len < 45.0 ) return;
            m_frame.m_awayFrom[i] = from;
            m_frame.m_awayTo[i] = to;
        };
        if ( m_planRng.uniform() < std::min( 1.0f, 1.7f * rests ) )
        {
            const float a = m_planRng.uniform(), b = m_planRng.uniform();
            switch ( m_frame.m_shape )
            {
                case SHAPE_GROWTH: rest( 0, 0.0f, 0.3f + 0.2f * a ); break;
                case SHAPE_WEATHERING: rest( 0, 0.55f + 0.15f * a, 1.0f ); break;
                case SHAPE_WAVES:
                    rest( 0, 0.2f + 0.03f * a, 0.33f + 0.04f * b );
                    rest( 1, 0.45f + 0.03f * a, 0.58f + 0.04f * b );
                    break;
                case SHAPE_VALLEY: rest( 0, 0.33f + 0.06f * a, 0.62f + 0.08f * b ); break;
                case SHAPE_PLATEAU:
                    rest( 0, 0.0f, 0.18f + 0.05f * a );
                    rest( 1, 0.84f + 0.04f * b, 1.0f );
                    break;
                case SHAPE_PERIOD: rest( 0, 0.0f, 0.42f + 0.08f * a ); break;
                case SHAPE_LEVEL:
                {
                    const float from = 0.18f + 0.3f * a;
                    rest( 0, from, from + 0.25f + 0.15f * b );
                    break;
                }
                default:   // the arch: it comes in on the way up and leaves on the way down
                    if ( !opening ) rest( 0, 0.0f, 0.3f * m_frame.m_peak + 0.15f * a );
                    rest( 1, 1.0f - ( 0.35f + 0.3f * b ) * ( 1.0f - m_frame.m_peak ), 1.0f );
                    break;
            }
        }
        // The bass: gone for one to two and a half minutes, back towards the height -- never while the second conductor
        // rests, and not where the register ends before the body of the sound begins.
        const double top = m_frame.m_centreHz * std::exp2( static_cast<double>( std::max( p.m_low, p.m_high ) - m_frame.m_centre ) / 12.0 );
        if ( len >= 240.0 && top >= 3.0 * FrameSubHz && m_planRng.uniform() < BassRestOdds * rests )
        {
            const float width = static_cast<float>( std::min( 60.0 + 90.0 * static_cast<double>( m_planRng.uniform() ), 0.35 * len ) / len );
            for ( int attempt = 0; attempt < 6; ++attempt )
            {
                const float from = between( 0.15f, 0.8f - width ), to = from + width;
                bool        free = true;
                for ( int i = 0; i < 2; ++i )
                    free = free && !( m_frame.m_awayTo[i] > m_frame.m_awayFrom[i] && from < m_frame.m_awayTo[i] && to > m_frame.m_awayFrom[i] );
                if ( !free ) continue;
                m_frame.m_bassFrom = from;
                m_frame.m_bassTo = to;
                break;
            }
        }
        // The foreground in episodes; a piece begins between two of them, or in one where it is thin.
        m_frame.m_nearOn = m_planRng.uniform() < 0.4f;
        m_frame.m_nearLeft = static_cast<double>( between( 45.0f, 150.0f ) );
    }

    Frame               m_frame;                   ///< the harmonic frame in force (stepFrame())
    const ClusterBrain *m_frameLeader = nullptr;   ///< the conductor whose frame this one keeps to (followFrame())
    Rng                 m_frameRng;                ///< the frame's own stream, seeded by reset()
    Rng                 m_answerRng;               ///< Answer's own stream (answerClock())
    Rng                 m_sectionRng;              ///< the sections' own stream (M34), seeded by reset()
    Rng                 m_figureRng;               ///< the figures' own stream (drawFigure())
    int                 m_lastFigure = 0;          ///< the figure of the last piece that had one, 0 none yet
    Rng                 m_planRng;                 ///< the plan's own stream (drawPlan())
    int                 m_lastShape[2] = {};       ///< the shapes of the two pieces before, the last first
    float               m_bassPresence = 1.0f;     ///< bassPresence() before its smoothing
    float               m_bassSwell = 0.0f;        ///< bassSwellDb()
    float               m_tone = 0.0f;             ///< toneDb()
    float               m_wide = 0.0f;             ///< wideDb()
    bool                m_away = false;            ///< a follower: it rests (secondAway()), noticed
    /** @brief One earlier piece's way round its chords. */
    struct Kept
    {
        uint16_t m_chord[4] = {};   ///< the chords above their centre
        int      m_root[4] = {};    ///< their roots
        int      m_len = 0;         ///< how many, 2 .. 4
        int      m_piece = 0;       ///< the piece they were last played in
    };
    static constexpr float RecallShare = 0.6f;   ///< of the pieces that could take an earlier one's chords, so many do: about one an hour
    static constexpr int KeptMost = 5;    ///< a listener's evening holds three to five things to come back to
    Kept                 m_keep[KeptMost];   ///< the loops of earlier pieces, for one to return (recall())
    int                  m_kept = 0;         ///< loops kept since reset()
    double              m_answerSeen = 1.0e9;      ///< the leader's seconds since its last onset, a tick ago

    Slot   m_slots[Slots];          ///< the cluster: one voice per slot, note -1 when empty
    double m_otherHz[OtherMax] = {};   ///< the other conductor's notes as they sound, Hz (listenTo()): slots and Overlap,
                                       ///< then another instrument's (hearAlso())
    int    m_otherCount = 0;        ///< how many of them (0: it hears no other)
    int    m_heardCount = 0;        ///< of them, the last ones another instrument sounds (hearAlso()); 0 without
    double m_fadeHz[2 * Slots] = {};   ///< the notes of the engine fading out, Hz (hearFading())
    int    m_fadeCount = 0;            ///< how many of them (0 outside a crossfade)
    double m_floorHz[FloorMax] = {};   ///< the engine's floor under the conductor, Hz (hearFloor())
    int    m_floorCount = 0;           ///< how many of them
    mutable Rng
        m_rng;   ///< the conductor's own random stream, seeded by reset(); mutable so that chooseNote() can add its little life while const
    static constexpr int Ring = 16;   ///< places in the deja-vu ring; Loop may use fewer
    int                  m_ring[Ring] = {
                         -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1
    };   ///< the deja-vu ring: the last notes chosen, -1 for an empty place
    int    m_ringPos = 0;    ///< the place the last choice was written to
    double m_excite = 0.0;   ///< Cascade: the rate's excitation, in multiples of the base rate
    float  m_ic[12] = {};    ///< Homeostat: fading histogram of chosen interval classes
    int m_lastNote = -1;   ///< the note chosen before this one, for the interval histogram and Smooth; -1 after reset()
    float m_lastLean = 0.0f;   ///< the homeostat's lean as of the last decision, for lean() and the Free-mode draw
    /**
     * @name The clocks the guards read (12.09.2026)
     *
     * The clocks the guards read (12.09.2026). Seconds since the last onset and the last release,
     * and the moment each of the 128 pitches was last let go. The running clock starts at a
     * million seconds rather than at zero so that a zeroed stamp reads as "long ago": every pitch
     * is free before it has ever sounded, without filling 128 entries by hand.
     * @{ */
    /** @brief Seconds since the last onset, and seconds since the last release. */
    double m_sinceOn = 1.0e9,
           m_sinceOff =
               1.0e9;   ///< seconds since the last onset and since the last release; huge until something has happened
    double m_now = 1.0e6;            ///< the running clock in seconds, from a million at reset()
    static constexpr double TailWait = 16.0;   ///< seconds a full chord stands for want of a tone no tail rubs with
    double       m_tailWaited = 0.0;           ///< of them spent since the first candidate refused after an onset
    mutable bool m_tailAsked = false;          ///< whether one was refused since the last onset
    static constexpr double TailDb = 26.0;   ///< a note let go counts until it has fallen this far
    static constexpr int    MaxTails = 24;   ///< the notes let go that are kept, at most
    /** @brief A note held at the last tick, to see it go. */
    struct Was
    {
        int    m_note = -1;    ///< the key
        double m_hz = 0.0;     ///< its pitch then, Hz
    };
    Tail m_tails[MaxTails];             ///< this conductor's notes that sound out, the oldest first
    int  m_tailCount = 0;               ///< how many
    Tail m_otherTails[MaxTails];        ///< the other conductor's (listenTo())
    int  m_otherTailCount = 0;          ///< how many
    Was  m_was[2 * Slots];              ///< the notes held at the last tick
    int  m_wasCount = 0;                ///< how many
    double m_pitchOffAt[128] = {};   ///< m_now at the moment each MIDI pitch was last let go, 0 for never
    /** @} */
    /**
     * @name The breath behind the event rate
     *
     * The breath behind the event rate: two sines whose periods stand in the golden ratio, so the
     * sum never repeats within a piece and the tide does not become a pulse.
     * @{ */
    double m_breathPhase = 0.0;   ///< phase of the slower sine in cycles of Breath Period; wraps at a million
    float  m_breathValue =
        0.0f;   ///< the breath's current value, -1 .. 1, applied as an exponent of two to the mean gap
    /** @} */
    double m_densityNow = -1.0;      ///< the density actually in force; negative until the first tick
    double m_densityTarget = -1.0;   ///< the density the glide is heading for, the knob's value
    double m_densityStep = 0.0;      ///< voices per second while a change is being carried out
    double m_silenceLeft = 0.0;      ///< seconds of planned pause still to run
    /** @brief Hold Onsets and Hold Root, as the near layer last set them. */
    bool m_onsetHold = false, m_rootHold = false;   ///< the foreground's asks (holdOnsets, holdRoot)
    bool m_ringingOut = false;                      ///< on its way out of a step (ringOut)
    static constexpr double BassWaitSeconds = 30.0;   ///< how long askBass() looks for a note
    double                  m_bassLeft = 0.0;         ///< of that, still to go; 0: not asked
    double                  m_bassTry = 0.0;          ///< seconds to the next look
    int      m_threadSerial = -1;                   ///< the chord last taken from another (takeThread)
    int      m_threadCentre = -1;                   ///< the root last taken from another (takeThread)
    uint16_t m_threadMode = 0;                      ///< the other's mode as this tuning has it (leadThread)
    uint16_t m_threadChord = 0;                     ///< its chord as this tuning has it (leadThread)
    // ---- root and long form
    int    m_homeRoot = 48;   ///< the root the night began on
    bool   m_homeCall = false;   ///< setHome() named another key and the frame has not gone there yet
    double m_age = 0.0;       ///< seconds since the conductor was reset
    double m_rootAge = 0.0;   ///< seconds since the root last moved
    bool   m_rootAsked = false;   ///< wanderRoot() got past its floor since the piece ended (27.11.2026)
    /** @brief The changeover's destination root, and the root it leaves. */
    int    m_pivotTo = -1,
           m_pivotOld = -1;     ///< the changeover's destination root and the root it leaves; -1 when none is running
    double m_pivotLeft = 0.0;   ///< seconds left of the changeover window
    bool   m_pivotAnnounced = false;   ///< the changeover's pivot tone has been looked for (found or not)
    int    m_pivotTones = 0;           ///< changeovers that found a tone belonging to both roots
    int    m_rootMoves = 0;            ///< times the root was sent somewhere else
    bool   m_settled = false;          ///< the cluster has once stood at its density: the exposition is over
    int    m_extraHeard =
        -1;   ///< Chords: the voice being exchanged, out of its slot for the vote, still heard by the rules
    const char *m_holdWhy = "hold";   ///< what the last holdFor() did, "hold" or "hold_layers", for M_OffWhy only
    double      m_holdDrawn = 0.0;    ///< the last holdFor()'s draw before Layers scaled it, for keepArrival()
    int m_pivotTone = -1;   ///< the pivot tone the running changeover began, for BrainParams::ArrivePivot; -1 when none
    /**
     * @brief Chords: a voice that has been exchanged keeps sounding until the one replacing it has been
     * in the air for Overlap seconds (R5.4), and only then is let go.
     *
     * Its slot has gone to the
     * arriving note, so it waits here -- and while it waits it still counts as sounding.
     */
    struct Leaving
    {
        int         m_note = -1;            ///< the MIDI note sounding out its overlap, -1 for an empty place
        double      m_in = 0.0;             ///< seconds until it may be let go
        const char *m_why = "exchange";     ///< why it left its slot, for M_OffWhy only
        double      m_age = 0.0;            ///< seconds it had sounded when it left its slot, for M_OffWhy only
    };
    Leaving m_leaving[Slots];   ///< the voices on their way out, one place per slot at most
    float   m_degreeBias[12] = {
        1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f
    };   ///< Degree Swap: a weight per interval class over the root, 1 until a root change swaps a third or a sixth (0.25 against 1.6)
    /** @brief One entry of the constellation memory. */
    struct Memo
    {
        uint32_t m_key;   ///< the chordKey() of the constellation
        double   m_at;    ///< m_now when it last sounded
    };
    /**
     * @brief One entry per constellation, kept from the last moment it sounded.
     *
     * An hour has a hundred to
     * two hundred of them, and at 48 the ring overwrote entries younger than the memory: a chord
     * three minutes gone came back, twice an hour under the rules at full. Thirty minutes of
     * memory at the rule book's rates want a few hundred.
     */
    static constexpr int MemoSize = 256;
    Memo                 m_memo[MemoSize] = {};   ///< the constellation memory, a ring of MemoSize entries
    int                  m_memoHead = 0;          ///< the next place of the ring a new constellation takes
    double               m_timer = 1.0;           ///< seconds until the next decision, run down by advanceTimer()
    double               m_timerMean = 0.0;   ///< the rate the standing wait was drawn against, so it can be rescaled
    bool                 m_filling = false;   ///< fill the cluster at speed, then go back to the event rate
    /// A Chords exchange that found nothing tries again relaxed (29.11.2026): 1 waives the constellation memory (the
    /// rests stay), 2 tries every voice (and its last step opens the register an octave upward). 0 everywhere else.
    /// The frame stays a veto at every step (30.11.2026): 2 had made it a leaning above 200 Hz, and with the rest of
    /// thirty seconds again (M31) a quick conductor that had let the mode's tones go found nothing in the frame and
    /// took what was left -- 211 of 387 presets of Empyrean's bank struck nine to eleven pitch classes in a minute
    /// (Labyrinths: "klingt nicht harmonisch"), none with the veto, the onsets a minute 22.6 -> 22.0 (median).
    int                  m_relax = 0;
    bool                 m_topUp = false;     ///< the fill is a top-up (topUp): at TopUpSeconds a note, not 0.35
    static constexpr int    MinVoices = 4;        ///< the conductor tops up to min(Density, this) (28.11.2026)
    static constexpr double TopUpSeconds = 4.0;   ///< a top-up's note to note, at the most (tickSeconds)
    int                  m_root = 48;         ///< the root the cluster is built around, MIDI
    bool m_wasOn = false;           ///< the conductor was on at the last tick, so a switch-off releases the voices once
    bool m_stepRequested = false;   ///< requestStep() has asked for an exchange that has not happened yet
    static constexpr int Recent = 8;            ///< Chords: the notes that left, most recent first-ish
    float                m_pcWeight[12] = {};   ///< how long each pitch class has been sounding, faded
    KeyProfile           m_profile;             ///< the scale's own key profile, as refreshProfile() last made it (F1)
    bool                 m_profileModal = false;   ///< the key is found against m_profile rather than major and minor
    bool                 m_keyless = false;        ///< the scale does not repeat at the octave: no key at all (F6)
    int                  m_recent[Recent] = {
                         -1, -1, -1, -1, -1, -1, -1, -1
    };   ///< Chords: the notes that left recently, a ring of Recent, -1 for empty
    int m_recentHead = 0;   ///< the next place of that ring
};

}   // namespace ambient
