/**
 * @file BassRest.h
 * @brief The bass that rests (31.12.2026, docs/ARRANGEMENT.md): a floor glides into what it holds from 100 Hz up, and back.
 *
 * In recordings of (dark) ambient, space ambient and drone the bass is not there all the time: it steps out for a while
 * and its return is an event. The conductor says when (ClusterBrain::bassPresence()); this takes the floor's lows away.
 * What stands from 100 Hz up -- its fifth, its octave, the overtones of its root -- stays, or the piece would be thin and
 * not merely light. Beside it the bass swells and recedes with the piece's form (ClusterBrain::bassSwellDb()): a gentle
 * shelf under 90 Hz. Empyrean's floor is voices on the card and takes both as their gain. The master's balance is told
 * of either (leanBalance()), or it would fill in what the piece leaves out.
 * @author Rene Weller
 */
#pragma once

#include "ambient/Constants.h"
#include <algorithm>
#include <cmath>

namespace ambient
{

/**
 * @brief Lets the master's balance expect the bass as the conductor has it: its two lowest bands' ranges go down with it.
 * @param[in,out] balance   the master's balance
 * @param[in]     lo        its ranges' lower edges with the bass there, dB of the whole
 * @param[in]     hi        and their upper edges
 * @param[in]     presence  ClusterBrain::bassPresence()
 * @param[in]     swellDb   ClusterBrain::bassSwellDb()
 * @tparam BalanceT  the generator's BalanceMatch
 */
template <class BalanceT>
void leanBalance( BalanceT &balance, const float *lo, const float *hi, float presence, float swellDb )
{
    const float sub = std::max( -24.0f, swellDb + 20.0f * std::log10( std::max( presence, 0.06f ) ) );
    float       l[BalanceT::Bands], h[BalanceT::Bands];
    for ( int b = 0; b < BalanceT::Bands; ++b )
    {   // under 56 Hz the whole of it, 56 .. 141 Hz about half
        const float down = b == 0 ? sub : b == 1 ? std::max( -6.0f, 0.5f * sub ) : 0.0f;
        l[b] = lo[b] + down;
        h[b] = hi[b] + down;
    }
    balance.setRanges( l, h );
}

/**
 * @brief A stereo floor between itself and its part over 90 Hz (a Butterworth high-pass of the fourth order), and under a
 *        shelf of the first order there.
 */
class BassRest
{
public:
    /** @brief The bass is there and nothing is remembered: a new start. */
    void reset()
    {
        m_here = m_gain = 1.0f;
        clear();
    }
    /** @brief How present the bass was at the end of the last block. @return 1 there .. 0 away */
    float here() const { return m_here; }
    /**
     * @brief One block, the presence gliding across it. While the bass is there nothing happens, to the bit.
     * @param[in]     want  how present the bass is at the block's end (ClusterBrain::bassPresence())
     * @param[in]     gain  how loud it is there, linear (ClusterBrain::bassSwellDb())
     * @param[in,out] l     the floor, left
     * @param[in,out] r     and right
     * @param[in]     n     samples
     * @param[in]     rate  the sample rate, Hz
     */
    void process( float want, float gain, float *l, float *r, int n, double rate )
    {
        if ( n <= 0 ) return;
        shelf( gain, l, r, n, rate );
        if ( want >= 1.0f && m_here >= 1.0f ) return;
        if ( m_here >= 1.0f ) clear();
        const double w0 = TwoPiD * Corner / rate, cw = std::cos( w0 ), sw = std::sin( w0 );
        float        b0[2], b1[2], a1[2], a2[2];
        for ( int k = 0; k < 2; ++k )
        {
            const double alpha = sw / ( 2.0 * ( k == 0 ? 0.54119610 : 1.30656296 ) ), a0 = 1.0 + alpha;
            b0[k] = static_cast<float>( 0.5 * ( 1.0 + cw ) / a0 );
            b1[k] = static_cast<float>( -( 1.0 + cw ) / a0 );
            a1[k] = static_cast<float>( -2.0 * cw / a0 );
            a2[k] = static_cast<float>( ( 1.0 - alpha ) / a0 );
        }
        const float step = ( want - m_here ) / static_cast<float>( n );
        for ( int c = 0; c < 2; ++c )
        {
            float *x = c == 0 ? l : r, *z = m_z[c];
            float  here = m_here;
            for ( int i = 0; i < n; ++i )
            {
                float y = x[i];
                for ( int k = 0; k < 2; ++k )
                {
                    const float in = y;
                    y = b0[k] * in + z[2 * k];
                    z[2 * k] = b1[k] * in - a1[k] * y + z[2 * k + 1];
                    z[2 * k + 1] = b0[k] * in - a2[k] * y;
                }
                here += step;
                x[i] = here * x[i] + ( 1.0f - here ) * y;
            }
        }
        m_here = want;
    }

private:
    static constexpr double Corner = 90.0;   ///< Hz: what stands from 100 Hz up is heard as before
    /**
     * @brief The swell: x + (g - 1) times its part under the corner, a low-pass of the first order, so no phase turns
     *        against another. At gain 1 nothing happens, to the bit.
     * @param[in]     gain  the bass's gain at the block's end
     * @param[in,out] l     the floor, left
     * @param[in,out] r     and right
     * @param[in]     n     samples
     * @param[in]     rate  the sample rate, Hz
     */
    void shelf( float gain, float *l, float *r, int n, double rate )
    {
        if ( gain == 1.0f && m_gain == 1.0f )
        {
            m_low[0] = m_low[1] = 0.0f;
            return;
        }
        const float a = static_cast<float>( 1.0 - std::exp( -TwoPiD * Corner / rate ) ), step = ( gain - m_gain ) / static_cast<float>( n );
        for ( int c = 0; c < 2; ++c )
        {
            float *x = c == 0 ? l : r;
            float  low = m_low[c], g = m_gain;
            for ( int i = 0; i < n; ++i )
            {
                low += a * ( x[i] - low );
                g += step;
                x[i] += ( g - 1.0f ) * low;
            }
            m_low[c] = low;
        }
        m_gain = gain;
    }
    /** @brief Forgets the filters' states. */
    void clear()
    {
        for ( auto &channel : m_z )
            for ( float &z : channel ) z = 0.0f;
    }
    float m_here = 1.0f;     ///< the presence at the end of the last block
    float m_gain = 1.0f;     ///< the swell's gain there
    float m_low[2] = {};     ///< the shelf's low-pass, per channel
    float m_z[2][4] = {};    ///< the two sections' states, per channel
};

}   // namespace ambient
