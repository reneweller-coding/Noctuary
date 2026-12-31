/**
 * @file PluginProcessor.h
 * @brief The Noctuary plugin: the core's ambient::Engine under a JUCE processor.
 *
 * **What is here.** NoctuaryProcessor is the one juce::AudioProcessor of the instrument; the
 * standalone application and every plugin format are built from it. It owns the engines
 * (ambient::Engine, which is the whole synth), the host's parameter tree (`apvts`, one parameter per
 * entry of ambient::paramTable()), the preset layers and their files, the OSC receiver with its
 * gesture layer, the WAV recorder, the set timeline, MIDI learn, the journeys and the favourites.
 * The editor (PluginEditor.h) reads and writes through this class and reaches the engine only
 * through engine().
 *
 * **Threads.** processBlock() runs on the audio thread and does nothing that allocates or waits:
 * it pushes the parameter tree into the engine, drains the OSC note queue, reads the MIDI buffer,
 * renders, crossfades and records. Everything that opens a file or writes hundreds of parameters
 * -- a preset change, a texture, a room, a whole state -- runs on the message thread: from the
 * editor, from the host's program change, or from the preset pump, a 30 Hz timer that carries out
 * what OSC asked for and finishes a transition that had to wait for an engine. The OSC thread only
 * writes parameters through the host and pushes events into two lock-free queues (ambient::OscSink).
 * The processor is itself a juce::Timer, for the standalone's session recall.
 *
 * **Two engines.** A preset change that is meant to be heard as a transition is not a parameter
 * morph but a crossfade between two engines: the preset playing keeps playing, untouched, on the
 * engine it is on, while the new one is built on the other engine (message thread) and the audio
 * thread swaps them at a block boundary. selectPreset(), beginTransition() and processBlock() are
 * the three ends of that handshake, and the atomics `m_live`, `m_swapTo`, `m_fading` and `m_endFade`
 * carry it between the threads. A prepared engine is about 110 MB, so the second one exists only
 * while a transition runs.
 *
 * **State.** getStateInformation() writes the parameter tree and everything that is not a
 * parameter: the Scala scale, the gesture mappings, the modulation matrix and the envelope shapes,
 * the route, the paths of the loaded textures, wavetable and rooms, the names of the loaded
 * presets, the layout switches, the MIDI map and the two Morph snapshots. The favourites live
 * outside it, by name, in the player's own file (Documents/Noctuary/favourites.txt).
 *
 * **Environment.** `AMBIENT_MUTE=1`, `AMBIENT_MANUAL` and `AMBIENT_SHOT` silence the device output
 * while the engine, its meters and the recorder keep running (see `m_muteOutput`). OSC listens on
 * port 9000.
 * @author Rene Weller
 */
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_osc/juce_osc.h>
#include "ambient/Engine.h"
#include "ambient/Handover.h"
#include "ambient/Presets.h"
#include "ambient/Gesture.h"
#include "ambient/Osc.h"
#include "ambient/Timeline.h"
#include "ambient/Journey.h"
#include "ambient/NightDirector.h"
#include "ambient/LibraryFiles.h"
#include "LinkClock.h"
#include "Jam.h"
#include "NightDesk.h"
#include "ScoreCues.h"
#include <array>
#include <atomic>

/**
 * @brief The Noctuary plugin processor: the instrument's engines, presets, state and inputs behind
 *        the JUCE processor interface.
 *
 * Also an ambient::OscSink (OSC writes parameters and pushes notes and preset changes through it)
 * and a juce::Timer (the standalone's session recall). See the file comment for the threads and
 * the two-engine transition.
 */
class NoctuaryProcessor : public juce::AudioProcessor, private ambient::OscSink, private juce::Timer
{
public:
    /**
     * @brief Builds the instrument: the crash log, the first engine, the parameter listeners, the
     *        preset packs and favourites, the map warm-up, the preset pump, OSC on port 9000 and
     *        the session-recall timer.
     */
    NoctuaryProcessor();
    /** @brief Stops OSC and the map warm-up first, then the timers, and writes the session a last time. */
    ~NoctuaryProcessor() override;

    /**
     * @brief Prepares every engine that exists at the host's rate and block size and ends any
     *        transition in flight (both engines have just been cleared, so there is nothing to
     *        fade out of).
     * @param[in] sampleRate       the host's sample rate in Hz (0 or less is taken as 48000)
     * @param[in] samplesPerBlock  the largest block the host will ask for
     */
    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    /** @brief Nothing to release: the engines keep their buffers, so stopping and starting the transport costs nothing. */
    void releaseResources() override {}
    /**
     * @brief Stereo or mono output only: the instrument is a synth and takes no audio in.
     * @param[in] layouts  the layout the host proposes
     * @return true for a stereo or mono main output
     */
    bool isBusesLayoutSupported( const BusesLayout &layouts ) const override;
    /**
     * @brief The audio thread's block: the engine swap of a transition, the macros and gestures,
     *        the OSC note queue, the parameter tree into the engine, the host's clock, the route
     *        mirror, the set timeline, the MIDI buffer, the render, the crossfade, the mono fold-down,
     *        the recorder and the mute.
     *
     * Never allocates and never waits; see the body for the order and the reasons.
     * @param[in,out] buffer  the host's output buffer (stereo, or mono, which gets the two channels halved)
     * @param[in,out] midi    notes, expression, MPE, clock and controllers; cleared on return
     */
    void processBlock( juce::AudioBuffer<float> &, juce::MidiBuffer & ) override;
    /**
     * @name Panic (11.11.2026)
     * Everything silent at once, and held. The block the panic arrives in fades out; from the next on processBlock
     * returns silence and touches neither engine, and the message thread (the preset pump, 30 times a second)
     * empties both the way a new prepareToPlay does -- every voice, echo, loop, grain, room and hall, a frozen one
     * too -- and stops the journey and a set's playback. The sound's settings, its samples and rooms stay. It plays
     * again (the conductor's chord at once, the piece from its beginning) when resume() is called, a note is played,
     * a preset is chosen, a journey starts or a state is loaded.
     * @{ */
    /** @brief Silence at once, held. Any thread. */
    void panic();
    /** @brief Plays again after a panic (nothing when none holds). Any thread. */
    void resume();
    /** @brief Whether a panic holds the instrument silent. Any thread. @return true from panic() until it plays again */
    bool halted() const { return m_halt.load( std::memory_order_relaxed ) != HaltNone; }
    /** @brief The message thread's part: empties the engines once the audio thread has let go of them (the pump calls it). */
    void servePanic();
    /** @} */
    /**
     * @name The sources' mixer (18.12.2026, after a submitted patch)
     * Mute and Solo for the four sources, a listening aid beside each source's Role (ambient::Engine::setSourceMix).
     * They live here, in the processor, so they outlast the editor being closed and opened again, and go into both
     * engines every block, so a preset's crossfade keeps them. They are not parameters: no preset, project, undo step
     * or automation lane holds them, and the dice cannot throw them. A project does not remember them either -- like a
     * desk's solo button they are for listening now, and a session that opened with a source silenced, and nothing on
     * the panel saying why, would be a fault to hunt for. Behind the four sources come the other parts of the sound
     * (23.12.2026, ambient::Engine::MixPartE): the same functions take their numbers.
     * @{ */
    /**
     * @brief Mutes or unmutes a source or another part. Any thread.
     * @param[in] slot  the source, 0 .. 3, or an Engine::MixPartE (others are ignored)
     * @param[in] on    true: silent
     */
    void setSourceMute( int slot, bool on );
    /**
     * @brief Solos a source or another part that sounds, or lets it go. Any thread.
     * @param[in] slot  the source, 0 .. 3, or an Engine::MixPartE before MIX_CLOUD (others are ignored)
     * @param[in] on    true: while any is soloed, the ones that are not fall silent; the spaces stay
     */
    void setSourceSolo( int slot, bool on );
    /** @brief Whether a source is muted. Any thread. @param[in] slot 0 .. 3 @return true when muted */
    bool sourceMuted( int slot ) const { return ( ( m_srcMute.load( std::memory_order_relaxed ) >> slot ) & 1u ) != 0u; }
    /** @brief Whether a source is soloed. Any thread. @param[in] slot 0 .. 3 @return true when soloed */
    bool sourceSoloed( int slot ) const
    {
        return ( ( m_srcSolo.load( std::memory_order_relaxed ) >> slot ) & 1u ) != 0u;
    }
    /** @} */

    /** @return a new NoctuaryEditor over this processor; the host owns and deletes it */
    juce::AudioProcessorEditor *createEditor() override;
    /** @return true: the instrument has its panel */
    bool hasEditor() const override { return true; }

