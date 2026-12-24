/**
 * @file Effects.h
 * @brief Stereo effects.
 *
 * ```{.unparsed}
 *   Ensemble    modulated three-tap chorus
 *   StereoDelay asymmetric L/R delay with cross-feed and damping (time-based width)
 *   Reverb      8-line feedback delay network with diffusion, damping, freeze,
 *               L/R asymmetry and a tail high-cut (the dark "infinite background")
 *   MidSide     mono bass below a crossover, gentle side upper-mid lift, width
 * ```
 * Buffers are allocated in prepare() only.
 *
 * The list above is the file as it began; the classes that joined it later each carry their own
 * account: Unmask (the far bus ducked band by band under the near bus), Patina (the master's age),
 * Diffuser (the swell in front of the reverb), HaasBand (the frequency-selective Haas widener) and
 * EarlyRoom (the first reflections of a shoebox from its geometry). The Ensemble has grown two
 * more modes beside the chorus, the Reverb three beside the classic network. Every class here is
 * prepared once with the rate, set once a block from the parameters and run on the audio thread
 * with a stereo block; none allocates after prepare(). ringRead(), the fractional read behind a
 * write index that every delay line here uses, sits between them.
 *
 * The granular cloud of the far plane lives in Cloud.h.
 * @author Rene Weller
 */
#pragma once
#include "Dsp.h"
#include "Oversample.h"
#include <vector>

