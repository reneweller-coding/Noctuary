/**
 * @file PieceTone.h
 * @brief The light and the width of a piece (31.12.2026, docs/ARRANGEMENT.md): the whole mix grows darker and brighter,
 *        narrower and wider over minutes, about the preset as it is.
 *
 * Measured the same day on 2,827 pieces of (dark) ambient, space ambient and drone: within a piece the brightness moves by
 * 0.7 octaves and the sides by 2 dB at the median, neither in step with the loudness. Ours moved by a third of either: a
 * conductor's notes carry the piece's light (ClusterBrain::formBright()), but not the layers that lie under them -- the
 * textures, the field, the halls -- and nothing carried the width. The conductor says how far (ClusterBrain::toneDb(),
 * wideDb()); this is a shelf of the first order over 500 Hz and a gain on the sides over 150 Hz. Over 1 kHz, where it lay
 * first, this music has so little that nothing was heard to move. It stands after the
 * master's balance, which would take back what it adds, and before Tame.
 * @author Rene Weller
 */
#pragma once

#include "ambient/Constants.h"
#include <cmath>

namespace ambient
{

/** @brief A slow shelf and a slow width on a stereo mix, both at rest at 0 dB. */
class PieceTone
{
public:
    /** @brief Back to rest, nothing remembered: a new start. */
    void reset() { *this = PieceTone(); }
    /**
     * @brief One block, both gains gliding across it. At rest nothing happens, to the bit.
     * @param[in]     tone  the shelf's gain over 500 Hz at the block's end, linear
     * @param[in]     wide  the sides' gain over 150 Hz there, linear
     * @param[in,out] l     the mix, left
     * @param[in,out] r     and right
     * @param[in]     n     samples
     * @param[in]     rate  the sample rate, Hz
     */
    void process( float tone, float wide, float *l, float *r, int n, double rate )
    {
        if ( n <= 0 ) return;
        if ( tone == 1.0f && wide == 1.0f && m_tone == 1.0f && m_wide == 1.0f )
        {
            m_running = false;
            return;
        }
        const float aTone = static_cast<float>( 1.0 - std::exp( -TwoPiD * ToneHz / rate ) );
        const float aWide = static_cast<float>( 1.0 - std::exp( -TwoPiD * WideHz / rate ) );
        const float stepTone = ( tone - m_tone ) / static_cast<float>( n ), stepWide = ( wide - m_wide ) / static_cast<float>( n );
        if ( !m_running )
        {   // it sets out from gains of 1, so where its filters stand is not heard: they begin on the signal
            m_low[0] = l[0];
            m_low[1] = r[0];
            m_sideLow = 0.5f * ( l[0] - r[0] );
            m_running = true;
        }
        for ( int i = 0; i < n; ++i )
        {
            m_tone += stepTone;
            m_wide += stepWide;
            m_low[0] += aTone * ( l[i] - m_low[0] );
            m_low[1] += aTone * ( r[i] - m_low[1] );
            const float left = l[i] + ( m_tone - 1.0f ) * ( l[i] - m_low[0] );
            const float right = r[i] + ( m_tone - 1.0f ) * ( r[i] - m_low[1] );
            const float side = 0.5f * ( left - right );
            m_sideLow += aWide * ( side - m_sideLow );
            const float more = ( m_wide - 1.0f ) * ( side - m_sideLow );
            l[i] = left + more;
            r[i] = right - more;
        }
        m_tone = tone;
        m_wide = wide;
    }

private:
    static constexpr double ToneHz = 500.0;   ///< where the shelf's half lies
    static constexpr double WideHz = 150.0;    ///< the sides under it stay: the bass is the middle's
    float m_tone = 1.0f;       ///< the shelf's gain at the end of the last block
    float m_wide = 1.0f;       ///< the sides' gain there
    float m_low[2] = {};       ///< the shelf's low-pass, per channel
    float m_sideLow = 0.0f;    ///< the sides' low-pass
    bool  m_running = false;   ///< whether the filters hold the signal
};

}   // namespace ambient
