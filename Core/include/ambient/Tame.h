/**
 * @file Tame.h
 * @brief The highs tamed (25.11.2026, after Zodiacal's of 13. and 18.11.2026): presence and air measured on the mix as
 *        their share of its power, and as far as they stand over Robert Rich's calm recordings, two high shelves at 1.8
 *        and 6 kHz take the excess away.
 *
 * Rene, 25.11.2026, on all three ambient synths: "Der Klang vieler Presets ist oftmals, insbesondere im hohen Bereich viel
 * zu verrauscht und auch tiefe Toene enthalten zuviele hohe Anteile, so dass insgesamt das Klangbild viel zu hoehenreich
 * ist." Measured the way Zodiacal's sound audit measures (twelve presets, five minutes each as played, against 159 calm
 * Robert Rich recordings), the presence of 1.4 to 5.7 kHz stood at a median of -20.9 dB of the whole in Noctuary where
 * he has -23.6, and single presets far over it -- Genome Veil at -10, FM sources and a lifted master tilt. The master's
 * Balance moves a band by 4 dB at most and over eight seconds; this is the quick and deep half.
 *
 * **Measure:** both ears' power (the air of a wide mix stands largely in its side), over 1425 and over 5700 Hz (two
 * high passes), followed quick to rise (1.5 s) and slow to fall (8 s), so a bright swell is caught while it lasts and a
 * quiet stretch does not reopen the shelves at once.
 *
 * **Aim:** presence over -24.6 dB of the whole and air over -40.9 dB -- his calm medians less one dB -- are taken down,
 * the presence by a second-order high shelf at 1.8 kHz, the air by one at 6 kHz with what the first already took
 * counted (and given back as far as the air stays under its aim), the excess cut 1.3 times over since a shelf takes a
 * band down by less than its depth; up to 15 dB each, deeper at 4 dB a second and back at 1. Nothing is raised over what
 * it was. (Zodiacal's first-order shelves at 2 kHz took the presence of Empyrean's brightest preset down by 3 dB at a
 * depth of 15: at 1.4 kHz they are 2 dB down, at 2.9 kHz 5.) Amount scales the cut; 0 with both shelves
 * back at 0 dB is a true bypass.
 * @author Rene Weller
 */
#pragma once
#include "ambient/Dsp.h"
#include "ambient/ToneEq.h"
#include <algorithm>
#include <cmath>

namespace ambient
{

/** @brief Presence and air brought under Robert Rich's calm medians by two dynamic high shelves. */
class TameHighs
{
public:
    static constexpr float PresAim = -24.6f;   ///< presence (1425-5700 Hz) over this share of the whole is taken down
    static constexpr float AirAim = -40.9f;    ///< air (over 5700 Hz) likewise
    static constexpr float MaxDb = 15.0f;      ///< the most a shelf takes away
    /// A shelf takes a band down by less than its depth (the second-order one at 1.8 kHz is a third of it down at
    /// 1.4 kHz): the excess is cut this many times over.
    static constexpr float  Over = 1.3f;
    static constexpr double Rise = 1.5;    ///< seconds the power follower takes to rise
    static constexpr double Fall = 8.0;    ///< and to fall
    static constexpr float  Down = 4.0f;   ///< dB a second a shelf cuts deeper
    static constexpr float  Back = 1.0f;   ///< and gives back

