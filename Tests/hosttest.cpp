/**
 * @file hosttest.cpp
 * @brief The host contract.
 *
 * The self test measures the instrument; this one measures the plugin around it. Everything here
 * is something a host does and a synth has to survive: prepare and release at rates and block
 * sizes nobody develops at, a state that has to come back exactly as it went out, programs
 * changed while audio is running, an editor opened and closed under load, and parameters written
 * from the message thread while the audio thread reads them. None of it was ever checked, because
 * the standalone only ever does one of these things at a time and always at 48 kHz.
 *
 * This is not a replacement for pluginval (which exercises the VST3 wrapper itself, and which is
 * worth running on the built plugin); it is the part that can live in the repository and run on
 * every build.
 *
 * Every section of main() is one host behaviour, named by its divider; the optional ones run under
 * AMBIENT_TIMING=1 (what a program change costs) and AMBIENT_FUZZ=1 (random parameters, narrowed
 * down by section). The exit code is the number of failed checks, clamped to one.
 * @author Rene Weller
 */
#include "AudioStart.h"
#include "PluginEditor.h"
#include "TestRate.h"
#include "PluginProcessor.h"
#include "ambient/MainStack.h"
#include "ambient/Scene.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <chrono>
#include <fstream>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace ambient;

namespace
{
int failures = 0;   ///< how many checks failed; decides the exit code

/**
 * @brief Sets or clears an environment variable of this process (the editor reads AMBIENT_MUTE to know it is tested).
 * @param[in] name   the variable
 * @param[in] value  its value, or nullptr to clear it
 */
void setTestEnv( const char *name, const char *value )
{
#ifdef _WIN32
    _putenv_s( name, value != nullptr ? value : "" );
#else
    if ( value != nullptr )
        setenv( name, value, 1 );
    else
        unsetenv( name );
#endif
}

/**
 * @brief Records one check: prints a FAIL line and counts it when @p ok is false.
 * @param[in] ok    the condition that has to hold
 * @param[in] what  what was measured, as the FAIL line prints it
 */
void check( bool ok, const char *what )
{
    if ( !ok )
    {
        std::printf( "FAIL: %s\n", what );
        ++failures;
    }
}

/**
 * @brief Whether every sample of every channel of @p b is a finite number.
 * @param[in] b  the buffer as the processor left it
 * @return false as soon as one NaN or infinity is found
 */
bool finite( const juce::AudioBuffer<float> &b )
{
    for ( int c = 0; c < b.getNumChannels(); ++c )
        for ( int i = 0; i < b.getNumSamples(); ++i )
            if ( !std::isfinite( b.getReadPointer( c )[i] ) ) return false;
    return true;
}

/**
 * @brief A block of audio with a couple of notes and some expression, which is what a host really sends.
 *
 * Runs @p blocks blocks through processBlock on the calling thread, clearing @p buf before each.
 * @param[in,out] p       the processor under test, prepared
 * @param[in,out] buf     the buffer to render into; its size is the block size the host uses
 * @param[in]     blocks  how many blocks to run
 * @param[in]     notes   true: two notes on (with channel pressure, pitch wheel and a CC on the second) in block 1,
 *                        both off in the second-to-last block; false: silence in
 */
void feed( NoctuaryProcessor &p, juce::AudioBuffer<float> &buf, int blocks, bool notes )
{
    juce::MidiBuffer midi;
    for ( int b = 0; b < blocks; ++b )
    {
        midi.clear();
        if ( notes && b == 1 )
        {
            midi.addEvent( juce::MidiMessage::noteOn( 1, 60, 0.8f ), 0 );
            midi.addEvent( juce::MidiMessage::noteOn( 2, 67, 0.6f ), 4 );
            midi.addEvent( juce::MidiMessage::channelPressureChange( 2, 90 ), 8 );
            midi.addEvent( juce::MidiMessage::pitchWheel( 2, 9000 ), 12 );
            midi.addEvent( juce::MidiMessage::controllerEvent( 2, 74, 100 ), 16 );
        }
        if ( notes && b == blocks - 2 )
        {
            midi.addEvent( juce::MidiMessage::noteOff( 1, 60 ), 0 );
            midi.addEvent( juce::MidiMessage::noteOff( 2, 67 ), 0 );
        }
        buf.clear();
        p.processBlock( buf, midi );
    }
}
/** @brief What the standalone starts to play through (AudioStart.h): the driver it takes, and that a choice stays. */
void audioStartTest()
{
    const juce::StringArray drivers{ "ASIO4ALL v2",      "Focusrite Thunderbolt ASIO",   "Focusrite USB ASIO",
                                     "Realtek ASIO",     "Voicemeeter AUX Virtual ASIO", "Voicemeeter Virtual ASIO",
                                     "Komplete Audio 6", "Generic Low Latency ASIO Driver" };
    const juce::String      board = "Speakers (Realtek(R) Audio)", focusrite = "Speakers (Focusrite USB Audio)";
    check( frame::asioDriver( drivers, focusrite, true ) == "Voicemeeter Virtual ASIO", "audio: Voicemeeter first, if it runs" );
    check( frame::asioDriver( drivers, focusrite, false ) == "Focusrite USB ASIO",
           "audio: else the driver of Windows' device" );
    check( frame::asioDriver( drivers, "Lautsprecher (Komplete Audio 6)", false ) == "Komplete Audio 6",
           "audio: whatever the language of the device's name" );
    check( frame::asioDriver( drivers, board, false ).isEmpty() &&
               frame::asioDriver( drivers, "CABLE-A Input (VB-Audio Cable A)", false ).isEmpty() &&
               frame::asioDriver( drivers, "Voicemeeter Input (VB-Audio Voicemeeter VAIO)", false ).isEmpty() &&
               frame::asioDriver( {}, focusrite, true ).isEmpty(),
           "audio: and no driver where none belongs to the device" );
    juce::PropertySet settings;
    const auto        choose = [&settings]( const char *type, const char *device )
    {
        juce::XmlElement setup( "DEVICESETUP" );
        setup.setAttribute( "deviceType", type );
        setup.setAttribute( "audioOutputDeviceName", device );
        settings.setValue( "audioSetup", &setup );
    };
    const auto chosen = [&settings]
    {
        const auto setup = settings.getXmlValue( "audioSetup" );
        return setup != nullptr ? setup->getStringAttribute( "audioOutputDeviceName" ) : juce::String();
    };
    check( !frame::keepsChoice( settings, true ), "audio: a first start has no choice to keep" );
    choose( "Windows Audio", "Headphones" );
    check( frame::keepsChoice( settings, true ) && chosen() == "Headphones", "audio: a device chosen in the dialog stays" );
    choose( "ASIO", "Voicemeeter AUX Virtual ASIO" );
    const bool there = frame::keepsChoice( settings, true ), away = !frame::keepsChoice( settings, false );
    check( there && away && chosen().isEmpty(), "audio: Voicemeeter's output is put aside while Voicemeeter does not run" );
    check( frame::keepsChoice( settings, true ) && chosen() == "Voicemeeter AUX Virtual ASIO", "audio: and is back when it does" );
}

/**
 * @brief The sections' switches and the preset boxes of the editor (01.01.2027, NoctuaryEditor::toggleSectionSwitch, followBox).
 *
 * A section switched off has its parameter at the bottom and comes back at the value it had, with every other parameter
 * untouched; one that is off in the preset comes on audibly. A page's dot switches off what is on and brings back just
 * that. And a box that the player has moved is not set back to what is still loaded.
 * @param[in,out] p   the processor
 * @param[in,out] ed  its editor
 */
void checkSwitches( NoctuaryProcessor &p, NoctuaryEditor &ed )
{
    auto value = [&p]( ParamIdE id ) { return p.m_apvts.getRawParameterValue( paramDesc( id ).m_key )->load(); };
    auto set = [&p]( ParamIdE id, float v )
    {
        auto *par = p.m_apvts.getParameter( paramDesc( id ).m_key );
        par->setValueNotifyingHost( par->convertTo0to1( v ) );
    };
    auto others = [&p]( ParamIdE but )
    {
        std::vector<float> all;
        for ( int k = 0; k < NumParams; ++k )
            if ( k != static_cast<int>( but ) ) all.push_back( p.m_apvts.getRawParameterValue( paramTable()[static_cast<size_t>( k )].m_key )->load() );
        return all;
    };
    check( NoctuaryEditor::sectionHasSwitch( "Delay" ) && !NoctuaryEditor::sectionHasSwitch( "Space" ) &&
               !NoctuaryEditor::sectionHasSwitch( "Morph" ),
           "a section that can be off has a switch, one that always works has none" );
    set( ParamIdE::DELAY_MIX, 0.37f );
    set( ParamIdE::SRC2_TYPE, 3.0f );
    const float mix = value( ParamIdE::DELAY_MIX ), type = value( ParamIdE::SRC2_TYPE );
    const auto  rest = others( ParamIdE::DELAY_MIX );
    ed.toggleSectionSwitch( "Delay" );
    check( ed.sectionSwitchOff( "Delay" ) && value( ParamIdE::DELAY_MIX ) <= 0.0f, "the delay is switched off" );
    ed.toggleSectionSwitch( "Delay" );
    check( !ed.sectionSwitchOff( "Delay" ) && std::abs( value( ParamIdE::DELAY_MIX ) - mix ) < 1.0e-4f, "and comes back at its mix" );
    check( others( ParamIdE::DELAY_MIX ) == rest, "and no other parameter moved" );
    ed.toggleSectionSwitch( "Source 2" );
    check( ed.sectionSwitchOff( "Source 2" ), "a source is switched off by its type" );
    ed.toggleSectionSwitch( "Source 2" );
    check( std::abs( value( ParamIdE::SRC2_TYPE ) - type ) < 0.5f, "and is of its type again" );
    set( ParamIdE::COSMOS_SEND, 0.0f );
    ed.toggleSectionSwitch( "Cosmos" );
    check( !ed.sectionSwitchOff( "Cosmos" ), "a section that is off in the preset can be switched on" );
    ed.toggleSectionSwitch( "Cosmos" );

    juce::ComboBox box;
    for ( int id = 1; id <= 3; ++id ) box.addItem( juce::String( id ), id );
    NoctuaryEditor::followBox( box, 1, true );
    box.setSelectedId( 2, juce::dontSendNotification );   // the player's choice, not yet reported
    NoctuaryEditor::followBox( box, 1 );                  // the timer, while 1 is still loaded
    check( box.getSelectedId() == 2, "a choice on its way is not taken back" );
    NoctuaryEditor::followBox( box, 3 );   // another one was loaded elsewhere
    check( box.getSelectedId() == 3, "a preset loaded elsewhere is shown" );
}
}   // namespace