    /** @return JucePlugin_Name, "Noctuary" (PRODUCT_NAME in Plugin/CMakeLists.txt) */
    const juce::String getName() const override { return JucePlugin_Name; }
    /** @return true: notes, expression, MPE, MIDI clock and learned controllers all arrive as MIDI (processBlock) */
    bool acceptsMidi() const override { return true; }
    /** @return false: nothing is sent back to the host; the set timeline replays its notes into the engine itself */
    bool producesMidi() const override { return true; }   ///< MIDI out: the conductors' notes as they play (02.10.2026)
    /** @return false: a synth with an audio output, not a MIDI processor */
    bool isMidiEffect() const override { return false; }
    /**
     * @return two minutes: the rooms, the delays and the slow envelopes go on long after the last
     *         note, and a host that renders only as long as the claimed tail would cut them off
     */
    double getTailLengthSeconds() const override { return 120.0; }

    /**
     * @name Programs == built-in presets from the core.
     * The host's program list is numPresets() long: the built-in presets followed by every loaded
     * pack, in the order ambient/Presets.h gives them.
     * @{ */
    /** @return numPresets(): the built-ins and every loaded pack */
    int getNumPrograms() override;
    /** @return the index of the preset playing; moved by setCurrentProgram, applySoundPreset and a loaded state */
    int getCurrentProgram() override { return m_currentProgram; }
    /**
     * @brief Applies preset @p index in full (sound and Cosmos), brings its near foreground while
     *        Auto is on, and reads its files -- unless the change came within a sweep, in which case
     *        the files wait for the pump (see the body).
     * @param[in] index  program number; out of range does nothing
     */
    void setCurrentProgram( int index ) override;
    /**
     * @param[in] index  program number
     * @return the preset's name, or an empty string out of range
     */
    const juce::String getProgramName( int index ) override;
    /** @brief Nothing: the presets are read-only data of the core and its packs. */
    void changeProgramName( int, const juce::String & ) override {}
    /** @} */

    /**
     * @brief Writes the whole state: the parameter tree plus the scale, the gesture mappings, the
     *        modulation matrix and envelope shapes, the route, the file paths, the loaded preset
     *        names, the layout switches, the MIDI map and the two Morph snapshots (see the body).
     * @param[out] destData  receives the binary form of the state's XML
     */
    void getStateInformation( juce::MemoryBlock &destData ) override;
    /**
     * @brief Restores a state written by getStateInformation(), older layouts included, and
     *        reloads the files it names from wherever they are on this machine.
     * @param[in] data         the block a host or a preset file hands back
     * @param[in] sizeInBytes  its length
     */
    void setStateInformation( const void *data, int sizeInBytes ) override;

    /**
     * @brief Loads a Scala scale as the instrument's user tuning and selects it.
     *
     * Message thread. Returns false if the file is not a valid Scala scale.
     * @param[in] text         the contents of a Scala (.scl) file
     * @param[in] displayName  what the tuning box shows; empty takes the name from the file
     * @return false if the file is not a valid Scala scale
     */
    bool loadScalaText( const juce::String &text, const juce::String &displayName );
    /**
     * @name Source-slot data
     * Source-slot data: a texture sample (any format JUCE reads; assumed recorded at C4 for
     * Pitch = Note) and a user wavetable (2048-sample frames). Paths are kept in the state.
     * One clip per source slot; the slotless form loads the file into all four, which is what a
     * preset that names a single file means and what the instrument always did.
     * @{ */
    /**
     * @brief Loads a recording into one source slot of the engine being prepared (target()).
     * @param[in] slot  0 .. ambient::Slots - 1; out of range does nothing
     * @param[in] file  any format JUCE reads; a "_A3" suffix names its pitch, else C4 is assumed
     * @return false if the slot is out of range or the file could not be read
     */
    bool loadTextureFile( int slot, const juce::File &file );
    /**
     * @brief Loads a recording into all four source slots.
     * @param[in] file  any format JUCE reads
     * @return false if the file could not be read
     */
    bool loadTextureFile( const juce::File &file );
    /**
     * @brief Loads a user wavetable: the core's reader first (Serum, Vital, Surge frame lengths),
     *        then JUCE's with the cycle length worked out from the samples.
     * @param[in] file  the wavetable file
     * @param[in] slot  the source that gets it as a table of its own (23.12.2026), or -1 for the shared table, which
     *                  every source plays and none then keeps one of its own; the first table loaded into an
     *                  instrument without a shared one becomes that
     * @return false if neither reader could open it or the engine refused it
     */
    bool loadWavetableFile( const juce::File &file, int slot = -1 );
    /**
     * @brief convolution room, mono or stereo
     * @param[in] file    the impulse response; as much as the Room keeps is read
     * @param[in] second  true loads room B (Room Morph), false room A
     * @return false if the file could not be read
     */
    bool loadImpulseFile( const juce::File &file, bool second = false );
    void clearImpulseB();   ///< Room Morph's second room gone; the room is A alone
    /** @return the name of room A's file without extension, or empty when the room is generated */
    juce::String impulseName() const
    {
        return m_impulseFile.existsAsFile() ? m_impulseFile.getFileNameWithoutExtension() : juce::String();
    }
    /** @return the name of room B's file without extension, or empty when there is none */
    juce::String impulseBName() const
    {
        return m_impulseBFile.existsAsFile() ? m_impulseBFile.getFileNameWithoutExtension() : juce::String();
    }
    /** @} */
    /**
     * @brief Level matching: while it is on, loading a preset trims the master gain by the difference
     *        between the loudness that was measured for it and a common target, so auditioning a
     *        hundred presets is not a ride on the volume knob. It never touches a preset's own settings.
     * @param[in] on  the switch; kept in the state
     */
    void setLevelMatch( bool on ) { m_levelMatch = on; }
    /** @return whether level matching is on (see setLevelMatch) */
    bool levelMatch() const { return m_levelMatch; }
    /**
     * @brief "New seed with every preset" (23.12.2026): while it is on, every preset loaded gets a Seed drawn afresh, so
     *        the conductors play it differently each time; off, a preset's own seed replays the same decisions. The
     *        player's choice for every instance, kept in the settings and not in a project (a project keeps the Seed).
     * @param[in] on  the switch; off by default
     */
    void setNewSeed( bool on );
    /** @return whether every preset gets a new seed (see setNewSeed) */
    bool newSeed() const { return m_newSeed.load( std::memory_order_relaxed ); }
    /**
     * @brief The compact layout switch (layout mode 1); kept in the state.
     * @param[in] on  true wraps the wide rows
     */
    void setCompactLayout( bool on ) { m_compact = on; }
    /** @return whether the editor is in the compact layout */
    bool compactLayout() const { return m_compact; }
    /**
     * @brief 0 normal, 1 compact (wide rows wrap), 2 expanded (every page of every tab row laid out
     *        under one another -- the tabs gone, the page tall), 3 pages (one page at a time, as in Empyrean). Kept in
     *        the state like Compact; Pages under a key of its own ("pages"), so that a build without it reads
     *        Normal rather than a mode it does not know.
     * @param[in] m  the mode; 1 also sets the compact switch
     */
    void setLayoutMode( int m )
    {
        m_layoutMode = m;
        m_compact = m == 1;
    }
    /** @return the layout mode, 0 .. 3 (see setLayoutMode) */
    int layoutMode() const { return m_layoutMode; }
    /**
     * @brief The page open in the Pages layout, kept in the state with it.
     * @param[in] p  index of the page
     */
    void setLayoutPage( int p ) { m_layoutPage = p; }
    /** @return the page open in the Pages layout */
    int layoutPage() const { return m_layoutPage; }
    /**
     * @param[in] slot  source slot, clamped to 0 .. ambient::Slots - 1
     * @return the name of the recording in that slot without extension, or empty
     */
    juce::String textureName( int slot = 0 ) const
    {
        const int k = juce::jlimit( 0, ambient::Slots - 1, slot );
        return m_textureFile[k].existsAsFile() ? m_textureFile[k].getFileNameWithoutExtension() : juce::String();
    }
    /**
     * @brief The name of the table a source plays on User.
     * @param[in] slot  the source, or -1 for the shared table
     * @return the file's name without extension -- the source's own, else the shared one --, or empty
     */
    juce::String wavetableName( int slot = -1 ) const
    {
        if ( slot >= 0 && slot < ambient::Slots && m_slotTableFile[slot].existsAsFile() )
            return m_slotTableFile[slot].getFileNameWithoutExtension();
        return m_wavetableFile.existsAsFile() ? m_wavetableFile.getFileNameWithoutExtension() : juce::String();
    }
    /**
     * @name User presets as files (full state including a loaded Scala scale).
     * @{ */
    /**
     * @brief Writes the whole state as XML.
     * @param[in] file  the file to write (replaced)
     * @return false if the state could not be written
     */
    bool savePresetFile( const juce::File &file );
    /**
     * @brief Reads a file written by savePresetFile and applies it as a state.
     * @param[in] file  the file to read
     * @return false if it does not parse as a Noctuary state
     */
    bool loadPresetFile( const juce::File &file );
    /**
     * @brief Where the player's own presets live: Documents/Noctuary/Presets, made if it is not there (18.12.2026).
     *
     * The save dialog used to open wherever the host's working folder happened to be, so presets ended up in a
     * project folder and the Sound box never knew of them.
     * @return the folder
     */
    static juce::File userPresetFolder();
    /**
     * @brief The player's own presets: every *.noctuary in userPresetFolder(), sorted by name (case ignored).
     * @return the files
     */
    static juce::Array<juce::File> userPresetFiles();
    /**
     * @brief The name of the player's own preset that is loaded: the file's name without its extension, set by
     *        savePresetFile and loadPresetFile, kept in the state, and cleared when a preset of the library is chosen.
     * @return the name, empty if the sound is not one of the player's files
     */
    const juce::String &userPresetName() const { return m_userPresetName; }
    /** @} */