    /**
     * @brief Sets the rate and clears everything.
     * @param[in] sampleRate  the sample rate in Hz
     */
    void prepare( double sampleRate )
    {
        m_fs = static_cast<float>( sampleRate );
        m_split[0].setQ( 1425.0f, SqrtHalf, m_fs );
        m_split[1].copyCoefficients( m_split[0] );
        m_split[2].setQ( 5700.0f, SqrtHalf, m_fs );
        m_split[3].copyCoefficients( m_split[2] );
        const ToneBand shelves[2] = { { ToneBandE::HIGH_SHELF, 1800.0f, SqrtHalf },
                                      { ToneBandE::HIGH_SHELF, 6000.0f, SqrtHalf } };
        m_eq.prepare( sampleRate, shelves, 2 );
        reset();
    }
    /** @brief Clears the measures and returns both shelves to 0 dB at once. */
    void reset()
    {
        for ( auto &s : m_split ) s.reset();
        for ( double &p : m_pow ) p = 0.0;
        for ( float &c : m_cut ) c = 0.0f;
        m_state.reset();
        const float zero[2] = { 0.0f, 0.0f };
        m_eq.setGains( zero );
    }
    /**
     * @brief One block through the tamer, in place.
     * @param[in,out] L       the left channel
     * @param[in,out] R       the right channel
     * @param[in]     n       samples
     * @param[in]     amount  0 .. 1: the share of the excess taken away
     */
    void process( float *L, float *R, int n, float amount )
    {
        if ( n <= 0 || !( m_fs > 0.0f ) ) return;
        double all = 0.0, over1 = 0.0, over2 = 0.0;
        for ( int i = 0; i < n; ++i )
        {
            float lp, bp, h1l, h1r, h2l, h2r;
            m_split[0].tick( L[i], lp, bp, h1l );
            m_split[1].tick( R[i], lp, bp, h1r );
            m_split[2].tick( L[i], lp, bp, h2l );
            m_split[3].tick( R[i], lp, bp, h2r );
            all += static_cast<double>( L[i] ) * L[i] + static_cast<double>( R[i] ) * R[i];
            over1 += static_cast<double>( h1l ) * h1l + static_cast<double>( h1r ) * h1r;
            over2 += static_cast<double>( h2l ) * h2l + static_cast<double>( h2r ) * h2r;
        }
        const double rise = 1.0 - std::exp( -static_cast<double>( n ) / ( Rise * m_fs ) );
        const double fall = 1.0 - std::exp( -static_cast<double>( n ) / ( Fall * m_fs ) );
        const double got[3] = { all / n, over1 / n, over2 / n };
        for ( int k = 0; k < 3; ++k ) m_pow[k] += ( got[k] > m_pow[k] ? rise : fall ) * ( got[k] - m_pow[k] );
        float       cut[2] = { 0.0f, 0.0f };
        const float a = std::clamp( amount, 0.0f, 1.0f );
        if ( a > 0.0f && m_pow[0] > 1e-12 )
        {
            const float pres =
                static_cast<float>( 10.0 * std::log10( std::max( m_pow[1] - m_pow[2], 1e-30 ) / m_pow[0] ) );
            const float air = static_cast<float>( 10.0 * std::log10( std::max( m_pow[2], 1e-30 ) / m_pow[0] ) );
            cut[0] = std::clamp( std::min( 0.0f, PresAim - pres ) * Over * a, -MaxDb, 0.0f );
            // the presence shelf takes the air down with it: the air's own shelf takes what is left over its aim, and
            // gives back what the first took as far as the air stays under its aim (never more: nothing is raised)
            cut[1] = std::clamp( ( AirAim - ( air + m_cut[0] ) ) * Over * a, -MaxDb, -m_cut[0] );
        }
        const float second = static_cast<float>( n ) / m_fs;
        const float from[2] = { m_cut[0], m_cut[1] };
        for ( int k = 0; k < 2; ++k ) m_cut[k] += std::clamp( cut[k] - m_cut[k], -Down * second, Back * second );
        if ( from[0] == m_cut[0] && from[1] == m_cut[1] )
        {
            m_eq.setGains( m_cut );   // the shelves run at 0 dB while nothing is cut, so they come in without a step
            m_eq.process( m_state, L, R, n );
            return;
        }
        // A cut that moves goes across the block in steps of 32 samples (27.11.2026): set once a block, each block's
        // new cut was a step in the highs at the block's edge -- the most frequent jump left in Noctuary's output.
        constexpr int Step = 32;
        for ( int s = 0; s < n; s += Step )
        {
            const int   len = std::min( Step, n - s );
            const float u = static_cast<float>( s + len ) / static_cast<float>( n );
            const float g[2] = { from[0] + ( m_cut[0] - from[0] ) * u, from[1] + ( m_cut[1] - from[1] ) * u };
            m_eq.setGains( g );
            m_eq.process( m_state, L + s, R + s, len );
        }
    }
    /**
     * @brief A shelf's cut as it stands, for the meters and the tests.
     * @param[in] s  0 the presence shelf (1.8 kHz), 1 the air shelf (6 kHz)
     * @return dB, 0 or less
     */
    float cutDb( int s ) const { return m_cut[std::clamp( s, 0, 1 )]; }

private:
    float         m_fs = 0.0f;     ///< the sample rate
    Svf           m_split[4];      ///< the measures: high passes at 1425 and 5700 Hz, left and right
    double        m_pow[3] = {};   ///< the mix's power, over 1425 and over 5700 Hz, followed
    float         m_cut[2] = {};   ///< the two shelves' cuts, dB, gliding
    ToneEq        m_eq;            ///< the two high shelves, 1.8 and 6 kHz
    ToneEq::State m_state;         ///< their memory
};

}   // namespace ambient