/**
 * @brief Runs every section of the host test in order and prints the verdict.
 *
 * Takes no arguments; the optional sections are switched on by the environment (AMBIENT_TIMING,
 * AMBIENT_FUZZ, AMBIENT_FUZZ_LONG). Needs a JUCE GUI initialiser because the editor is created and
 * painted, but never spins a message loop.
 * @return 0 when every check passed, 1 otherwise
 */
int main()
{
    ambient::ensureMainStack( nullptr, 64ull << 20 );   // Linux: the stack Windows and macOS link in (MainStack.h)
    juce::ScopedJuceInitialiser_GUI juceInit;
    setTestEnv( "AMBIENT_NO_SETTINGS", "1" );   // the player's own choices neither read nor written (23.12.2026)
    audioStartTest();

    // ---------------------------------------------------------------- rates and block sizes
    for ( double sr : { 44100.0, 48000.0, 96000.0 } )
    {
        for ( int block : { 16, 64, 512, 2048 } )
        {
            auto p = std::make_unique<NoctuaryProcessor>();
            p->setPlayConfigDetails( 0, 2, sr, block );
            p->prepareToPlay( sr, block );
            juce::AudioBuffer<float> buf( 2, block );
            feed( *p, buf, 12, true );
            const juce::String what =
                "renders finite at " + juce::String( static_cast<int>( sr ) ) + " Hz, block " + juce::String( block );
            check( finite( buf ), what.toRawUTF8() );
            // A block smaller or larger than the one it was prepared with: hosts do this.
            juce::AudioBuffer<float> odd( 2, juce::jmax( 1, block / 3 ) );
            feed( *p, odd, 4, false );
            check( finite( odd ), ( what + " (short block)" ).toRawUTF8() );
            p->releaseResources();
            // Prepared, released and prepared again is the sequence around every device change.
            p->prepareToPlay( sr, block );
            feed( *p, buf, 4, true );
            check( finite( buf ), ( what + " (after a device change)" ).toRawUTF8() );
            p->releaseResources();
        }
    }

    // ---------------------------------------------------------------- state round trip
    {
        auto a = std::make_unique<NoctuaryProcessor>();
        a->prepareToPlay( DefaultSampleRate, 256 );
        juce::Random rng( 1234 );
        // Move every parameter somewhere unusual, so a state that silently drops one shows up.
        for ( const ParamDesc &d : paramTable() )
            if ( auto *par = a->m_apvts.getParameter( d.m_key ) )
                par->setValueNotifyingHost( 0.15f + 0.7f * rng.nextFloat() );
        a->setMorphSlotFromCurrent( 0 );
        a->engine().setModMatrixText( "lfo2>cutoff:0.4;env3>z_x:-0.2:macro_a" );
        a->engine().setEnvShape( 1, "0:0/2:1/5:-0.5!s1" );
        a->engine().setSrcEnvShape( 2, "0:0/1.5:0.8:-0.3/4:1!s1" );
        juce::MemoryBlock blob;
        a->getStateInformation( blob );

        auto b = std::make_unique<NoctuaryProcessor>();
        b->prepareToPlay( DefaultSampleRate, 256 );
        b->setStateInformation( blob.getData(), static_cast<int>( blob.getSize() ) );
        int wrong = 0;
        for ( const ParamDesc &d : paramTable() )
        {
            const float x = a->engine().getParam( d.m_id ), y = b->engine().getParam( d.m_id );
            if ( std::fabs( x - y ) > 1.0e-4f * juce::jmax( 1.0f, std::fabs( x ) ) )
            {
                ++wrong;
                if ( wrong < 4 ) std::printf( "  state differs: %s %g vs %g\n", d.m_key, x, y );
            }
        }
        check( wrong == 0, "every parameter survives a state round trip" );
        {   // The Pages layout is kept under a key of its own: a build that knows only Normal, Compact and Expanded
            // reads "layout" and would clamp a 3 to Expanded; without the key it opens Normal.
            a->setLayoutMode( 3 );
            a->setLayoutPage( 7 );
            juce::MemoryBlock pagesBlob;
            a->getStateInformation( pagesBlob );
            const auto xml =
                juce::AudioProcessor::getXmlFromBinary( pagesBlob.getData(), static_cast<int>( pagesBlob.getSize() ) );
            check( xml != nullptr && !xml->hasAttribute( "layout" ) && xml->getIntAttribute( "pages" ) == 1,
                   "the Pages layout is stored where older builds do not read it (they open Normal)" );
            auto c = std::make_unique<NoctuaryProcessor>();
            c->setStateInformation( pagesBlob.getData(), static_cast<int>( pagesBlob.getSize() ) );
            check( c->layoutMode() == 3 && c->layoutPage() == 7, "the Pages layout and its page come back" );
            a->setLayoutMode( 0 );
            {   // a new seed with every preset (23.12.2026): off, the preset's own; on, one drawn each time
                auto      *sp = c->m_apvts.getRawParameterValue( "seed" );
                const auto seedOf = [&]( int program )
                {
                    c->setCurrentProgram( program );
                    return static_cast<int>( std::lround( sp->load() ) );
                };
                const int own = seedOf( 3 );
                check( seedOf( 3 ) == own, "a preset brings its own seed" );
                c->setNewSeed( true );
                int other = 0;
                for ( int k = 0; k < 6; ++k ) other += seedOf( 3 ) != own ? 1 : 0;
                check( other >= 5, "with the switch on, every preset gets a new seed" );
                c->setNewSeed( false );
                check( seedOf( 3 ) == own, "and off, its own again" );
            }
        }
        char m1[4096], m2[4096];
        a->engine().writeModMatrix( m1, sizeof( m1 ) );
        b->engine().writeModMatrix( m2, sizeof( m2 ) );
        check( juce::String( m1 ) == juce::String( m2 ), "the modulation matrix survives a state round trip" );
        char e1[512], e2[512];
        a->engine().writeEnvShape( 1, e1, sizeof( e1 ) );
        b->engine().writeEnvShape( 1, e2, sizeof( e2 ) );
        check( juce::String( e1 ) == juce::String( e2 ), "an envelope shape survives a state round trip" );
        char s1[512], s2[512];
        a->engine().writeSrcEnvShape( 2, s1, sizeof( s1 ) );
        b->engine().writeSrcEnvShape( 2, s2, sizeof( s2 ) );
        check( juce::String( s1 ) == juce::String( s2 ) && juce::String( s1 ).contains( "!s1" ),
               "a source's own envelope survives a state round trip" );
        float va[NumParams], vb[NumParams];
        a->engine().morphSlot( 0, va );
        b->engine().morphSlot( 0, vb );
        int mw = 0;
        for ( int i = 0; i < NumParams; ++i )
            if ( std::fabs( va[i] - vb[i] ) > 1.0e-4f * juce::jmax( 1.0f, std::fabs( va[i] ) ) ) ++mw;
        check( mw == 0, "a morph snapshot survives a state round trip" );
    }

    // ---------------------------------------------------------------- what the host sees restored
    // The round trip above compares what the ENGINE holds, which is what the sound is made of.
    // A host compares something narrower and just as binding: the value of every parameter object
    // it can automate. pluginval found four that came back at whatever they had been set to
    // rather than at what the state said, and nothing here would have noticed, because the engine
    // value was right in each case.
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        juce::MemoryBlock blob;
        p->getStateInformation( blob );
        std::vector<float> saved;
        for ( auto *par : p->getParameters() ) saved.push_back( par->getValue() );
        juce::Random rng( 99 );
        for ( auto *par : p->getParameters() ) par->setValueNotifyingHost( rng.nextFloat() );
        p->setStateInformation( blob.getData(), static_cast<int>( blob.getSize() ) );
        int wrong = 0, i = 0;
        for ( auto *par : p->getParameters() )
        {
            if ( std::fabs( par->getValue() - saved[static_cast<size_t>( i )] ) > 0.01f )
            {
                if ( wrong < 8 )
                    std::printf( "  not restored: %-14s saved %.4f, now %.4f\n", par->getName( 20 ).toRawUTF8(),
                                 saved[static_cast<size_t>( i )], par->getValue() );
                ++wrong;
            }
            ++i;
        }
        check( wrong == 0, "every host parameter is restored by setStateInformation" );
    }

    // ---------------------------------------------------------------- the player's own presets
    // A preset file names the sound the Sound box shows (18.12.2026): saving takes the file's name, a whole state
    // brings it back, and a preset of the library chosen afterwards is no longer the player's own.
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        const juce::File file =
            juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "hosttest Mine.noctuary" );
        check( p->savePresetFile( file ) && p->userPresetName() == "hosttest Mine",
               "a saved preset is the player's own, by its file's name" );
        p->applySoundPreset( 1 );
        check( p->userPresetName().isEmpty(), "a preset of the library chosen is no longer the player's own" );
        check( p->loadPresetFile( file ) && p->userPresetName() == "hosttest Mine", "a loaded preset file names the sound" );
        juce::MemoryBlock blob;
        p->getStateInformation( blob );
        auto q = std::make_unique<NoctuaryProcessor>();
        q->prepareToPlay( DefaultSampleRate, 256 );
        q->setStateInformation( blob.getData(), static_cast<int>( blob.getSize() ) );
        check( q->userPresetName() == "hosttest Mine", "a project brings the player's preset name back" );
        file.deleteFile();
        check( NoctuaryProcessor::userPresetFolder().getFileName() == "Presets" &&
                   NoctuaryProcessor::userPresetFolder().getParentDirectory().getFileName() == "Noctuary",
               "the player's presets live in Documents/Noctuary/Presets" );
    }

    // ---------------------------------------------------------------- what the host lists
    // A host shows a parameter by its name alone: "Level" four times over, one per source, was all an automation
    // lane said (18.12.2026, a report from Ableton). Every name a host can list has to be its own.
    {
        auto                                 p = std::make_unique<NoctuaryProcessor>();
        std::unordered_map<std::string, int> seen;
        int                                  twice = 0;
        for ( auto *par : p->getParameters() )
            if ( ++seen[par->getName( 1000 ).toStdString()] == 2 )
            {
                if ( twice < 8 ) std::printf( "  listed twice: %s\n", par->getName( 1000 ).toRawUTF8() );
                ++twice;
            }
        check( twice == 0 && !seen.empty(), "every host parameter has a name of its own" );
        check( seen.count( "S2 Level" ) == 1 && seen.count( "Level" ) == 0, "a source's level is listed with its source" );
    }

    // ---------------------------------------------------------------- random parameter settings
    // AMBIENT_FUZZ=1: not part of the normal run. Sets every parameter to a random value, plays a
    // chord, and asks only that the result be a number. Then it narrows a failure down to the
    // parameters that actually cause it, by putting them back one at a time.
    // AMBIENT_TIMING=1: what one program change costs a host. pluginval hammers every parameter
    // it can see, and through the VST3 wrapper that includes the program change -- so this number,
    // times the number of writes it makes, is the fifteen minutes it gave up after.
    if ( std::getenv( "AMBIENT_TIMING" ) != nullptr )
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        std::printf( "  timing: %d programs are on offer\n", p->getNumPrograms() );
        auto time = [&p]( int from, int count, const char *what )
        {
            const auto t0 = std::chrono::steady_clock::now();
            for ( int i = 0; i < count; ++i ) p->setCurrentProgram( from + i );
            const double each = std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count() / count;
            std::printf( "  timing: %-28s %7.1f ms each\n", what, each * 1000.0 );
            return each;
        };
        // Built-ins first: most of them name no files at all. Then presets out of the library,
        // which nearly all name a clip, a wavetable or a room, and those are read off the disk.
        const double built = time( 0, 20, "a built-in program" );
        const double pack = p->getNumPrograms() > 600 ? time( 600, 20, "a program from the library" ) : built;
        const double each = std::max( built, pack );
        std::printf( "  timing: fifteen minutes of the slower is %.0f changes\n", 900.0 / each );
        check( true, "timing done" );
    }

    if ( std::getenv( "AMBIENT_FUZZ" ) != nullptr )
    {
        juce::AudioBuffer<float> buf( 2, 256 );
        // Plays a chord on a fresh instrument and says whether the sound stayed a number, while
        // `pick` is being written to from another thread the whole time.
        auto trial = [&buf]( const char *section, double seconds, int seed )
        {
            auto p = std::make_unique<NoctuaryProcessor>();
            p->prepareToPlay( DefaultSampleRate, 256 );
            std::vector<juce::AudioProcessorParameter *> pick;
            int                                          i = 0;
            for ( auto *par : p->getParameters() )
            {
                if ( section == nullptr ||
                     std::strcmp( paramTable()[static_cast<size_t>( i )].m_section, section ) == 0 )
                    pick.push_back( par );
                ++i;
            }
            std::atomic<bool> stop{ false };
            std::thread       hammer(
                [&pick, &stop, seed]
                {
                    juce::Random rng( seed );
                    while ( !stop.load() )
                        for ( auto *par : pick )
                        {
                            par->setValueNotifyingHost( rng.nextFloat() );
                            if ( stop.load() ) return;
                        }
                } );
            const auto       t0 = std::chrono::steady_clock::now();
            bool             ok = true;
            juce::MidiBuffer midi;
            for ( int b = 0;
                  ok && std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count() < seconds; ++b )
            {
                midi.clear();
                if ( b == 1 )
                {
                    midi.addEvent( juce::MidiMessage::noteOn( 1, 48, 0.9f ), 0 );
                    midi.addEvent( juce::MidiMessage::noteOn( 1, 55, 0.7f ), 8 );
                }
                buf.clear();
                p->processBlock( buf, midi );
                ok = finite( buf );
            }
            stop.store( true );
            hammer.join();
            return ok;
        };
        // Does a fresh instrument, left alone, stay a number? The control for everything below.
        std::printf( "  fuzz: nothing written at all      -> %s\n",
                     trial( "no such section", 2.0, 1 ) ? "finite" : "NON-FINITE" );
        std::printf( "  fuzz: every parameter at once     -> %s\n",
                     trial( nullptr, 4.0, 7 ) ? "finite" : "NON-FINITE" );
        std::vector<const char *> sections;
        for ( const ParamDesc &d : paramTable() )
        {
            bool have = false;
            for ( const char *s2 : sections )
                if ( std::strcmp( s2, d.m_section ) == 0 )
                {
                    have = true;
                    break;
                }
            if ( !have ) sections.push_back( d.m_section );
        }
        for ( const char *sec : sections )
        {
            bool ok = true;
            for ( int rep = 0; rep < 3 && ok; ++rep )
                ok = trial( sec, std::getenv( "AMBIENT_FUZZ_LONG" ) ? 5.0 : 1.2, 7 + rep );
            if ( !ok ) std::printf( "      %-16s *** NON-FINITE ***\n", sec );
        }
        std::printf( "  fuzz: sections not listed above stayed finite\n" );
        check( true, "fuzz finished" );
    }

    // ---------------------------------------------------------------- a program brings its files
    // A program change that stands on its own still reads what the preset names, right there and
    // then. Only a sweep is held back, and only until it stops -- so this has to keep working, or
    // presets would quietly play with whatever clip happened to be loaded before.
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        int withClip = -1;
        for ( int i = 0; i < p->getNumPrograms() && withClip < 0; ++i )
            if ( preset( i ).m_texture != nullptr && *preset( i ).m_texture != 0 ) withClip = i;
        if ( withClip >= 0 )
        {
            p->setCurrentProgram( withClip );
            bool any = false;
            for ( int k = 0; k < ambient::Slots; ++k )
            {
                const ambient::Texture *t = p->engine().displayTexture( k );
                if ( t != nullptr && !t->empty() ) any = true;
            }
            check( any, "a program change on its own loads the clip the preset names" );
        }
    }

    // ------------------------------------------------------ a program brings its foreground
    // The near layer is a bank of its own, kept across sound presets, and a pack preset brings
    // the one its artist's table gives it while Auto is on. Until 13.09.2026 that call stood only
    // at the end of the by-hand path, so a host's program change -- and every journey step, which
    // crossfades and is therefore served here -- arrived without one, while the Full-scope apply
    // put whatever was playing back to its default of silence. Both halves are measured: what a
    // program brings, and what it has to leave standing.
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        int withNear = -1;
        for ( int i = builtinPresetCount(); i < p->getNumPrograms() && withNear < 0; ++i )
        {
            const int pack = presetPack( i );
            if ( pack < 0 ) continue;
            float f = 1.0f;
            if ( nearAutoPick( presetPackName( pack ), preset( i ).m_name, f ) > 0 ) withNear = i;
        }
        if ( withNear < 0 )
        {
            std::printf( "  (no pack preset with a foreground in reach -- near auto not measured)\n" );
        }
        else
        {
            // A preset reaches the engine through the parameter tree, and the tree is pushed into
            // the engine once a block -- so the engine is asked after a block, not before one.
            juce::AudioBuffer<float> buf( 2, 256 );
            juce::MidiBuffer         midi;
            auto                     settle = [&]
            {
                for ( int k = 0; k < 4; ++k )
                {
                    buf.clear();
                    midi.clear();
                    p->processBlock( buf, midi );
                }
            };
            p->setCurrentProgram( withNear );
            settle();
            const float brought = p->engine().getParam( ParamIdE::FORE_LEVEL );
            check( brought > 0.0f, "a program change brings the foreground its pack gives the preset" );
            // A built-in belongs to no pack, so Auto has nothing to say about it and must leave
            // the layer alone. This is the half that was silently wrong: the apply cleared it.
            p->setCurrentProgram( 0 );
            settle();
            check( p->engine().getParam( ParamIdE::FORE_LEVEL ) == brought,
                   "and a program that brings none leaves the one that is playing alone" );
        }
    }

    // ----------------------------------------------- the Every a foreground is brought with
    // Auto scales the near preset's Every by a factor from the artist's table. The factor was
    // multiplied onto the engine's value, which is the one BEFORE the near preset arrived -- the
    // preset is written into the parameter tree, and the tree reaches the engine a block later.
    // So a fresh instrument scaled the default, and every further change scaled the result of the
    // last: a factor above one ran the Every up to its fifteen-minute ceiling within a few presets
    // and held it there. Rene waited twenty minutes in a journey for a near event (13.09.2026).
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        juce::AudioBuffer<float> buf( 2, 256 );
        juce::MidiBuffer         midi;
        int                      chosen = -1, nearIdx = -1;
        float                    factor = 1.0f, nearRate = 0.0f;
        for ( int i = builtinPresetCount(); i < p->getNumPrograms() && chosen < 0; ++i )
        {
            const int pack = presetPack( i );
            if ( pack < 0 ) continue;
            float     f = 1.0f;
            const int pick = nearAutoPick( presetPackName( pack ), preset( i ).m_name, f );
            if ( pick <= 0 ) continue;
            float v[NumParams];
            for ( int k = 0; k < NumParams; ++k ) v[k] = paramTable()[static_cast<size_t>( k )].m_def;
            applyPreset(
                nearPreset( pick ), [&]( ParamIdE id, float x ) { v[static_cast<int>( id )] = x; },
                PresetScopeE::NEAR_LAYER );
            const float r = v[static_cast<int>( ParamIdE::FORE_RATE )];
            // One whose own Every is not the default and whose result is under the ceiling, so a
            // wrong base cannot give the right answer by accident.
            if ( std::fabs( r - 120.0f ) > 1.0f && r * f < 890.0f && std::fabs( f - 1.0f ) > 0.05f )
            {
                chosen = i;
                nearIdx = pick;
                factor = f;
                nearRate = r;
            }
        }
        if ( chosen < 0 )
        {
            std::printf( "  (no pack preset with a scaled foreground in reach -- Auto's Every not measured)\n" );
        }
        else
        {
            const float want = std::clamp( nearRate * factor, 10.0f, 900.0f );
            auto        settle = [&]
            {
                for ( int k = 0; k < 4; ++k )
                {
                    buf.clear();
                    midi.clear();
                    p->processBlock( buf, midi );
                }
            };
            p->setCurrentProgram( chosen );
            settle();
            const float got = p->engine().getParam( ParamIdE::FORE_RATE );
            std::printf( "  [probe] Auto's Every: %s at %.0f s, factor %.2f -> want %.0f s, got %.0f s\n",
                         nearPreset( nearIdx ).m_name, nearRate, factor, want, got );
            check( std::fabs( got - want ) < 1.0f,
                   "Auto scales the near preset's own Every, not what the engine held before" );
            p->setCurrentProgram( chosen );   // the same preset again
            settle();
            check( std::fabs( p->engine().getParam( ParamIdE::FORE_RATE ) - want ) < 1.0f,
                   "and the same preset again brings the same Every, not a compounded one" );
        }
    }

    // ------------------------------------------- Morph, a journey, and the engine that plays it
    // Rene, 13.09.2026, in a journey: the volume knob did nothing, no near event came, a texture
    // preset showed no grains, "and most knobs seem to have no function at all". One cause for
    // all four. The Journey row sits in the Morph section, and a closed section shows only Active
    // and Position -- so reaching the row meant switching Morph on. With Morph on the engine
    // renders every parameter from snapshots A and B instead of from the knobs, and both
    // snapshots start at the defaults: the instrument was held at Init, whatever was turned and
    // whatever the journey loaded. And a snapshot that WAS chosen lived in one engine, while every
    // crossfade -- every journey step -- hands the sound to the other.
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        juce::AudioBuffer<float> buf( 2, 256 );
        juce::MidiBuffer         midi;
        auto                     settle = [&]
        {
            for ( int k = 0; k < 4; ++k )
            {
                buf.clear();
                midi.clear();
                p->processBlock( buf, midi );
            }
        };
        auto knob = [&]( ParamIdE id, float v )
        {
            if ( auto *prm = p->m_apvts.getParameter( paramDesc( id ).m_key ) )
                prm->setValueNotifyingHost( prm->convertTo0to1( v ) );
        };
        int texPreset = -1, other = -1;
        for ( int i = 0; i < p->getNumPrograms() && ( texPreset < 0 || other < 0 ); ++i )
        {
            const char *s = preset( i ).m_settings;
            if ( s == nullptr ) continue;
            if ( texPreset < 0 && std::strstr( s, "src1_type=Texture" ) != nullptr )
                texPreset = i;
            else if ( texPreset >= 0 && other < 0 )
                other = i;
        }
        if ( texPreset < 0 || other < 0 )
        {
            std::printf( "  (no texture preset in reach -- Morph over a journey not measured)\n" );
        }
        else
        {
            const float texture = static_cast<float>( static_cast<int>( SourceTypeE::TEXTURE ) );
            p->setCurrentProgram( texPreset );
            settle();
            knob( ParamIdE::MORPH_ACTIVE, 1.0f );   // what reaching the Journey row took
            settle();
            check( p->engine().effectiveParam( ParamIdE::SRC1_TYPE ) == texture,
                   "Morph switched on with no snapshot chosen leaves the texture source playing" );
            knob( ParamIdE::MASTER_GAIN, -18.0f );
            settle();
            check( std::fabs( p->engine().effectiveParam( ParamIdE::MASTER_GAIN ) + 18.0f ) < 0.05f,
                   "and the volume knob still reaches the sound" );
            knob( ParamIdE::FORE_LEVEL, 0.7f );
            settle();
            check( std::fabs( p->engine().effectiveParam( ParamIdE::FORE_LEVEL ) - 0.7f ) < 1.0e-4f,
                   "and so does the near layer's level" );
            // A snapshot that was chosen has to survive the crossfade a journey step makes.
            knob( ParamIdE::MORPH_ACTIVE, 0.0f );
            knob( ParamIdE::DEPTH, 0.77f );
            settle();
            p->setMorphSlotFromCurrent( 0 );
            p->selectPreset( other, true );   // a crossfade, which is what a journey step is
            settle();
            float a[NumParams];
            p->engine().morphSlot( 0, a );
            check( std::fabs( a[static_cast<int>( ParamIdE::DEPTH )] - 0.77f ) < 1.0e-4f,
                   "a snapshot chosen before a crossfade is still there after it" );
            // The map blend is the same kind of hold: while it is on, the engine plays the blend of
            // the presets around the cursor and nothing a journey loads. Measured, not assumed.
            knob( ParamIdE::MAP_X, 0.3f );
            knob( ParamIdE::MAP_Y, 0.6f );
            knob( ParamIdE::MAP_ACTIVE, 1.0f );
            for ( int k = 0; k < 40; ++k )
            {
                buf.clear();
                midi.clear();
                p->processBlock( buf, midi );
            }
            if ( !p->engine().mapActive() )
            {
                std::printf( "  (the map is not ready in this run -- a journey over the map blend not measured)\n" );
            }
            else
            {
                Journey j;
                j.m_name = "probe";
                JourneyStep s1;
                s1.m_preset = preset( texPreset ).m_name;
                s1.m_dwellLo = s1.m_dwellHi = 600.0;
                s1.m_fadeLo = s1.m_fadeHi = 1.0;
                JourneyStep s2 = s1;
                s2.m_preset = preset( other ).m_name;
                j.m_steps = { s1, s2 };
                p->startJourney( j );
                for ( int k = 0; k < 40; ++k )
                {
                    buf.clear();
                    midi.clear();
                    p->processBlock( buf, midi );
                }
                check( p->m_apvts.getRawParameterValue( paramDesc( ParamIdE::MAP_ACTIVE ).m_key )->load() < 0.5f,
                       "starting a journey takes the map blend off" );
                check( !p->engine().mapActive() &&
                           p->engine().effectiveParam( ParamIdE::DEPTH ) == p->engine().getParam( ParamIdE::DEPTH ),
                       "so the engine that plays the journey plays its preset, not the blend" );
                p->stopJourney();
            }
            // The volume across a fade. A journey step fades for up to a minute and a half, after a
            // head start in which the leaving engine is nearly all there is to hear, and that engine
            // keeps every parameter it had -- so the knob reached only the one that was not yet
            // audible. It has to reach the leaving one too, by as much as it was turned.
            p->setMorphSelectSeconds( 60.0f );
            p->selectPreset( texPreset, true );
            for ( int k = 0; k < 3; ++k )
            {
                buf.clear();
                midi.clear();
                p->processBlock( buf, midi );
                p->servePendingPreset();
            }
            if ( const ambient::Engine *leaving = p->leavingEngine() )
            {
                const float before = leaving->getParam( ParamIdE::MASTER_GAIN );
                const float knobNow =
                    p->m_apvts.getRawParameterValue( paramDesc( ParamIdE::MASTER_GAIN ).m_key )->load();
                knob( ParamIdE::MASTER_GAIN, knobNow - 12.0f );
                for ( int k = 0; k < 2; ++k )
                {
                    buf.clear();
                    midi.clear();
                    p->processBlock( buf, midi );
                }
                const ambient::Engine *still = p->leavingEngine();
                check( still != nullptr &&
                           std::fabs( still->getParam( ParamIdE::MASTER_GAIN ) - ( before - 12.0f ) ) < 0.05f,
                       "the volume turned during a fade reaches the preset that is leaving, by as much" );
            }
            else
            {
                check( false, "a crossfade is in flight to measure the volume across" );
            }
        }
    }

    // ---------------------------------------------------------------- a preset's two rooms
    // A pack preset names impulse A and, since the ninth field, impulse B. One that names both gives
    // the Room both; one that names only A takes the old B away -- Room Morph blended into whatever
    // B was left from before, so a preset sounded like its history. And a file longer than twelve
    // seconds is read whole now: the Room keeps a minute.
    {
        const juce::File dir =
            juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "noctuary_roomtest" );
        dir.deleteRecursively();
        dir.createDirectory();
        auto writeIr = []( const juce::File &f, double seconds, uint32_t seed )
        {
            const int          sr = TestRate, n = static_cast<int>( seconds * sr );
            std::vector<float> inter( static_cast<size_t>( 2 * n ) );
            uint32_t           s = seed;
            for ( int i = 0; i < n; ++i )
            {
                // A 16-second decay: the Room drops the end whose energy falls under its budget
                // (-107 dB), and an 8-second one would get there after 14 seconds.
                const float g = static_cast<float>( std::pow( 10.0, -3.0 * i / ( 16.0 * sr ) ) );
                for ( int c = 0; c < 2; ++c )
                {
                    s = s * 1664525u + 1013904223u;
                    inter[static_cast<size_t>( 2 * i + c )] =
                        0.5f * g * ( static_cast<float>( ( s >> 8 ) & 0xFFFF ) / 32767.5f - 1.0f );
                }
            }
            std::ofstream  o( f.getFullPathName().toStdString(), std::ios::binary );
            auto           u32 = [&]( uint32_t v ) { o.write( reinterpret_cast<const char *>( &v ), 4 ); };
            auto           u16 = [&]( uint16_t v ) { o.write( reinterpret_cast<const char *>( &v ), 2 ); };
            const uint32_t bytes = static_cast<uint32_t>( inter.size() * 4 );
            o.write( "RIFF", 4 );
            u32( 36 + bytes );
            o.write( "WAVE", 4 );
            o.write( "fmt ", 4 );
            u32( 16 );
            u16( 3 );
            u16( 2 );
            u32( TestRate );
            u32( TestRate * 8 );
            u16( 8 );
            u16( 32 );
            o.write( "data", 4 );
            u32( bytes );
            o.write( reinterpret_cast<const char *>( inter.data() ), bytes );
        };
        writeIr( dir.getChildFile( "rooma.wav" ), 1.0, 1 );
        writeIr( dir.getChildFile( "roomb.wav" ), 1.0, 2 );
        writeIr( dir.getChildFile( "roomlong.wav" ), 20.0, 3 );
        {
            std::ofstream pack( dir.getChildFile( "RoomTest.ambientpack" ).getFullPathName().toStdString() );
            pack << "pack Room Test Pack\n";
            pack
                << "Room Test Both|room_level=0.5;room_morph=0.5|0.5 0.5 0.5 0.5 0.5 0.5 0.5 0.5 0|||rooma.wav|||roomb.wav\n";
            pack << "Room Test One|room_level=0.5|0.5 0.5 0.5 0.5 0.5 0.5 0.5 0.5 0|||rooma.wav||\n";
        }
        check( ambient::loadPresetPack( dir.getChildFile( "RoomTest.ambientpack" ).getFullPathName().toRawUTF8() ),
               "a pack with two rooms loads" );
        int both = -1, one = -1;
        for ( int i = 0; i < ambient::numPresets(); ++i )
        {
            if ( std::strcmp( preset( i ).m_name, "Room Test Both" ) == 0 ) both = i;
            if ( std::strcmp( preset( i ).m_name, "Room Test One" ) == 0 ) one = i;
        }
        check( both >= 0 && one >= 0, "its presets are in the list" );
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        if ( both >= 0 && one >= 0 )
        {
            p->applySoundPreset( both );
            check( p->engine().hasImpulseB() && p->impulseBName() == "roomb",
                   "a preset that names impulse B brings it" );
            p->applySoundPreset( one );
            check( !p->engine().hasImpulseB() && p->impulseBName().isEmpty(),
                   "a preset that names only its room takes the old B away" );
            check( p->impulseName() == "rooma", "and keeps its own A" );
        }
        check( p->loadImpulseFile( dir.getChildFile( "roomlong.wav" ) ), "a twenty-second impulse loads" );
        check( p->engine().impulseSeconds() > 15.0f, "and is kept longer than the old twelve-second limit" );
        p.reset();
        dir.deleteRecursively();
    }

    // ---------------------------------------------------------------- parameters under two threads
    // What a host does when it plays back automation on everything at once, which is what
    // pluginval's parameter thread safety test does -- and where it gave up after fifteen minutes.
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        juce::AudioBuffer<float> buf( 2, 256 );
        std::atomic<bool>        stop{ false };
        std::atomic<long long>   writes{ 0 };
        auto                     hammer = [&p, &stop, &writes]( int seed )
        {
            juce::Random rng( seed );
            while ( !stop.load() )
            {
                for ( auto *par : p->getParameters() )
                {
                    par->setValueNotifyingHost( rng.nextFloat() );
                    writes.fetch_add( 1, std::memory_order_relaxed );
                    if ( stop.load() ) return;
                }
            }
        };
        std::thread t1( hammer, 1 ), t2( hammer, 2 );
        const auto  t0 = std::chrono::steady_clock::now();
        long long   blocks = 0;
        while ( std::chrono::steady_clock::now() - t0 < std::chrono::seconds( 4 ) )
        {
            juce::MidiBuffer midi;
            buf.clear();
            p->processBlock( buf, midi );
            ++blocks;
        }
        stop.store( true );
        t1.join();
        t2.join();
        const double secs = std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count();
        const double audioSecs = blocks * 256.0 / DefaultSampleRate;
        std::printf(
            "  stress: %lld blocks (%.1f s of audio) and %lld parameter writes in %.1f s wall -- %.2fx real time\n",
            blocks, audioSecs, writes.load(), secs, audioSecs / secs );
        check( finite( buf ), "audio stays finite while two threads write every parameter" );
        // Real time is the bar a host holds it to. Well under it here means a host that
        // automates a lot cannot keep up either. Not asked of a sanitized build, which is several
        // times slower by design and would fail this every time while proving nothing.