namespace ambient
{

/**
 * @brief The widener of a plane: a three-tap chorus, a microshift or a velvet-noise decorrelator.
 *
 * Both channels go through one of three ways of widening (setMode), wet against dry by Mix; Depth
 * and Rate mean something different in each. At Mix 0 the delay lines are still fed, so the effect
 * has its history when it comes back, but nothing else is computed.
 */
class Ensemble
{
public:
    /**
     * @brief Sizes the delay lines (0.45 s: the chorus taps and the microshifter's longest read) and clears them.
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate );
    /**
     * @brief The three knobs, once a block; what they mean depends on the mode.
     * @param[in] mix     0 .. 1 wet against dry; 0 skips everything but feeding the lines
     * @param[in] depth   Chorus: the sweep, 6 ms at 1. Microshift: the detune, 12 cents at 1. Velvet: how much of the
     *                    30 ms sequence is used, 0.1 .. 1
     * @param[in] rateHz  Chorus: the LFO rate in Hz (each tap at its own multiple). Microshift: a very slow wander of
     *                    the detune. Velvet: unused
     */
    void set( float mix, float depth, float rateHz )
    {
        m_mix = mix;
        m_depth = depth;
        m_rate = rateHz;
    }
    /**
     * @brief Which of the three ways of widening runs.
     *
     * Chorus (0) is the three modulated taps this has always been. Microshift (1) is the other
     * way a mix engineer widens a drone: the two channels are detuned by a few cents in opposite
     * directions and delayed by different amounts, with nothing modulated. It survives a mono
     * sum -- two channels a few cents apart are never at a fixed phase, so there is no comb to
     * cancel into -- where a deep chorus at 13 to 22 ms is exactly a comb filter waiting to be
     * summed. Depth becomes the detune in cents, Rate a very slow wander of it.
     * Velvet (2) is the third way, and the one the decorrelation literature settled on
     * (Valimaki, Alary and Politis 2017): each channel is convolved with its own sparse
     * random impulse response -- a few hundred impulses of +-1 a second, one per equal
     * interval at a random position inside it, which is "velvet noise". A sparse sequence of
     * signed unit impulses has a flat magnitude response, so the two channels come out
     * decorrelated without being coloured, and nothing is modulated, so nothing warbles.
     * @param[in] mode  0 Chorus, 1 Microshift, 2 Velvet
     */
    void setMode( int mode ) { m_mode = mode; }
    /**
     * @brief Runs a block in place through the current mode.
     * @param[in,out] L  left channel, n samples, replaced by the mix
     * @param[in,out] R  right channel, likewise
     * @param[in]     n  samples in the block
     */
    void process( float *L, float *R, int n );

private:
    /**
     * @brief The chorus: three taps at 13, 17 and 22 ms, each swept by its own LFO, the right channel a quarter cycle
     *        on.
     * @param[in,out] L  left channel, in place
     * @param[in,out] R  right channel
     * @param[in]     n  samples in the block
     */
    void processChorus( float *L, float *R, int n );
    /**
     * @brief The microshift: two delay-line pitch shifters, +c cents on the left and -c on the right, at 11 and 19 ms.
     *
     * The read pointer travels 200 ms and hands over to a second tap in a 25 ms cross-fade, so the
     * shifter is a plain delay line at a slowly changing delay rather than a two-tap comb (see
     * Effects.cpp for the measurement behind that).
     * @param[in,out] L  left channel, in place
     * @param[in,out] R  right channel
     * @param[in]     n  samples in the block
     */
    void processShift( float *L, float *R, int n );
    /**
     * @brief The velvet-noise decorrelator: each channel convolved with its own sparse sequence of +-1 impulses.
     *
     * Builds the sequences on first use. Depth shortens the sequence; the gain is renormalised for
     * the taps in use.
     * @param[in,out] L  left channel, in place
     * @param[in,out] R  right channel
     * @param[in]     n  samples in the block
     */
    void processVelvet( float *L, float *R, int n );
    /**
     * @brief Draws the two velvet sequences: VelvetTaps impulses over 30 ms, one per equal interval at a random
     *        position, signs at random.
     * @param[in] seed  seeds the draw (a fixed constant, so the sequences are the same on every machine)
     */
    void buildVelvet( uint64_t seed );
    static constexpr int VelvetTaps = 96;                    ///< impulses per channel
    int                  m_velvetPos[2][VelvetTaps] = {};    ///< where each impulse sits, in samples
    float                m_velvetSign[2][VelvetTaps] = {};   ///< +-1, with the 1/sqrt(N) gain folded in
    int                  m_velvetLen = 0;                    ///< the sequence's length in samples
    std::vector<float>   m_bufL,                             ///< the left delay line, a power-of-two ring
        m_bufR;                                              ///< the right delay line
    int m_mask = 0,                                          ///< ring size - 1
        m_w = 0;                                             ///< the write index, shared by both lines
    double m_sr = DefaultSampleRate;                         ///< sample rate in Hz
    double m_ph[3] = { 0.0, 0.33, 0.66 };   ///< the chorus LFOs' phases in cycles, one per tap, staggered
    float  m_mix = 0.4f,                    ///< wet against dry
        m_depth = 0.4f,                     ///< the Depth knob
        m_rate = 0.2f;                      ///< the Rate knob in Hz
    int m_mode = 0;                         ///< 0 chorus, 1 microshift, 2 velvet
    /**
     * @name Microshift state: the two shifters' window phases and the slow wander of the detune.
     * @{ */
    double m_shPh[2] = { 0.0, 0.5 };   ///< where each channel's read pointer is in its 200 ms ramp, 0 .. 1
    double m_wanderPh = 0.0;           ///< the phase of the detune's wander, in cycles
    /** @} */
};

/**
 * @brief Asymmetric stereo delay with cross-feed, damping, an absorption band and a duck on the loop's brightness.
 *
 * Two delay lines whose times glide to their targets and wander by 0.3 ms; the feedback of each
 * side is a blend of its own and the other's output (cross), low-passed (damping) and, with
 * absorb up, band-limited harder the higher the feedback. Wet only: the caller mixes.
 */
class StereoDelay
{
public:
    /**
     * @brief Sizes the delay lines for 4 s and clears them.
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate );
    /**
     * @brief The delay's settings, once a block.
     *
     * absorb: with it up, the loop also loses its low end and its high cut sinks as the feedback
     * rises, so long echoes drown into a fog instead of merely getting quieter.
     * @param[in] timeL     left delay in seconds, 0.001 .. 4
     * @param[in] timeR     right delay in seconds, 0.001 .. 4
     * @param[in] feedback  loop gain, 0 .. 0.98
     * @param[in] cross     0 .. 1: how much of each side's feedback comes from the other side
     * @param[in] damping   0 .. 1: the one-pole low pass in the loop, from open to a coefficient of 0.1
     * @param[in] absorb    0 .. 1: at full feedback and full absorb the loop keeps 320 Hz .. 1 kHz
     */
    void set( float timeL, float timeR, float feedback, float cross, float damping, float absorb = 0.0f );
    /**
     * @brief How far the loop's brightness is pulled down while the input is loud.
     *
     * Duck: how far the loop's high cut is pulled down while the input is loud. The idea is the
     * one the far reverb's Unmask already uses -- get out of the way of the thing being played --
     * applied to the echoes: a fresh attack should not have to fight the brightness of the last
     * one's tail. At 0 the loop behaves exactly as it did.
     * @param[in] amount  0 .. 1; the duck is driven by the input's level over its own slow average, so a drone ducks
     *                    nothing
     */
    void setDuck( float amount ) { m_duck = clampv( amount, 0.0f, 1.0f ); }
    /** @brief Empties the lines and the filters' and the duck's memory; the times and settings stay (a panic). */
    void clear();
    /**
     * @brief Writes the wet signal only; the caller mixes it.
     * @param[in]  inL   left input, n samples
     * @param[in]  inR   right input
     * @param[out] wetL  receives the left echoes
     * @param[out] wetR  receives the right echoes
     * @param[in]  n     samples in the block
     */
    void process( const float *inL, const float *inR, float *wetL, float *wetR, int n );

private:
    std::vector<float> m_bufL,          ///< the left delay line, a power-of-two ring
        m_bufR;                         ///< the right delay line
    int m_mask = 0,                     ///< ring size - 1
        m_w = 0;                        ///< the write index, shared by both lines
    double m_sr = DefaultSampleRate;    ///< sample rate in Hz
    float  m_tL = 0,                    ///< the left delay asked for, in samples
        m_tR = 0,                       ///< the right delay asked for
        m_tLcur = 0,                    ///< the left delay as it glides (0 before the first set())
        m_tRcur = 0;                    ///< the right delay as it glides
    float m_fb = 0.5f,                  ///< loop gain
        m_cross = 0.3f,                 ///< the cross-feed, 0 .. 1
        m_lpc = 0.5f;                   ///< the damping one-pole's coefficient, 1 - 0.9 damping
    float m_lpL = 0,                    ///< the damping low pass's state, left
        m_lpR = 0;                      ///< and right
    float m_absorb = 0.0f,              ///< the Absorb knob
        m_hpc = 0.0f,                   ///< the absorption band's low-cut coefficient
        m_lpc2 = 1.0f;                  ///< the absorption band, from feedback and absorb
    float m_loL = 0,                    ///< the absorption low cut's state, left
        m_loR = 0,                      ///< and right
        m_hiL = 0,                      ///< the absorption high cut's state, left
        m_hiR = 0;                      ///< and right
    float m_duck = 0.0f,                ///< the Duck knob
        m_duckEnv = 0.0f,               ///< the input's slow average, about 3.5 s
        m_duckFast = 0.0f;              ///< how much, and the two envelopes driving it
    double m_modPh[2] = { 0.0, 0.5 };   ///< the phases of the two delays' slow wander (0.07 and 0.053 Hz), in cycles
};

/**
 * @brief The long loop (20.10.2026, from Empyrean): Robert Rich's sleep concerts laid loops on a long delay under the field recordings
 *        -- an Electro-Harmonix 16-second delay then: play into it, let it circle, a drone under it.
 *
 * A stereo delay of 4 .. 16 s fed with the dry voices. Every round passes a low pass (Tone), a gentle saturation
 * (Drive, level-matched) and a high pass at 20 Hz against what a round of saturation leaves at DC, so the loop grows
 * a little darker and softer each time round -- at a feedback of 0.9 it loses 0.92 dB a round, the highs much faster:
 * the fundamental stands for minutes, the attack is gone after a few rounds. The right side is a 23rd longer than
 * the left, so the two rounds drift apart and the loop stays wide without a Haas delay (which would comb in mono).
 * A new time glides in over about two seconds, as a tape's speed would. Wet only: the caller mixes.
 */
class LongLoop
{
public:
    /**
     * @brief Sizes the delay lines for 16.5 s and clears them.
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate );
    /**
     * @brief The loop's settings, once a block.
     * @param[in] seconds   the left side's time, 4 .. 16 s (the right is a 23rd longer)
     * @param[in] feedback  the loop gain, 0 .. 0.98
     * @param[in] toneHz    the low pass in the loop, Hz
     * @param[in] drive     0 .. 1: the saturation in the loop (0: none)
     */
    void set( float seconds, float feedback, float toneHz, float drive );
    /**
     * @brief Writes the wet signal only; the caller mixes it.
     * @param[in]  inL   left input, n samples
     * @param[in]  inR   right input
     * @param[out] wetL  receives the left loop
     * @param[out] wetR  receives the right loop
     * @param[in]  n     samples in the block
     */
    void process( const float *inL, const float *inR, float *wetL, float *wetR, int n );
    /** @brief Empties the loop. */
    void clear();

private:
    std::vector<float> m_bufL;           ///< the left line, a power-of-two ring
    std::vector<float> m_bufR;           ///< the right line
    int                m_mask = 0;       ///< ring size - 1
    int                m_w = 0;          ///< the write index, shared by both lines
    double             m_sr = DefaultSampleRate;   ///< sample rate in Hz
    float              m_t = 0.0f;       ///< the left time asked for, in samples
    float              m_tCur = 0.0f;    ///< the left time as it glides (0 before the first set())
    float              m_glide = 0.0f;   ///< the glide's step per sample (about two seconds)
    float              m_fb = 0.9f;      ///< the loop gain
    float              m_lpc = 0.3f;     ///< the loop's low pass coefficient
    float              m_drive = 0.0f;   ///< the saturation's gain into tanh (0: none)
    float              m_hpc = 0.0f;     ///< the 20 Hz high pass's coefficient
    float              m_lpL = 0.0f;     ///< the low pass's state, left
    float              m_lpR = 0.0f;     ///< and right
    float              m_dcL = 0.0f;     ///< the high pass's state, left
    float              m_dcR = 0.0f;     ///< and right
};

/**
 * @brief The 8-line feedback delay network: the dark infinite background of the far plane.
 *
 * Each channel goes through its own pre-delay and four-stage all-pass diffusion into its own half
 * of the network (the left into lines 0-3, whose taps are the left output, the right into 4-7);
 * a Householder reflection mixes all eight lines back into themselves with per-line gains set for
 * the decay, a one-pole damping in every loop, and a DC blocker on the input. Four modes (setMode)
 * change how the lines scatter, what lengths they have and whether the matrix turns. The tail is
 * high-cut and low-cut on the way out, the right output a little late for asymmetry; freeze holds
 * the loop lossless with the input shut.
 */
class Reverb
{
public:
    /**
     * @brief Allocates the lines, the diffusers, the pre-delays and the scattering all-passes for the rate, and sets
     *        the defaults.
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate );
    /**
     * @brief The main settings, once a block.
     * @param[in] size          scales the line lengths, 0.5 .. 3 (1 is 30 .. 80 ms)
     * @param[in] decaySeconds  time to -60 dB, at least 0.1 s; the per-line gains follow from it
     * @param[in] damping       0 .. 1: the one-pole low pass in every loop, from open to a coefficient of 0.08
     * @param[in] preDelayMs    pre-delay before the diffusion, 0 .. 500 ms, glided
     * @param[in] freeze        true holds the loop at unity gain, without damping and with the input shut
     * @param[in] mix           0 .. 1 wet against dry
     */
    void set( float size, float decaySeconds, float damping, float preDelayMs, bool freeze, float mix );
    /**
     * @brief The stereo asymmetry and the tail's filter funnel, once a block.
     *
     * asymmetry 0..1: right-hand lines lengthened and the right output delayed by up to 10 ms
     * highcutHz: one-pole low-pass on the wet output (20000 = off)
     * lowcutHz:  two one-pole high-passes on the wet output, 12 dB/oct (20 = off). The other half
     *            of the filter funnel a mixing engineer puts on a reverb return: without it the
     *            tail piles up in the low mids, where it turns the whole picture to mud rather
     *            than sitting behind it.
     * @param[in] asymmetry  0 .. 1: lines 4-7 up to 8 % longer and the right output up to 10 ms late
     * @param[in] highcutHz  200 .. 20000 Hz; 19000 and above turns the filter off
     * @param[in] lowcutHz   20 .. 1000 Hz, the -3 dB point of the pair; 21 and below turns it off
     */
    void setSpace( float asymmetry, float highcutHz, float lowcutHz = 20.0f );
    /**
     * @brief Which network runs: classic, scattering, colourless or rotating.
     *
     * Classic (0) is the network as it always was. Scattering (1) puts a Schroeder all-pass
     * inside every delay line's loop, after Schlecht and Habets (2020): each pass round the
     * network then scatters every echo into many, so the echo density grows much faster
     * (measured: 0.60 -> 0.76 of Gaussian after 50 ms) while the late tail stays at least as
     * smooth. Same decay, same level, same lines; a denser texture of tail.
     *
     * Colourless (2) is Scattering with a second change: the eight line lengths are not the
     * hand-picked primes of the classic network but a set searched offline for the flattest
     * magnitude response (Tools/optimise_fdn.py, after the colourless-FDN work of Dal Santo,
     * Prawda, Schlecht and Valimaki). A delay network's tail is a sum of modes at the lines'
     * own frequencies, and where those pile up the tail rings; lengths chosen against that
     * measure ring less -- 0.31 dB of third-octave spread against the classic set's 0.47.
     * Rotating (3) is Colourless with the feedback changed: the line lengths stop moving (the
     * classic network wobbles each by a sample and a half, which is how it keeps its modes from
     * ringing) and the feedback matrix turns instead -- eight Givens rotations on pairs of
     * lines, their angles advancing at a few hundredths of a hertz, in front of the Householder
     * reflection the network always had. A product of rotations and a reflection is orthogonal
     * whatever the angles are, so the loop is lossless at every instant and the tail loses
     * energy only through the gains and the damping, as designed; and because the modes are
     * being re-mixed rather than re-tuned, nothing in the tail is pitch-modulated (Schlecht and
     * Habets 2015, time-varying feedback matrices). Measured: the band pattern of the tail
     * drifts from one moment to the next where the fixed network's stays put.
     * @param[in] mode  0 Classic, 1 Scattering, 2 Colourless, 3 Rotating; the line lengths take effect at the next
     *                  set()
     */
    void setMode( int mode ) { m_mode = mode; }
    /**
     * @brief The high-pass in front of the input (Send Low Cut, 25.09.2026): nothing under it is
     *        thrown into the tail.
     *
     * A second-order Butterworth on the wet path only -- the dry share of an insert passes as it
     * was -- after the DC blocker and before the pre-delay. The production guide's first rule of
     * reverb is a filter before every send, 150 to 300 Hz: a hall fed with the fundamentals of a
     * drone answers with a low-frequency mass that no return filter takes out again, because by
     * then it has recirculated for the length of the tail. The Low Cut of setSpace() stays what it
     * was, a filter on the tail. Off at 20 Hz and below.
     * @param[in] hz  the -3 dB point in Hz; 20 or less switches it off
     */
    void setSendLowcut( float hz );
    /** @brief Empties the network, the diffusers, the pre-delays and every filter's memory; the settings, the line
     *         lengths as they glide and the turning matrix stay (a panic: the tail gone at once, a frozen one too). */
    void clear();
    /**
     * @brief Runs a block in place, mixing the tail against the dry signal.
     * @param[in,out] L  left channel, n samples
     * @param[in,out] R  right channel
     * @param[in]     n  samples in the block
     */
    void process( float *L, float *R, int n );

private:
    static constexpr int Lines = 8;   ///< delay lines in the network
    static constexpr int Rotations =
        8;                          ///< Givens rotations of the turning matrix: four on neighbouring pairs, four across
    float m_rot = 0.0f;             ///< 0 fixed matrix .. 1 turning, glided
    float m_rotC[Rotations] = {},   ///< the cosines of the rotation angles
        m_rotS[Rotations] = {};     ///< the angles, as cos and sin
    float m_rotDc[Rotations] = {},   ///< cos of each angle's per-sample step
        m_rotDs[Rotations] = {};     ///< their per-sample advance
    int m_rotNorm = 0;   ///< samples since the rotation pairs were last pulled back onto the unit circle (every 4096)
    static constexpr int Allpasses = 4;     ///< stages of input diffusion per channel
    std::vector<float>   m_line[Lines];     ///< the eight delay lines, power-of-two rings
    std::vector<float>   m_ap[Allpasses],   ///< the left channel's input diffusion
        m_apR[Allpasses];                   ///< the input diffusion, a chain per channel
    std::vector<float> m_pre,               ///< the left pre-delay ring
        m_preR,                             ///< the right pre-delay ring
        m_outR;                             ///< the pre-delay, a ring per channel
    int m_mask = 0,                         ///< ring size - 1 for the lines, diffusers and pre-delays
        m_w = 0,                            ///< the write index, shared
        m_outMask = 0;                      ///< m_outR size - 1
    double m_sr = DefaultSampleRate;        ///< sample rate in Hz
    /**
     * A one-pole DC blocker on the input, 5 Hz. A network whose loop gain is a hair under one
     * -- a forty-second tail -- passes an offset with a gain of hundreds: measured, a texture
     * with -0.1 of offset stood at -2.1 on the far bus after thirty seconds, the Patina's
     * clipper railed on it and the output DC blocker turned the rail into silence.
     */
    float m_dcInX[2] = {},                    ///< the blocker's last input per channel
        m_dcInY[2] = {},                      ///< its last output per channel
        m_dcR = 0.999f;                       ///< its pole, 5 Hz at the rate
    float m_lenTarget[Lines] = {},            ///< each line's length asked for, in samples
        m_lenCur[Lines] = {};                 ///< each line's length as it glides
    float  m_gain[Lines] = {};                ///< each line's loop gain, from its length and the decay; 1 when frozen
    float  m_lp[Lines] = {};                  ///< the damping one-pole's state per line
    double m_modPh[Lines] = {};               ///< the phase of each line's length wobble, in cycles
    float  m_modRate[Lines] = {};             ///< each wobble's rate in Hz, 0.11 .. 0.37
    int    m_apLen[Allpasses] = {};           ///< the input diffusers' lengths in samples (5.1 .. 13.7 ms)
    float  m_preTarget = 0.0f,                ///< the pre-delay asked for, in samples
        m_preCur = 0.0f;                      ///< the pre-delay as it glides
    float m_outDelayTarget = 0.0f,            ///< the right output's delay asked for, in samples
        m_outDelayCur = 0.0f;                 ///< that delay as it glides
    float m_damp = 0.4f,                      ///< the Damping knob
        m_mix = 0.45f,                        ///< wet against dry
        m_decay = 12.0f,                      ///< time to -60 dB in seconds
        m_size = 1.6f,                        ///< the Size knob
        m_asym = 0.0f;                        ///< the asymmetry, 0 .. 1
    float m_hcCoef = 1.0f,                    ///< the tail high cut's one-pole coefficient; 1 is off
        m_hcL = 0.0f,                         ///< the high cut's state, left
        m_hcR = 0.0f;                         ///< and right
    float m_lcCoef = 0.0f;                    ///< 0 = off
    float m_lcL1 = 0.0f,                      ///< the tail low cut's first one-pole, left
        m_lcR1 = 0.0f,                        ///< first one-pole, right
        m_lcL2 = 0.0f,                        ///< second one-pole, left
        m_lcR2 = 0.0f;                        ///< second one-pole, right
    bool m_freeze = false;                    ///< whether the loop is held lossless with the input shut
    Svf  m_sendHpL,                           ///< @brief the input high-pass (Send Low Cut), left
        m_sendHpR;                            ///< the input high-pass, right
    bool               m_sendHpOn = false;    ///< whether the input high-pass runs (Send Low Cut above 20 Hz)
    int                m_mode = 0;            ///< 0 classic, 1 scattering, 2 colourless, 3 rotating
    std::vector<float> m_sc[Lines];           ///< the scattering all-passes, one per line
    int                m_scLen[Lines] = {};   ///< their lengths in samples (1.9 .. 7.1 ms, mutually prime)
};

/**
 * @brief The background ducked under the near bus, band by band.
 *
 * The background steps aside for the foreground, band by band. A mixing engineer rides the
 * reverb return down while a line is sounding and lets it back up in the gaps; done per band it
 * is what keeps a dense pad from swallowing its own notes. The near bus is the side chain, fast
 * to duck and slow to return -- the return is the part the ear hears as the room breathing back in.
 *
 * Seven bands since 25.09.2026, an octave apart from 150 Hz to 4.8 kHz: the production guide's
 * spectral ducking wants six to eight, so that the background gives way only where the
 * foreground actually is (three bands let a flute at 2 kHz take out everything from 300 Hz up).
 * The split is a cascade of one-poles whose bands sum back to the input exactly, so at no duck
 * the signal is untouched. The engine runs two: one on the far hall, one on the convolution room
 * (the guide's "near ducks the main room"), both on the Unmask knob.
 */
class Unmask
{
public:
    static constexpr int Bands = 7;   ///< bands of the split: under 150 Hz, five octaves to 4.8 kHz, above
    /**
     * @brief Sets the crossovers, the duck (20 ms) and return times for the rate, and resets.
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate );
    /**
     * @brief The amount, the spread and the return time, once a block.
     *
     * spread: how far a loud low band also ducks the bands above it. Masking in the ear is
     * asymmetric -- a low tone masks the frequencies above it far more than those below
     * (Zwicker and Fastl 1999, the upward spread of masking) -- and at 0 the bands are
     * independent.
     * returnSeconds: how long the background takes to come back after a duck (the duck itself is
     * 20 ms, the guide's attack). The guide's release is half a second, which is the parameter's
     * default since 25.09.2026; longer, and the horizon's return is a gesture.
     * @param[in] amount         0 = off (and then not computed at all); 1 ducks by up to about 16 dB
     * @param[in] spread         0 .. 1, see above
     * @param[in] returnSeconds  0.05 .. 30 s; the release coefficient is recomputed only when it changes
     */
    void set( float amount, float spread = 0.0f, float returnSeconds = 0.5f );
    /**
     * @brief Ducks the background where the near bus has energy, in place.
     * @param[in]     nearL  the near bus, left, n samples (read only)
     * @param[in]     nearR  the near bus, right
     * @param[in,out] farL   the background (the far hall, or the room's return), left, ducked in place
     * @param[in,out] farR   the background, right
     * @param[in]     n      samples in the block
     */
    void process( const float *nearL, const float *nearR, float *farL, float *farR, int n );
    /** @brief Clears the crossover states, the envelopes and the gains (back to 1). */
    void reset();

private:
    /**
     * @brief Splits one sample into the Bands bands: a second-order low-pass at every crossover,
     *        each band the difference of two neighbours, so the bands add back to the input exactly.
     * @param[in,out] lp    the crossovers' filters, Bands - 1 of them, advanced here
     * @param[in]     x     the input sample
     * @param[out]    band  receives the bands, lowest first; they sum to x
     */
    static void split( Svf *lp, float x, float *band );
    Svf   m_xNear[Bands - 1];    ///< the near bus's crossovers (the near bus is summed to mono)
    Svf   m_xBg[2][Bands - 1];   ///< the background's crossovers, per channel
    float m_env[Bands] = {};     ///< the near bus's band envelopes
    float m_gain[Bands] = {
        1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f
    };   ///< what the background is multiplied by, smoothed
    float m_aCoef = 0.01f,    ///< the attack coefficient of the envelopes and gains: the duck, 20 ms
        m_rCoef = 0.0005f;    ///< the release coefficient: the return, m_returnSec
    float m_amount = 0.0f,    ///< the Unmask knob, 0 .. 1
        m_spread = 0.0f,      ///< the Spread knob, 0 .. 1
        m_returnSec = 0.5f;   ///< the return time in seconds
    double m_sr = DefaultSampleRate;   ///< sample rate in Hz
};

/**
 * @brief The master's age: wow and flutter, lost highs, a noise floor and a gentle saturation.
 *
 * The master's age: tape wow, the highs a worn machine loses, a noise floor that lives under the
 * music, and a gentle saturation. Every one of them is a defect, and together they are most of
 * what separates a recording from a render. Off at amount 0, and then bypassed entirely.
 */
class Patina
{
public:
    /**
     * @brief Sizes the wow's delay rings, seeds the generator and resets.
     * @param[in] sampleRate  the engine's rate in Hz
     * @param[in] seed        seeds the hiss and the wow's drift
     */
    void prepare( double sampleRate, uint64_t seed );
    /**
     * @brief The four knobs, once a block; all clamped to 0 .. 1.
     * @param[in] amount  the whole effect's depth; 0 bypasses it
     * @param[in] wow     the depth of the pitch waver (up to 2.2 ms of swing at amount 1)
     * @param[in] hiss    the noise floor's level
     * @param[in] age     the lost top end: the high cut falls from 20 kHz towards 4 kHz with age x amount
     */
    void set( float amount, float wow, float hiss, float age );
    /**
     * @brief Runs a block in place: wow and flutter, the high cut, the hiss, the saturation.
     * @param[in,out] L  left channel, n samples
     * @param[in,out] R  right channel
     * @param[in]     n  samples in the block
     */
    void process( float *L, float *R, int n );
    /** @brief Clears the delay rings, the high-cut states and the level envelope. */
    void reset();
    /**
     * @brief Whether the patina does anything.
     * @return  true when amount is above 0 -- off at 0, and then not computed at all
     */
    bool active() const { return m_amount > 0.0f; }

private:
    std::vector<float> m_bufL,   ///< the left wow delay ring, 4096 samples
        m_bufR;                  ///< the right wow delay ring
    int m_mask = 0,              ///< ring size - 1
        m_w = 0;                 ///< the write index, kept inside the ring
    double m_sr = DefaultSampleRate;   ///< sample rate in Hz
    float  m_amount = 0.0f,      ///< the Amount knob
        m_wow = 0.3f,            ///< the Wow knob
        m_hiss = 0.2f,           ///< the Hiss knob
        m_age = 0.3f;            ///< the Age knob
    float m_lpC = 1.0f,          ///< the age high cut's one-pole coefficient; 1 is off
        m_lpL = 0.0f,            ///< its state, left
        m_lpR = 0.0f;            ///< its state, right
    float   m_env = 0.0f;   ///< the signal's level, fast up and slow down, which raises the hiss (modulation noise)
    Drifter m_wowDrift;     ///< the slow, irregular wow
    double  m_flutterPh = 0.0;   ///< the phase of the steady 6 Hz flutter, in cycles
    Rng     m_rng;               ///< the patina's own generator: the hiss and the wow's knots
    Oversampler4 m_osL,          ///< @brief the saturation at four times the rate, left
        m_osR;                   ///< and right
};

/**
 * @brief The master's stereo stage: mono bass, a lift on the side's upper mids, width, a tilt and the mono guard.
 *
 * The block is split into mid and side; the side is high-passed at the bass-mono frequency,
 * given a broad 3 kHz bell, scaled by the width (and the guard's trim), and put back. A tilt EQ
 * runs ahead of that when it is not flat.
 */
class MidSide
{
public:
    /**
     * @brief Takes the rate, resets the filters and sets the defaults (150 Hz, +2 dB, 1.2).
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate );
    /**
     * @brief The three main settings, once a block.
     * @param[in] bassMonoHz  below this the side is removed, 20 .. 400 Hz (a Butterworth high pass on the side)
     * @param[in] sideAirDb   the side's 3 kHz bell, 0 .. 12 dB
     * @param[in] width       the side's gain, 0 .. 2; 1 leaves it as it is
     */
    void set( float bassMonoHz, float sideAirDb, float width );
    /**
     * @brief A spectral tilt on both channels.
     *
     * Tilt: a see-saw around the pivot -- one first-order low pass and its complement, weighted
     * against each other. Flat at 0 dB and then not computed at all.
     * @param[in] dB       the difference between the top and the bottom; positive brightens, half of it each way
     * @param[in] pivotHz  where the see-saw turns, 20 Hz .. 0.45 of the rate
     */
    void setTilt( float dB, float pivotHz );
    /**
     * @brief Runs a block in place.
     * @param[in,out] L  left channel, n samples
     * @param[in,out] R  right channel
     * @param[in]     n  samples in the block
     */
    void process( float *L, float *R, int n );
    /**
     * @brief Switches the mono guard.
     *
     * Mono safety. Everything upstream is built to widen -- all-pass phase width, asymmetric
     * delays, a reverb whose two sides are deliberately different -- and a drone that is
     * gigantic in stereo can vanish when it is summed to mono. The side channel is measured
     * against the mid over a long window and the width is eased back only when the side actually
     * dominates: a slow, small correction that a listener cannot hear and a mono sum can.
     * @param[in] on  false puts the trim back to 1 and leaves the width alone
     */
    void setMonoGuard( bool on ) { m_guardOn = on; }
    /**
     * @brief The guard's current trim on the width.
     * @return  1 = untouched, for the meter; down to 0.75 when the side has been dominating
     */
    float widthTrim() const { return m_guard; }   // 1 = untouched, for the meter

private:
    Svf m_hp,                  ///< the side's high pass at the bass-mono frequency
        m_air;                 ///< the side's 3 kHz bell (its band pass, added)
    float m_airGain = 0.0f,    ///< the bell's gain as a linear amount added, 10^(dB / 20) - 1
        m_width = 1.0f;        ///< the side's gain
    float m_midPow = 0.0f,     ///< the mid's power on a slow average (about 1.5 s)
        m_sidePow = 0.0f,      ///< the side's power before the trim, likewise
        m_guard = 1.0f;        ///< the guard's trim on the width, 0.75 .. 1
    bool  m_guardOn = true;    ///< whether the guard measures and trims
    float m_tiltLo = 1.0f,     ///< the tilt's gain below the pivot
        m_tiltHi = 1.0f,       ///< its gain above
        m_tiltC = 0.1f,        ///< the pivot one-pole's coefficient
        m_tiltState[2] = {};   ///< the pivot one-pole's state per channel
    bool   m_tiltOn = false;   ///< whether the tilt is more than 0.05 dB from flat
    double m_sr = DefaultSampleRate;   ///< sample rate in Hz
};

/**
 * @brief The swell in front of the reverb: four modulated all-passes per channel.
 *
 * A diffusion field: four modulated all-passes that turn an impulse into a swell before the
 * reverb ever sees it. A feedback network answers immediately by construction; this is what
 * gives a tail the slow arrival a large room has.
 */
class Diffuser
{
public:
    /**
     * @brief Sizes the rings for the rate and sets the four lengths (13.7, 21.3, 33.1, 47.9 ms).
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate );
    /**
     * @brief The amount, once a block.
     * @param[in] amount  0 .. 1: the all-pass coefficient (0.5 .. 0.85), the modulation depth and the wet mix at once;
     *                    0 bypasses
     */
    void set( float amount );
    /**
     * @brief Runs a block in place.
     * @param[in,out] L  left channel, n samples
     * @param[in,out] R  right channel
     * @param[in]     n  samples in the block
     */
    void process( float *L, float *R, int n );
    /** @brief Clears the rings. */
    void reset();

private:
    static constexpr int Stages = 4;           ///< all-passes in the chain
    std::vector<float>   m_buf[2][Stages];     ///< one ring per channel per stage
    int                  m_len[Stages] = {};   ///< the stages' nominal delays in samples
    int                  m_mask = 0,           ///< ring size - 1
        m_w = 0;                               ///< the write index, shared
    double m_modPh[Stages] = {
        0.0, 0.3, 0.6, 0.85
    };   ///< the phase of each stage's read-point modulation, in cycles (the right channel takes the opposite side)
    float  m_amount = 0.0f;   ///< the Diffusion knob
    double m_sr = DefaultSampleRate;   ///< sample rate in Hz
};

/**
 * @brief Read `delay` samples (>= 1, fractional) behind write index `w` from a power-of-two ring.
 * @param[in] buf    the ring
 * @param[in] mask   its size - 1
 * @param[in] w      the write index (the sample at w is not yet written for this step)
 * @param[in] delay  how far behind w to read, at least 1, linearly interpolated between two samples
 * @return the interpolated sample
 */
inline float ringRead( const float *buf, int mask, int w, float delay )
{
    const int   di = static_cast<int>( delay );
    const float f = delay - static_cast<float>( di );
    const float a = buf[( w - di ) & mask];
    const float b = buf[( w - di - 1 ) & mask];
    return a + f * ( b - a );
}

/**
 * @brief The frequency-selective Haas effect.
 *
 * Delaying a whole channel by ten to thirty milliseconds
 * widens it and destroys it in mono: the two channels comb, and the comb's first notch lands in
 * the bass. Done to one band only -- roughly 1.2 to 4 kHz, where the ear takes its direction from
 * level rather than from time -- and cross-fed, so each side hears the other's delayed band six
 * decibels down, the width appears at the edges and the low end and the top stay exactly where
 * they were. Off at amount 0, and then not computed.
 */
class HaasBand
{
public:
    /**
     * @brief Sizes the one delay line (50 ms), sets the band's two filters and snaps the delay to the knob.
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate )
    {
        m_sr = sampleRate;
        int size = 1;
        while ( size < static_cast<int>( 0.05 * m_sr ) + 8 ) size <<= 1;
        m_bufL.assign( static_cast<size_t>( size ), 0.0f );
        m_mask = size - 1;
        m_w = 0;
        m_smDelay = m_timeMs * static_cast<float>( m_sr / 1000.0 ) + 1.0f;
        // Two poles at the ends of the band: a high-pass at 1.2 kHz and a low-pass at 4 kHz, which
        // between them is the band the paper isolates.
        m_hp[0].setQ( 1200.0f, 0.7f, static_cast<float>( m_sr ) );
        m_lp[0].setQ( 4000.0f, 0.7f, static_cast<float>( m_sr ) );
    }
    /**
     * @brief The amount and the delay, once a block; both glide inside process().
     * @param[in] amount  0 .. 1; the delayed band enters the side channel at -6 dB at 1
     * @param[in] timeMs  the delay, 1 .. 45 ms
     */
    void set( float amount, float timeMs )
    {
        m_amount = clampv( amount, 0.0f, 1.0f );
        m_timeMs = clampv( timeMs, 1.0f, 45.0f );
    }
    /**
     * @brief Runs a block in place: the mid's band, delayed, added on the left and taken off on the right.
     * @param[in,out] L  left channel, n samples
     * @param[in,out] R  right channel
     * @param[in]     n  samples in the block
     */
    void process( float *L, float *R, int n )
    {
        if ( m_amount <= 0.0f && m_smAmount <= 1.0e-5f )
        {
            m_w = ( m_w + n ) & 0x3FFFFFFF;
            return;
        }
        // The delay follows the knob at the same pace as the amount: read straight from the knob
        // it would jump the read pointer, which is a click, not a change of width.
        const float delayTarget = m_timeMs * static_cast<float>( m_sr / 1000.0 ) + 1.0f;
        const float c = 1.0f - std::exp( -1.0f / ( 0.05f * static_cast<float>( m_sr ) ) );   // 50 ms
        float      *bl = m_bufL.data();
        for ( int i = 0; i < n; ++i )
        {
            m_smAmount += c * ( m_amount - m_smAmount );
            m_smDelay += c * ( delayTarget - m_smDelay );
            const float delay = m_smDelay;
            // The band of what is in the middle -- the part of the picture that has no width yet.
            float       lp, bp, hp;
            const float mid = 0.5f * ( L[i] + R[i] );
            m_hp[0].tick( mid, lp, bp, hp );
            float band = hp;
            m_lp[0].tick( band, lp, bp, hp );
            band = lp;
            bl[m_w & m_mask] = band;
            // Into the side channel: added on the left, taken off on the right. That is what "hard
            // to the opposite side" comes to once it is made symmetrical, and it is the only form
            // of it that is exactly mono-safe -- summed to mono the two cancel to the sample, so
            // the centre of the mix is the same picture it was before the widening.
            const float d = m_smAmount * 0.5f * ringRead( bl, m_mask, m_w, delay );   // -6 dB at full amount
            L[i] += d;
            R[i] -= d;
            ++m_w;
        }
    }

private:
    std::vector<float> m_bufL;       ///< one band, one line: it goes to the sides
    int                m_mask = 0,   ///< ring size - 1
        m_w = 0;                     ///< the write index
    double m_sr = DefaultSampleRate;   ///< sample rate in Hz
    Svf    m_hp[1],                  ///< the band's high pass at 1.2 kHz
        m_lp[1];                     ///< the band's low pass at 4 kHz
    float m_amount = 0.0f,           ///< the Haas knob
        m_smAmount = 0.0f,           ///< the amount as it glides (50 ms)
        m_timeMs = 15.0f,            ///< the delay asked for, in ms
        m_smDelay = 0.0f;            ///< the delay as it glides, in samples plus one
};

/**
 * @brief The early reflections of a room, from its geometry rather than from a reverb's statistics.
 *
 * A feedback delay network makes a plausible tail out of numbers that mean nothing in particular.
 * The first reflections are not statistics: they arrive from the six surfaces of the room at times
 * and from directions that follow from where the source is standing, and the ear reads those times
 * and directions as the size of the room and the distance of the source (Blauert 1997 for the
 * direction, Bronkhorst and Houtgast 1999 for the distance). A reverb whose early part does not
 * move when the source moves is a room the source is not in.
 *
 * This is the scattering delay network of De Sena, Hacihabiboglu and Cvetkovic (2015) in its
 * simplest useful form: one node at the centre of each of the six walls of a shoebox, a delay from
 * the source to each node and from each node to the listener, an absorption filter at each node,
 * and a single scattering stage that feeds every node from all the others so the reflections go on
 * reflecting. The first arrivals are then at the geometrically right times, from the right
 * directions, and they move when the source does -- which is the whole point -- while the later
 * energy is handed to the far reverb, whose job it already is.
 *
 * One simplification is worth naming. The source position is one position for the whole near bus,
 * taken from where the voices actually are (the level-weighted mean of their pan and distance),
 * not one per voice: six delay lines per voice would cost more than the rest of the instrument.
 * What that buys is a room whose early pattern follows the music; what it gives up is a different
 * early pattern for two voices sounding at once from different places.
 */
class EarlyRoom
{
public:
    static constexpr int Walls = 6;   ///< the shoebox's surfaces: left, right, front, back, ceiling, floor

