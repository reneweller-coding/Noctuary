/**
 * @file NightDesk.cpp
 * @brief The listener's desk for a night (see NightDesk.h).
 * @author Rene Weller
 */
#include "NightDesk.h"
#include "Frame.h"

#include <algorithm>
#include <cmath>

namespace frame
{

namespace
{
/** @brief A preset has to have played this long to stand in the night's list, seconds (not what somebody clicks through). */
constexpr double ListedAfter = 20.0;
/** @brief Minutes in words. @param[in] m  minutes @return "45 min", "1 h 30 min" */
juce::String minutesText( int m )
{
    if ( m < 60 ) return juce::String( m ) + " min";
    return juce::String( m / 60 ) + " h" + ( m % 60 != 0 ? " " + juce::String( m % 60 ) + " min" : juce::String() );
}
}   // namespace

DeskLine::DeskLine( juce::Colour back, juce::Colour ink ) : m_back( back ), m_ink( ink )
{
    setInterceptsMouseClicks( false, false );
    setVisible( false );
}

void DeskLine::show( const juce::String &text )
{
    m_text = text;
    if ( auto *p = getParentComponent() )
    {
        const int w = std::min( p->getWidth() - 24, 40 + juce::GlyphArrangement::getStringWidthInt(
                                                             juce::Font( juce::FontOptions( 15.0f ) ), text ) );
        setBounds( ( p->getWidth() - w ) / 2, p->getHeight() - 58, w, 34 );
    }
    setVisible( true );
    toFront( false );
    repaint();
    startTimer( 6000 );
}

void DeskLine::paint( juce::Graphics &g )
{
    g.setColour( m_back.withAlpha( 0.94f ) );
    g.fillRoundedRectangle( getLocalBounds().toFloat(), 6.0f );
    g.setColour( m_ink );
    g.setFont( juce::FontOptions( 15.0f ) );
    g.drawFittedText( m_text, getLocalBounds().reduced( 14, 4 ), juce::Justification::centred, 1, 0.7f );
}

NightDesk::NightDesk( Host host, bool remembers ) : m_host( std::move( host ) ), m_remembers( remembers )
{
    if ( m_remembers )
    {
        const Settings &s = Settings::of( m_host.m_app );
        m_quiet.store( juce::jlimit( 0.0f, ambient::QuietShelf::MostDb, s.value( "quietListening", "0" ).getFloatValue() ) );
        m_curve = juce::jlimit( 0, static_cast<int>( ambient::NightCurve::MostDb ), s.value( "nightCurve", "0" ).getIntValue() );
        m_round = s.value( "journeysGoRound", "0" ).getIntValue() > 0;
        m_fadeMinutes = juce::jlimit( 1, 120, s.value( "sleepFade", "30" ).getIntValue() );
        if ( m_host.m_standalone ) readList();
        // Kept by the standalone from the start; in a project the host records, so there it is asked for.
        m_tape.setMinutes( s.value( "tapeMinutes", m_host.m_standalone ? "10" : "0" ).getIntValue() );
    }
    startTimer( 1000 );
}

NightDesk::~NightDesk()
{
    stopTimer();
    *m_alive = false;
}

void NightDesk::prepare( double sampleRate )
{
    m_tape.prepare( sampleRate );
    m_tape.setMinutes( m_tape.minutes() );
    m_shelf.prepare( sampleRate );
    m_bedtime.prepare( sampleRate );
}

void NightDesk::process( float *L, float *R, int n )
{
    m_tape.push( L, R, n );
    m_shelf.process( L, R, n, m_quiet.load( std::memory_order_relaxed ) );
    m_bedtime.process( L, R, n );
}

void NightDesk::remember( const juce::String &key, const juce::String &value ) const
{
    if ( m_remembers ) Settings::of( m_host.m_app ).setValue( key, value );
}

void NightDesk::say( const juce::String &text ) const
{
    if ( m_onSay ) m_onSay( text );
}

void NightDesk::setQuiet( float db )
{
    m_quiet.store( juce::jlimit( 0.0f, ambient::QuietShelf::MostDb, db ) );
    remember( "quietListening", juce::String( m_quiet.load() ) );
}

void NightDesk::setCurve( int db )
{
    m_curve = juce::jlimit( 0, static_cast<int>( ambient::NightCurve::MostDb ), db );
    remember( "nightCurve", juce::String( m_curve ) );
    m_nightOn = false;   // taken up anew at the next tick, from where the night stands
}

void NightDesk::setGoesRound( bool on )
{
    m_round = on;   // off: each journey's own word again, a file of the player's may go round
    remember( "journeysGoRound", on ? "1" : "0" );
    if ( m_host.m_roundChanged ) m_host.m_roundChanged();
    m_nightOn = false;   // the curve learns of the end, or that there is none
    say( on ? "Journeys begin again at their end" : "Journeys end after their last step, which plays on" );
}

void NightDesk::setSleep( int minutes )
{
    m_told = false;
    m_sleepAtEnd = minutes < 0;
    if ( minutes > 0 )
        m_bedtime.sleepIn( minutes * 60.0, m_fadeMinutes * 60.0 );
    else
        m_bedtime.stayAwake();
    if ( minutes > 0 )
        say( "Silent in " + minutesText( minutes ) + ", fading over the last " +
             minutesText( std::min( minutes, m_fadeMinutes ) ) );
    else if ( minutes < 0 )
        say( "Fades out with the journey's end" );
    else
        say( "No sleep timer" );
}

juce::String NightDesk::carry() const
{
    const double gone = m_nightSince > 0.0 ? ( juce::Time::getMillisecondCounterHiRes() - m_nightSince ) * 0.001 : -1.0;
    return juce::String( m_bedtime.sleepsIn(), 1 ) + " " + juce::String( m_sleepAtEnd ? 1 : 0 ) + " " +
           juce::String( gone, 1 ) + " " + juce::String( m_bedtime.nightDb(), 3 );
}

void NightDesk::takeUp( const juce::String &line )
{
    const juce::StringArray f = juce::StringArray::fromTokens( line, " ", "" );
    if ( f.size() < 4 ) return;
    if ( const double left = f[0].getDoubleValue(); left >= 0.0 )
        m_bedtime.sleepIn( std::max( left, 5.0 ), m_fadeMinutes * 60.0 );
    m_sleepAtEnd = f[1].getIntValue() != 0;
    if ( const double gone = f[2].getDoubleValue(); gone >= 0.0 )
    {
        m_nightSince = juce::Time::getMillisecondCounterHiRes() - gone * 1000.0;
        m_bedtime.resumeAt( f[3].getDoubleValue() );
    }
}

void NightDesk::keepNow()
{
    if ( m_tape.minutes() == 0 )
    {
        say( "The tape is off: Settings, Night and listening, Keep the last minutes" );
        return;
    }
    const juce::Time  now = juce::Time::getCurrentTime();
    const juce::String name = m_host.m_playing ? m_host.m_playing() : juce::String();
    const juce::File   file = recordings().getNonexistentChildFile(
        juce::File::createLegalFileName( now.formatted( "%Y-%m-%d %H.%M" ) + ( name.isEmpty() ? "" : " " + name ) ), ".flac" );
    say( "Keeping the last " + minutesText( std::max( 1, juce::roundToInt( m_tape.keptSeconds() / 60.0 ) ) ) + " ..." );
    m_tape.keep( file,
                 [this, alive = std::weak_ptr<bool>( m_alive ), file, name]( double seconds )
                 {
                     const auto there = alive.lock();
                     if ( there == nullptr || !*there ) return;
                     if ( seconds <= 0.0 )
                     {
                         say( "Nothing was kept: " + file.getFullPathName() + " could not be written" );
                         return;
                     }
                     say( "Kept " + juce::String( seconds / 60.0, 1 ) + " min: " + file.getFullPathName() );
                     for ( auto e = m_list.rbegin(); e != m_list.rend(); ++e )
                         if ( e->m_name == name )
                         {
                             e->m_note = "kept: " + file.getFileName();
                             break;
                         }
                     writeList();
                 } );
}

void NightDesk::rateNow( int verdict )
{
    const juce::String name = m_host.m_playing ? m_host.m_playing() : juce::String();
    if ( name.isEmpty() || !m_host.m_rate || !m_host.m_verdict ) return;
    const bool same = m_host.m_verdict( name ) == verdict;
    m_host.m_rate( name, same ? 0 : verdict );
    say( name + ( same ? ": no verdict any more" : verdict > 0 ? ": liked" : ": never again" ) );
    writeList();
}

bool NightDesk::keyPressed( const juce::KeyPress &key )
{
    if ( key == juce::KeyPress::F6Key )
        rateNow( 1 );
    else if ( key == juce::KeyPress::F7Key )
        rateNow( -1 );
    else if ( key == juce::KeyPress::F8Key )
        keepNow();
    else
        return false;
    return true;
}

juce::String NightDesk::keysText()
{
    return "F6\tlike the preset that plays (again: no verdict)\n"
           "F7\tnever this preset again\n"
           "F8\tkeep the last minutes as a file\n";
}

juce::String NightDesk::status() const
{
    juce::StringArray what;
    if ( m_tape.recording() )
    {
        const int s = juce::roundToInt( m_tape.recordedSeconds() );
        what.add( "recording " + juce::String( s / 60 ) + ":" + juce::String( s % 60 ).paddedLeft( '0', 2 ) );
    }
    if ( m_bedtime.asleep() )
        what.add( "asleep" );
    else if ( const double left = m_bedtime.sleepsIn(); left >= 0.0 )
        what.add( "silent in " + minutesText( std::max( 1, static_cast<int>( std::ceil( left / 60.0 ) ) ) ) );
    else if ( m_sleepAtEnd )
        what.add( "ends with the journey" );
    return what.joinIntoString( ", " );
}

juce::File NightDesk::recordings() const
{
    return juce::File::getSpecialLocation( juce::File::userMusicDirectory ).getChildFile( m_host.m_app );
}

juce::File NightDesk::listFile() const
{   // a night belongs to its evening: until noon it is still yesterday's
    const juce::Time evening = juce::Time::getCurrentTime() - juce::RelativeTime::hours( 12.0 );
    return juce::File::getSpecialLocation( juce::File::userDocumentsDirectory )
        .getChildFile( m_host.m_app )
        .getChildFile( "Nights" )
        .getChildFile( evening.formatted( "%Y-%m-%d" ) + ".txt" );
}

juce::String NightDesk::verdictText( const juce::String &name ) const
{
    const int v = m_host.m_verdict ? m_host.m_verdict( name ) : 0;
    return v > 0 ? "liked" : v < 0 ? "never again" : "";
}

void NightDesk::writeList() const
{
    if ( !m_remembers || !m_host.m_standalone || m_list.empty() ) return;
    juce::String t = "# " + m_host.m_app + ": what played this night (time, preset, verdict, note)\n";
    for ( const Entry &e : m_list )
        t << e.m_at.formatted( "%Y-%m-%d %H:%M:%S" ) << "\t" << e.m_name << "\t" << verdictText( e.m_name ) << "\t"
          << e.m_note << "\n";
    const juce::File f = listFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText( t, false, false, "\n" );
}

void NightDesk::readList()
{
    juce::StringArray lines;
    lines.addLines( listFile().loadFileAsString() );
    for ( const juce::String &l : lines )
    {
        if ( l.startsWithChar( '#' ) || l.isEmpty() ) continue;
        const juce::StringArray f = juce::StringArray::fromTokens( l, "\t", "" );
        if ( f.size() < 2 ) continue;
        const juce::StringArray n = juce::StringArray::fromTokens( f[0], "- :", "" );
        if ( n.size() < 6 ) continue;
        m_list.push_back( { juce::Time( n[0].getIntValue(), n[1].getIntValue() - 1, n[2].getIntValue(), n[3].getIntValue(),
                                        n[4].getIntValue(), n[5].getIntValue() ),
                            f[1], f.size() > 3 ? f[3] : juce::String() } );
    }
}

void NightDesk::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    // --- what plays
    const juce::String name = m_host.m_playing ? m_host.m_playing() : juce::String();
    if ( name != m_seen )
    {
        m_seen = name;
        m_seenSince = now;
    }
    const juce::Time since = juce::Time::getCurrentTime() - juce::RelativeTime( ( now - m_seenSince ) * 0.001 );
    if ( m_host.m_standalone && name.isNotEmpty() && now - m_seenSince >= ListedAfter * 1000.0 &&
         ( m_list.empty() || m_list.back().m_name != name ) )
    {
        // a new evening is a new list
        if ( !m_list.empty() && ( since - m_list.back().m_at ).inHours() > 12.0 ) m_list.clear();
        m_list.push_back( { since, name, {} } );
        writeList();
    }
    // --- the night
    const bool runs = m_host.m_journeyRuns && m_host.m_journeyRuns();
    if ( runs != m_nightOn )
    {
        if ( runs )
        {
            const bool fresh = m_nightSince <= 0.0;
            if ( fresh ) m_nightSince = now;
            const double gone = ( now - m_nightSince ) * 0.001, left = m_host.m_nightLeft ? m_host.m_nightLeft() : -1.0;
            const bool   round = m_host.m_journeyRound && m_host.m_journeyRound();   // no morning to come back up for
            m_bedtime.startNight( m_curve, left >= 0.0 && !round ? gone + left : -1.0, gone );
        }
        else
        {
            m_bedtime.stopNight();
            m_nightSince = 0.0;
        }
        m_nightOn = runs;
    }
    // --- the timer
    if ( m_sleepAtEnd && runs && m_bedtime.sleepsIn() < 0.0 )
    {
        const double left = m_host.m_nightLeft ? m_host.m_nightLeft() : -1.0;
        if ( left >= 0.0 && left <= m_fadeMinutes * 60.0 ) m_bedtime.sleepIn( left, left );
    }
    if ( m_bedtime.asleep() )
    {   // told to stop, and a second later, when it has, awake again: whoever plays next is heard at once
        if ( !m_told && m_host.m_sleep )
            m_host.m_sleep();
        else
            m_bedtime.stayAwake();
        m_told = !m_told;
        m_sleepAtEnd = false;
    }
}

