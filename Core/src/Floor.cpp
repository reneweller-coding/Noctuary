/**
 * @file Floor.cpp
 * @brief The floor's levels (see Floor.h).
 * @author Rene Weller
 */
#include "ambient/Floor.h"
#include "ambient/MeterLanes.h"

#include <algorithm>
#include <cmath>

namespace ambient
{

namespace
{
constexpr float FloorSubHz = 56.0f;     ///< the sub's upper edge, the bass band's lower
constexpr float FloorSubLowHz = 22.1f;  ///< the sub's lower edge, as the references measure it (29.11.2026)
constexpr float FloorBassHz = 141.0f;   ///< the bass band's upper edge
constexpr float FloorStartDb = -12.0f;  ///< where both levels begin, before anything is heard
constexpr float FloorMinDb = -60.0f;    ///< the lowest level (silent there)
constexpr float FloorMaxDb = 6.0f;      ///< the highest
constexpr float FloorGlideDb = 0.25f;   ///< the levels' step per block (2.5 dB a second)
}   // namespace

void FloorMatch::prepare( double sampleRate )
{
    m_rate = sampleRate;
    for ( int c = 0; c < 2; ++c )
    {
        m_restMeter[0][c].prepare( FloorSubLowHz, FloorSubHz, sampleRate );   // from 22.1 Hz (29.11.2026): no tone
        m_restMeter[1][c].prepare( FloorSubHz, FloorBassHz, sampleRate );
        for ( int v = 0; v < Voices; ++v )
        {
            m_voiceMeter[v][0][c].prepare( FloorSubLowHz, FloorSubHz, sampleRate );   // under it counts as sub
            m_voiceMeter[v][1][c].prepare( FloorSubHz, FloorBassHz, sampleRate );
        }
    }
    m_blockLength = std::max( 1, static_cast<int>( 0.1 * sampleRate ) );
    m_avgCoef = static_cast<float>( 1.0 - std::exp( -0.1 / 4.0 ) );
    m_fastCoef = static_cast<float>( 1.0 - std::exp( -0.1 / 0.5 ) );
    reset();
}

void FloorMatch::reset()
{
    for ( auto &band : m_restMeter )
        for ( BandMeter &m : band ) m.clear();
    for ( auto &voice : m_voiceMeter )
        for ( auto &band : voice )
            for ( BandMeter &m : band ) m.clear();
    m_blockRest.fill( 0.0 );
    m_avgRest.fill( 0.0 );
    m_fastRest = 0.0;
    for ( int v = 0; v < Voices; ++v )
        for ( int k = 0; k < 3; ++k ) m_blockVoice[v][k] = m_avgVoice[v][k] = 0.0;
    m_db.fill( FloorStartDb );
    m_from.fill( 0.0f );   // silent until the music is heard (the presence)
    m_to.fill( 0.0f );
    m_loudest = 0.0;
    m_count = 0;
    m_heard = false;
}

void FloorMatch::setAims( float bassDb, float subDb )
{
    m_bassAim = std::pow( 10.0, bassDb / 10.0 );
    m_subAim = std::pow( 10.0, subDb / 10.0 );
}

void FloorMatch::solve( double &x, double &y ) const
{
    x = y = -1.0;
    const double R = m_avgRest[2];
    if ( R <= 1e-14 ) return;   // nothing to stand under: keep the levels
    const double d = m_subAim, b = m_bassAim;
    const double r1 = d * R - m_avgRest[0], r2 = b * R - m_avgRest[1];
    // The whole's sub share at d and its bass share at b, with x and y the voices' power gains:
    //   x (As - d At) + y (Bs - d Bt) = d R - Rs,   x (Ab - b At) + y (Bb - b Bt) = b R - Rb.
    // Each voice's power, all of it in the two bands (27.11.2026). The meters are crossovers: they share a broad
    // signal out between the bands, but a single tone inside a band an octave wide they read low -- the bass voice at
    // 92 Hz at 55 hundredths of its power, the Foundation at 46 Hz at 47. So the floor was raised until it held two
    // thirds of the whole where its aims ask for under four tenths (measured: the bass band at -2.5 dB of the whole
    // for an aim of -5.2, and one low tone holding 66 % of the power against 14 % in 23 reference pieces). What the
    // meters read is kept as the split between the bands and scaled to the voice's whole.
    double An[3], Bn[3];
    auto   whole = []( const double *V, double *o ) {
        const double in = V[0] + V[1];
        const double k = in > 1e-30 ? V[2] / in : 1.0;
        o[0] = V[0] * k;
        o[1] = V[1] * k;
        o[2] = V[2];
    };
    whole( m_avgVoice[0], An );
    whole( m_avgVoice[1], Bn );
    const double *A = An, *B = Bn;
    const bool    haveA = A[2] > 1e-14, haveB = B[2] > 1e-14;
    // A voice alone serves the band it mostly fills; none at all where the rest holds that band already.
    auto alone = [&]( const double *V ) {
        if ( V[2] <= 1e-14 ) return 0.0;
        const bool   sub = V[0] > V[1];
        const double c = sub ? V[0] - d * V[2] : V[1] - b * V[2];
        const double r = sub ? r1 : r2;
        return c > 1e-30 ? std::max( r / c, 0.0 ) : 0.0;
    };
    if ( haveA && haveB )
    {
        const double a11 = A[0] - d * A[2], a12 = B[0] - d * B[2], a21 = A[1] - b * A[2], a22 = B[1] - b * B[2];
        const double det = a11 * a22 - a12 * a21;
        // Two voices on one octave fill the bands alike: no answer of their own (the first then carries it).
        if ( std::fabs( det ) > 1e-3 * ( std::fabs( a11 * a22 ) + std::fabs( a12 * a21 ) ) )
        {
            x = ( r1 * a22 - a12 * r2 ) / det;
            y = ( a11 * r2 - a21 * r1 ) / det;
            if ( x >= 0.0 && y >= 0.0 ) return;
        }
        if ( x < 0.0 && y >= 0.0 )
        {
            x = 0.0;
            y = alone( B );
            return;
        }
        // The first voice alone where it reaches the sub or the bass at all; else the second.
        if ( A[0] + A[1] > 0.1 * A[2] )
        {
            x = alone( A );
            y = 0.0;
        }
        else
        {
            x = 0.0;
            y = alone( B );
        }
        return;
    }
    x = haveA ? alone( A ) : 0.0;
    y = haveB ? alone( B ) : 0.0;
}

void FloorMatch::block()
{
    // The gate: on the rest, within 8 dB of its loudest block of about the last minute.
    const double total = m_blockRest[2];
    m_fastRest += ( total - m_fastRest ) * m_fastCoef;
    m_loudest = std::max( m_loudest * std::pow( 10.0, -0.1 / 60.0 ), total );
    if ( total > 1e-12 && total >= m_loudest * std::pow( 10.0, -MixGateDb / 10.0 ) )
    {
        for ( int k = 0; k < 3; ++k )
        {
            const size_t i = static_cast<size_t>( k );
            m_avgRest[i] = m_heard ? m_avgRest[i] + ( m_blockRest[i] - m_avgRest[i] ) * m_avgCoef : m_blockRest[i];
            for ( int v = 0; v < Voices; ++v )
                m_avgVoice[v][k] =
                    m_heard ? m_avgVoice[v][k] + ( m_blockVoice[v][k] - m_avgVoice[v][k] ) * m_avgCoef : m_blockVoice[v][k];
        }
        m_heard = true;
    }
    m_blockRest.fill( 0.0 );
    for ( int v = 0; v < Voices; ++v )
        for ( int k = 0; k < 3; ++k ) m_blockVoice[v][k] = 0.0;
    // The next block's ramp: from where this one ended, a step towards the aims.
    m_from = m_to;
    if ( !m_heard ) return;
    // The presence: the rest's amplitude now against its gated average -- 0 in silence, 1 while the music plays.
    const float presence = m_fastRest > 1e-14 && m_avgRest[2] > 0.0
                               ? static_cast<float>( std::min( 1.0, std::sqrt( m_fastRest / m_avgRest[2] ) ) )
                               : 0.0f;
    double gains[Voices];
    solve( gains[0], gains[1] );
    for ( int v = 0; v < Voices; ++v )
    {
        const size_t i = static_cast<size_t>( v );
        if ( gains[v] >= 0.0 )
        {
            const float aim = gains[v] > 1e-6
                                  ? std::clamp( static_cast<float>( 10.0 * std::log10( gains[v] ) ), FloorMinDb, FloorMaxDb )
                                  : FloorMinDb;
            m_db[i] += std::clamp( aim - m_db[i], -FloorGlideDb, FloorGlideDb );
        }
        m_to[i] = m_db[i] <= FloorMinDb + 0.01f || presence < 1.0e-5f ? 0.0f : presence * std::pow( 10.0f, m_db[i] / 20.0f );
    }
}

void FloorMatch::process( const float *restL, const float *restR, const float *aL, const float *aR, const float *bL,
                          const float *bR, float *outL, float *outR, int n )
{
    const float *vl[Voices] = { aL, bL };
    const float *vr[Voices] = { aR, bR };
    const float  inv = 1.0f / static_cast<float>( m_blockLength );
    MeterLanes   lanes;   // [rest, first voice, second voice][sub, bass], the left side's and then the right's
    static_assert( Voices == 2, "three inputs a side" );
    for ( int s = 0; s < 2; ++s )
        for ( int c = 0; c < 2; ++c )
        {
            lanes.take( c * MeterLanes::Half + s, m_restMeter[s][c] );
            for ( int v = 0; v < Voices; ++v ) lanes.take( c * MeterLanes::Half + 2 + 2 * v + s, m_voiceMeter[v][s][c] );
        }
    lanes.ready();
    alignas( 32 ) double sq[MeterLanes::Lanes];
    for ( int done = 0; done < n; )
    {
        // Split at every block's end: the levels ramp over a block, the same samples whatever the host's blocks.
        const int len = std::min( n - done, m_blockLength - m_count );
        for ( int j = 0; j < len; ++j )
        {
            const int   i = done + j;
            const float t = static_cast<float>( m_count + j + 1 ) * inv;
            const float l = restL[i], r = restR[i];
            const float in[6] = { l, vl[0][i], vl[1][i], r, vr[0][i], vr[1][i] };
            lanes.stepThree( in, sq );
            m_blockRest[0] += sq[0] + sq[MeterLanes::Half];
            m_blockRest[1] += sq[1] + sq[MeterLanes::Half + 1];
            m_blockRest[2] += static_cast<double>( l ) * l + static_cast<double>( r ) * r;
            float oL = 0.0f, oR = 0.0f;
            for ( int v = 0; v < Voices; ++v )
            {
                const float x = vl[v][i], y = vr[v][i];
                for ( int s = 0; s < 2; ++s )
                    m_blockVoice[v][s] += sq[2 + 2 * v + s] + sq[MeterLanes::Half + 2 + 2 * v + s];
                m_blockVoice[v][2] += static_cast<double>( x ) * x + static_cast<double>( y ) * y;
                const size_t k = static_cast<size_t>( v );
                const float  g = m_from[k] + ( m_to[k] - m_from[k] ) * t;
                oL += g * x;
                oR += g * y;
            }
            outL[i] = oL;
            outR[i] = oR;
        }
        done += len;
        m_count += len;
        if ( m_count >= m_blockLength )
        {
            m_count = 0;
            block();
        }
    }
    for ( int s = 0; s < 2; ++s )
        for ( int c = 0; c < 2; ++c )
        {
            lanes.give( c * MeterLanes::Half + s, m_restMeter[s][c] );
            for ( int v = 0; v < Voices; ++v ) lanes.give( c * MeterLanes::Half + 2 + 2 * v + s, m_voiceMeter[v][s][c] );
        }
}

}   // namespace ambient