    /**
     * @brief Allocates the lines for the largest room, sets a default room and source, and snaps every delay to its
     *        target.
     * @param[in] sampleRate  the engine's rate in Hz
     */
    void prepare( double sampleRate )
    {
        m_sr = sampleRate;
        // Long enough for the longest path in the largest room: forty metres across is a hundred
        // and seventeen milliseconds, and every delay in here is shorter than that.
        int size = 1;
        while ( size < static_cast<int>( 0.14 * m_sr ) + 8 ) size <<= 1;
        m_inL.assign( static_cast<size_t>( size ), 0.0f );
        m_inR.assign( static_cast<size_t>( size ), 0.0f );
        for ( auto &v : m_press ) v.assign( static_cast<size_t>( size ), 0.0f );
        for ( auto &row : m_pair )
            for ( auto &v : row ) v.assign( static_cast<size_t>( size ), 0.0f );
        m_mask = size - 1;
        m_w = 0;
        for ( int k = 0; k < Walls; ++k )
        {
            m_lp[k] = 0.0f;
            m_dSrc[k] = 1.0f;
            m_gSrc[k] = 0.0f;
        }
        setRoom( 8.0f, 0.35f, 1.0f );
        setSource( 0.0f, 0.4f );
        for ( int k = 0; k < Walls; ++k )
        {
            m_dSrc[k] = m_dSrcT[k];
            m_gSrc[k] = m_gSrcT[k];
            m_dEar[k] = m_dEarT[k];
            for ( int m = 0; m < Walls; ++m ) m_dPair[k][m] = m_dPairT[k][m];
        }
    }

