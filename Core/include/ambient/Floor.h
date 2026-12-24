/**
 * @file Floor.h
 * @brief The floor under the music: the low voices' levels set by what the rest of the music holds (see FloorMatch).
 *
 * Beside Balance.h, whose band meters it reads with, and a file of its own since 24.12.2026: the balance is the
 * family's, the same everywhere; the floor is this instrument's, tuned to its own low voices.
 * @author Rene Weller
 */
#pragma once
#include "ambient/Balance.h"
#include <array>

namespace ambient
{

/**
 * @brief The floor (21.10.2026): the Foundation's two voices set so that the music stands where Ultimae's does -- the
 *        bass band (56-141 Hz) at a share of the whole, and the sub under it at its own.
 *
 * Measured as played, Noctuary's built-ins kept a median 95 % of their power under 150 Hz, most of it under 56 Hz
 * (the Foundation an octave or two under the music, about 20 dB over it), and a quarter of them under 8 % -- no floor
 * at all; Ultimae's masters keep their floor between 56 and 141 Hz (-3.8 dB of the whole) and a sub not far under it
 * (-6.8 dB; read as -2.4 and -26 dB until 11.11.2026, see BalanceMatch above). So the Foundation as it is (the first
 * voice) is joined by a second on its pitch class in the bass (56 .. 112 Hz: octaves above a deep Foundation, below a
 * high one); and both are set by what the rest of the music holds.
 *
 * Feed-forward: what is measured is the rest (everything but the floor) and each voice's own power per band at a level
 * of one; the levels that bring the whole's two shares to their aims follow in closed form -- two equations, two
 * unknowns, no voice below silence. Gated and averaged as BalanceMatch (100 ms blocks, the blocks within 8 dB of the
 * loudest of the last minute, about four seconds). The levels glide at 2.5 dB a second, decided at a block's end and
 * ramped over the next, so they change at the same samples whatever the host's block size. And the floor follows the
 * music's presence: its levels times the rest's amplitude over the last half second against its gated average, so
 * it is silent before the first note, swells in with the music and fades with its tail.
 */
class FloorMatch
{
public:
    static constexpr int Voices = 2;   ///< the Foundation as it is, and the one above it in the bass

    /**
     * @brief Sets the rate and clears everything.
     * @param[in] sampleRate  the sample rate in Hz
     */
    void prepare( double sampleRate );

    /** @brief Clears the averages and returns both levels to where they begin. */
    void reset();

    /**
     * @brief The aims: the whole's share in the bass band and under it.
     * @param[in] bassDb  the bass band's share (56-141 Hz), dB of the whole
     * @param[in] subDb   the sub's (under 56 Hz)
     */
    void setAims( float bassDb, float subDb );

    /**
     * @brief Measures the rest and writes the floor: both voices at their levels.
     * @param[in]  restL  the rest of the music, left
     * @param[in]  restR  and right
     * @param[in]  aL     the first voice at a level of one, left
     * @param[in]  aR     and right
     * @param[in]  bL     the second, left
     * @param[in]  bR     and right
     * @param[out] outL   the floor, left
     * @param[out] outR   and right
     * @param[in]  n      the number of samples
     */
    void process( const float *restL, const float *restR, const float *aL, const float *aR, const float *bL,
                  const float *bR, float *outL, float *outR, int n );

    /**
     * @param[in] voice  0 the Foundation as it is, 1 the one above it
     * @return its level now, dB against one
     */
    float levelDb( int voice ) const { return m_db[static_cast<size_t>( voice )]; }

private:
    /** @brief A block's end: the gate, the averages, the aims and the next block's ramp. */
    void block();

    /**
     * @brief The power gains that bring the whole's shares to their aims, from the averages.
     * @param[out] x  the first voice's power gain (negative: no aim, keep the level)
     * @param[out] y  the second's
     */
    void solve( double &x, double &y ) const;

    double                       m_rate = DefaultSampleRate;   ///< the sample rate
    double                       m_bassAim = 0.35;       ///< the bass band's share aimed at (power ratio)
    double                       m_subAim = 0.002;       ///< the sub's
    BandMeter                    m_restMeter[2][2];      ///< the rest's meters: [sub, bass][left, right]
    BandMeter                    m_voiceMeter[Voices][2][2];   ///< each voice's: [voice][sub, bass][left, right]
    std::array<double, 3>        m_blockRest{};          ///< this block's rest: sub, bass, all
    std::array<double, 3>        m_avgRest{};            ///< and its gated averages
    double                       m_fastRest = 0.0;       ///< the rest's power over the last half second (not gated)
    double                       m_blockVoice[Voices][3] = {};   ///< this block's voices at one: sub, bass, all
    double                       m_avgVoice[Voices][3] = {};     ///< and their gated averages
    std::array<float, Voices>    m_db{};                 ///< the levels now, dB
    std::array<float, Voices>    m_from{};               ///< this block's levels at its start (linear)
    std::array<float, Voices>    m_to{};                 ///< and at its end
    double                       m_loudest = 0.0;        ///< the rest's loudest block of the last minute (decaying)
    int                          m_count = 0;            ///< samples in this block so far
    int                          m_blockLength = 4800;   ///< samples a block (100 ms)
    float                        m_avgCoef = 0.0f;       ///< the averages' step per gated block (about 4 s)
    float                        m_fastCoef = 0.0f;      ///< the presence's step per block (half a second)
    bool                         m_heard = false;        ///< a gated block has been averaged
};

}   // namespace ambient