juce::PopupMenu NightDesk::listMenu()
{
    juce::PopupMenu menu;
    const int       n = static_cast<int>( m_list.size() ), from = std::max( 0, n - 60 );
    for ( int i = from; i < n; ++i )
    {
        const Entry        e = m_list[static_cast<size_t>( i )];
        const int          v = m_host.m_verdict ? m_host.m_verdict( e.m_name ) : 0;
        const juce::String mark = verdictText( e.m_name );
        juce::PopupMenu    one;
        if ( m_host.m_play ) one.addItem( "Play it again", [this, e] { m_host.m_play( e.m_name ); } );
        if ( m_host.m_rate )
        {
            one.addItem( "Liked", true, v > 0,
                         [this, e, v]
                         {
                             m_host.m_rate( e.m_name, v > 0 ? 0 : 1 );
                             writeList();
                         } );
            one.addItem( "Never again", true, v < 0,
                         [this, e, v]
                         {
                             m_host.m_rate( e.m_name, v < 0 ? 0 : -1 );
                             writeList();
                         } );
        }
        menu.addSubMenu( e.m_at.formatted( "%H:%M" ) + "   " + e.m_name + ( mark.isEmpty() ? "" : "   (" + mark + ")" ) +
                             ( e.m_note.isEmpty() ? "" : "   " + e.m_note ),
                         one );
    }
    if ( n > 0 )
    {
        menu.addSeparator();
        menu.addItem( "The list as a file ...", [this] { listFile().revealToUser(); } );
    }
    return menu;
}