    /**
     * @brief Independent layers: the sound chain (everything but Cosmos) and the Cosmos chain.
     *
     * Applies the sound part of a preset, moves the program number and name with it, forgets the
     * Z-plane and Strike layer presets, reads the preset's files, matches the level and brings the
     * Auto foreground.
     * @param[in] index  preset index; out of range does nothing
     */
    void applySoundPreset( int index );
    /**
     * @brief Applies the Cosmos part of a Cosmos preset, and nothing else.
     * @param[in] index  index into the Cosmos presets; out of range does nothing
     */
    void applyCosmosPreset( int index );
    /**
     * @brief The two newer layers. Like Cosmos: each resets its own section and touches nothing else.
     * @param[in] index  index into the Z-plane presets; out of range does nothing
     */
    void applyZPreset( int index );
    /**
     * @brief The Strike layer's preset, applied like a Z-plane one.
     * @param[in] index  index into the Strike presets; out of range does nothing
     */
    void applyStrikePreset( int index );
    /**
     * @brief The near layer (13.09.2026): like the Cosmos, kept across sound presets. A near preset may
     *        name a clip of the library's archive for its source; the player may open one by hand.
     * @param[in] index  index into the near presets; out of range does nothing
     */
    void applyNearPreset( int index );
    /**
     * @brief Hands the night guard's row of the near preset loaded to every engine (20.11.2026, plan C3).
     */
    void pushNearGuard();
    /**
     * @brief Auto:the foreground a pack preset brings (the artist's table); applied with the sound
     *        preset while fore_auto is on, and again when it is switched on for the preset playing.
     * @param[in] soundIndex  the sound preset whose table entry is looked up
     */
    void applyNearAuto( int soundIndex );
    /**
     * @brief Hands the cast's guests for a preset to the engine being prepared (ambient::castApply); none for -1.
     * @param[in] soundIndex  the preset that begins to play, or -1
     */
    void pushCast( int soundIndex );
    /** @brief Brings the Auto foreground for the sound preset playing now (the switch was just turned on). */
    void nearAutoNow() { applyNearAuto( m_soundIndex ); }
    /**
     * @brief Writes the fore_auto switch through the host.
     * @param[in] on  the switch
     */
    void setNearAuto( bool on ) { setParam( ambient::ParamIdE::FORE_AUTO, on ? 1.0f : 0.0f ); }
    /**
     * @brief The recordings, tables and rooms the preset names that are not on this disk; their places are empty.
     * @return file names, none when everything is there
     */
    const juce::StringArray &missingFiles() const { return m_missingFiles; }
    /**
     * @brief Loads one recording as the near layer's clip, into the engine being prepared.
     * @param[in] file  any format JUCE reads
     * @return false if the file could not be read
     */
    bool loadNearClipFile( const juce::File &file );
    /**
     * @brief a pool: every event plays one of its recordings, at random
     * @param[in] dir  a folder of recordings; up to NearPoolMax of them are taken, spread over the folder
     * @return false if not one of them could be read
     */
    bool loadNearClipFolder( const juce::File &dir );
    /** @brief Takes the near layer's clip or pool away. */
    void clearNearClip();
    /** @return the clip's name, or "folder (count)" for a pool, or empty */
    juce::String nearClipName() const
    {
        if ( m_nearClipFile.existsAsFile() ) return m_nearClipFile.getFileNameWithoutExtension();
        if ( m_nearClipFile.isDirectory() )
            return m_nearClipFile.getFileName() + " (" + juce::String( m_nearClipCount ) + ")";
        return {};
    }
    static constexpr int NearPoolMax = 48;   ///< recordings a pool holds at most (loadNearClipFolder)
    /** @return the Z-plane layer preset loaded, or -1 when the sound preset brought its own */
    int zPresetIndex() const { return m_zIndex; }
    /** @return the Strike layer preset loaded, or -1 when the sound preset brought its own */
    int strikePresetIndex() const { return m_strikeIndex; }
    /** @return the near preset loaded, or -1 for none */
    int nearPresetIndex() const { return m_nearIndex; }
    /**
     * @name Session recall
     * Session recall (standalone). JUCE writes the whole state into its settings file when the
     * window is closed and reads it back on the next start -- but only then, so a crash, a kill
     * or a power cut loses the evening. The timer here writes it whenever it has actually
     * changed, and the switch turns the whole thing off and forgets what was stored.
     * @{ */
    /**
     * @brief The switch: on starts the timer and writes the session now, off stops it and drops the stored state.
     * @param[in] on  the switch; kept in the standalone's settings file
     */
    void setSessionRecall( bool on );
    /** @return whether the session is being recalled */
    bool sessionRecall() const { return m_sessionRecall; }
    /**
     * @brief Whether there is a settings file to recall a session from.
     * @return false in a plugin: there the host owns the state
     */
    static bool sessionRecallAvailable();
    /**
     * @brief The standalone's Ableton Link, as the settings menu says it: off, alone, or how many apps are with it.
     * @return the Link's state as text
     */
    juce::String linkStatus() const;
    /**
     * @brief Message thread, 30 times a second: joins or leaves the Link session as the settings say (the standalone).
     * @pre called on the message thread
     */
    void linkTick();
    /**
     * @brief The score cues, as the settings menu says it: off, or where they go and how many have gone.
     * @return the cues' state as text
     */
    juce::String cueStatus() const { return m_cues != nullptr ? m_cues->status() : juce::String( "off" ); }
    /**
     * @brief The family jam, as the settings menu says it (Jam.h): off, leading, or whom it follows.
     * @return the jam's state as text
     */
    juce::String jamStatus() const { return m_jam.status(); }
    /**
     * @brief What plays now, for the score cues (02.10.2026; Settings > Score cues; ScoreCues.h asks thirty times a
     *        second).
     *
     * An ambient piece has no blocks and no drops, so Noctuary says what it has: its clock's bar line while the clock
     * runs (`/noct/bar i`), the key its conductor plays in (`/noct/key s`, "A JI Minor": the root and the tuning), a new
     * scene when a preset or a journey's step arrives (`/noct/scene s f`: its name and an energy), and since 25.12.2026
     * every note and every layer that sounds (`/noct/note`, `/noct/layer`) -- of both engines while one crosses into the
     * other. KaleidoscopeEnhanced reads them (its CueReceiver.h).
     * @param[out] now  receives it
     * @pre called on the message thread
     */
    void fillScore( frame::ScoreCues::Now &now );
    /** @brief Writes the state into the standalone's settings file if it has changed since the last write. */
    void saveSession();
    /** @} */

    /** @return the sound preset loaded, or -1 when a state named one the library no longer has */
    int soundPresetIndex() const { return m_soundIndex; }
    /**
     * @brief The loudest sample of the main output since the last call, for the mixer's meter (24.12.2026, after a
     *        submitted patch).
     * @param[in] ch  0 left, 1 right
     * @return the peak, linear; 0 when nothing sounded
     */
    float takeOutputPeak( int ch )
    {
        return ch >= 0 && ch < 2 ? m_outPeak[static_cast<size_t>( ch )].exchange( 0.0f, std::memory_order_relaxed )
                                 : 0.0f;
    }
    /** @return the Cosmos preset loaded, or -1 when the program brought its own Cosmos layer */
    int cosmosPresetIndex() const { return m_cosmosIndex; }

