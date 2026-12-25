/**
 * @file ScoreCues.cpp
 * @brief The score cues for a visualiser: see ScoreCues.h.
 * @author Rene Weller
 */
#include "ScoreCues.h"

#include "Frame.h"

namespace frame
{

namespace
{
constexpr int    TicksOn = 30;           ///< looks a second while the cues are on ...
constexpr int    TicksOff = 2;           ///< ... and at the settings while they are off
constexpr double Still = 0.5;            ///< s without a block after which the audio stands still
constexpr float  SceneEnergy = 0.35f;    ///< how much of a scene a preset is: an ambient piece has no drops
/// the pitch classes as the key names them
const char *const Roots[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}   // namespace

ScoreCues::ScoreCues( Host host ) : m_host( std::move( host ) )
{
    startTimerHz( TicksOff );
}

ScoreCues::~ScoreCues()
{
    stopTimer();
    if ( m_port != 0 ) m_score.end();
}

juce::String ScoreCues::status() const
{
    if ( m_port == 0 ) return Settings::of( m_host.m_app ).cues() ? "no socket" : "off";
    return juce::String( m_sent ) + " sent";
}

void ScoreCues::follow()
{
    const Settings &s = Settings::of( m_host.m_app );
    const int       want = s.cues() ? s.cuePort() : 0;
    if ( want == m_port ) return;
    if ( m_port != 0 ) m_score.end();   // to the port it leaves
    m_out.disconnect();
    m_port = want > 0 && m_out.connect( "127.0.0.1", want ) ? want : 0;
    m_sent = 0;
    m_bar = -1;
    m_key = m_scene = {};
    m_host.m_listen( m_port != 0 );
    // two programs, or two runs of one, do not share their numbers
    if ( m_port != 0 ) m_score.begin( juce::Random::getSystemRandom().nextInt( 1 << 30 ) );
    startTimerHz( m_port != 0 ? TicksOn : TicksOff );
}

void ScoreCues::timerCallback()
{
    follow();
    if ( m_port == 0 ) return;
    const double seconds = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if ( const std::uint32_t blocks = m_blocks.load( std::memory_order_relaxed ); blocks != m_seen )
    {
        m_seen = blocks;
        m_movedAt = seconds;
    }
    m_now = Now{};
    if ( seconds - m_movedAt > Still )
    {   // no device, a stopped host: what the engine last said is not heard any more
        m_score.step( seconds, nullptr, 0, nullptr );
        return;
    }
    m_host.m_ask( m_now );
    frameOfIt( m_now );
    m_score.step( seconds, m_now.m_notes, m_now.m_count, m_now.m_layers );
}

void ScoreCues::frameOfIt( const Now &now )
{
    if ( now.m_bar >= 0 && now.m_bar != m_bar &&
         counted( m_out.send( m_host.m_prefix + "/bar", static_cast<juce::int32>( now.m_bar ) ) ) )
        m_bar = now.m_bar;
    if ( now.m_root >= 0 )
        if ( const juce::String key = juce::String( Roots[now.m_root % 12] ) + " " + now.m_tuning;
             key != m_key && counted( m_out.send( m_host.m_prefix + "/key", key ) ) )
            m_key = key;
    if ( now.m_scene.isEmpty() || now.m_scene == m_scene ) return;
    // Noctuary has a word of its own for it; in Phosphene's dialect a new preset is a section
    const bool own = m_host.m_prefix == "/noct";
    if ( counted( m_out.send( m_host.m_prefix + ( own ? "/scene" : "/section" ),
                              own ? now.m_scene : juce::String( "Groove" ), SceneEnergy ) ) )
        m_scene = now.m_scene;
}

void ScoreCues::note( int id, float pitch, float velocity, const char *voice )
{
    counted( m_out.send( m_host.m_prefix + "/note", static_cast<juce::int32>( id ), pitch, velocity,
                         juce::String( voice ) ) );
}

void ScoreCues::layer( int number, float level, float brightness, const char *name )
{
    counted( m_out.send( m_host.m_prefix + "/layer", static_cast<juce::int32>( number ), level, brightness,
                         juce::String( name ) ) );
}

bool ScoreCues::counted( bool sent )
{
    if ( sent ) ++m_sent;
    return sent;
}

}   // namespace frame