void NightDesk::fillMenu( juce::PopupMenu &menu )
{
    juce::PopupMenu night;
    const double    left = m_bedtime.sleepsIn();
    if ( const juce::String s = status(); s.isNotEmpty() ) night.addSectionHeader( s );
    {
        juce::PopupMenu sleep;
        sleep.addItem( "Off", true, left < 0.0 && !m_sleepAtEnd, [this] { setSleep( 0 ); } );
        for ( const int m : { 15, 30, 45, 60, 90, 120, 180, 360, 480 } )
            sleep.addItem( "Silent in " + minutesText( m ), [this, m] { setSleep( m ); } );
        if ( m_host.m_nightLeft )
            sleep.addItem( "With the journey's end", m_host.m_nightLeft() >= 0.0, m_sleepAtEnd, [this] { setSleep( -1 ); } );
        sleep.addSeparator();
        juce::PopupMenu fade;
        for ( const int m : { 5, 10, 20, 30, 60 } )
            fade.addItem( minutesText( m ), true, m == m_fadeMinutes,
                          [this, m]
                          {
                              m_fadeMinutes = m;
                              remember( "sleepFade", juce::String( m ) );
                              if ( const double l = m_bedtime.sleepsIn(); l >= 0.0 ) m_bedtime.sleepIn( l, m * 60.0 );
                          } );
        sleep.addSubMenu( "Fading over the last", fade );
        night.addSubMenu( "Sleep timer", sleep, true, nullptr, left >= 0.0 || m_sleepAtEnd );
    }
    if ( m_host.m_journeyRuns )
    {
        juce::PopupMenu curve;
        static const std::pair<int, const char *> Depths[] = { { 0, "Even: the whole night at one level" },
                                                               { 3, "Gentle: 3 dB down after the first hours" },
                                                               { 6, "As at a sleep concert: 6 dB down" },
                                                               { 9, "Deep: 9 dB down" } };
        for ( const auto &d : Depths )
            curve.addItem( d.second, true, m_curve == d.first, [this, k = d.first] { setCurve( k ); } );
        night.addSubMenu( "Night curve of a journey", curve, true, nullptr, m_curve > 0 );
        night.addItem( "Journeys begin again at their end", true, m_round, [this] { setGoesRound( !m_round ); } );
    }
    {
        juce::PopupMenu quiet;
        static const std::pair<int, const char *> Rooms[] = { { 0, "Off: at living-room level and louder" },
                                                              { 4, "A little: quietly in the evening" },
                                                              { 8, "Bedroom" },
                                                              { 12, "Very quiet: just above the room's own noise" } };
        for ( const auto &r : Rooms )
            quiet.addItem( r.second, true, juce::roundToInt( this->quiet() ) == r.first,
                           [this, k = r.first] { setQuiet( static_cast<float>( k ) ); } );
        night.addSubMenu( "Quiet listening (keeps the bass)", quiet, true, nullptr, this->quiet() > 0.0f );
    }
    night.addSeparator();
    if ( m_host.m_rate )
    {
        const juce::String name = m_host.m_playing ? m_host.m_playing() : juce::String();
        const int          v = name.isNotEmpty() && m_host.m_verdict ? m_host.m_verdict( name ) : 0;
        night.addItem( "Like what plays (F6)", name.isNotEmpty(), v > 0, [this] { rateNow( 1 ); } );
        night.addItem( "Never again (F7)", name.isNotEmpty(), v < 0, [this] { rateNow( -1 ); } );
    }
    if ( m_host.m_standalone )
        night.addSubMenu( "What played this night", listMenu(), !m_list.empty() );
    night.addSeparator();
    night.addItem( "Keep the last " + minutesText( std::max( 1, juce::roundToInt( m_tape.keptSeconds() / 60.0 ) ) ) + " (F8)",
                   m_tape.keptSeconds() > 1.0, false, [this] { keepNow(); } );
    if ( m_tape.recording() )
        night.addItem( "Stop the recording", [this] { m_tape.stop(); } );
    else
    {
        auto start = [this]( bool back )
        {
            const juce::File f = recordings().getNonexistentChildFile(
                juce::Time::getCurrentTime().formatted( "%Y-%m-%d %H.%M" ), ".flac" );
            say( m_tape.record( f, back ) ? "Recording to " + f.getFullPathName() : "Cannot write " + f.getFullPathName() );
        };
        night.addItem( "Record from now on", [start] { start( false ); } );
        night.addItem( "Record, with the minutes kept in front", m_tape.keptSeconds() > 1.0, false, [start] { start( true ); } );
    }
    {
        juce::PopupMenu keep;
        for ( const int m : { 0, 5, 10, 20, 30, 60 } )
            keep.addItem( m == 0 ? juce::String( "Off" ) : minutesText( m ), true, m == m_tape.minutes(),
                          [this, m]
                          {
                              m_tape.setMinutes( m );
                              remember( "tapeMinutes", juce::String( m ) );
                          } );
        night.addSubMenu( "Keep the last minutes in memory", keep );
    }
    night.addItem( "The folder of recordings ...",
                   [this]
                   {
                       recordings().createDirectory();
                       recordings().startAsProcess();
                   } );
    menu.addSubMenu( "Night and listening", night );
}