    /**
     * @name Morph slots and travelling preset changes
     * Morph slots A (0) and B (1).
     * Choosing a preset while another one is playing: instead of the cut, the instrument travels.
     * The state now becomes slot A, the chosen preset slot B, and the morph position glides from
     * 0 to 1 over `seconds`; when it arrives, the preset's own values are written into the
     * parameters and the morph switches itself off, so what is left is the preset and not a
     * blend. Off, or with the browser's switch off, a preset still lands the moment it is chosen.
     * @{ */
    /**
     * @brief The browser's and the journeys' way to a preset: a cut, or a crossfade of two engines
     *        (see the body and beginTransition).
     * @param[in] index     preset index; out of range does nothing
     * @param[in] viaMorph  true asks for the transition; false, or the browser's switch off, is a cut
     */
    void selectPreset( int index, bool viaMorph );
    /** @return the browser's switch: whether a chosen preset travels */
    bool morphOnSelect() const { return m_morphOnSelect; }
    /**
     * @brief The browser's switch: whether a chosen preset travels.
     * @param[in] on  the switch
     */
    void setMorphOnSelect( bool on ) { m_morphOnSelect = on; }
    /** @return how long a transition takes, in seconds */
    float morphSelectSeconds() const { return m_morphSelectSeconds.load( std::memory_order_relaxed ); }
    /**
     * @brief How long a transition takes; a journey sets it per step.
     * @param[in] s  seconds, clamped to 0.5 .. 600
     */
    void setMorphSelectSeconds( float s ) { m_morphSelectSeconds = juce::jlimit( 0.5f, 600.0f, s ); }
    /** @} */

    /**
     * @name Journeys
     * Journeys (13.09.2026): presets in a row, each held for a while drawn from its range, each
     * crossfaded into the next over a drawn fade, round and round if asked to -- an evening that
     * plays itself. A journey names presets, not indices, and skips a name the library no longer
     * has. The player advances on the preset pump; the editor asks for the status.
     * @{ */
    /**
     * @brief Loads a journey file and starts it.
     * @param[in] file  a .journey file; its name is the journey's when the file names none
     * @return false if the file does not parse
     */
    bool startJourney( const juce::File &file );
    /**
     * @brief Starts a journey: lets Morph, the map and a route go, seeds the player from the clock
     *        and begins the first step now.
     * @param[in] j  the journey; one with no steps does nothing
     * @return false if the journey has no steps
     */
    bool startJourney( const ambient::Journey &j );
    /** @brief Stops the player; the preset playing stays. */
    void stopJourney();
    /** @return whether a journey is running */
    bool journeyRunning() const { return m_journeyPlayer.running(); }
    /** @return "\<name\>  3/12  4:12" while one runs, else empty */
    juce::String journeyStatus() const;
    /** @return the journey being edited or played */
    const ambient::Journey &journey() const { return m_journey; }
    /**
     * @brief The journey being written anew (15.10.2026: the timeline's edits, "Edit a copy").
     * @param[in] j  the journey
     */
    void setJourney( const ambient::Journey &j ) { m_journey = j; }
    /** @return the player: the journey under way, its step, the time left in it (the timeline draws it) */
    const ambient::JourneyPlayer &journeyPlayer() const { return m_journeyPlayer; }
    /**
     * @brief Goes to step @p step of the journey under way (the timeline's click); nothing when none runs.
     * @param[in] step  the step
     */
    void skipJourneyTo( int step );
    /**
     * @brief the sound preset playing, appended
     * @param[in] dwellLo  shortest hold in seconds
     * @param[in] dwellHi  longest hold in seconds
     * @param[in] fadeLo   shortest crossfade into the next step, in seconds
     * @param[in] fadeHi   longest crossfade, in seconds
     */
    void journeyAddCurrent( double dwellLo, double dwellHi, double fadeLo, double fadeHi );
    /** @brief Empties the journey being edited. */
    void journeyClear() { m_journey = ambient::Journey(); }
    /**
     * @brief Writes the journey being edited; its name is the file's when it has none.
     * @param[in] file  the .journey file to write; its folder is created
     * @return false if the journey is empty or could not be written
     */
    bool saveJourney( const juce::File &file );
    /** @return Documents/Noctuary/Journeys, made if need be */
    static juce::File userJourneyFolder();
    /** @return the templates beside the library and the user's own */
    static juce::Array<juce::File> journeyFiles();
    /** @brief message thread, from the pump */
    void journeyTick();
    /** @} */
    /**
     * @name The transition in flight
     * Which preset the instrument is travelling towards, -1 when it is not, and how far it has
     * come (0..1) -- the browser draws both.
     * What the map draws as the travelling line: where the sound is coming from, where it is
     * going, and how far it has come. A change counts as travelling from the moment it is asked
     * for -- the incoming engine may be published a block before the audio thread takes it up,
     * and a line that appeared one frame late would look like a dropped click.
     * @{ */
    /** @return whether a change has been published or a crossfade is running */
    bool transitionInFlight() const
    {
        return m_swapTo.load( std::memory_order_acquire ) >= 0 || m_fading.load( std::memory_order_acquire ) >= 0;
    }
    /** @return the preset the instrument is travelling towards, -1 when it is not */
    int morphingTo() const { return transitionInFlight() ? m_soundIndex : -1; }
    /** @return the preset it is coming from, -1 when it is not travelling */
    int morphingFrom() const { return transitionInFlight() ? m_fadingFrom : -1; }
    /** @return how far the crossfade has come, 0..1; 1 when nothing is in flight */
    float morphProgress() const { return transitionInFlight() ? m_stepFade.position() : 1.0f; }
    /** @} */
    /**
     * @brief Fills a Morph slot with a preset's values over the knobs as they stand.
     * @param[in] slot         0 (A) or 1 (B)
     * @param[in] presetIndex  preset index; out of range does nothing
     */
    void setMorphSlotFromPreset( int slot, int presetIndex );
    /**
     * @brief Fills a Morph slot with the knobs as they stand, named "(captured)".
     * @param[in] slot  0 (A) or 1 (B)
     */
    void setMorphSlotFromCurrent( int slot );
    /**
     * @brief The name the Morph box shows for a slot.
     *
     * An empty name is a slot nobody chose, which plays as the knobs stand (Engine::morphSlotSet).
     * It used to read "Init", and that was true: the slot held the defaults, which is the fault.
     * @param[in] slot  0 (A) or 1 (B)
     * @return the preset's name, "(captured)", or "as played" for a slot nobody chose
     */
    juce::String morphSlotName( int slot ) const
    {
        return m_slotName[slot & 1].isEmpty() ? juce::String( "as played" ) : m_slotName[slot & 1];
    }

    /**
     * @name OSC input and gesture layer (see ambient/Osc.h for the namespace).
     * @{ */
    /** @return the gesture layer: OSC inputs mapped onto parameters */
    ambient::GestureLayer &gestures() { return m_gestures; }
    /** @return whether the OSC server is listening */
    bool oscRunning() const { return m_osc.running(); }
    /** @return the UDP port it listens on (9000) */
    int oscPort() const { return m_osc.port(); }
    /** @return the server's last error, e.g. the port taken by another instance */
    juce::String oscError() const { return m_osc.lastError(); }
    /** @return how many OSC messages have arrived */
    juce::uint64 oscMessages() const { return m_osc.messagesReceived(); }
    /**
     * @brief Replaces the gesture mappings from their text form (kept in the state).
     * @param[in] text  the mappings, one per line, as gestureMappings() writes them
     * @return false if the text does not parse; nothing changes then
     */
    bool setGestureMappings( const juce::String &text );
    /** @return the gesture mappings in their text form */
    juce::String gestureMappings() const;
    /** @} */

    /**
     * @name Recording the output: a 32-bit float WAV or a 24-bit FLAC, by the file's ending (message thread).
     * @{ */
    /**
     * @brief Starts writing the output; a recording already running is stopped first.
     * @param[in] file  the file to write (replaced)
     * @return false if the file or the writer could not be opened
     */
    bool startRecording( const juce::File &file );
    /** @brief Stops the recording and closes the file. */
    void stopRecording();
    /** @return whether the output is being written */
    bool isRecording() const { return m_desk->tape().recording(); }
    /** @return the length of the recording so far, in seconds */
    double recordedSeconds() const { return m_desk->tape().recordedSeconds(); }
    /** @} */
    /** @brief The listener's desk (NightDesk.h). @return the desk; there for the processor's life */
    frame::NightDesk &desk() { return *m_desk; }
    /** @brief How long until the last step of the journey under way is over. @return seconds; negative without one */
    double nightLeft() const;

    /**
     * @name MIDI learn: arm a parameter, the next controller message binds to it.
     * @{ */
    /**
     * @brief Arms a parameter; the next controller message binds to it.
     * @param[in] id  the parameter
     */
    void armMidiLearn( ambient::ParamIdE id ) { m_learnTarget.store( static_cast<int>( id ) ); }
    /**
     * @brief Unbinds a parameter from its controller and disarms it if it was armed.
     * @param[in] id  the parameter
     */
    void clearMidiLearn( ambient::ParamIdE id );
    /**
     * @param[in] id  the parameter
     * @return the controller bound to it, -1 if unmapped
     */
    int midiCcFor( ambient::ParamIdE id ) const;
    /** @return the parameter armed for learning, -1 for none */
    int learnTarget() const { return m_learnTarget.load(); }
    /** @} */
    /** @return the name of the loaded Scala scale, or empty */
    juce::String userScaleName() const { return m_userScaleName; }