    /**
     * @brief The room's size, absorption and width, once a block; the geometry is recomputed and glided into.
     *
     * size: the room's longest dimension in metres (the shoebox is size x 0.8 size x 0.45 size,
     * proportions with no simple ratio between them, so its own modes do not pile up).
     * absorb: how much each surface takes out per reflection, and how dark what comes back is.
     * @param[in] sizeMetres  2 .. 40 m
     * @param[in] absorb      0 .. 1; the wall filter's corner falls from 16 kHz by five octaves at 1
     * @param[in] width       0 .. 1.5: how far each wall's direction is spread across the field; 0 puts every
     *                        reflection in the middle
     */
    void setRoom( float sizeMetres, float absorb, float width )
    {
        m_room = clampv( sizeMetres, 2.0f, 40.0f );
        m_absorb = clampv( absorb, 0.0f, 1.0f );
        m_width = clampv( width, 0.0f, 1.5f );
        const float d = m_room, w = m_room * 0.8f, h = m_room * 0.45f;
        m_half[0] = w * 0.5f;
        m_half[1] = w * 0.5f;   // left, right
        m_half[2] = d * 0.5f;
        m_half[3] = d * 0.5f;   // front, back
        m_half[4] = h * 0.5f;
        m_half[5] = h * 0.5f;   // ceiling, floor
        // Each wall's node sits at the centre of that wall; the listener is at the origin.
        for ( int k = 0; k < Walls; ++k )
        {
            for ( int a = 0; a < 3; ++a ) m_node[k][a] = 0.0f;
            m_node[k][k / 2] = ( k & 1 ) ? m_half[k] : -m_half[k];
        }
        // How dark a reflection comes back: a one-pole whose corner falls with the absorption.
        const float fc = 16000.0f * std::pow( 2.0f, -5.0f * m_absorb );
        m_lpCoef = 1.0f - std::exp( -TwoPi * fc / static_cast<float>( m_sr ) );
        roomGeometry();
        sourceGeometry();
    }