juce::Image settingsPicture( juce::Component &panel, juce::Component &button, const std::function<void()> &settings,
                             NightDesk &desk )
{
    juce::Image img = panel.createComponentSnapshot( panel.getLocalBounds() );
    // the window of the menu opened last, drawn into the picture; it goes with the program
    auto draw = [&img]( juce::Point<int> topRight )
    {
        auto &screen = juce::Desktop::getInstance();
        for ( int i = screen.getNumComponents() - 1; i >= 0; --i )
        {
            juce::Component *menu = screen.getComponent( i );
            if ( menu->getName() != "menu" ) continue;   // JUCE's name for it; its four shadows are windows too
            const juce::Point<int> at( topRight.x - menu->getWidth(), topRight.y );
            juce::Graphics         g( img );
            g.drawImageAt( menu->createComponentSnapshot( menu->getLocalBounds() ), at.x, at.y );
            return at;
        }
        return topRight;
    };
    settings();
    const juce::Rectangle<int> under = panel.getLocalArea( &button, button.getLocalBounds() );
    const juce::Point<int>     at = draw( { under.getRight(), under.getBottom() + 4 } );
    juce::PopupMenu            menu;
    desk.fillMenu( menu );
    juce::PopupMenu::MenuItemIterator it( menu );
    if ( it.next() && it.getItem().subMenu != nullptr )
    {   // "Night and listening", open beside it
        juce::PopupMenu night( *it.getItem().subMenu );
        night.showMenuAsync( juce::PopupMenu::Options().withTargetComponent( &button ) );
        draw( { at.x - 4, at.y } );
    }
    return img;
}

}   // namespace frame