    /**
     * @name Set timeline: record every parameter change and note with its time, play a set back.
     * @{ */
    /** @brief Starts recording: reserves the room, writes the starting state at t = 0. */
    void startSetRecording();
    /**
     * @brief Stops recording, waits for the audio thread to leave the timeline, and writes it.
     * @param[in] saveTo  the file to write; an empty File only stops
     * @return false if the file could not be written
     */
    bool stopSetRecording( const juce::File &saveTo );
    /** @return whether a set is being recorded */
    bool isRecordingSet() const { return m_setRecording.load(); }
    /**
     * @brief Loads a set file and plays it from the start; recording stops.
     * @param[in] file  a file written by stopSetRecording
     * @return false if the file does not load
     */
    bool playSetFile( const juce::File &file );
    /** @brief Stops playback where it is. */
    void stopSetPlayback() { m_setPlaying.store( false ); }
    /** @return whether a set is being played */
    bool isPlayingSet() const { return m_setPlaying.load(); }
    /** @return the position in the set being recorded or played, in seconds */
    double setTime() const { return m_setTime.load(); }
    /** @} */
    /**
     * @name Route over the map (text form, see ambient/Route.h), kept in the plugin state.
     * @{ */
    /**
     * @brief Hands a route to the engine and keeps its text for the state.
     * @param[in] text  the route in its text form
     * @return false if the engine does not accept the text; nothing changes then
     */
    bool setRouteText( const juce::String &text )
    {
        if ( !live().setRouteText( text.toRawUTF8() ) ) return false;
        m_routeText = text;
        return true;
    }
    /** @return the route in its text form, or empty */
    juce::String routeText() const { return m_routeText; }
    /** @brief Takes the route away, in the engine and in the state. */
    void clearRoute()
    {
        live().clearRoute();
        m_routeText.clear();
    }
    /**
     * @brief Appends a waypoint to the engine's route and reads the route's text back.
     * @param[in] w  the waypoint
     * @return false if the engine refused it (the route is full)
     */
    bool addRoutePoint( const ambient::Waypoint &w )
    {
        if ( !live().addRoutePoint( w ) ) return false;
        char buf[4096];
        live().writeRoute( buf, sizeof( buf ) );
        m_routeText = buf;
        return true;
    }
    /** @} */
    /**
     * @name Favourite presets
     * Favourite presets (the browser's stars). By name, in a file of the player's own
     * (Documents\\Noctuary\\favourites.txt, one name a line), so they survive a library that is
     * generated again under the same names and are the same in the standalone and in every DAW.
     * The plugin state used to carry them by index, and the 2.0 library renumbered every index.
     * juce::BigInteger grows on demand, so the library's size is not a limit here.
     * @{ */
    /**
     * @param[in] preset  preset index
     * @return whether it is starred
     */
    bool isFavourite( int preset ) const { return preset >= 0 && m_favourites[preset]; }
    /**
     * @brief Stars or unstars a preset and writes the file.
     * @param[in] preset  preset index; out of range does nothing
     * @param[in] on      starred or not
     */
    void setFavourite( int preset, bool on );
    /** @return how many installed presets are starred */
    int favouriteCount() const { return m_favourites.countNumberOfSetBits(); }
    /**
     * @brief The browser's "favourites first": the starred presets at the top of the list, whatever the
     *        sort. Remembered in the same file.
     * @return the switch
     */
    bool favouritesFirst() const { return m_favouritesFirst; }
    /**
     * @brief Sets "favourites first" and writes the file.
     * @param[in] on  the switch
     */
    void setFavouritesFirst( bool on )
    {
        m_favouritesFirst = on;
        saveFavourites();
    }
    /** @} */

    /**
     * @name The near bank's taste (20.11.2026, plan C2)
     * "Like" and "never again" for near presets, beside the near preset box. By name, in the player's own file beside
     * the favourites (Documents\\Noctuary\\near_taste.txt, `like <name>` / `never <name>`, see ambient::NearTasteLists),
     * read when the instrument starts and written only when a verdict changes. Auto (ambient::nearAutoPick) never
     * draws a "never again" preset and draws a liked one ambient::NearLikedFactor times as often.
     * @{ */
    /**
     * @param[in] nearIndex  a near preset of the bank
     * @return the player's verdict on it
     */
    ambient::NearTasteE nearTasteOf( int nearIndex ) const { return ambient::nearTaste( nearIndex ); }
    /**
     * @brief Gives a near preset a verdict (NONE takes it back) and writes the file. A "never again" for the near
     *        preset Auto is playing draws Auto again at once, for the sound preset that is playing; one chosen by
     *        hand (Auto off) plays on.
     * @param[in] nearIndex  a near preset of the bank (1 ..; Near Off has no verdict)
     * @param[in] verdict    the verdict
     */
    void setNearTaste( int nearIndex, ambient::NearTasteE verdict );
    /** @return Documents/Noctuary/near_taste.txt, its folder made if need be */
    static juce::File nearTasteFile();
    /** @} */

    /**
     * @name Never again (20.11.2026, plan C2: the counterpart to the favourites)
     * A sound preset the player never wants to hear again: marked in the browser beside its star, kept by name in a
     * plain text file beside the favourites (Documents\\Noctuary\\never_again.txt, one name a line, see
     * ambient::readNameList; AMBIENT_NEVER_AGAIN_FILE names another file for tests and screenshots). Read the first
     * time it is asked for, never written when the instrument loads, written whole (beside it, then renamed) when a
     * mark changes. The night director never takes such a preset, and every journey passes over its steps (the one
     * before crossfades into the one after; marked while a journey runs, from its next step on; a journey whose every
     * step is marked plays as written). The browser, its search and the map still show them -- dimmed.
     * @{ */
    /**
     * @param[in] preset  preset index
     * @return whether the player never wants it again
     */
    bool isNeverAgain( int preset ) const;
    /**
     * @brief Marks or unmarks a preset as never again, writes the file and tells the journey under way.
     * @param[in] preset  preset index; out of range does nothing
     * @param[in] on      marked or not
     */
    void setNeverAgain( int preset, bool on );
    /** @return how many installed presets are marked */
    int neverAgainCount() const;
    /** @return the file's names, in its order (names the library lacks kept) */
    const std::vector<std::string> &neverAgainNames() const;
    /** @return the file: AMBIENT_NEVER_AGAIN_FILE, or Documents/Noctuary/never_again.txt */
    static juce::File neverAgainFile();
    /** @} */

    /**
     * @name The night director (20.11.2026, plan D3)
     * A whole night as a journey with a form (ambient::composeNight): falling asleep, a deep middle in waves of about
     * ninety minutes, a morning. It becomes the journey being written (the timeline shows it; the disk saves it);
     * nothing starts by itself.
     * @{ */
    /**
     * @brief Composes a night from the presets this library has, none of the never-again ones, and makes it the
     *        journey being written.
     * @param[in] hours       how long, 1 .. 14
     * @param[in] choice      the presets drawn from (ambient::nightChoiceName)
     * @param[in] seed        the dice
     * @param[in] favourites  whether the favourites are preferred
     * @param[in] name        the journey's name
     * @param[in] of          the presets it may take, by index (the browser's list, 25.12.2026); nullptr: any
     * @return the night and how it came about (its journey empty when nothing could be chosen)
     */
    ambient::NightPlan makeNight( double hours, int choice, uint64_t seed, bool favourites, const std::string &name,
                                  const std::vector<int> *of = nullptr );
    /** @} */

    /**
     * @name What of the library is on this computer (25.12.2026)
     * The setup's first choice is a starter library of 2 GB, so most presets name recordings that are not here. Those
     * are dimmed in the browser and can be hidden, the night director and the journeys pass over them, and one chosen
     * all the same says what is missing (LibraryFiles.h). Looked up once per process, on a thread of its own; until it
     * is, everything counts as here.
     * @{ */
    /** @return which presets have all their files */
    ambient::LibraryCheck &library() const { return *m_library; }
    /** @return "Bell Garden: 2 of its 5 files are not on this computer: ...", or the player's own files a session names
     *          and the disk does not have; "" when everything is there */
    juce::String missingHere() const;
    /** @return whether the browser lists only presets that have all their files */
    bool onlyPlayable() const { return m_onlyPlayable; }
    /** @brief Sets onlyPlayable() and keeps it with the player's settings. @param[in] on  the choice */
    void setOnlyPlayable( bool on );
    /** @} */

    /**
     * @brief Bumped whenever any parameter changes, from wherever.
     *
     * A display that draws nothing but
     * parameters -- the filter response, an envelope, the vector square -- has no business
     * repainting fifteen times a second while the panel stands still, and asks this instead.
     * @return a counter that only ever grows; compare with the last value seen
     */
    uint32_t paramGeneration() const { return m_paramGen.load( std::memory_order_relaxed ); }