    /**
     * @brief Where the source stands.
     *
     * Where the source stands, from the near bus's own voices: pan -1..1 across the room, and
     * distance 0..1 from the listener towards the far wall.
     * @param[in] pan       -1 (left wall) .. 1 (right wall)
     * @param[in] distance  0 (just in front of the listener) .. 1 (a metre short of the front wall)
     */
    void setSource( float pan, float distance )
    {
        const float p = clampv( pan, -1.0f, 1.0f ), d = clampv( distance, 0.0f, 1.0f );
        m_src[0] = p * ( m_half[0] - 0.5f );
        m_src[1] = 0.8f + d * ( m_half[2] - 1.0f );   // in front of the listener
        m_src[2] = 0.0f;
        sourceGeometry();
    }

    /**
     * @brief The level of the reflections added to the output.
     * @param[in] level  0 .. 1, glided across the block inside process(); 0 lets the room fall silent and then skip
     */
    void setLevel( float level ) { m_level = clampv( level, 0.0f, 1.0f ); }
    /** @brief Empties every ring and the walls' memory; the room and the source stay where they are (a panic). */
    void clear()
    {
        std::fill( m_inL.begin(), m_inL.end(), 0.0f );
        std::fill( m_inR.begin(), m_inR.end(), 0.0f );
        for ( auto &p : m_press ) std::fill( p.begin(), p.end(), 0.0f );
        for ( auto &row : m_pair )
            for ( auto &p : row ) std::fill( p.begin(), p.end(), 0.0f );
        for ( float &s : m_lp ) s = 0.0f;
    }
    /**
     * @brief Whether process() has anything to do.
     * @return  true while the level asked for or the glided level is above nothing
     */
    bool active() const { return m_level > 0.0f || m_smLevel > 1.0e-5f; }

