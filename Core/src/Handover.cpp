/**
 * @file Handover.cpp
 * @brief A preset step's hand-over (see Handover.h).
 * @author Rene Weller
 */
#include "ambient/Handover.h"

#include "ambient/Constants.h"
#include "ambient/Journey.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ambient
{

int stepKey( const Engine &engine )
{
    return clampv( static_cast<int>( std::lround( engine.getParam( ParamIdE::ROOT_NOTE ) ) ), 0, 11 );
}

void keepKey( Engine &engine, int from )
{
    engine.setParam( ParamIdE::ROOT_NOTE, static_cast<float>( journeyKey( from, stepKey( engine ) ) ) );
}

void handOver( const Engine &out, Engine &in )
{
    // The CONDUCTOR's cluster is twelve notes -- not ambient::Slots, which is the four source slots. Arrays of the wrong
    // one of the two had ended the process without a word (PluginProcessor.cpp until 25.12.2026).
    int    notes[ClusterBrain::Slots];
    float  vels[ClusterBrain::Slots];
    double hz[ClusterBrain::Slots];
    for ( int which = 0; which < 2; ++which )
    {
        const bool second = which == 1;
        const int  n = out.soundingCluster( notes, vels, second );
        for ( int i = 0; i < n; ++i ) hz[i] = out.frequencyOf( notes[i] );   // only the common tones go over (28.11.2026)
        if ( n > 0 )
            in.adoptCluster( notes, vels, n, second, hz );
        else if ( !second )
            in.requestBrainFill();
    }
    // A sequence that was running keeps its ring and its place in it, a gap that was half over stays half over. The note
    // that was sounding belongs to the engine that is leaving.
    in.adoptNear( out.nearState() );
}

void carrySettings( const Engine &out, Engine &in )
{
    in.setNearGuard( out.nearGuard() );
    for ( int slot = 0; slot < 2; ++slot )
    {
        if ( out.morphSlotSet( slot ) )
        {
            float v[NumParams];
            out.morphSlot( slot, v );
            in.setMorphSlot( slot, v );
        }
        else
        {
            in.clearMorphSlot( slot );
        }
    }
}

bool StepAuto::leave( bool now )
{
    const bool own = m_moved && now == m_set ? m_own : now;
    m_moved = false;
    return own;
}

bool StepAuto::step( const std::string &near, bool now )
{
    m_own = leave( now );
    if ( near.empty() ) return m_own;
    m_set = near == "auto";
    m_moved = true;
    return m_set;
}

namespace
{
/** @brief Whether steps are led as on an album at all. @return false with AMBIENT_ALBUM_STEP=0 in the environment */
bool albumSteps()
{
    static const bool on = []
    {
        const char *e = std::getenv( "AMBIENT_ALBUM_STEP" );
        return e == nullptr || e[0] != '0';
    }();
    return on;
}
}   // namespace

void StepFade::begin( bool album )
{
    m_position.store( 0.0f, std::memory_order_relaxed );
    m_head = 0.0;
    m_album = album && albumSteps();
    m_walking = false;
    m_fresh = true;
}

void StepFade::stop()
{
    begin( false );
}

void StepFade::lead( Engine &out, Engine &in, double seconds )
{
    float leaving[2 * ClusterBrain::Slots];
    in.setFadeHeard( leaving, out.jamNotes( leaving, 2 * ClusterBrain::Slots ) );
    if ( m_fresh ) out.leadOn();   // it may have been arriving itself when this step came
    m_fresh = false;
    if ( !m_album ) return;
    const bool early = static_cast<double>( position() ) < AlbumMiddle;
    if ( early && ( m_walking || seconds >= AlbumSeconds ) )
    {
        in.walkWith( out );
        m_walking = true;
    }
    else if ( !early && m_walking )
    {
        in.leadOn();
        out.ringOut( AlbumRingOut * seconds );
        m_walking = false;
    }
}

bool StepFade::mix( float *left, float *right, const float *outLeft, const float *outRight, int n, double sr,
                    double seconds )
{
    if ( n <= 0 ) return false;
    const double t0 = static_cast<double>( position() );
    // The ramp does not start before there is something to ramp in: -60 dBFS is audible, and a conductor that has not
    // played its first note is not. The head start is capped, so a preset that is silent by design still arrives.
    bool ramping = t0 > 0.0;
    if ( !ramping )
    {
        double e = 0.0;
        for ( int i = 0; i < n; ++i )
            e += static_cast<double>( left[i] ) * left[i] + static_cast<double>( right[i] ) * right[i];
        m_head += n / sr;
        ramping = std::sqrt( e / ( 2.0 * n ) ) > 1.0e-3 || m_head >= HeadStart;
    }
    const double t1 = ramping ? std::min( 1.0, t0 + n / ( sr * std::max( seconds, 0.25 ) ) ) : 0.0;
    const float  inA = static_cast<float>( std::sin( 0.5 * PiD * t0 ) ), inB = static_cast<float>( std::sin( 0.5 * PiD * t1 ) );
    const float  outA = static_cast<float>( std::cos( 0.5 * PiD * t0 ) ), outB = static_cast<float>( std::cos( 0.5 * PiD * t1 ) );
    const float  step = 1.0f / static_cast<float>( n );
    for ( int i = 0; i < n; ++i )
    {
        const float x = static_cast<float>( i + 1 ) * step;
        const float gIn = inA + ( inB - inA ) * x, gOut = outA + ( outB - outA ) * x;
        left[i] = left[i] * gIn + outLeft[i] * gOut;
        right[i] = right[i] * gIn + outRight[i] * gOut;
    }
    m_position.store( static_cast<float>( t1 ), std::memory_order_relaxed );
    if ( t1 < 1.0 ) return false;
    if ( m_walking ) m_walking = false;
    return true;
}

int scoreOfBoth( const Engine &live, int liveTag, const Engine *leaving, float position, ScoreNote *notes, int most,
                 ScoreLayer *layers )
{
    constexpr uint32_t PerEngine = 1024;   // slots of an engine: more than it has voices
    int                n = live.scoreNotes( notes, most );
    live.scoreLayers( layers );
    const float in = leaving != nullptr ? static_cast<float>( std::sin( 0.5 * PiD * position ) ) : 1.0f;
    for ( int i = 0; i < n; ++i )
    {
        notes[i].m_slot += static_cast<uint32_t>( liveTag & 1 ) * PerEngine;
        notes[i].m_gain *= in;
    }
    if ( leaving == nullptr ) return n;
    const float out = static_cast<float>( std::cos( 0.5 * PiD * position ) );
    const int   more = leaving->scoreNotes( notes + n, most - n );
    for ( int i = n; i < n + more; ++i )
    {
        notes[i].m_slot += static_cast<uint32_t>( ( liveTag & 1 ) ^ 1 ) * PerEngine;
        notes[i].m_gain *= out;
    }
    ScoreLayer theirs[ScoreLayers];
    leaving->scoreLayers( theirs );
    for ( int k = 0; k < ScoreLayers; ++k )
    {
        const float a = layers[k].m_power * in * in, b = theirs[k].m_power * out * out;
        if ( a + b > 0.0f ) layers[k].m_hz = ( a * layers[k].m_hz + b * theirs[k].m_hz ) / ( a + b );
        layers[k].m_power = a + b;
    }
    return n + more;
}

}   // namespace ambient