    juce::AudioProcessorValueTreeState
        m_apvts;   ///< the host's parameters: one per entry of ambient::paramTable(), by key
    /**
     * @brief The instrument that is sounding.
     *
     * There are two of them (see selectPreset): a preset change
     * that is meant to be heard as a transition lets the old one keep playing while the new one
     * fades in, and the two swap roles when it has arrived. Everything that means "the synth"
     * -- parameters, notes, the editor's displays -- means the live one.
     * @return the live engine
     */
    ambient::Engine &engine() { return live(); }

    /**
     * @brief The name a host lists a parameter by (18.12.2026, after a submitted patch).
     *
     * The table's names are the panel's labels, read under a section title: "Level" four times (one per source),
     * "Depth" twenty-two times. A host shows the name alone, so a name that more than one parameter has gets its
     * section in front ("S2 Level", "Filter Depth"); a name that is still not unique after that ("Strike Decay" of
     * the Strike section against Near Events' own "Strike Decay") gets its section too, and anything left over its
     * key in brackets. Only the shown name changes: presets, projects and automation find a parameter by its key.
     * @param[in] d  the parameter
     * @return the name, unique over the whole table
     */
    static juce::String hostName( const ambient::ParamDesc &d );

private:
    /**
     * @brief One host parameter per entry of ambient::paramTable(): Float (with a value text that
     *        shows more digits below one), Int, Bool or Choice, each under its key and hostName().
     * @return the layout the parameter tree is built from, once, in the constructor
     */
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    /**
     * @brief One listener on every parameter; counting is all it does, so it costs nothing on the audio
     *        thread when a host automates something.
     */
    struct ParamWatch : juce::AudioProcessorParameter::Listener
    {
        /**
         * @brief Binds the counter.
         * @param[in,out] g  the counter to bump (the processor's m_paramGen)
         */
        explicit ParamWatch( std::atomic<uint32_t> &g ) : m_gen( g ) {}
        /** @brief Bumps the counter; the value itself is not looked at. */
        void parameterValueChanged( int, float ) override { m_gen.fetch_add( 1, std::memory_order_relaxed ); }
        /** @brief Nothing: a gesture's start and end are not a change. */
        void parameterGestureChanged( int, bool ) override {}
        std::atomic<uint32_t> &m_gen;   ///< the counter, read by paramGeneration()
    };
    std::atomic<uint32_t> m_paramGen{ 0 };              ///< the generation paramGeneration() reports
    ParamWatch            m_paramWatch{ m_paramGen };   ///< registered on every parameter in the constructor