#if !defined( __SANITIZE_ADDRESS__ )
        check( audioSecs > secs, "audio keeps up with real time while every parameter is automated" );
#else
        std::printf( "  (sanitized build: the real-time bar is not asked of it)\n" );
#endif
    }

    // ---------------------------------------------------------------- which preset it says it is
    // The state carried every knob but never the name of the preset they came from, so a restored
    // session played the right sound under the label "Init" and looked like a feature that did
    // not work. The name is stored, not the index: a pack added between two sessions renumbers
    // every preset behind it.
    {
        auto a = std::make_unique<NoctuaryProcessor>();
        a->prepareToPlay( DefaultSampleRate, 256 );
        // Any preset but the empty one. It used to name a built-in, which tied a host test to a
        // library that is regenerated whole -- and what is under test here is the name, not which
        // preset carries it.
        const int which = numPresets() / 2;
        check( which > 0 && preset( which ).m_name[0] != 0, "the preset the round trip is built on exists" );
        a->applySoundPreset( which );
        a->applyCosmosPreset( 3 );
        juce::MemoryBlock blob;
        a->getStateInformation( blob );

        auto b = std::make_unique<NoctuaryProcessor>();
        b->prepareToPlay( DefaultSampleRate, 256 );
        b->setStateInformation( blob.getData(), static_cast<int>( blob.getSize() ) );
        check( b->soundPresetIndex() == which, "a restored session still knows which sound preset it holds" );
        check( b->cosmosPresetIndex() == 3, "a restored session still knows which cosmos preset it holds" );

        // A state from before the names existed must not blank the boxes: no name means keep
        // whatever the default is, not "nothing selected".
        auto xml = juce::AudioProcessor::getXmlFromBinary( blob.getData(), static_cast<int>( blob.getSize() ) );
        check( xml != nullptr, "the state is readable as XML" );
        xml->removeAttribute( "soundPreset" );
        xml->removeAttribute( "cosmosPreset" );
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary( *xml, old );
        auto c = std::make_unique<NoctuaryProcessor>();
        c->prepareToPlay( DefaultSampleRate, 256 );
        c->setStateInformation( old.getData(), static_cast<int>( old.getSize() ) );
        check( c->soundPresetIndex() >= 0 && c->cosmosPresetIndex() >= 0,
               "a state without preset names leaves the boxes on their default" );
    }

    // ---------------------------------------------------------------- programs while playing
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        juce::AudioBuffer<float> buf( 2, 256 );
        bool                     ok = true;
        const int                n = p->getNumPrograms();
        for ( int i = 0; i < juce::jmin( n, 40 ); ++i )
        {
            p->setCurrentProgram( i * juce::jmax( 1, n / 40 ) );
            feed( *p, buf, 2, i % 4 == 0 );
            if ( !finite( buf ) ) ok = false;
        }
        check( ok, "programs can be changed while audio is running" );
        p->releaseResources();
    }

    // ---------------------------------------------------------------- editor, and writes from
    // the message thread while the audio thread renders
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( DefaultSampleRate, 256 );
        juce::AudioBuffer<float> buf( 2, 256 );
        std::atomic<bool>        stop{ false };
        std::atomic<bool>        bad{ false };
        // The "audio thread": a separate thread, so the parameter writes below really are
        // concurrent rather than interleaved by the scheduler on one thread.
        std::thread audio(
            [&]
            {
                juce::AudioBuffer<float> local( 2, 256 );
                juce::MidiBuffer         midi;
                while ( !stop.load() )
                {
                    midi.clear();
                    local.clear();
                    p->processBlock( local, midi );
                    if ( !finite( local ) ) bad.store( true );
                }
            } );
        juce::Random rng( 99 );
        for ( int i = 0; i < 400; ++i )
        {
            const ParamDesc &d = paramTable()[static_cast<size_t>( rng.nextInt( NumParams ) )];
            if ( auto *par = p->m_apvts.getParameter( d.m_key ) ) par->setValueNotifyingHost( rng.nextFloat() );
        }
        {   // An editor opened and thrown away twice while the audio thread keeps going.
            for ( int i = 0; i < 2; ++i )
            {
                auto *ed = p->createEditorIfNeeded();
                check( ed != nullptr, "the editor can be created" );
                if ( ed != nullptr )
                {
                    // Lay it out and paint it. A plugin may not spin a message loop, so the
                    // editor's timers cannot be driven here; painting synchronously is what
                    // actually exercises every display, and it is where a bad pointer would show.
                    ed->setBounds( 0, 0, 1600, 950 );
                    const juce::Image shot = ed->createComponentSnapshot( ed->getLocalBounds(), true, 1.0f );
                    check( shot.isValid() && shot.getWidth() > 100, "the editor paints" );
                    // The Pages layout (20.11.2026) leaves nothing out: every parameter stands on a page of it,
                    // or in the header or the modulation strip, which every layout shares (the map's and the
                    // route's on the Map page since 04.12.2026).
                    if ( auto *ne = dynamic_cast<NoctuaryEditor *>( ed ); ne != nullptr && i == 0 )
                    {
                        const juce::StringArray missing = ne->paramsMissingFromPages();
                        for ( int m = 0; m < juce::jmin( 5, missing.size() ); ++m )
                            std::printf( "  on no page: %s\n", missing[m].toRawUTF8() );
                        check( missing.isEmpty(), "every parameter stands on a page of the Pages layout" );
                        checkSwitches( *p, *ne );
                    }
                    // A section in a window of its own (09.12.2026): its knobs go with it and come back, every cell
                    // keeps a parent all the while, and the editor can be thrown away with a section still out (the
                    // second editor is deleted that way).
                    // AMBIENT_MUTE marks the run as automated: the pop-out windows then leave the player's settings
                    // alone (they remember which sections are out), until the editor is gone.
                    // Not on Linux: the CI runs under Xvfb with no window manager, and a pop-out is a real top-level
                    // window -- the X server rejects one of its properties there (BadAtom, 18.12.2026), which says
                    // nothing about a desktop with a window manager.
#if !JUCE_LINUX
                    if ( auto *ne = dynamic_cast<NoctuaryEditor *>( ed ); ne != nullptr )
#else
                    if ( NoctuaryEditor *ne = nullptr; ne != nullptr )
#endif
                    {
                        setTestEnv( "AMBIENT_MUTE", "1" );
                        check( ne->canPopOut( "Brain 2" ) && !ne->canPopOut( "Master" ),
                               "a panel section can be taken out, the header's cannot" );
                        ne->popOutSection( "Brain 2" );
                        check( ne->sectionPopped( "Brain 2" ), "a section goes out into a window of its own" );
                        // The preset picker (01.01.2027) opens over it, twice, with words and without, and goes again; with
                        // the second editor it is still open when the editor is deleted.
                        ne->openPicker( "dark choir" );
                        ne->openPicker();
                        if ( i == 0 ) ne->closePicker();
                        check( ne->cellsWithoutParent() == 0, "every cell has a parent with a section out" );
                        const juce::Image outShot = ed->createComponentSnapshot( ed->getLocalBounds(), true, 1.0f );
                        check( outShot.isValid(), "the editor paints with a section out" );
                        // The modulation strip in a window of its own (23.12.2026), beside the section's.
                        ne->popOutStrip( i == 0 ? juce::Rectangle<int>() : juce::Rectangle<int>( 60, 60, 800, 900 ) );   // the tall shape
                        check( ne->stripPopped(), "the modulation strip goes out into a window of its own" );
                        const juce::Image noStrip = ed->createComponentSnapshot( ed->getLocalBounds(), true, 1.0f );
                        check( noStrip.isValid(), "the editor paints without the strip" );
                        if ( i == 0 )
                        {
                            ne->popBackStrip();
                            check( !ne->stripPopped(), "and the strip comes back" );
                            const juce::Image back = ed->createComponentSnapshot( ed->getLocalBounds(), true, 1.0f );
                            check( back.isValid(), "the editor paints with the strip back" );
                            ne->popBackSection( "Brain 2" );
                            check( !ne->sectionPopped( "Brain 2" ), "and it comes back" );
                            check( ne->cellsWithoutParent() == 0, "every cell has a parent after it came back" );
                        }
                    }
                    p->editorBeingDeleted( ed );
                    delete ed;
                    setTestEnv( "AMBIENT_MUTE", nullptr );
                }
            }
        }
        stop.store( true );
        audio.join();
        check( !bad.load(), "the output stays finite while parameters are written from another thread" );
        p->releaseResources();
    }

    {   // A preset transition is a crossfade between two engines, not a parameter morph. The
        // morph flipped every switch at half way and every source restarted -- audibly a cut in
        // the middle. What is checked here is what the ear checks: that the level never jumps
        // from one block to the next while the change travels, that the displays know what is
        // travelling and when it has arrived, and that both engines stay finite throughout.
        const double sr = DefaultSampleRate;
        const int    block = 256;
        auto         p = std::make_unique<NoctuaryProcessor>();
        p->prepareToPlay( sr, block );
        p->setMorphSelectSeconds( 2.0f );
        // Two presets that share as little as possible: the first built-in bank, and the first
        // pack preset with a grain texture in its first slot if a library is loaded.
        int a = 1, b = -1;
        for ( int i = 0; i < numPresets() && b < 0; ++i )
        {
            const char *st = preset( i ).m_settings;
            if ( st != nullptr && std::strstr( st, "src1_type=Texture" ) != nullptr ) b = i;
        }
        if ( b < 0 ) b = 2;
        juce::AudioBuffer<float> buf( 2, block );
        juce::MidiBuffer         midi;
        auto                     rmsOf = [&]()
        {
            double e = 0.0;
            for ( int c = 0; c < 2; ++c )
                for ( int i = 0; i < block; ++i )
                {
                    const float v = buf.getReadPointer( c )[i];
                    e += v * v;
                }
            return std::sqrt( e / ( 2.0 * block ) ) + 1e-9;
        };
        {   // a wavetable and a scale of the player's own, before any preset change
            std::vector<float> frame( 2048 );
            for ( int i = 0; i < 2048; ++i ) frame[static_cast<size_t>( i )] = std::sin( TwoPi * i / 2048.0f );
            check( p->engine().loadUserWavetable( frame.data(), static_cast<int>( frame.size() ) ),
                   "a user wavetable loads" );
            check( p->loadScalaText( "! test.scl\nTest scale\n 3\n!\n 100.0\n 200.0\n 2/1\n", "Test" ),
                   "a Scala scale loads" );
        }
        p->selectPreset( a, false );
        midi.addEvent( juce::MidiMessage::noteOn( 1, 57, 0.8f ), 0 );
        midi.addEvent( juce::MidiMessage::noteOn( 1, 64, 0.7f ), 0 );
        for ( int k = 0; k < 400; ++k )
        {
            buf.clear();
            p->processBlock( buf, midi );
            midi.clear();
        }   // settle, chord held
        const double before = rmsOf();
        p->selectPreset( b, true );
        check( p->morphingTo() == b, "a travelling preset change names its destination" );
        // Both ends, because the map draws a line between them: without the departure the line ran
        // from the new preset to itself, and its label was printed over the arrival's own name.
        check( p->morphingFrom() == a, "and where it is travelling from" );
        check( p->morphingFrom() != p->morphingTo(), "the two ends of the line are two different presets" );
        // The ramp waits for the incoming engine to be audible (up to a capped head start) and only
        // then runs its two seconds; the checks below count from where it starts.
        // Level is compared between neighbouring windows of sixteen blocks (85 ms): one block is
        // shorter than a period of the sub these presets carry, and the block RMS of a 40 Hz tone
        // swings by several dB on its own. A cut in the middle would still show as a step of many
        // dB between two 85 ms windows; the same measure on the arrived preset alone, sounding
        // steadily, is printed beside it as the yardstick for what "no step" looks like here.
        bool   ok = true;
        double worstJump = 0.0, mid = -1.0, jumpFrom = 0.0, jumpTo = 0.0;
        int    jumpAt = -1, head = 0;
        double win = 0.0, prevWin = -1.0;
        auto   step = [&]( int k, double &worst, int *at, double *from, double *to )
        {
            win += rmsOf() * rmsOf();
            if ( ( k + 1 ) % 16 != 0 ) return;
            const double now = std::sqrt( win / 16.0 );
            win = 0.0;
            if ( prevWin > 0.0 && std::max( now, prevWin ) > 3e-4 )
            {   // a step in the noise floor is not a step
                const double j = std::fabs( 20.0 * std::log10( now / prevWin ) );
                if ( j > worst )
                {
                    worst = j;
                    if ( at )
                    {
                        *at = k;
                        *from = prevWin;
                        *to = now;
                    }
                }
            }
            prevWin = now;
        };
        while ( p->morphProgress() <= 0.0f && head < 2000 )
        {
            buf.clear();
            p->processBlock( buf, midi );
            ++head;
        }
        for ( int k = 0; k < 416; ++k )
        {
            buf.clear();
            p->processBlock( buf, midi );
            ok = ok && finite( buf );
            step( k, worstJump, &jumpAt, &jumpFrom, &jumpTo );
            if ( k == 187 ) mid = p->morphProgress();
        }
        const double arrived = rmsOf();
        // The yardstick, and it has to be a long one. A preset carrying a looping modulation
        // envelope moves its own level by several dB on a cycle of ten or twenty seconds -- Fell
        // Span, which this test happened to pick out of the 2.0 library, swings 3.3 dB at six
        // seconds and again at ten, cold, with no transition anywhere near it. Measured over four
        // seconds it looked perfectly steady and the transition looked broken; measured over forty
        // the preset is seen for what it is. What this check is for is a CUT in the middle of a
        // crossfade, which is twenty dB and more, not a preset breathing on its own clock.
        double steadyJump = 0.0;
        win = 0.0;
        prevWin = -1.0;
        for ( int k = 0; k < 3800; ++k )
        {
            buf.clear();
            p->processBlock( buf, midi );
            step( k, steadyJump, nullptr, nullptr, nullptr );
        }
        const double later = rmsOf();
        std::printf(
            "  [probe] transition %d -> %d: level before %.1f dBFS, head start %d blocks, worst 85 ms step %.2f dB at block %d (%.1f -> %.1f dBFS; steady preset alone %.2f dB), half way at %.2f, on arrival %.1f dBFS, 4 s later %.1f dBFS, voices %d\n",
            a, b, 20.0 * std::log10( before ), head, worstJump, jumpAt, 20.0 * std::log10( jumpFrom ),
            20.0 * std::log10( jumpTo ), steadyJump, mid, 20.0 * std::log10( arrived ), 20.0 * std::log10( later ),
            p->engine().activeVoices() );
        check( ok, "both engines stay finite through a transition" );
        check( head < 2000, "the incoming engine speaks and the ramp starts" );
        // The floor is 4 dB (3 until 19.11.2026): the arriving chord's own entry steps 3.4 dB here, 0.2 under the old
        // floor and the same before and after the two conductors began to hear each other -- what moved was the
        // yardstick, the arriving preset breathing 2.1 dB on its own before and 1.8 dB since its conductors choose
        // differently. A cut is twenty dB.
        check( worstJump < std::max( 4.0, steadyJump + 1.5 ),
               "a transition never steps in level more than the arriving preset does on its own" );
        check( mid > 0.3 && mid < 0.7, "half way through the time given, the fade is about half way" );
        check( arrived > 1e-3, "when the old preset is gone the new one is already audible" );
        // What the player loaded by hand has to survive the change of engine -- and the engine
        // has changed by now, so this is asked of the new one. A preset brings its own sample
        // and wavetable; a Scala scale and a table opened from a file live in the engine and
        // nowhere else, and a transition builds a fresh one.
        check( p->engine().userWavetable() != nullptr, "a wavetable the player loaded survives a transition" );
        check( std::strstr( p->engine().userScale().m_name, "Test" ) != nullptr,
               "and so does the scale they tuned it to" );
        // The conductor arrives having already made up its mind. Growing an empty chord one note
        // per event is an entrance from silence and a failure here: the preset being faded out was
        // sounding a full cluster. At the library's slower rates -- Interior Bloom asks six voices
        // at an event every 98.8 seconds -- that was two voices after a minute and four after
        // seven. A few seconds of audio after the change, the new one should be at its density.
        {
            auto q = std::make_unique<NoctuaryProcessor>();
            q->prepareToPlay( sr, block );
            q->setMorphSelectSeconds( 2.0f );
            int slow = -1;
            for ( int i = 0; i < numPresets() && slow < 0; ++i )
            {
                const char *st = preset( i ).m_settings;
                if ( st != nullptr && std::strstr( st, "brain_rate=9" ) != nullptr &&
                     std::strstr( st, "brain_density=" ) != nullptr )
                    slow = i;
            }
            if ( slow >= 0 )
            {
                juce::AudioBuffer<float> buf( 2, block );
                q->selectPreset( 1, false );
                feed( *q, buf, 40, false );
                q->selectPreset( slow, true );
                q->servePresetRequests();
                feed( *q, buf, static_cast<int>( 4.0 * sr / block ), false );   // four seconds
                const int want = static_cast<int>( q->engine().getParam( ParamIdE::BRAIN_DENSITY ) );
                const int got = q->engine().activeVoices();
                // The conductor's own count beside the voices: they answer different questions.
                // Notes it holds but that never became voices mean the voices were the problem;
                // one note held means the filling itself never ran.
                int       cn[ambient::ClusterBrain::Slots];
                float     cv[ambient::ClusterBrain::Slots];
                const int cluster = q->engine().soundingCluster( cn, cv );
                std::printf( "  [probe] four seconds after a change into %s: %d of %d voices, conductor holds %d\n",
                             preset( slow ).m_name, got, want, cluster );
                check( got >= juce::jmin( want, 3 ),
                       "the conductor fills its cluster when it takes over from one that was sounding" );
            }
        }
        {   // A change made while the conductor holds a FULL chord. The handover reads the leaving
            // conductor's cluster into two arrays, and those were sized by the number of source
            // slots (four) instead of the conductor's twelve: with more than four notes sounding it
            // wrote past their end, and /GS ended the process on the spot -- no crash handler, no
            // dump, no event, an exit that looked clean. The instrument simply vanished when a
            // preset was picked, which is what the crash log in PluginProcessor.cpp was written for.
            //
            // The transition test above never showed it: two seconds after its own change the
            // conductor is still holding one or two notes. So this one waits for five.
            auto q = std::make_unique<NoctuaryProcessor>();
            q->prepareToPlay( sr, block );
            q->setMorphSelectSeconds( 1.0f );
            q->selectPreset( 1, false );
            auto set = [&]( const char *key, float v )
            {
                if ( auto *p = q->m_apvts.getParameter( key ) ) p->setValueNotifyingHost( p->convertTo0to1( v ) );
            };
            set( "brain_density", 10.0f );       // a wide cluster...
            set( "brain_rate", 2.0f );           // ...filled quickly, so the test is seconds and not minutes
            set( "brain_density_slew", 0.0f );   // ...and at once: the library's presets ramp a change of
                                                 // density over minutes now (Anti 9), which is right and
                                                 // which would keep this test under five voices for ever
            set( "brain_onset_guard", 0.0f );    // and two onsets may be closer than three seconds here
            set( "brain_sync", 0.0f );           // Free. Sync does not put the events on a grid, it REPLACES
                                                 // the rate with a number of bars -- the preset this test
                                                 // starts from carried one, and Event Rate 2 s meant nothing:
                                                 // three voices in a minute instead of thirteen.
            set( "brain_hold_min", 600.0f );
            set( "brain_hold_max", 1200.0f );
            set( "cast_on", 0.0f );   // home alone: the guests come from the map's neighbours and share the cluster's
                                      // notes, so with them the count here hung on the map (02.12.2026: the map
                                      // redrawn with four new packs, and preset 1 held two voices for a minute)
            juce::AudioBuffer<float> buf( 2, block );
            int                      held = 0;
            for ( int k = 0; k < static_cast<int>( 60.0 * sr / block ) && held <= 4; ++k )
            {
                feed( *q, buf, 1, false );
                held = q->engine().activeVoices();
            }
            std::printf( "  [probe] conductor holding %d voices at the change\n", held );
            check( held > 4, "the conductor filled a cluster wider than the four source slots" );
            q->selectPreset( 2, true );   // the handover: this is where it used to die
            q->servePresetRequests();
            feed( *q, buf, static_cast<int>( 3.0 * sr / block ), false );
            check( q->engine().activeVoices() > 0,
                   "a preset change under a full cluster survives and goes on sounding" );
        }
        check( p->morphingTo() < 0 && p->morphingFrom() < 0 && p->morphProgress() >= 1.0f,
               "when the time is up the change has arrived and nothing travels" );
        p->releaseResources();
    }

    // ---------------------------------------------------------------- the planes' outputs (02.10.2026)
    {
        // A stereo output per plane (near, far, cosmos, room) besides the main one, off by default; switched on,
        // each carries its plane while the main output plays on.
        auto                              p = std::make_unique<NoctuaryProcessor>();
        juce::AudioProcessor::BusesLayout layout = p->getBusesLayout();
        check( layout.outputBuses.size() == 1 + ambient::Engine::NumStems,
               "the four planes have outputs of their own" );
        for ( int b = 1; b < layout.outputBuses.size(); ++b )
            layout.outputBuses.getReference( b ) = juce::AudioChannelSet::stereo();
        check( p->setBusesLayout( layout ), "the host can switch every plane's output on" );
        p->prepareToPlay( DefaultSampleRate, 512 );
        juce::AudioBuffer<float> buf( p->getTotalNumOutputChannels(), 512 );
        juce::MidiBuffer         midi;
        double                   peak[1 + ambient::Engine::NumStems] = {};
        bool                     ok = true;
        for ( int b = 0; b < TestRate * 6 / 512; ++b )
        {
            midi.clear();
            if ( b == 0 )
                for ( int note : { 48, 55, 60, 67 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, note, 0.8f ), 0 );
            buf.clear();
            p->processBlock( buf, midi );
            for ( int k = 0; k <= ambient::Engine::NumStems; ++k )
            {
                auto bus = p->getBusBuffer( buf, false, k );
                for ( int c = 0; c < bus.getNumChannels(); ++c )
                    for ( int s = 0; s < bus.getNumSamples(); ++s )
                    {
                        const float v = bus.getReadPointer( c )[s];
                        if ( !std::isfinite( v ) ) ok = false;
                        peak[k] = std::max( peak[k], static_cast<double>( std::fabs( v ) ) );
                    }
            }
        }
        int planes = 0;
        for ( int k = 1; k <= ambient::Engine::NumStems; ++k )
            if ( peak[k] > 1.0e-4 ) ++planes;
        check( ok && peak[0] > 0.01, "with every plane's output on, the main output plays on" );
        check( planes >= 2, "and the planes' outputs carry their planes" );
        p->releaseResources();
    }

    // ---------------------------------------------------------------- the panic (11.11.2026)
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->setPlayConfigDetails( 0, 2, DefaultSampleRate, 512 );
        p->prepareToPlay( DefaultSampleRate, 512 );
        juce::AudioBuffer<float> buf( 2, 512 );
        juce::MidiBuffer         midi;
        auto                     peakOver = [&]( int blocks, bool pump )
        {
            float peak = 0.0f;
            for ( int b = 0; b < blocks; ++b )
            {
                buf.clear();
                midi.clear();
                p->processBlock( buf, midi );
                if ( pump ) p->servePanic();
                peak = std::max( peak, buf.getMagnitude( 0, buf.getNumSamples() ) );
            }
            return peak;
        };
        auto knob = [&]( ParamIdE id, float v )
        {
            if ( auto *prm = p->m_apvts.getParameter( paramDesc( id ).m_key ) )
                prm->setValueNotifyingHost( prm->convertTo0to1( v ) );
        };
        feed( *p, buf, 40, true );
        const float before = peakOver( 900, false );   // ten seconds: the conductor's chord in its halls
        // Whatever plays by itself is switched off now (the conductors, the foreground's events, the Foundation and
        // its floor), a quarter of a second before the panic: the voices are let go, the halls ring on.
        knob( ParamIdE::BRAIN_ON, 0.0f );
        knob( ParamIdE::BRAIN2_ON, 0.0f );
        knob( ParamIdE::FORE_LEVEL, 0.0f );
        knob( ParamIdE::SUB_LEVEL, 0.0f );
        knob( ParamIdE::FLOOR, 0.0f );
        const float ringing = peakOver( 24, false );
        p->panic();
        (void)peakOver( 1, false );   // the block that fades out
        const bool  held = p->halted();
        const float silent = peakOver( 100, true );   // the pump empties the engines meanwhile
        // woken: nothing of what rang may ring on
        p->resume();
        const float rest = peakOver( 200, false );
        const bool  awake = !p->halted();
        knob( ParamIdE::BRAIN_ON, 1.0f );
        // a panic again; a played note wakes it and sounds
        p->panic();
        (void)peakOver( 20, true );
        const bool again = p->halted();
        buf.clear();
        midi.clear();
        midi.addEvent( juce::MidiMessage::noteOn( 1, 60, 0.8f ), 0 );
        p->processBlock( buf, midi );
        const float note = peakOver( 400, false );
        std::printf( "panic: peak %.4f before, %.4f ringing as it came, %.2e held, %.2e woken, %.4f a note played\n",
                     static_cast<double>( before ), static_cast<double>( ringing ), static_cast<double>( silent ),
                     static_cast<double>( rest ), static_cast<double>( note ) );
        check( before > 1.0e-3f && ringing > 1.0e-3f && held && silent == 0.0f,
               "a panic makes the output silent at once and keeps it so" );
        // Emptied as a new prepareToPlay empties them. (Until 11.11.2026 a prepare left the chord's lows sounding
        // through both halls, 40 dB under what had rung: Reverb::prepare did not reset the send's high pass, and
        // what it still held rang the emptied network. This check found it.)
        check( awake && rest < 1.0e-6f, "woken, nothing of what rang rings on: the engines were emptied" );
        check( again && !p->halted() && note > 1.0e-3f,
               "a note played into the silence wakes the instrument and sounds" );
        p->releaseResources();
    }

    // ---------------------------------------------------------------- the sources' mixer (18.12.2026)
    {   // Mute and Solo are no part of the state: the blob a host saves is the same with them as without, a project
        // loaded does not bring them, and they outlast the editor being closed (they are the processor's).
        auto p = std::make_unique<NoctuaryProcessor>();
        p->setPlayConfigDetails( 0, 2, DefaultSampleRate, 512 );
        p->prepareToPlay( DefaultSampleRate, 512 );
        juce::AudioBuffer<float> buf( 2, 512 );
        feed( *p, buf, 20, true );
        juce::MemoryBlock before, after;
        p->getStateInformation( before );
        p->setSourceMute( 1, true );
        p->setSourceSolo( 2, true );
        p->getStateInformation( after );
        check( before == after, "Mute and Solo leave the state a host saves as it was" );
        feed( *p, buf, 4, false );
        check( p->engine().sourceMuteMask() == 0x2u && p->engine().sourceSoloMask() == 0x4u,
               "the processor hands Mute and Solo to the engine" );
        if ( auto *ed = p->createEditorIfNeeded() )
        {
            p->editorBeingDeleted( ed );
            delete ed;
        }
        check( p->sourceMuted( 1 ) && p->sourceSoloed( 2 ) && !p->sourceMuted( 0 ),
               "Mute and Solo outlast the editor" );
        auto q = std::make_unique<NoctuaryProcessor>();
        q->setStateInformation( after.getData(), static_cast<int>( after.getSize() ) );
        check( !q->sourceMuted( 1 ) && !q->sourceSoloed( 2 ), "a project loaded does not bring them" );
        p->releaseResources();
    }

    // ---------------------------------------------------------------- a wavetable of its own for each source (23.12.2026)
    {   // loaded, named, saved in the state and read back; one that a state does not hold does not stay
        const juce::File dir =
            juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "noctuary_tables" );
        dir.createDirectory();
        juce::File files[2] = { dir.getChildFile( "first.wav" ), dir.getChildFile( "second.wav" ) };
        for ( int k = 0; k < 2; ++k )
        {
            juce::AudioBuffer<float> table( 1, 2048 );
            for ( int i = 0; i < 2048; ++i )
                table.setSample( 0, i,
                                 0.8f * std::sin( TwoPi * static_cast<float>( ( 1 + 2 * k ) * i ) / 2048.0f ) );
            files[k].deleteFile();
            juce::WavAudioFormat wav;
            if ( auto out = files[k].createOutputStream() )
                if ( auto *w = wav.createWriterFor( out.get(), DefaultSampleRate, 1, 24, {}, 0 ) )
                {
                    out.release();
                    w->writeFromAudioSampleBuffer( table, 0, 2048 );
                    delete w;
                }
        }
        auto p = std::make_unique<NoctuaryProcessor>();
        p->setPlayConfigDetails( 0, 2, DefaultSampleRate, 512 );
        p->prepareToPlay( DefaultSampleRate, 512 );
        juce::AudioBuffer<float> buf( 2, 512 );
        check( p->loadWavetableFile( files[0], 0 ) && p->wavetableName( 3 ) == "first",
               "the first table loaded is every source's" );
        juce::MemoryBlock shared, own;
        p->getStateInformation( shared );
        check( p->loadWavetableFile( files[1], 1 ), "a second one loads for Source 2" );
        check( p->wavetableName( 1 ) == "second" && p->wavetableName( 0 ) == "first" && p->wavetableName() == "first",
               "and is its own: the other sources keep the first" );
        feed( *p, buf, 4, true );
        p->getStateInformation( own );
        auto q = std::make_unique<NoctuaryProcessor>();
        q->setPlayConfigDetails( 0, 2, DefaultSampleRate, 512 );
        q->prepareToPlay( DefaultSampleRate, 512 );
        q->setStateInformation( own.getData(), static_cast<int>( own.getSize() ) );
        feed( *q, buf, 4, true );
        check( q->wavetableName( 1 ) == "second" && q->wavetableName( 2 ) == "first", "a project brings both back" );
        check( q->engine().userWavetable( 1 ) != nullptr &&
                   q->engine().userWavetable( 1 ) != q->engine().userWavetable( 0 ),
               "and the engine has the source's own" );
        q->setStateInformation( shared.getData(), static_cast<int>( shared.getSize() ) );
        feed( *q, buf, 4, true );
        check( q->wavetableName( 1 ) == "first" && q->engine().userWavetable( 1 ) == q->engine().userWavetable( 0 ),
               "a project without one takes the source's own away" );
        p->releaseResources();
        q->releaseResources();
        dir.deleteRecursively();
    }

    // ---------------------------------------------------------------- the scenes, and a file that is not there (25.12.2026)
    {
        auto p = std::make_unique<NoctuaryProcessor>();
        p->setPlayConfigDetails( 0, 2, DefaultSampleRate, 512 );
        p->prepareToPlay( DefaultSampleRate, 512 );
        juce::AudioBuffer<float> buf( 2, 512 );
        feed( *p, buf, 4, false );
        auto wait = []( int ms )
        {   // the timers without a message loop
            for ( const auto end = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>( ms );
                  juce::Time::getMillisecondCounter() < end; )
            {
                juce::Timer::callPendingTimersSynchronously();
                juce::Thread::sleep( 10 );
            }
        };
        int                          count = 0, set = 0;
        const ambient::SceneSetting *s = ambient::sceneSettings( 2, count );
        wait( 1700 );   // a preset's own scene is left alone for a second and a half after it has come
        auto *choice = p->m_apvts.getParameter( "scene" );
        choice->setValueNotifyingHost( choice->convertTo0to1( 2.0f ) );
        wait( 300 );
        for ( int i = 0; i < count; ++i )
            if ( const ParamDesc *d = findParam( s[i].m_key ) )
            {
                auto       *q = p->m_apvts.getParameter( s[i].m_key );
                const float v = q->convertFrom0to1( q->getValue() );
                if ( std::fabs( v - s[i].m_value ) <= 0.02f * ( d->m_max - d->m_min ) ) ++set;
            }
        std::printf( "  [probe] a scene chosen in a host: %d of its %d knobs set\n", set, count );
        check( count > 0 && set == count, "a scene chosen sets its knobs without the standalone's window" );

        // a preset whose recording is not on the disk: silence in its place and a name, not the one before
        const juce::File clip = juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "hosttest_clip.wav" );
        {
            juce::AudioBuffer<float> noise( 1, 96000 );
            juce::Random             rnd( 5 );
            for ( int i = 0; i < noise.getNumSamples(); ++i ) noise.setSample( 0, i, rnd.nextFloat() - 0.5f );
            clip.deleteFile();
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream>( clip );
            if ( auto w = juce::WavAudioFormat().createWriterFor(
                     out, juce::AudioFormatWriterOptions{}.withSampleRate( DefaultSampleRate ).withNumChannels( 1 ).withBitsPerSample( 24 ) ) )
                w->writeFromAudioSampleBuffer( noise, 0, noise.getNumSamples() );
        }
        auto held = [&]
        {
            const ambient::Texture *t = p->engine().displayTexture( 0 );
            return t != nullptr && !t->empty();
        };
        juce::MemoryBlock without, with;
        p->getStateInformation( without );
        const bool before = held();
        check( p->loadTextureFile( 0, clip ), "a recording loads" );
        p->getStateInformation( with );
        p->setStateInformation( without.getData(), static_cast<int>( without.getSize() ) );
        check( held() == before, "a state that names no recording does not keep the one before" );
        p->setStateInformation( with.getData(), static_cast<int>( with.getSize() ) );
        clip.deleteFile();
        check( held(), "and is there" );
        p->setStateInformation( with.getData(), static_cast<int>( with.getSize() ) );
        feed( *p, buf, 4, false );
        std::printf( "  [probe] its file gone: held %d, missing: %s\n", held() ? 1 : 0,
                     p->missingFiles().joinIntoString( ", " ).toRawUTF8() );
        check( !held() && p->missingFiles().contains( clip.getFileName() ),
               "its file gone, the place is empty and the file is named" );
        p->releaseResources();
    }

    // ---------------------------------------------------------------- the tape (25.12.2026)
    {
        const juce::File dir = juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "noctuary_tape" );
        dir.deleteRecursively();
        constexpr int      block = 480;
        frame::Tape        tape;
        std::vector<float> l( block ), r( block );
        std::int64_t       at = 0;
        auto               value = []( std::int64_t i ) { return 0.5f * std::sin( 0.031f * static_cast<float>( i % 100000 ) ); };
        auto               play = [&]( double seconds )
        {   // as fast as the packing follows, so that the ring is never full on a busy machine either
            for ( int k = 0; k < static_cast<int>( seconds * 100.0 ); ++k )
            {
                for ( int i = 0; i < block; ++i )
                {
                    l[static_cast<size_t>( i )] = value( at + i );   // left up, right down
                    r[static_cast<size_t>( i )] = -l[static_cast<size_t>( i )];
                }
                tape.push( l.data(), r.data(), block );
                at += block;
                for ( int w = 0; w < 1000 && tape.behind() > 10 * TestRate; ++w ) juce::Thread::sleep( 10 );
            }
        };
        auto read = [&]( const juce::File &f, juce::AudioBuffer<float> &into )
        {
            juce::AudioFormatManager m;
            m.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> in( m.createReaderFor( f ) );
            if ( in == nullptr ) return false;
            into.setSize( 2, static_cast<int>( in->lengthInSamples ) );
            return in->read( &into, 0, into.getNumSamples(), 0, true, true );
        };
        // the largest difference from what was played, from a sample of the file on
        auto wrong = [&]( const juce::AudioBuffer<float> &a, std::int64_t first, int from, int to )
        {
            float w = 0.0f;
            for ( int i = from; i < to; ++i )
                w = std::max( { w, std::fabs( a.getSample( 0, i ) - value( first + i ) ),
                                std::fabs( a.getSample( 1, i ) + value( first + i ) ) } );
            return w;
        };
        tape.prepare( DefaultSampleRate );
        play( 1.0 );
        check( tape.keptSeconds() == 0.0, "a tape nobody asked for keeps nothing" );
        tape.setMinutes( 1 );
        at = 0;
        play( 90.0 );
        juce::Thread::sleep( 600 );
        const juce::File kept = dir.getChildFile( "kept.flac" ), rec = dir.getChildFile( "rec.wav" ), both = dir.getChildFile( "both.flac" );
        tape.keep( kept, nullptr );
        check( tape.record( rec ), "a recording starts" );   // (waits for the work before it)
        const std::int64_t recFrom = at;
        play( 12.34 );
        tape.stop();
        check( tape.record( both, true ), "and one with the minutes kept in front" );
        play( 3.0 );
        tape.stop();
        const std::int64_t       end = at;
        juce::AudioBuffer<float> a, b, c;
        const bool               readable = read( kept, a ) && read( rec, b ) && read( both, c );
        check( readable, "the files can be read" );
        if ( readable )
        {
            const int na = a.getNumSamples(), nb = b.getNumSamples(), nc = c.getNumSamples();
            const float wa = wrong( a, recFrom - na, TestRate, na - TestRate ), wb = wrong( b, recFrom, 0, nb ),
                        wc = wrong( c, end - nc, 0, nc );
            std::printf( "  [probe] tape: kept %.2f s (off by %.1e), recorded %.2f s (%.1e), with the minutes %.2f s (%.1e)\n",
                         na / DefaultSampleRate, static_cast<double>( wa ), nb / DefaultSampleRate, static_cast<double>( wb ),
                         nc / DefaultSampleRate, static_cast<double>( wc ) );
            check( na >= 60 * TestRate && na < 66 * TestRate && wa < 1e-6f, "the last minute, whole and in order" );
            check( std::fabs( a.getSample( 0, 0 ) ) < 1e-6f && std::fabs( a.getSample( 0, na - 1 ) ) < 1e-3f, "faded at its ends" );
            check( nb == 1234 * block && wb == 0.0f, "a recording is what was played, to the bit" );
            check( nc > 60 * TestRate + 3 * TestRate && wc < 1e-6f, "with the minutes in front it has no seam" );
        }
        check( tape.problem().isEmpty(), "and nothing was lost" );
        dir.deleteRecursively();
    }

    if ( failures == 0 )
        std::printf( "hosttest: all checks passed\n" );
    else
        std::printf( "hosttest: %d failure(s)\n", failures );
    return failures == 0 ? 0 : 1;
}