    /**
     * @brief Runs a block: the near bus into the walls, the walls into each other and into the ears.
     *
     * Adds the room's early reflections to L/R, from the near bus in inL/inR (which must not be
     * the same buffers). Every wall hears one channel: the left wall the left and the right wall
     * the right, and of the four walls straight ahead, behind, above and below, two each -- those
     * come back from the middle whichever channel they heard, so the split only changes their
     * delays. Identical channels excite the room exactly as the mono sum used to. Halves of both
     * channels on the middle walls were tried first and cancel an anti-phase pair there: it
     * reached the room 10.7 dB down, from the side walls alone.
     * @param[in]     inL  the near bus, left, n samples
     * @param[in]     inR  the near bus, right
     * @param[in,out] L    left output; the reflections are added
     * @param[in,out] R    right output, likewise
     * @param[in]     n    samples in the block
     */
    void process( const float *inL, const float *inR, float *L, float *R, int n )
    {
        if ( !active() )
        {
            m_w = ( m_w + n ) & 0x3FFFFFFF;
            return;
        }
        const float lvlStep = 1.0f / static_cast<float>( std::max( 1, n ) );
        // Every reflection loses this much on top of what the wall filter takes: the matrix below
        // conserves energy exactly, so this factor alone decides how long the early field runs.
        const float g = ( 1.0f - m_absorb ) * 0.8f;
        for ( int i = 0; i < n; ++i )
        {
            m_smLevel += ( m_level - m_smLevel ) * lvlStep;
            m_inL[static_cast<size_t>( m_w & m_mask )] = inL[i];
            m_inR[static_cast<size_t>( m_w & m_mask )] = inR[i];
            // The source's own path glides rather than jumps: a delay that steps is a click, and
            // the near bus's centre of gravity moves whenever a voice starts or stops.
            float inc[Walls][Walls];
            float sum[Walls], inject[Walls];
            for ( int k = 0; k < Walls; ++k )
            {
                m_dSrc[k] += 0.0005f * ( m_dSrcT[k] - m_dSrc[k] );
                m_gSrc[k] += 0.0005f * ( m_gSrcT[k] - m_gSrc[k] );
                // The walls' distances glide too. setRoom() runs every block from the parameters,
                // and while the source's distance already glided, the ear and wall-pair delays
                // were set outright: automating Early Size moved six read heads by hundreds of
                // samples at once, a click per block.
                m_dEar[k] += 0.0005f * ( m_dEarT[k] - m_dEar[k] );
                inject[k] = ( FromLeft[k] * ringRead( m_inL.data(), m_mask, m_w, m_dSrc[k] ) +
                              FromRight[k] * ringRead( m_inR.data(), m_mask, m_w, m_dSrc[k] ) ) *
                            m_gSrc[k];
                float s = inject[k];
                for ( int j = 0; j < Walls; ++j )
                {
                    if ( j == k )
                    {
                        inc[j][k] = 0.0f;
                        continue;
                    }
                    m_dPair[j][k] += 0.0005f * ( m_dPairT[j][k] - m_dPair[j][k] );
                    inc[j][k] = ringRead( m_pair[j][k].data(), m_mask, m_w, m_dPair[j][k] );
                    s += inc[j][k];
                }
                sum[k] = s;
            }
            float wetL = 0.0f, wetR = 0.0f;
            for ( int k = 0; k < Walls; ++k )
            {
                // The wall takes its bite out of everything that reaches it.
                m_lp[k] += m_lpCoef * ( sum[k] - m_lp[k] );
                // Isotropic scattering: what leaves towards one neighbour is the average of
                // everything that arrived, less what that neighbour itself sent. Written out over
                // five incoming waves the factor is two fifths, and the matrix it forms is its own
                // inverse -- it moves energy between the walls without creating or losing any.
                const float c = 0.4f * m_lp[k];
                for ( int m = 0; m < Walls; ++m )
                {
                    if ( m == k ) continue;
                    m_pair[k][m][static_cast<size_t>( m_w & m_mask )] = g * ( c - inc[m][k] );
                }
                // What the listener hears of this wall, delayed by its own distance and placed by
                // its direction.
                m_press[k][static_cast<size_t>( m_w & m_mask )] = c;
                const float toEar = ringRead( m_press[k].data(), m_mask, m_w, m_dEar[k] ) * m_gEar[k];
                wetL += toEar * m_panL[k];
                wetR += toEar * m_panR[k];
            }
            L[i] += wetL * m_smLevel;
            R[i] += wetR * m_smLevel;
            ++m_w;
        }
    }

private:
    /**
     * @brief Wall to wall and wall to listener: these change only when the room changes.
     *
     * From each node's position: its delay and gain to the ear (spherical spreading and the
     * absorption), its pan from its axis and the width, and the delay to every other node. A
     * delay that has never been set is snapped to its target, the others glide in process().
     */
    void roomGeometry()
    {
        const float c = SpeedOfSound;
        const float maxD = static_cast<float>( m_mask - 8 );
        for ( int k = 0; k < Walls; ++k )
        {
            float dnl = 0.0f;
            for ( int a = 0; a < 3; ++a ) dnl += m_node[k][a] * m_node[k][a];
            dnl = std::sqrt( dnl );
            m_dEarT[k] = std::min( maxD, dnl / c * static_cast<float>( m_sr ) + 1.0f );
            if ( m_dEar[k] <= 0.0f ) m_dEar[k] = m_dEarT[k];   // first time: nothing to glide from
            m_gEar[k] = ( 1.0f - m_absorb ) / ( 1.0f + dnl );
            // Direction: the wall's own axis, widened or narrowed by Width.
            const float x = m_node[k][0] / std::max( 0.001f, dnl );
            const float pan = clampv( x * m_width, -1.0f, 1.0f );
            m_panL[k] = std::sqrt( 0.5f * ( 1.0f - pan ) );
            m_panR[k] = std::sqrt( 0.5f * ( 1.0f + pan ) );
            for ( int m = 0; m < Walls; ++m )
            {
                if ( m == k )
                {
                    m_dPairT[k][m] = 1.0f;
                    m_dPair[k][m] = 1.0f;
                    continue;
                }
                float d2 = 0.0f;
                for ( int a = 0; a < 3; ++a )
                {
                    const float u = m_node[m][a] - m_node[k][a];
                    d2 += u * u;
                }
                m_dPairT[k][m] = std::min( maxD, std::sqrt( d2 ) / c * static_cast<float>( m_sr ) + 1.0f );
                if ( m_dPair[k][m] <= 0.0f ) m_dPair[k][m] = m_dPairT[k][m];
            }
        }
    }