    /**
     * @brief Two engines, but only the one that is playing exists most of the time.
     *
     * A prepared engine is
     * about 110 MB -- delay lines, two convolution rooms, the cloud, the reverbs -- and keeping a
     * second one standing doubled what an instance costs for the seconds a transition lasts. The
     * incoming one is built when a change is asked for (message thread, where allocating is
     * allowed) and released once the crossfade has ended and nothing else is waiting.
     */
    std::unique_ptr<ambient::Engine> m_engines[2];
    double                           m_lastSampleRate =
        ambient::DefaultSampleRate;   ///< what prepareToPlay last saw; an engine built later is prepared at this rate
    int              m_lastBlockSize = 512;   ///< and this block size
    ambient::NoteTap m_noteTap;   ///< MIDI out (02.10.2026): what both engines' conductors played in this block
    // The planes as outputs of their own (02.10.2026): a stereo bus each for near, far, cosmos and room besides the main
    // output, off until the host switches one on; then the instrument's engine writes them (Engine::setStemBuffers).
    // The planes of the preset that plays: during a preset's crossfade the one leaving is in the main output only.
    juce::AudioBuffer<float> m_planeBuf;   ///< 2 x NumStems channels, a block long (prepareToPlay)
    std::array<float *, 2 * ambient::Engine::NumStems> m_planePtr{};   ///< near L/R, far L/R, cosmos L/R, room L/R
    bool m_planesOn = false;   ///< audio thread: the engine writes the planes now
    /**
     * @brief The buses: the main output, then one stereo output per plane, those off by default.
     * @return the buses
     */
    static BusesProperties busLayout();
    /**
     * @param[in] i  0 or 1
     * @return the engine at that index, which must exist
     */
    ambient::Engine &engineAt( int i ) { return *m_engines[i]; }
    /**
     * @brief message thread: build and prepare it if it is gone
     * @param[in] i  0 or 1
     * @return the engine at that index, built and prepared if it was not there
     */
    ambient::Engine &ensureEngine( int i );
    /**
     * @brief the scale, wavetable, clips and room the player loaded
     * @param[in,out] e  the engine that has just been built, to receive them from the live one
     */
    void carryUserData( ambient::Engine &e );
    /** @brief message thread: give back the one nothing is using */
    void releaseIdleEngine();
    /**
     * @brief Which of the two is the instrument right now.
     *
     * Read by both threads and written only by the
     * audio thread, at a block boundary (see the swap in processBlock): the message thread
     * prepares the other engine in full and then asks for the change, so no engine is ever
     * written by one thread while the other renders it.
     */
    std::atomic<int> m_live{ 0 };
    /** @return the live engine */
    ambient::Engine &live() { return *m_engines[m_live.load( std::memory_order_relaxed )]; }
    /**
     * @brief Where the message thread's engine writes go while a transition is being prepared: the
     *        incoming engine, which nothing renders yet.
     *
     * Null the rest of the time, when they mean the
     * instrument itself. Message thread only.
     */
    ambient::Engine *m_prepareTarget = nullptr;
    /** @return the engine a file or a matrix should land in: the incoming one while preparing, else the live one */
    ambient::Engine &target() { return m_prepareTarget != nullptr ? *m_prepareTarget : live(); }
    /**
     * @brief The engine the audio thread pushes the parameter tree into, or -1 for "whichever is live".
     *
     * While a transition is being prepared it is the incoming one, so that the preset now being
     * written into the tree does not also land on the engine that is still playing the old sound.
     */
    std::atomic<int> m_paramTarget{ -1 };
    /**
     * @brief Published when the incoming engine is ready; the audio thread makes it live and starts the
     *        crossfade at the next block. -1 = nothing waiting.
     */
    std::atomic<int> m_swapTo{ -1 };
    /**
     * @brief Asks the audio thread to let go of the engine that is fading out, so the message thread may
     *        prepare it for the next change. A transition interrupted this way ends where it stands.
     */
    std::atomic<bool> m_endFade{ false };
    /** @brief The map was switched off: the message thread writes the blend it left into the parameters. */
    std::atomic<bool> m_mapExit{ false };
    /**
     * @brief Until when an exit is one a journey caused, whose blend must not be written over the journey's
     *        first preset (hi-res milliseconds; message thread only). See startJourney.
     */
    double m_mapExitDiscardUntil = 0.0;
    int    m_routeMirrorLeft = 0;   ///< samples until the route's cursor is told to the host again
    int    m_pendingPreset = -1;    ///< a change waiting for the audio thread to free an engine
    int    m_journeyKeyFrom = -1;   ///< a journey's step: the key it comes from (ambient::journeyKey), -1 none
    /**
     * @brief message thread: prepare the incoming engine and publish it
     * @param[in] index  the preset to build on the other engine
     */
    void beginTransition( int index );
    /**
     * @brief A change asked for while both engines were busy is served from here, a few milliseconds
     *        later.
     *
     * A timer rather than a wait: the message thread must not block on the audio thread,
     * and with no audio device running it would never be let go.
     * It also carries out the preset changes OSC asks for: those write the whole parameter tree
     * and read files, which is not work for the audio thread.
     */
    struct PresetPump : juce::Timer
    {
        /**
         * @brief Binds the processor.
         * @param[in,out] p  the processor whose requests the pump serves
         */
        explicit PresetPump( NoctuaryProcessor &p ) : m_proc( p ) {}
        /** @brief 30 times a second: the OSC preset requests, a pending transition, the journey's step. */
        void timerCallback() override
        {
            m_proc.servePanic();
            m_proc.servePresetRequests();
            m_proc.servePendingPreset();
            m_proc.journeyTick();
            m_proc.linkTick();
        }
        NoctuaryProcessor &m_proc;   ///< the processor
    };
    PresetPump             m_presetPump{ *this };   ///< runs for the life of the instrument
    frame::LinkClock       m_link;     ///< Ableton Link in the standalone (02.10.2026; Settings > Ableton Link)
    frame::JamBus          m_jam{ "Noctuary" };   ///< the family jam's bus (Settings > Family jam; Jam.h)
    int                    m_jamLeadKey = -1;     ///< audio thread: the key the leader sent last (root * 16 + tuning)
    juce::String           m_jamLogged;           ///< the last line written to FAMILY_JAM_LOG
    std::unique_ptr<frame::ScoreCues> m_cues;     ///< the score cues for a visualiser (ScoreCues.h)
    bool                   m_scoreOn = false;     ///< it listens: an engine built from now on is listened to as well
    ambient::Journey       m_journey;             ///< the journey being edited or played
    ambient::JourneyPlayer m_journeyPlayer;       ///< its clock and step counter
    double                 m_journeyLastTick = 0.0;   ///< seconds (the hi-res counter) at the last tick
    std::atomic<double>    m_journeyStay{ 0.0 };      ///< JourneyPlayer::stay() at the last tick, for the live engine
    ambient::EventQueue    m_presetEvents;            ///< OSC preset changes, waiting for the message thread
public:
    void servePendingPreset();    ///< message thread; does nothing until an engine is free
    void servePresetRequests();   ///< message thread; the preset changes OSC asked for
private:
    /**
     * @brief A transition in flight: the engine on its way out, and how far the crossfade has come.
     *
     * -1 when nothing is fading. Equal-power, so the sum never dips in the middle. Written on the
     * audio thread and read by the map, which draws the crossing, so both are atomic.
     */
    std::atomic<int>   m_fading{ -1 };
    /**
     * @brief The crossfade's clock, its gains and what the two presets do meanwhile (Handover.h). Begun on the message
     *        thread while nothing fades (beginTransition), the audio thread's while m_fading is set.
     */
    ambient::StepFade m_stepFade;
    /**
     * @name The panic's handshake
     * m_halt goes None -> Asked (panic(), any thread) -> Held (the audio thread, after the block that fades out: from
     * here it touches no engine) -> Purged (the message thread, after it emptied them) -> None (the audio thread,
     * when a resume was asked for). The engines belong to the message thread exactly while it reads Held.
     * @{ */
    static constexpr int HaltNone = 0;             ///< playing
    static constexpr int HaltAsked = 1;            ///< a panic asked for: the next block fades out
    static constexpr int HaltHeld = 2;             ///< silent; the engines wait to be emptied
    static constexpr int HaltPurged = 3;           ///< silent and empty: a resume wakes it
    std::atomic<int>     m_halt{ HaltNone };       ///< where the handshake stands
    std::atomic<bool>    m_resumeAsked{ false };   ///< resume() was asked for (or a note played into the silence)
    float                m_haltGain = 1.0f;        ///< audio thread: the output's gain at the last block's end
    /**
     * @brief A block as the instrument plays it (what processBlock was before the panic stood in front of it).
     * @param[in,out] buffer  the output buses
     * @param[in,out] midi    notes, expression, MPE, clock and controllers; cleared on return
     */
    void renderBlock( juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi );
    /** @} */
    /** @var std::atomic\<unsigned\> m_srcMute
     *  @brief The sources' mixer: the muted sources as bits (setSourceMute); m_srcSolo the soloed ones. */
    std::atomic<unsigned> m_srcMute{ 0u }, m_srcSolo{ 0u };   ///< m_srcSolo: the soloed sources as bits
    /**
     * @brief Which preset the leaving engine is playing, so the map can draw the line from there.
     *
     * The
     * program number is the arriving one from the moment the change is made -- the name, the
     * parameters and the ring all move at once -- so the departure has to be remembered here.
     */
    int m_fadingFrom = -1;
    /**
     * @brief The volume across a fade (audio thread only): the leaving engine's own level at the change,
     *        and the parameter at the change, so the player's turn reaches it as a difference.
     */
    float m_fadeGainFrom = 0.0f, m_fadeGainBase = 0.0f;
    /** @var float NoctuaryProcessor::m_fadeGainBase
     *  @brief the master gain parameter as the arriving preset left it; what the player turns is measured from here */
public:
    /**
     * @brief The engine on its way out while a transition fades, else null. For the checks; the audio
     *        thread owns it for exactly as long as this returns it.
     * @return the fading engine, or null
     */
    const ambient::Engine *leavingEngine() const
    {
        const int f = m_fading.load( std::memory_order_acquire );
        return f >= 0 ? m_engines[f].get() : nullptr;
    }

private:
    std::array<std::atomic<float>, 2> m_outPeak{};   ///< the main output's peaks since takeOutputPeak(); audio writes
    /**
     * @brief The notes held right now, from MIDI, OSC and the set timeline alike.
     *
     * They are handed to the
     * incoming engine of a transition: a chord held through a preset change stays held.
     */
    std::array<std::atomic<float>, 128> m_heldVel{};   ///< audio writes, beginTransition reads
    /**
     * @brief A note to the live engine, remembered in m_heldVel.
     * @param[in] note  MIDI note 0 .. 127; anything else is ignored
     * @param[in] vel   velocity 0 .. 1; remembered as at least 1/127 so a held note is never mistaken for none
     */
    void noteOn( int note, float vel );
    /**
     * @brief A note off to the live engine, forgotten in m_heldVel.
     * @param[in] note  MIDI note 0 .. 127; anything else is ignored
     */
    void noteOff( int note );
    /** @brief Every note off, in m_heldVel and in the live engine. */
    void allNotesOff();
    double m_sampleRate = ambient::
        DefaultSampleRate;   ///< from prepareToPlay; the fade cannot trust getSampleRate() before the host sets it
    juce::AudioBuffer<float> m_fadeBuf;   ///< the leaving engine renders into this while a crossfade runs
    /**
     * @brief Output muted at the device: set by AMBIENT_MUTE=1, and implied by AMBIENT_MANUAL (the
     *        export plays a chord for its pictures; nobody asked to hear it). Read once, at start.
     */
    const bool m_muteOutput = juce::SystemStats::getEnvironmentVariable( "AMBIENT_MUTE", "" ).isNotEmpty() ||
                              juce::SystemStats::getEnvironmentVariable( "AMBIENT_MANUAL", "" ).isNotEmpty() ||
                              juce::SystemStats::getEnvironmentVariable( "AMBIENT_SHOT", "" ).isNotEmpty();
    std::array<std::atomic<float> *, ambient::NumParams>
                             m_raw{};     ///< the tree's raw values, one per parameter, for the audio thread
    juce::AudioBuffer<float> m_scratch;   ///< the live engine renders into this; the host's buffer is filled from it
    /** @brief The loaded Scala file's text, kept for the state and for a new engine (carryUserData). */
    juce::String m_scalaText, m_userScaleName;   ///< the name the tuning box shows for the loaded scale (in the state)
    juce::StringArray m_missingFiles;    ///< what the preset names and the disk does not have (missingFiles())
    ambient::StepAuto m_stepAuto;        ///< Near Auto through a journey, and the player's own setting after it
    int               m_stepNear = -1;   ///< the near preset the step being applied names, or -1
    /** @brief The recording behind each source slot; the paths travel in the state and the files are read again on load. */
    juce::File m_textureFile[ambient::Slots], m_wavetableFile, m_impulseFile,
        m_impulseBFile;                           ///< room B's file, empty when there is none
    juce::File m_slotTableFile[ambient::Slots];   ///< each source's own wavetable's file, empty when it has none
    /** @var juce::File NoctuaryProcessor::m_wavetableFile
     *  @brief the shared user wavetable's file, empty when there is none */
    /** @var juce::File NoctuaryProcessor::m_impulseFile
     *  @brief room A's file, empty when the room is generated */
    /** @brief Level matching is on (setLevelMatch); in the state. */
    bool m_levelMatch = false, m_compact = false;   ///< the compact layout (layout mode 1); in the state
    /** @brief What the browser last set for a travelling preset change. */
    bool               m_morphOnSelect = true;
    std::atomic<float> m_morphSelectSeconds{ 20.0f };   ///< editor writes, audio reads
    /** @brief Draws a new Seed for the preset just applied, if the player wants one (setNewSeed). */
    void              drawSeed();
    std::atomic<bool> m_newSeed{ false };   ///< every preset gets a new seed (setNewSeed); in the settings
    int                m_layoutMode = 0;                ///< 0 normal, 1 compact, 2 expanded, 3 pages (setLayoutMode)
    int                m_layoutPage = 0;                ///< the page open in the Pages layout (setLayoutPage)
    /**
     * @brief Trims the master gain after a preset so its measured loudness meets the common target;
     *        does nothing while level matching is off or the preset was never measured.
     * @param[in] presetIndex  the preset just loaded, whose measured loudness (ambient::presetMeta) is matched
     */
    void applyLevelMatch( int presetIndex );
    juce::BigInteger m_favourites;   ///< one bit per installed preset: starred
    juce::StringArray
         m_favouriteNames;   ///< the file's names, in its order -- kept even for presets that are not installed
    bool m_favouritesFirst = false;   ///< the browser's "favourites first", remembered in the same file
    /** @brief What of the library is here: one look for every instance in the process. */
    juce::SharedResourcePointer<ambient::LibraryCheck> m_library;
    bool m_onlyPlayable = false;   ///< the browser's "only what I can play"
    int  m_passedLooks = 0;        ///< library().looks() when the journey was last told what to pass over
    /**
     * @brief Tells the journeys' player what to pass over: the presets never wanted again and those whose files are not
     *        here.
     * @param[in] j  the journey it plays, or is about to
     */
    void passOver( const ambient::Journey &j );
    /** @return Documents/Noctuary/favourites.txt, its folder made if need be */
    static juce::File favouritesFile();
    /** @brief Reads the file: the "first" switch and the names, looked up once in the preset list. */
    void loadFavourites();
    /** @brief Writes the file: a header line, the "first" switch, one name a line. */
    void saveFavourites() const;
    ambient::NearTasteLists m_nearTaste;   ///< the near taste file's lists, names the bank lacks kept
    /** @brief Reads the never-again file the first time it is needed (message thread). */
    void loadNeverAgain() const;
    mutable bool                     m_neverAgainLoaded = false;   ///< the file has been read
    mutable std::vector<std::string> m_neverAgain;   ///< the never-again file's names, in its order
    mutable juce::BigInteger         m_neverAgainBits;   ///< one bit per installed preset: never again
    juce::String m_routeText;   ///< the route in its text form, for the state
    /** @brief set timeline (recording appends on the audio thread; save/load on the message thread while stopped) */
    ambient::SetTimeline m_setRec, m_setPlay;   ///< the set being played
    /** @brief A set is being recorded (the audio thread appends to m_setRec). */
    std::atomic<bool> m_setRecording{ false },
        m_setPlaying{ false };   ///< a set is being played (the audio thread steps through m_setPlay)
    /** @brief Set while the audio thread is writing into the recording, so stopping can wait for it. */
    std::atomic<bool>   m_setRecBusy{ false };
    std::atomic<bool>   m_setPlayBusy{ false };   ///< and while it is stepping through a set being played
    std::atomic<double> m_setTime{ 0.0 };         ///< the position in seconds, for the editor
    float  m_setLast[ambient::NumParams] = {};    ///< the value last recorded per parameter; a change is what differs
    double m_setClock = 0.0;                      ///< the audio thread's clock into the set, in seconds
    /**
     * @brief Reads an audio file folded to one channel, at most two minutes of it.
     * @param[in]  file        any format JUCE reads
     * @param[out] mono        receives the samples, all channels averaged
     * @param[out] sampleRate  receives the file's rate
     * @return false if the file could not be read
     */
    bool readMono( const juce::File &file, std::vector<float> &mono, double &sampleRate );
    /**
     * @brief Reads an audio file keeping its image: even channels to the left, odd to the right.
     * @param[in]  file        any format JUCE reads
     * @param[out] left        receives the left samples (the only ones for a mono file)
     * @param[out] right       receives the right samples; left empty for a mono file
     * @param[out] sampleRate  receives the file's rate
     * @return false if the file could not be read
     */
    bool readStereo( const juce::File &file, std::vector<float> &left, std::vector<float> &right, double &sampleRate );
    int m_currentProgram = 0;   ///< the host's program number: the preset playing
    /** @brief A program change reads files off the disk; these two hold a sweep back until it stops. */
    std::atomic<int> m_pendingFiles{ -1 };       ///< the preset whose files still wait to be read, -1 none
    double           m_lastProgramAt = -1.0e9;   ///< hi-res milliseconds of the last program change (or its files read)
    /** @brief The sound preset loaded, -1 when a state named one the library no longer has. */
    int m_soundIndex = 0, m_cosmosIndex = 0, m_zIndex = 0, m_strikeIndex = 0,
        m_nearIndex = 0;   ///< the near preset loaded, -1 for none
    /** @var int NoctuaryProcessor::m_cosmosIndex
     *  @brief the Cosmos preset loaded, -1 when the program brought its own Cosmos layer */
    /** @var int NoctuaryProcessor::m_zIndex
     *  @brief the Z-plane layer preset loaded, -1 when the sound preset brought its own */
    /** @var int NoctuaryProcessor::m_strikeIndex
     *  @brief the Strike layer preset loaded, -1 when the sound preset brought its own */
    juce::File m_nearClipFile;        ///< a file, or the folder of a pool
    int        m_nearClipCount = 0;   ///< recordings in the pool, 1 for a single clip, 0 for none
    /**
     * @brief The names, not the indices: a pack added or removed between two sessions renumbers every
     *        preset behind it, and an index would then name a different sound.
     */
    juce::String m_soundName, m_cosmosName, m_nearName;   ///< the near preset's name, for the state
    juce::String m_userPresetName;   ///< the player's own preset that is loaded (userPresetName), empty if none
    /** @var juce::String NoctuaryProcessor::m_cosmosName
     *  @brief the Cosmos preset's name, for the state */
    /** @return the standalone's settings, or null in a plugin */
    static juce::PropertySet *standaloneSettings();
    void timerCallback() override;         ///< session recall: save when the state has changed
    /** @brief The scene the knob stands at. @return index into SceneNames */
    int sceneNow() const;
    /** @brief Scene (20.10.2026, Scene.h): a newly chosen scene sets its knobs; not after a preset or a state load. */
    void sceneTick();
    int    m_scene = 0;               ///< the scene the knobs were last set to (or loaded with)
    double m_sceneQuietUntil = 0.0;   ///< until this time (ms) a scene's change is a load's, not a choice
    bool         m_sessionRecall = true;   ///< the session-recall switch
    juce::uint32 m_savedStateHash =
        0;   ///< FNV-1a of the state last written, so an unchanged state is not written again
    /**
     * @brief Applies a preset's parameters through the host and, for the layers that have it, hands
     *        its modulation to the engine being prepared.
     * @param[in] p      the preset
     * @param[in] scope  which of its parameters to apply (ambient::PresetScope)
     */
    void applyScoped( const ambient::Preset &p, ambient::PresetScopeE scope );
    /**
     * @brief a pack preset's own sample and wavetable
     * @param[in] index  the preset whose files are read
     */
    void loadPresetFiles( int index );
    /**
     * @brief what a program change reads off the disk: the preset's files (with the cast's) and its near clip
     *        (applyNearAuto); put off to the pump while a sweep of changes still moves (setCurrentProgram)
     * @param[in] index  the program
     */
    void serveProgramFiles( int index );
    std::array<std::atomic<int>, 128> m_ccMap{};             ///< controller -> parameter index, -1 = none
    std::atomic<int>                  m_learnTarget{ -1 };   ///< the parameter armed for MIDI learn, -1 none
    /** @brief Samples rendered so far: the time base the MIDI clock ticks are measured against. */
    double m_clockSamples = 0.0,
           m_lastClockSample = -1.0;   ///< MIDI clock: running sample count, for the tick intervals
    /**
     * @brief MPE: which note each channel is currently playing, so its bend, pressure and slide reach
     *        the right voice. Channel 1 (index 0) is the master channel and holds no note.
     */
    int          m_mpeNote[16] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    juce::String m_slotName[2] = { "", "" };   ///< empty = not chosen