    /** @brief Source to wall: recomputed whenever the source moves, and glided into place per sample. */
    void sourceGeometry()
    {
        const float c = SpeedOfSound;
        const float maxD = static_cast<float>( m_mask - 8 );
        for ( int k = 0; k < Walls; ++k )
        {
            float dsn = 0.0f;
            for ( int a = 0; a < 3; ++a )
            {
                const float u = m_node[k][a] - m_src[a];
                dsn += u * u;
            }
            dsn = std::sqrt( dsn );
            m_dSrcT[k] = std::min( maxD, dsn / c * static_cast<float>( m_sr ) + 1.0f );
            m_gSrcT[k] = 1.0f / ( 1.0f + dsn );   // spherical spreading over the first leg
        }
    }

    /**
     * @name Which channel of the near bus each wall hears (left, right, front, back, ceiling, floor).
     * @{ */
    static constexpr float FromLeft[Walls] = {
        1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f
    };   ///< 1 where the wall hears the left channel: left, front, ceiling
    static constexpr float FromRight[Walls] = {
        0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f
    };   ///< 1 where the wall hears the right channel: right, back, floor
    /** @} */
    std::vector<float> m_inL,                  ///< the near bus's left channel, a ring the source paths read
        m_inR;                                 ///< the near bus's right channel
    std::vector<float> m_press[Walls];         ///< what leaves each wall, a ring per wall, read by the ear path
    std::vector<float> m_pair[Walls][Walls];   ///< what wall k sends towards wall m, a ring per pair
    int                m_mask = 0,             ///< ring size - 1
        m_w = 0;                               ///< the write index, shared by every ring
    double m_sr = DefaultSampleRate;           ///< sample rate in Hz
    float  m_node[Walls][3] = {},              ///< each wall's node in metres, the listener at the origin
        m_half[Walls] = {};                    ///< half the room's extent along each wall's axis, in metres
    float m_src[3] = { 0.0f, 2.0f, 0.0f };     ///< the source's position in metres
    float m_dPair[Walls][Walls] = {},          ///< wall-to-wall delays in samples as they glide
        m_dPairT[Walls][Walls] = {};           ///< the delays the geometry asks for
    float m_dSrc[Walls] = {},                  ///< source-to-wall delays as they glide
        m_dSrcT[Walls] = {},                   ///< the delays the source position asks for
        m_gSrc[Walls] = {},                    ///< source-to-wall gains as they glide
        m_gSrcT[Walls] = {};                   ///< the gains the source position asks for, 1 / (1 + distance)
    float m_dEar[Walls] = {},                  ///< wall-to-ear delays as they glide
        m_dEarT[Walls] = {},                   ///< the delays the room asks for
        m_gEar[Walls] = {};                    ///< wall-to-ear gains, (1 - absorb) / (1 + distance)
    float m_panL[Walls] = {},                  ///< each wall's gain into the left output
        m_panR[Walls] = {};                    ///< and into the right, equal power from its direction and the width
    float m_lp[Walls] = {};                    ///< each wall's absorption one-pole state
    float m_lpCoef = 1.0f;                     ///< the absorption one-pole's coefficient, from m_absorb
    float m_room = 8.0f,                       ///< the room's longest dimension in metres
        m_absorb = 0.35f,                      ///< the Absorb knob
        m_width = 1.0f,                        ///< the Width knob
        m_level = 0.0f,                        ///< the level asked for
        m_smLevel = 0.0f;                      ///< the level as it glides across the block
};

}   // namespace ambient