    /**
     * @name OscSink
     * The ambient::OscSink overrides, called from the OSC thread, and the OSC machinery behind them.
     * @{ */
    /**
     * @brief Writes a parameter's real value through the host, so automation and the editor see it.
     * @param[in] id     the parameter
     * @param[in] value  its real value (Hz, dB, ...), converted to the host's 0..1
     */
    void setParam( ambient::ParamIdE id, float value ) override;
    /**
     * @brief Writes a parameter through the host from its normalised form.
     * @param[in] id    the parameter
     * @param[in] norm  0..1 along the knob curve, clamped
     */
    void setParamNormalised( ambient::ParamIdE id, float norm ) override;
    /**
     * @brief Notes to the audio thread's queue, preset changes to the message thread's.
     * @param[in] e  the event
     */
    void event( const ambient::ControlEvent &e ) override;
    /**
     * @brief The head's yaw for the live engine's binaural mode.
     * @param[in] degrees  the yaw from /ambient/head
     */
    void setHeadYaw( float degrees ) override { live().setHeadYaw( degrees ); }
    ambient::GestureLayer m_gestures;      ///< OSC inputs mapped onto parameters, updated once a block
    ambient::OscServer    m_osc;           ///< the UDP receiver on port 9000
    ambient::EventQueue   m_events;        ///< notes from OSC, popped on the audio thread
    juce::String          m_mappingText;   ///< the gesture mappings as text, for the state
    /** @} */

    /** @brief Makes the desk and tells it what plays here (25.12.2026). */
    void openDesk();
    std::unique_ptr<frame::NightDesk>
        m_desk;   ///< the listener's desk: the tape, quiet listening, the night's curve, the sleep timer, the list

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( NoctuaryProcessor )
};
