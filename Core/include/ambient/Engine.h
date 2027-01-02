/**
 * @file Engine.h
 * @brief The engine: voices, cluster brain, spatial routing, effects, parameters.
 *
 * Framework-free. `process()` never allocates; parameters are plain atomics so the
 * host layer can write them from any thread.
 *
 * Signal flow:
 * @code{.unparsed}
 *   voices -> near bus (dry plane) -> ensemble -> stereo delay -> near reverb ----+
 *          -> far bus (reverb send) + delay "to far" -> far reverb (dark, wide) --+-> mid/side -> master
 * @endcode
 *
 * One Engine is one instrument: the plugin, the standalone, the Quest app and the render tool each
 * own one (a preset change in the plugin builds a second and crossfades, which is what the adopt
 * and hand-over calls below are for). The host calls prepare() once, then process() from its audio
 * thread; everything else is a setter or an observer. The implementation is split over three
 * files: Engine.cpp (construction, presets, morph, textures, notes and the display taps),
 * EngineControl.cpp (what is decided once per block: the modulators, the clock and readParams(),
 * which turns the parameter atomics into the structures the voices and the effects are given) and
 * EngineRender.cpp (process() and renderChunk(), the signal path).
 *
 * Threads, in one place: parameters and the observers are relaxed atomics or plain reads that a
 * torn value cannot hurt; the larger data -- the user scale, the wavetable, the cycles, the
 * textures, the route, the matrix and the envelope shapes -- travel from the message thread into
 * pending copies that the audio thread picks up at the top of a block, published by a version
 * counter, a double buffer or the modulation lock, as each section says.
 * @author Rene Weller
 */
#pragma once
#include "NoteTap.h"
#include "ScoreNotes.h"
#include "Params.h"
#include "Tuning.h"
#include "Voice.h"
#include "Effects.h"
#include "Balance.h"
#include "BassRest.h"
#include "PieceTone.h"
#include "Floor.h"
#include "Tame.h"
#include "Image.h"
#include "Cloud.h"
#include "Memory.h"
#include "Cosmos.h"
#include "Convolution.h"
#include "Body.h"
#include "Route.h"
#include "Modulation.h"
#include "Clock.h"
#include <functional>
#include "ClusterBrain.h"
#include "Near.h"
#include "Presets.h"
#include "Loudness.h"
#include <array>
#include <atomic>
#include <vector>
#include <cstdint>

namespace ambient
{

/**
 * @brief How much of the finished output the engine keeps for the displays to look at.
 *
 * A power of two:
 * the ring is indexed with a mask.
 */
constexpr int OutTapLen = 16384;

/**
 * @brief What a guest of the cast brings beside its values (Engine::setCastGuest, 27.11.2026): its clips and its own
 *        wavetable, read from its files on the message thread (castLoadMedia, Cast.h).
 */
struct CastMedia
{
    Texture            m_tex[Slots];       ///< a clip per slot, empty for none
    std::vector<float> m_table;            ///< the wavetable file's samples, cycles end to end; empty for none
    int                m_tableCycle = 0;   ///< samples per cycle
};

/**
 * @brief The instrument: sixteen voices, two conductors and the near-event scheduler, the two
 *        planes with their effects, the parameter store, and every hand-over and observer a host
 *        needs around them.
 *
 * See the file comment for where the pieces live and how the threads meet. In short: prepare() on
 * the message thread, process() on the audio thread, parameters from anywhere, and the setters of
 * larger data on the message thread, where several of them wait (microseconds, or one block) for
 * the audio thread to let go of what they are about to overwrite.
 */
class Engine
{
public:
    static constexpr int MaxVoices =
        16;   ///< voices the engine renders at once; allocate() steals the quietest releasing or the oldest past that

    /**
     * @brief The engine as built, before prepare(): every parameter at its default, both morph slots
     *        following the knobs, the modulation envelopes on their default shapes, the built-in
     *        scales made, the Scala and Timbre slots named, and the master smoother at -6 dB.
     */
    Engine();
    /**
     * @brief Allocates and prepares everything for a sample rate and a largest block (message thread,
     *        before the first process(); again at a rate change).
     *
     * Every buffer, delay ring and effect is sized here and never again; the random streams are
     * seeded from the Seed parameter (the Memory, the Body, the Patina and the near layer on their
     * own constants, so switching one on never moves another's dice); a generated hall goes into
     * the Room unless a user impulse is kept; the conductors are reset an octave below the key
     * root; and readParams() runs once so the first block has its structures. The preset map's
     * vectors are deliberately NOT built here (see Engine.cpp; PresetMap::warmupAsync does it).
     * @param[in] sampleRate    Hz
     * @param[in] maxBlockSize  the largest n process() will be given; raised to ControlBlock at least, and larger
     *                          blocks are chunked anyway
     * @pre called on the message thread
     */
    void prepare( double sampleRate, int maxBlockSize );
    /**
     * @brief Starts the piece over: kills every voice, forgets the held keys, and reseeds the first
     *        conductor, the strike coin and the near scheduler from the seed, so the same notes come
     *        back; the effects' tails are left to ring out.
     */
    void reset();

    /**
     * @brief Writes a parameter (any thread, a relaxed atomic store).
     * @param[in] id  the parameter
     * @param[in] v   its value in the parameter's own units (Params.h); nothing is clamped here
     */
    void setParam( ParamIdE id, float v ) { m_params[static_cast<int>( id )].store( v, std::memory_order_relaxed ); }
    /**
     * @brief Reads a parameter as the host set it (any thread); effectiveParam() is what is actually playing.
     * @param[in] id  the parameter
     * @return its value in the parameter's own units
     */
    float getParam( ParamIdE id ) const { return m_params[static_cast<int>( id )].load( std::memory_order_relaxed ); }
    /**
     * @brief Loads a preset of the main bank.
     *
     * any thread; sets every parameter (full preset) -- and the modulation with it: the matrix rows
     * and the envelope shapes of its mod and envs fields (applyPresetModulation()).
     * @param[in] index  0 .. numPresets() - 1
     * @return false for an index outside the bank, or when a field of the preset did not parse
     */
    bool applyPreset( int index );
    /// @name The cast (27.11.2026, docs/PLAN_MOTION.md M1-M3)
    /// @{
    static constexpr int CastGuests = 3;   ///< how many guests an engine holds beside home
    /// The longest a conductor's note swells, seconds (29.11.2026, Rene's word). A preset's Attack of 40 .. 60 s made
    /// every note hold attack + 4 s, so its conductor stood still for a minute at a time where Robert Rich's notes
    /// stand five; its own Attack still swells a note played on the keyboard.
    static constexpr float ConductorAttackMax = 12.0f;
    /**
     * @brief Gives a guest's place another preset's sound, or empties it.
     *
     * Message thread. The guest brings everything that makes one note's timbre (the sources, the spectrum, the
     * strands, the air, the strike, the voice filter); home keeps the envelope's times, the conductors, the planes,
     * the space, every effect and the modulation. The place is taken over at a block boundary, and only while no
     * voice plays the sound it held: until then the request waits. The caller has checked that the preset can be a
     * guest (castEligible in Cast.h).
     * @param[in] place    0 .. CastGuests - 1
     * @param[in] raw      NumParams values in each parameter's own units (applyPreset over the defaults), or nullptr
     *                     to empty the place
     * @param[in] envs     the preset's envelope shapes (Preset::m_envs), or nullptr for the defaults
     * @param[in] levelDb  the guest's notes against home's, from the two presets' measured levels
     * @param[in] preset   the preset's index, for the note log and the panel; -1 when unknown
     * @param[in,out] media  the guest's clips and wavetable (CastMedia), taken over (moved from); nullptr for none
     */
    void setCastGuest( int place, const float *raw, const char *envs, float levelDb, int preset,
                       CastMedia *media = nullptr );
    /** @brief Empties every guest's place (message thread; see setCastGuest). */
    void clearCast();
    /**
     * @brief Which preset a guest's place holds as the audio thread sees it.
     * @param[in] place  0 .. CastGuests - 1
     * @return the preset index given to setCastGuest, or -1 for an empty place
     */
    int castGuestPreset( int place ) const;
    /**
     * @brief Which sound a sounding note of an owner took (the note log): 0 home, 1 .. 3 a guest.
     * @param[in] note   MIDI note
     * @param[in] owner  an Owner
     * @return the sound, or -1 when no voice plays that note for that owner
     */
    int noteSound( int note, int owner ) const;
    /**
     * @brief How many voices play a sound now (or ring out its strike); the tests ask.
     * @param[in] sound  0 home, 1 .. 3 a guest
     * @return the count, near events included under home
     */
    int castVoices( int sound ) const;
    /**
     * @brief Puts every conductor's note on one sound (the tools' level check: a guest alone inside home).
     * @param[in] sound  0 .. 3, or -1 for the cast as the knobs say (the default)
     */
    void setCastForce( int sound ) { m_castForce = sound >= 0 && sound <= CastGuests ? sound : -1; }
    /** @brief What the cast's level measure knows of one sound (castLevel). */
    struct CastLevelS
    {
        float m_rawDb = -200.0f;    ///< the mean power per holding note, the note's shape taken out, dB
        float m_heardDb = -200.0f;  ///< the same as heard (the shape's gain and the trim in), dB
        bool  m_known = false;      ///< measured for long enough to be trusted (about 10 s of notes)
        float m_trimDb = 0.0f;      ///< the trim a new note of this sound gets now (home: 0), cast_level not included
        bool  m_dropped = false;    ///< known and more than 15 dB under home per note: it takes no more notes
    };
    /**
     * @brief The cast's level measure for one sound (tests and tools).
     * @param[in] sound  0 home, 1 .. 3 a guest
     * @return its state; the defaults for a sound out of range
     */
    CastLevelS castLevel( int sound ) const
    {
        return sound >= 0 && sound <= CastGuests ? m_castLvl[sound] : CastLevelS{};
    }
    /** @brief A new home preset: the level measure starts again for every sound (message thread; castApply calls it). */
    void castNewHome() { m_castHomeAsked.fetch_add( 1, std::memory_order_release ); }
    /**
     * @brief The two sounds of the piece that plays now (plan M2).
     * @param[out] a  the first conductor's (and the low register's) sound
     * @param[out] b  the second conductor's (and the high register's) sound
     * @return whether the cast is playing at all (Cast on and a guest present)
     */
    bool castSounds( int &a, int &b ) const
    {
        a = m_castA;
        b = m_castB;
        return m_castLive;
    }
    /**
     * @brief The cast as the panel's Cast page draws it (27.11.2026): this piece's two sounds, the presets in the
     *        places, the piece's progress and form, and the conductors' notes that sound with the sound each plays.
     */
    struct CastPicture
    {
        static constexpr int MaxNotes = 16;   ///< notes it holds at most
        bool  m_on = false;                   ///< the cast plays (Cast on and a guest present)
        int   m_a = 0;                        ///< this piece's sound A (the first conductor's, or the low notes): 0 home
        int   m_b = 0;                        ///< and B (the second's, or the high notes)
        int   m_piece = 0;                    ///< the pieces the first conductor has played
        int   m_grade = -1;                   ///< the piece's kind: 0 still, 1 field, 2 pendulum, 3 loop; -1 no frame
        float m_phase = 0.0f;                 ///< how far through the piece, 0 .. 1
        float m_arc = 0.0f;                   ///< its form's height there, 0 .. 1
        int   m_preset[4] = { -1, -1, -1, -1 };   ///< per place 1 .. 3 the preset in it (index 0 unused), -1 none
        int   m_count = 0;                        ///< notes below
        int   m_note[MaxNotes] = {};              ///< the conductors' notes that sound, MIDI
        int   m_sound[MaxNotes] = {};             ///< the sound each plays: 0 home, 1 .. 3 a place
        int   m_source[MaxNotes] = {};            ///< its conductor, 1 or 2
        float m_gain[MaxNotes] = {};              ///< its envelope, 0 .. 1
    };
    /** @brief The cast's picture as the last block left it (27.11.2026). Any thread. @return it */
    CastPicture castPicture() const;
    /// @}
    /**
     * @brief The conductors alone -- no voices, no audio -- for `seconds` at `dt`, every event handed to
     *        `sink` with its time and which conductor made it (1 or 2), every root change to `rootSink`.
     *
     * The rule book's own check (its section 11): an hour of notes, measured, with the parameters
     * exactly as the render reads them and seeded as the render seeds them. What it leaves out is
     * the matrix -- a route onto a brain parameter is not run here -- and the adaptive tuning.
     * The near events are reported as a third conductor (3): their notes on and off, a glide as
     * the new note beginning, a move not at all. Runs readParams() first; offline only, never
     * while process() is being called.
     * @param[in] seconds   how long to run
     * @param[in] dt        the step in seconds (the render's control block, typically)
     * @param[in] sink      receives (time, conductor 1/2/3, event) for every note on and off
     * @param[in] rootSink  receives (time, root note) at the start and at every root change; may be empty
     * @param[in] listen    called at the start of every step with the audit's clock (plan E3: the offline jam sets the
     *                      leader's root and notes there, setJam() and setJamHeard(), and reads a leader's jamNotes());
     *                      a root set by setJam() is followed as process() follows it. May be empty
     */
    void auditConductor( double seconds, double dt, const std::function<void( double, int, const BrainEvent & )> &sink,
                         const std::function<void( double, int )> &rootSink,
                         const std::function<void( double )>      &listen = nullptr );
    /**
     * @brief Which arrival repairs the two conductors play with (BrainParams::m_arrive): a sum of the
     *        BrainParams::Arrive bits; BrainParams::ArriveAll (15, all four repairs) by default, 0 for none -- the
     *        conductor as it was before plan F1b.
     *
     * The repairs of plan F1b (20.11.2026) are on by default since Rene heard them the same evening. This is a
     * developer's switch for measurements and comparisons: the render tool and the conductor audit set it from
     * `--arrive N` or AMBIENT_BRAIN_ARRIVE (0 gives the old conductor exactly). No panel, preset or pack reads or
     * writes it. Takes effect at the next readParams().
     * @param[in] mask  the bits, 0 .. 63
     */
    void setArriveMask( int mask ) { m_arriveMask = mask; }
    /** @return the arrival repairs set with setArriveMask(), BrainParams::ArriveAll by default */
    int arriveMask() const { return m_arriveMask; }
    /**
     * @brief Loads a preset of the main bank as a sound layer.
     *
     * sound layer only: everything except the Cosmos section -- and the modulation, which belongs to
     * the sound (its matrix and envelope shapes come along).
     * @param[in] index  0 .. numPresets() - 1
     * @return false for an index outside the bank or a field that did not parse
     */
    bool applySoundPreset( int index );
    /**
     * @brief Loads a preset of the Cosmos bank.
     *
     * Cosmos layer only, from the Cosmos preset bank
     * @param[in] index  0 .. numCosmosPresets() - 1
     * @return false for an index outside the bank
     */
    bool applyCosmosPreset( int index );
    /**
     * @brief Loads a preset of the Z-plane bank.
     *
     * Z-plane layer only: the filter and where its point sits
     * @param[in] index  0 .. numZPresets() - 1
     * @return false for an index outside the bank
     */
    bool applyZPreset( int index );
    /**
     * @brief Loads a preset of the Strike bank.
     *
     * Strike layer only: the Karplus-Strong pluck
     * @param[in] index  0 .. numStrikePresets() - 1
     * @return false for an index outside the bank
     */
    bool applyStrikePreset( int index );
    /**
     * @brief Loads a preset of the Near bank.
     *
     * the near layer only: the Near Source and the Near Events
     * @param[in] index  0 .. numNearPresets() - 1
     * @return false for an index outside the bank
     */
    bool applyNearPreset( int index );
    /**
     * @name The near events (Near.h)
     * The near events (Near.h): whether one is sounding, how far it has come, how many there
     * have been; and the whole scheduler, so an engine taking over at a preset change can carry
     * on the sequence that was running rather than start the foreground again.
     * @{ */
    /** @brief Whether a near event is sounding right now. @return true while one is */
    bool nearActive() const { return m_near.active(); }
    /** @brief How far the current event has come. @return 0..1 of its length */
    float nearProgress() const { return m_near.progress(); }
    /** @brief How many events the scheduler has played since it was reset. @return the count */
    int nearEventsPlayed() const { return m_near.events(); }
    /** @brief How many times a sequence has mutated. @return the count */
    int nearMutations() const { return m_near.mutations(); }
    /** @brief The whole scheduler, to be copied into the engine that takes over. @return the scheduler as it stands */
    const NearEvents &nearState() const { return m_near; }
    /**
     * @brief Takes another engine's scheduler over, sequence and all (message thread, before this
     *        engine is heard).
     * @param[in] n  the state the leaving engine's nearState() gave
     * @pre called on the message thread
     */
    void adoptNear( const NearEvents &n )
    {
        m_near = n;
        m_guardEvent = -1;   // the night guard is decided again at the next note, from where the event stands
    }
    /**
     * @brief The night guard's row for the near preset loaded (20.11.2026, plan C3; nearGuardOf()). Used only while
     *        the near layer's Night is on, and then decided once as each event begins. applyNearPreset() sets it; a
     *        host that applies near presets itself (the plugin) sets it here. Any thread.
     * @param[in] g  the row; NearGuard{} for none
     */
    void setNearGuard( const NearGuard &g )
    {
        m_guardFade.store( g.m_fade, std::memory_order_relaxed );
        m_guardGainDb.store( g.m_gainDb, std::memory_order_relaxed );
    }
    /** @return the night guard's row as set */
    NearGuard nearGuard() const
    {
        NearGuard g;
        g.m_fade = m_guardFade.load( std::memory_order_relaxed );
        g.m_gainDb = m_guardGainDb.load( std::memory_order_relaxed );
        return g;
    }
    /** @} */

    /**
     * @name MIDI, audio thread only.
     * @{ */
    /**
     * @brief A key goes down: a voice starts on the keys' plane (KeysDepth), with portamento from the
     *        previous key when set; under Hold a key that is already sounding is released instead.
     * @param[in] note      0 .. 127
     * @param[in] velocity  0 .. 1
     */
    void noteOn( int note, float velocity );
    /**
     * @brief A key comes up: its voice is released, unless Hold latches the keys.
     * @param[in] note  0 .. 127
     */
    void noteOff( int note );
    /** @brief Releases every voice of every owner and forgets the held keys. */
    void allNotesOff();
    /**
     * @brief From now on every conductor note it plays is also written to @p tap (null: stops; NoteTap.h, MIDI out).
     * @param[out] tap  where the notes go, null to stop
     */
    void setNoteTap( NoteTap *tap ) { m_noteTap = tap; }
    /**
     * @brief The family jam (02.10.2026, the plugin's Jam.h), audio thread: the first conductor's root held on the
     *        leader's pitch class @p rootPc (-1: its own; the nearest such note to where it stands, the second
     *        conductor a fixed interval from it as ever), and the leader's @p energy (0..1; negative: none) brightening
     *        or darkening the voices' filters.
     * @param[in] rootPc  the leader's pitch class, -1 for its own
     * @param[in] energy  the leader's energy
     */
    void setJam( int rootPc, float energy )
    {
        m_jamRoot = rootPc;
        m_jamEnergy = energy;
    }
    /**
     * @brief The family jam's leader heard (plan E3, 20.11.2026), audio thread: the notes another instrument sounds,
     *        weighed by both conductors as each weighs the other's (ClusterBrain::hearAlso) until the next call. A
     *        follower whose "Hear leader" is on hands the leader's notes here every block; nothing else calls it, and
     *        with @p n 0 the conductors choose as they always did.
     * @param[in] hz  the notes, Hz
     * @param[in] n   how many (at most ClusterBrain::HeardMax are kept)
     */
    void setJamHeard( const double *hz, int n )
    {
        m_jamHeardCount = hz != nullptr ? std::clamp( n, 0, ClusterBrain::HeardMax ) : 0;
        for ( int k = 0; k < m_jamHeardCount; ++k ) m_jamHeard[k] = hz[k];
    }
    /**
     * @brief A preset change's crossfade (27.11.2026), audio thread: the notes the engine fading out still sounds
     *        (its jamNotes()), against which neither conductor of this one places a close second
     *        (ClusterBrain::hearFading) until the next call. The host hands them here every block of the fade and
     *        @p n 0 after it.
     * @param[in] hz  the notes, Hz
     * @param[in] n   how many (at most 2 * ClusterBrain::Slots are kept)
     */
    void setFadeHeard( const float *hz, int n )
    {
        m_fadeHeardCount = hz != nullptr ? std::clamp( n, 0, 2 * ClusterBrain::Slots ) : 0;
        for ( int k = 0; k < m_fadeHeardCount; ++k ) m_fadeHeard[k] = static_cast<double>( hz[k] );
    }
    /**
     * @name A step as on an album (25.12.2026, Handover.h)
     * Audio thread, before process(), from StepFade::lead().
     * @{ */
    /**
     * @brief Up to the middle of the fade, every block: this engine follows the harmony of the one that is leaving
     *        where its tuning holds it (ClusterBrain::takeThread), and leaves the bass and the foreground to it.
     * @param[in] leaving  the engine that is leaving
     */
    void walkWith( const Engine &leaving );
    /**
     * @brief From the middle on: this engine leads. The bass is its own now: the band comes in as after a change of
     *        the bass's tone, and where its register reaches under ClusterBrain::BassHz a conductor plays its next note
     *        there (ClusterBrain::askBass).
     */
    void leadOn()
    {
        if ( m_stepPart != StepPartE::FOLLOWS ) return;
        m_stepPart = StepPartE::NONE;
        if ( m_threadTaken ) m_brain.leadThread();   // the harmony opens as this tuning plays it
        m_bassComes = true;
    }
    /**
     * @brief From the middle on, the engine that is leaving: no new note and no near event, the bass goes, and the
     *        voices go one after another, the lowest first. Until reset().
     * @param[in] seconds  over how long
     */
    void ringOut( double seconds );
    /** @} */
    /**
     * @brief The notes both conductors sound now, in Hz, as another conductor would hear them (plan E3): the first's,
     *        then the second's while it is on (ClusterBrain::soundingHz). What a leader of the family jam sends.
     * @param[out] hz   receives the notes
     * @param[in]  cap  room in @p hz
     * @return how many
     * @pre the audio thread, between blocks (or the audit's own thread)
     */
    int jamNotes( float *hz, int cap ) const;
    /** @} */
    /** @brief Autoplay: exchange a voice of the cluster now, whatever its timer says. Any thread. */
    void autoplayStep() { m_autoStepAsked.store( true, std::memory_order_relaxed ); }
    /**
     * @name Per-note expression (MPE, polyphonic aftertouch, CC 74).
     * Per-note expression (MPE, polyphonic aftertouch, CC 74). `note` < 0 addresses every
     * sounding voice, which is what a plain keyboard's channel pressure and wheel mean.
     * @{ */
    /**
     * @brief Pressure on a sounding note.
     * @param[in] note  the note, or < 0 for every sounding voice
     * @param[in] v     0 .. 1
     */
    void setPressure( int note, float v );
    /**
     * @brief Slide (CC 74, the MPE Y axis) on a sounding note.
     * @param[in] note  the note, or < 0 for every sounding voice
     * @param[in] v     0 .. 1
     */
    void setSlide( int note, float v );
    /**
     * @brief Pitch bend on a sounding note.
     * @param[in] note        the note, or < 0 for every sounding voice
     * @param[in] normalised  -1 .. 1, scaled by the Bend Range parameter
     */
    void setBend( int note, float normalised );
    /** @} */
    /**
     * @brief The mod wheel (CC 1), 0..1.
     *
     * It belongs to the instrument rather than to a note, and reaches
     * the sound only through the matrix -- there is no fixed route from it. The value is a target
     * the modulation follows over 30 ms (a 7-bit controller steps).
     * @param[in] v  0 .. 1, clamped
     */
    void setWheel( float v );
    /**
     * @brief The head's yaw in degrees (0 ahead, positive to the right), from a headset or an OSC head
     *        tracker.
     *
     * Only the Headphones binaural mode listens to it. Any thread.
     * @param[in] degrees  the yaw
     */
    void setHeadYaw( float degrees );
    /**
     * @brief The sources' mixer (18.12.2026, after a submitted patch): which of the four source slots are muted and
     *        which soloed -- a listening aid, as a desk's Mute and Solo are, and not a parameter.
     *
     * A muted slot falls silent; while any slot is soloed, every slot that is not falls silent too, and Mute wins over
     * Solo. Underneath, each slot's Role still decides which notes it sounds in: a soloed slot on Highest plays the
     * highest notes only. Every voice fades a slot to its new gain in a straight line over a tenth of a second
     * (Voice::MixFadeSec), Source 1's strand bank included. Nothing of it is a parameter, so presets, projects and
     * the undo history never see it. Any thread; read once per block.
     *
     * The other parts that sound have a bit of their own behind the four slots (23.12.2026, MixPartE): the Strike, the
     * Foundation with the Floor, and the near layer are muted and soloed like the slots, one row of seven. The
     * spaces -- Cloud, the delays, the Cosmos, the Room, the Far Reverb -- can be muted, but no Solo silences them, as
     * a desk keeps its returns: a source alone is heard in its room. They fade over the same tenth of a second.
     * @param[in] muteMask  bit k set: slot k, or the part MixPartE k, muted
     * @param[in] soloMask  bit k set: soloed (bits from MixPartE::CLOUD on are ignored)
     */
    void setSourceMix( unsigned muteMask, unsigned soloMask );
    /** @brief The mixer's strips behind the four sources: the bits of setSourceMix(). */
    enum MixPartE
    {
        MIX_STRIKE = Slots,   ///< the Strike
        MIX_FOUNDATION,       ///< the Foundation and the Floor
        MIX_NEAR,             ///< the near layer's events
        MIX_CLOUD,            ///< the Cloud: from here on spaces, which no Solo silences
        MIX_DELAY,            ///< Delay and Delay 2
        MIX_COSMOS,           ///< the Cosmos
        MIX_ROOM,             ///< the Room
        MIX_FAR,              ///< the Far Reverb
        MIX_PARTS             ///< how many strips there are
    };
    /** @return the mute mask setSourceMix() was last given (bit k: slot k muted) */
    unsigned sourceMuteMask() const { return m_srcMute.load( std::memory_order_relaxed ); }
    /** @return the solo mask setSourceMix() was last given (bit k: slot k soloed) */
    unsigned sourceSoloMask() const { return m_srcSolo.load( std::memory_order_relaxed ); }

    /**
     * @brief Renders `n` stereo samples (replaces L/R).
     *
     * Any n; larger than maxBlockSize is chunked. Audio thread. Denormals are switched off for the
     * duration; the pending scale and wavetable are taken over; the arc, the drifters, the Kuramoto
     * bank and the morph glide advance; the map blend, the clock and the modulation step; readParams()
     * turns the parameters into this block's structures; then renderChunk() runs the signal path in
     * chunks of the prepared size. Afterwards the sleep check, and the note masks, the voice count
     * and the root are published for the observers.
     * @param[in,out] L  left output, n samples, overwritten
     * @param[in,out] R  right output, n samples, overwritten
     * @param[in]     n  samples to render
     * @pre called on the audio thread
     */
    void process( float *L, float *R, int n );

    /**
     * @name Stems.
     * Stems. Pass eight pointers -- near L/R, far L/R, cosmos L/R, room L/R -- each with room for
     * the n of the next process() call, and they are filled alongside the mix; pass nullptr to
     * stop. What is in them is what each plane contributes to the output at the point it joins
     * it, so the four sum to the mix before the master stage (the Cosmos path's own send into
     * the far plane is part of the far stem, where it is heard).
     * @{ */
    static constexpr int NumStems = 4;   ///< stereo stems: near, far, cosmos (the Memory counted in), room
    /**
     * @brief The name of a stem, for the render tool's file names.
     * @param[in] i  0 .. NumStems - 1
     * @return "near", "far", "cosmos" or "room"; "" outside the range
     */
    static const char *stemName( int i );
    /**
     * @brief Where the next process() call writes the stems.
     * @param[in] eightPointers  eight buffers in the order above, or null to stop writing stems
     */
    void setStemBuffers( float *const *eightPointers ) { m_stems = eightPointers; }
    /** @} */

    /**
     * @brief Sets the Scala slot's scale.
     *
     * Any thread. Applied at the start of the next block. Waits (microseconds) while the audio
     * thread is copying the previous one, then writes the pending copy and bumps its version.
     * @param[in] s  the scale for the User (Scala) slot
     */
    void setUserScale( const FixedScale &s );
    /**
     * @brief User wavetable (Table = User in a source slot) and texture (Type = Texture), message
     *        thread.
     *
     * The texture is double-buffered: the call waits (at most one block) until the
     * audio thread has left the buffer it is about to overwrite, then swaps. The wavetable itself
     * travels as a pending copy with a version (8 KB the audio thread copies at the top of a
     * block); this call waits only while that copy is in progress.
     *
     * A source can have a table of its own (23.12.2026); one that has none plays the shared table, which is what a
     * preset's wavetable is and what the instrument had alone until then.
     * @param[in] t     the analysed table (Wavetable::analyse); one without frames takes the slot's away
     * @param[in] slot  the source it is for, 0 .. Slots - 1, or -1 for the shared one
     */
    void setUserWavetable( const Wavetable &t, int slot = -1 );
    /**
     * @brief The same file as single cycles, for the Wavetable type.
     *
     * Double-buffered like a texture rather
     * than copied on the audio thread: 256 frames at ten resolutions are megabytes. Message
     * thread; waits for every block begun before the call to end (waitForQuiet()).
     * @param[in] t     the built cycle table (CycleTable::build); an empty one takes the slot's away
     * @param[in] slot  the source it is for, 0 .. Slots - 1, or -1 for the shared one
     */
    void setUserCycles( const CycleTable &t, int slot = -1 );
    /**
     * @brief Reads the frames both ways -- spectra for the Harmonic type, cycles for the Wavetable type --
     *        and sets both.
     *
     * `frameLen` is one cycle's length; readWavetableFile finds it for a file. Message thread.
     * @param[in] mono      the file's samples, frames end to end
     * @param[in] n         how many samples
     * @param[in] frameLen  samples per frame (one cycle)
     * @param[in] slot      the source that gets it, or -1 for all of them: the shared table, and no source keeps one
     *                      of its own
     * @return false when the analysis or the cycle build fails (silence, or nothing either type could play)
     * @pre called on the message thread
     */
    bool loadUserWavetable( const float *mono, int n, int frameLen = 2048, int slot = -1 );
    /**
     * @brief Takes a source's own table away: it plays the shared one again. Message thread.
     * @param[in] slot  0 .. Slots - 1
     */
    void clearUserWavetable( int slot );
    /** @brief The shared table and every source's own taken away: the built-in one again. Message thread. */
    void clearUserWavetables();
    /**
     * @brief The shared table and every source's own from another engine, as they were last set there. Message thread.
     * @param[in] from  the engine that is playing
     */
    void copyUserTables( const Engine &from );
    /**
     * @brief One clip per source slot, so four slots typed Texture (or Stretch) can play four different
     *        recordings -- which is what makes the Vector's four corners four landscapes.
     *
     * The slotless
     * form loads the same clip into every slot: what the instrument always did, and what a preset
     * that names one file still means. Message thread: the mono clip is copied into the slot's
     * buffer that is not playing -- after waitForQuiet(), see Engine.cpp for why the flag that used
     * to stand there asked the wrong question -- its offset is removed, it is measured, and the
     * slot's active index flips to it.
     * @param[in] slot        0 .. Slots - 1; anything else is ignored
     * @param[in] mono        the samples
     * @param[in] n           how many
     * @param[in] sampleRate  the recording's rate in Hz (not positive reads as 48 kHz)
     * @param[in] baseHz      the pitch the clip is heard as unshifted, Hz (not positive reads as middle C)
     * @param[in] seamless    whether the clip loops without a seam
     * @pre called on the message thread
     */
    void setTexture( int slot, const float *mono, int n, double sampleRate, double baseHz = 0.0,
                     bool seamless = false );
    /**
     * @brief The same mono clip into every slot (see the slot form).
     * @param[in] mono        the samples
     * @param[in] n           how many
     * @param[in] sampleRate  the recording's rate in Hz
     * @param[in] baseHz      the pitch the clip is heard as unshifted, Hz
     * @param[in] seamless    whether the clip loops without a seam
     */
    void setTexture( const float *mono, int n, double sampleRate, double baseHz = 0.0, bool seamless = false )
    {
        for ( int k = 0; k < Slots; ++k ) setTexture( k, mono, n, sampleRate, baseHz, seamless );
    }
    /**
     * @brief The same clip with both its channels.
     *
     * `R` may be null, which is the mono form above; when it
     * is not, the granular source reads the pair and keeps the recording's own image instead of
     * playing its mono sum. The mono sum is still made here, because the band model, the Paulstretch
     * and the Spectral resynthesis are all built on it.
     * @param[in] slot        0 .. Slots - 1; anything else is ignored
     * @param[in] L           left channel
     * @param[in] R           right channel, or null for the mono form
     * @param[in] n           samples per channel
     * @param[in] sampleRate  the recording's rate in Hz
     * @param[in] baseHz      the pitch the clip is heard as unshifted, Hz
     * @param[in] seamless    whether the clip loops without a seam
     */
    void setTexture( int slot, const float *L, const float *R, int n, double sampleRate, double baseHz = 0.0,
                     bool seamless = false );
    /**
     * @brief The same stereo clip into every slot (see the slot form).
     * @param[in] L           left channel
     * @param[in] R           right channel, or null
     * @param[in] n           samples per channel
     * @param[in] sampleRate  the recording's rate in Hz
     * @param[in] baseHz      the pitch the clip is heard as unshifted, Hz
     * @param[in] seamless    whether the clip loops without a seam
     */
    void setTexture( const float *L, const float *R, int n, double sampleRate, double baseHz = 0.0,
                     bool seamless = false )
    {
        for ( int k = 0; k < Slots; ++k ) setTexture( k, L, R, n, sampleRate, baseHz, seamless );
    }
    /**
     * @brief A clip that has already been read and measured, handed from one engine to another (a preset
     *        change builds a new engine and the player's own sample has to survive it).
     *
     * Copies the band
     * model with it rather than measuring the same clip a second time. Message thread, after
     * waitForQuiet(); an empty clip is ignored.
     * @param[in] slot  0 .. Slots - 1
     * @param[in] src   the other engine's displayTexture(slot)
     * @pre called on the message thread
     */
    void setTexture( int slot, const Texture &src );
    /**
     * @brief Empties a slot: its active index goes to -1 and the source falls back to silence (the buffers stay for the
     *        next clip).
     * @param[in] slot  0 .. Slots - 1; anything else is ignored
     */
    void clearTexture( int slot );
    /**
     * @name The near source's own clips (13.09.2026)
     * The near source's own clips (13.09.2026): what a near event plays when its type reads a
     * recording -- a voice off a radio loop, a launch, the wind on Mars. A pool rather than one
     * clip, because a preset may name a folder of phrases and every event then takes one of
     * them, at random and never the one just played; a single clip is a pool of one. Its own
     * buffers, so the near layer's presets carry their clips and the sound preset's four slots
     * keep theirs; a near source with no clip of its own reads Source 4's. Double-buffered like
     * the slots' clips: the message thread fills the pool that is not active and flips the index.
     * @{ */
    /**
     * @brief Builds a Texture from a recording without touching the engine: the mono sum (and the pair,
     *        when R is given), cut to at most `maxSeconds`, its offset removed, measured.
     * @param[in] L           left channel
     * @param[in] R           right channel, or null for mono
     * @param[in] n           samples per channel
     * @param[in] sampleRate  the recording's rate in Hz (not positive reads as 48 kHz)
     * @param[in] baseHz      the pitch the clip is heard as unshifted, Hz (not positive reads as middle C)
     * @param[in] seamless    whether the clip loops without a seam
     * @param[in] maxSeconds  the most that is kept, from the start (at least one second)
     * @return the clip; empty for a null pointer or n <= 0
     */
    static Texture makeTexture( const float *L, const float *R, int n, double sampleRate, double baseHz = 0.0,
                                bool seamless = false, double maxSeconds = 120.0 );
    /**
     * @brief One recording as the whole pool: at most two minutes of it (a rover driving for sixteen
     *        minutes is a bed, not an event).
     * @param[in] L           left channel
     * @param[in] R           right channel, or null
     * @param[in] n           samples per channel
     * @param[in] sampleRate  the recording's rate in Hz
     * @param[in] baseHz      the pitch the clip is heard as unshifted, Hz
     * @param[in] seamless    whether the clip loops without a seam
     */
    void setNearTexture( const float *L, const float *R, int n, double sampleRate, double baseHz = 0.0,
                         bool seamless = false );
    /**
     * @brief One already-measured clip as the whole pool (a hand-over from another engine).
     * @param[in] src  the clip; an empty one is ignored
     */
    void setNearTexture( const Texture &src );
    /**
     * @brief The whole pool at once, moved in.
     *
     * Empty clips are dropped; an empty pool clears. The pool that is not active is written
     * after waitForQuiet() and published; the pick is left to the audio thread, which clamps it.
     * @param[in] pool  the clips, moved
     */
    void setNearTextures( std::vector<Texture> pool );
    /** @brief No pool: the near source reads Source 4's clip again. */
    void clearNearTexture() { m_nearPoolActive.store( -1, std::memory_order_release ); }
    /** @brief Whether a pool with at least one clip is active. @return true when there is one */
    bool hasNearTexture() const { return displayNearPool() != nullptr; }
    /** @brief How many clips the active pool holds. @return the count, 0 without a pool */
    int nearTextureCount() const
    {
        const std::vector<Texture> *p = displayNearPool();
        return p != nullptr ? static_cast<int>( p->size() ) : 0;
    }
    /**
     * @brief The active pool, for the displays (message thread, no synchronisation).
     * @return the pool, or null when none is active or it is empty
     * @pre called on the message thread
     */
    const std::vector<Texture> *displayNearPool() const
    {
        const int a = m_nearPoolActive.load( std::memory_order_relaxed );
        return a >= 0 && !m_nearPools[a].empty() ? &m_nearPools[a] : nullptr;
    }
    /**
     * @brief The clip the current (or next) event plays.
     * @return the picked clip of the active pool, or null without a pool
     */
    const Texture *displayNearTexture() const
    {
        const std::vector<Texture> *p = displayNearPool();
        if ( p == nullptr ) return nullptr;
        return &( *p )[std::min( static_cast<size_t>( std::max( 0, m_nearPick ) ), p->size() - 1 )];
    }
    /** @} */
    /**
     * @brief Whether a slot holds a clip.
     * @param[in] slot  0 .. Slots - 1, clamped
     * @return true when the slot's active index is set
     */
    bool hasTexture( int slot = 0 ) const
    {
        return m_textureActive[slot < 0 ? 0 : ( slot >= Slots ? Slots - 1 : slot )].load( std::memory_order_relaxed ) >=
               0;
    }
    /**
     * @brief Convolution room: a stereo (R may be null) impulse response, message thread.
     * @param[in] L           left channel of the impulse
     * @param[in] R           right channel, or null
     * @param[in] n           samples per channel
     * @param[in] sampleRate  the impulse's rate in Hz
     */
    void setImpulse( const float *L, const float *R, int n, double sampleRate )
    {
        m_room.setImpulse( L, R, n, sampleRate );
        m_userImpulse = true;
    }
    /**
     * @brief The room's second impulse: Room Morph blends it into the first inside the one convolution,
     *        so a morph costs what one room costs.
     * @param[in] L           left channel of the impulse
     * @param[in] R           right channel, or null
     * @param[in] n           samples per channel
     * @param[in] sampleRate  the impulse's rate in Hz
     */
    void setImpulseB( const float *L, const float *R, int n, double sampleRate )
    {
        m_room.setImpulseB( L, R, n, sampleRate );
        m_hasImpulseB = true;
    }
    /** @brief The loaded room gone: the generated hall again, as an engine begins. Message thread. */
    void clearImpulse()
    {
        if ( !m_userImpulse ) return;
        m_room.generateDefault( static_cast<uint64_t>( m_seed ) + 7 );
        m_userImpulse = false;
    }
    /** @brief Whether a second impulse is loaded. @return true when Room Morph has something to go to */
    bool hasImpulseB() const { return m_hasImpulseB; }
    /** @brief The second impulse gone: Room Morph has nothing to go to, and the room is A alone. */
    void clearImpulseB()
    {
        m_hasImpulseB = false;
        m_room.clearImpulseB();
    }
    /** @brief The length of the room's impulse. @return seconds */
    float impulseSeconds() const { return m_room.impulseSeconds(); }
    /** @brief Whether the room plays a loaded impulse rather than the generated hall. @return true after setImpulse() */
    bool hasUserImpulse() const { return m_userImpulse; }
    /**
     * @brief Longest impulse the Room keeps (memory grows with it: about 46 MB of delay line for a
     *        minute); call before prepare().
     *
     * A minute on the desktop; the Quest app sets 4 s, measured
     * there with the convolver before this one (a third of one of its cores).
     * @param[in] s  seconds, clamped to 0.5 .. 60
     * @pre called before prepare()
     */
    void setRoomMaxSeconds( float s ) { m_roomMaxSeconds = clampv( s, 0.5f, 60.0f ); }
    /** @brief The room's longest impulse. @return seconds, as setRoomMaxSeconds() left it */
    float roomMaxSeconds() const { return m_roomMaxSeconds; }
    /** @brief How many frames the shared user wavetable has. @return the count, 0 when none is loaded */
    int userWavetableFrames() const { return m_userTableFrames.load( std::memory_order_relaxed ); }
    /**
     * @brief Pitch = Free in the key (29.11.2026): for each slot that plays a pitched clip at its own speed
     *        (Texture, Clip, Stretch, Spectral), the factor that moves the clip -- at its octave and ratio -- onto the
     *        nearest root or fifth of the first conductor's root, at most about three and a half semitones. Without
     *        it the clip stood wherever its recording did: against the preset's root a minor second, a tritone or a
     *        major seventh as often as a fifth.
     * @param[in,out] vp  the sound whose slots are set (home's, or a guest's)
     */
    void keyFreeClips( VoiceParams &vp ) const;
    /**
     * @brief The pitches a note's sources add (29.11.2026): every loud slot that follows the note at a multiple
     *        other than one -- its octave times its ratio -- for both conductors' BrainParams::m_srcMul, from home's
     *        sound and the guests'.
     */
    void fillSourceMultiples();
    /**
     * @name For the displays
     * For the displays (message thread, no synchronisation -- a torn read costs a pixel).
     * @{ */
    /**
     * @brief The user wavetable the audio thread reads.
     * @param[in] slot  a source: its own table, or the shared one where it has none; -1 the shared one
     * @return the table, or null when none is loaded
     */
    const Wavetable *userWavetable( int slot = -1 ) const
    {
        if ( slot >= 0 && slot < Slots && m_userTable[slot].m_frames > 0 ) return &m_userTable[slot];
        return m_userTable[SharedTable].m_frames > 0 ? &m_userTable[SharedTable] : nullptr;
    }
    /**
     * @brief The user cycles the audio thread reads.
     * @param[in] slot  a source: its own, or the shared ones where it has none; -1 the shared ones
     * @return the active buffer, or null when none is loaded
     */
    const CycleTable *userCycles( int slot = -1 ) const
    {
        for ( int k : { slot, static_cast<int>( SharedTable ) } )
        {
            if ( k < 0 || k > SharedTable ) continue;
            const int a = m_cyclesActive[k].load( std::memory_order_acquire );
            if ( a >= 0 && !m_userCycles[k][a].empty() ) return &m_userCycles[k][a];
        }
        return nullptr;
    }
    /**
     * @brief The clip a slot plays.
     * @param[in] slot  0 .. Slots - 1, clamped
     * @return the slot's active clip, or null when it holds none
     */
    const Texture *displayTexture( int slot = 0 ) const
    {
        const int k = slot < 0 ? 0 : ( slot >= Slots ? Slots - 1 : slot );
        const int a = m_textureActive[k].load( std::memory_order_relaxed );
        return a >= 0 ? &m_textures[k][a] : nullptr;
    }
    /** @} */

    /**
     * @name Morph
     * Morph: two full parameter snapshots (A = 0, B = 1). While MorphActive is on the
     * engine plays lerp(A, B, position); the position glides toward MorphPos at
     * 1/MorphGlide per second. Meant for a hand in VR: one continuous gesture moves
     * the whole instrument from one world to another.
     * @{ */
    /**
     * @brief Fills a slot from a parameter vector and marks it chosen.
     *
     * NumParams values, any thread. The values are stored first and the flag after, so the audio
     * thread never sees "chosen" over a half-written snapshot.
     * @param[in] slot    0 for A, anything else for B
     * @param[in] values  NumParams values in the parameters' own units
     */
    void setMorphSlot( int slot, const float *values );
    /**
     * @brief Chooses a slot from what sounds now: copy the live parameters into a slot (any thread).
     * @param[in] slot  0 for A, anything else for B
     */
    void captureMorphSlot( int slot );
    /**
     * @brief Reads a slot out.
     * @param[in]  slot  0 for A, anything else for B
     * @param[out] out   receives NumParams values
     */
    void morphSlot( int slot, float *out ) const;
    /**
     * @brief Forgets a slot: it follows the knobs again.
     *
     * A slot nobody has chosen is not a snapshot of anything, and plays as the knobs stand.
     * Until 13.09.2026 both slots began at the defaults, so switching Morph on before choosing
     * A or B held the whole instrument at Init: every knob dead, the near layer silent, a texture
     * preset without its texture. setMorphSlot and captureMorphSlot choose a slot; this forgets it.
     * @param[in] slot  0 for A, anything else for B
     */
    void clearMorphSlot( int slot );
    /**
     * @brief Whether a slot has been chosen.
     * @param[in] slot  0 for A, 1 for B
     * @return true when it holds a snapshot
     */
    bool morphSlotSet( int slot ) const { return m_slotSet[slot & 1].load( std::memory_order_relaxed ); }
    /** @brief Where the gliding morph position stands. @return 0 (A) .. 1 (B) */
    float morphPosition() const { return m_morphCur.load( std::memory_order_relaxed ); }
    /**
     * @brief Put the gliding position somewhere without waiting for the glide: a preset change
     *        that travels has to start at A even if the morph was standing somewhere else.
     * @param[in] p  0 .. 1
     */
    void resetMorphPosition( float p ) { m_morphCur.store( p, std::memory_order_relaxed ); }
    /**
     * @brief What is actually playing.
     *
     * The map blend while the map is active (performance parameters excepted), else the morph's
     * interpolation between the chosen slots -- in the skewed domain for floats, rounded for ints,
     * flipped halfway for choices, and from the live value where a slot is not chosen -- else the
     * live parameter. Any thread; atomics throughout.
     * @param[in] id  the parameter
     * @return its effective value in the parameter's own units
     */
    float effectiveParam( ParamIdE id ) const;
    /** @} */
    /**
     * @name Preset map (MapActive / MapX / MapY / MapRadius)
     * Preset map (MapActive / MapX / MapY / MapRadius): the engine blends the presets around
     * the cursor at control rate and glides every parameter toward the blend with the Morph
     * Glide time constant. While active it overrides the live parameters and the morph.
     * blendValue() is the gliding value the host should copy back into its parameters when
     * the map is switched off, so the sound stays where the map left it.
     * @{ */
    /**
     * @brief The gliding blend value of a parameter (any thread).
     * @param[in] id  the parameter
     * @return where the glide stands, in the parameter's own units
     */
    float blendValue( ParamIdE id ) const
    {
        return m_blendCur[static_cast<int>( id )].load( std::memory_order_relaxed );
    }
    /** @brief Whether the map blend is overriding the parameters. @return true while it is */
    bool mapActive() const { return m_blendActive.load( std::memory_order_relaxed ); }
    /** @} */
    /**
     * @name Route over the map
     * Route over the map. The host calls routeStep() once per block (dt in seconds, before its
     * own speed scaling): while RouteActive the route moves the cursor and the engine plays the
     * map blend; the new cursor is returned so the host can mirror it into its parameters.
     * The route text is performance state (plugin state / OSC / Quest config), not a preset.
     * The audio thread walks m_route; every edit goes into m_routePending and is published with a
     * version, the way the user scale and the texture already are. The lock that used to sit in
     * the plugin protected nothing: routeStep never took it.
     * @{ */
    /** @brief The route being played. @return what is playing (message thread may read) */
    const Route &route() const { return m_route; }
    /** @brief The route as edited. @return what was last edited */
    const Route &routeEdit() const { return m_routePending; }
    /**
     * @brief Replaces the pending route from its text form and publishes it (message thread).
     * @param[in] text  the route (Route.h)
     * @return false when the text does not parse; nothing is published then
     * @pre called on the message thread
     */
    bool setRouteText( const char *text )
    {
        if ( !m_routePending.parse( text ) ) return false;
        m_routeVersion.fetch_add( 1, std::memory_order_release );
        return true;
    }
    /**
     * @brief Appends a waypoint to the pending route and publishes it (message thread).
     * @param[in] w  the waypoint
     * @return false when the route is full
     * @pre called on the message thread
     */
    bool addRoutePoint( const Waypoint &w )
    {
        if ( !m_routePending.add( w ) ) return false;
        m_routeVersion.fetch_add( 1, std::memory_order_release );
        return true;
    }
    /**
     * @brief Empties the pending route and publishes it (message thread).
     * @pre called on the message thread
     */
    void clearRoute()
    {
        m_routePending.clear();
        m_routeVersion.fetch_add( 1, std::memory_order_release );
    }
    /**
     * @brief The pending route as text.
     * @param[in,out] buf  the buffer
     * @param[in]     cap  its size in bytes
     * @return what Route::write returns: characters written
     */
    int writeRoute( char *buf, size_t cap ) const { return m_routePending.write( buf, cap ); }
    /**
     * @brief One block of the route (audio thread, or the host's timer, once per block).
     *
     * Picks up a published edit (and restarts from the cursor, so a route changed while it plays
     * does not jump), starts the route from the current cursor when RouteActive comes on, stops
     * it when it goes off, advances it by dt times RouteSpeed, writes the cursor into MapX, MapY
     * and MapRadius, forces MapActive on (a route always plays through the map), and clears
     * RouteActive when a non-looping route ends.
     * @param[in]  dt      seconds since the previous call, before the speed scaling
     * @param[out] x       receives the cursor's x (the parameter's value when the route is not active)
     * @param[out] y       receives the cursor's y
     * @param[out] radius  receives the cursor's radius
     * @return true while the route is running
     */
    bool routeStep( double dt, float &x, float &y, float &radius );
    /** @brief Whether the playing route is under way. @return true while it moves the cursor */
    bool routeRunning() const { return m_route.running(); }
    /** @} */
    /** @brief Whether the effects are asleep. @return no voice and no tail for two seconds: effects skipped */
    bool asleep() const { return m_asleep; }
    /**
     * @brief One of the four Kuramoto oscillators' phases, for pictures.
     * @param[in] i  0 .. 3 (masked)
     * @return Kuramoto oscillator phases, for pictures -- radians, 0 .. 2 pi
     */
    float coherencePhase( int i ) const { return m_kuraPhase[i & 3]; }
    /**
     * @name The Lenia field
     * The Lenia field, for pictures and tests: a cell (0..1), how many full steps it has taken,
     * how often it had to be reseeded (dead or saturated), and the four readings the matrix sees.
     * @{ */
    static constexpr int LeniaSize = 32;   ///< the torus is this many cells on a side
    /**
     * @brief One cell of the field; the coordinates wrap on the torus.
     * @param[in] x  column, any integer
     * @param[in] y  row, any integer
     * @return the cell, 0..1
     */
    float leniaCell( int x, int y ) const
    {
        return m_lenia[( ( y % LeniaSize + LeniaSize ) % LeniaSize ) * LeniaSize +
                       ( ( x % LeniaSize + LeniaSize ) % LeniaSize )];
    }
    /** @brief Full field updates so far. @return the count */
    int leniaSteps() const { return m_leniaSteps; }
    /** @brief How often the field died out or filled up and was reseeded. @return the count */
    int leniaReseeds() const { return m_leniaReseeds; }
    /**
     * @brief One of the four readings the matrix sees, glided.
     * @param[in] k  0 .. 3 (masked)
     * @return 0..1, the mean of a three-by-three patch near a corner
     */
    float leniaOut( int k ) const { return m_leniaOut[k & 3]; }
    /** @} */
    /**
     * @name The attractors
     * The attractors, for the tests: how many blocks they have been integrated, and a reading.
     * @{ */
    /** @brief Blocks the Lorenz and Roessler systems have been stepped. @return the count */
    int chaosSteps() const { return m_chaosSteps; }
    /**
     * @brief One of the six readings: Lorenz x, y, z, then Roessler x, y, z.
     * @param[in] k  0 .. 5
     * @return -1..1, the coordinate scaled by the attractor's extent and clamped
     */
    float chaosOut( int k ) const { return m_chaosOut[k % 6]; }
    /** @} */

    /**
     * @name Clock (Clock.h)
     * ---- clock (Clock.h). A host with a play head calls setHostClock() once per block, before
     * process(); MIDI clock messages arrive through midiClock*() (audio thread). Which of them
     * the engine follows is the ClockSource parameter; without either it runs its own tempo.
     * @{ */
    /**
     * @brief The host's transport for this block.
     * @param[in] bpm           its tempo
     * @param[in] beatPosition  its position in quarter notes
     * @param[in] playing       whether it is running
     */
    void setHostClock( double bpm, double beatPosition, bool playing )
    {
        m_hostBpm = bpm;
        m_hostBeat = beatPosition;
        m_hostPlaying = playing;
        m_hostSeen = true;
    }
    /**
     * @brief A MIDI clock tick.
     *
     * one 0xF8; the interval may be 0 when unknown. Twenty-four to a quarter; the tempo settles
     * over a beat's worth of ticks so jitter does not wobble every synced LFO, the beat advances
     * by a twenty-fourth while running, and the silence timer restarts.
     * @param[in] secondsSinceLastTick  the interval, or 0 when it is not known (the tempo is then left)
     */
    void midiClockTick( double secondsSinceLastTick );
    /** @brief MIDI Start (0xFA): the beat goes back to zero and the clock runs. */
    void midiClockStart();
    /** @brief MIDI Continue (0xFB): the clock runs from where it stood. */
    void midiClockContinue();
    /** @brief MIDI Stop (0xFC): the clock stops; the beat keeps its position. */
    void midiClockStop();
    /** @} */
    /**
     * @name What the engine is following right now, for displays.
     * @{ */
    /** @brief The tempo in force. @return BPM */
    double tempo() const { return m_tempoOut.load( std::memory_order_relaxed ); }
    /** @brief The beat position in force. @return quarter notes */
    double beatPosition() const { return m_beatOut.load( std::memory_order_relaxed ); }
    /** @brief Whether the clock in force is running. @return true while it counts */
    bool clockRunning() const { return m_runningOut.load( std::memory_order_relaxed ); }
    /** @} */

    /**
     * @name Modulation
     * ---- modulation (message thread for the setters; see Modulation.h for the text forms)
     * The matrix rows and the envelope shapes are data, published the way the route and the user
     * scale are: written into a pending copy and picked up at the next block.
     * @{ */
    /** @brief Back to nothing: the matrix cleared, the six envelopes back to default */
    void resetModulation();
    /**
     * @brief Loads a preset's modulation: the mod and envs fields of a preset
     *
     * Cleared, filled and announced once at the end, under the lock. The envs field holds the six
     * modulation envelopes and then the four sources' own, separated by '~'.
     * @param[in] p  the preset
     * @return false when a field did not parse (what parsed is kept)
     */
    bool applyPresetModulation( const Preset &p );
    /** @} */
private:
    /**
     * @brief take the pending matrix and shapes (message thread waits)
     *
     * A spin on m_modLock. Everything that writes into the pending copies has to hold it, because
     * the audio thread copies the very bytes the parser writes (EngineControl.cpp).
     * @pre called on the message thread
     */
    void lockModulation();
    /** @brief Releases the lock lockModulation() took. */
    void unlockModulation();
    /** @brief clear without announcing; call with the lock held -- the matrix emptied, the six envelopes and the four source envelopes back to their default shapes */
    void clearPendingModulation();
    /** @brief announce, once everything is written; with the lock held -- bumps m_modVersion, and the audio thread copies at the top of its next block */
    void publishModulation();

public:
    /**
     * @brief Replaces the matrix from its text form (message thread, under the lock) and publishes it.
     * @param[in] text  the rows (ModMatrix::parse)
     * @return false when the text does not parse; nothing is published then
     * @pre called on the message thread
     */
    bool setModMatrixText( const char *text );
    /**
     * @brief The edited matrix as text.
     * @param[in,out] buf  the buffer
     * @param[in]     cap  its size in bytes
     * @return characters written, 0 when it did not fit
     */
    int writeModMatrix( char *buf, size_t cap ) const { return m_matrixPending.write( buf, cap ); }
    /** @brief The matrix as edited (the pending copy, what the editor shows). @return the rows */
    const ModMatrix &modMatrix() const { return m_matrixPending; }
    /**
     * @brief Replaces one modulation envelope's shape from its text form and publishes it (message thread).
     * @param[in] index  0 .. NumModEnvs - 1
     * @param[in] text   the shape (ModEnv::parse)
     * @return false for an index outside the six or a text that does not parse
     * @pre called on the message thread
     */
    bool setEnvShape( int index, const char *text );
    /**
     * @brief One modulation envelope's edited shape as text.
     * @param[in]     index  0 .. NumModEnvs - 1
     * @param[in,out] buf    the buffer
     * @param[in]     cap    its size in bytes
     * @return characters written; 0 for an index outside the six or a text that did not fit
     */
    int writeEnvShape( int index, char *buf, size_t cap ) const;
    /**
     * @brief One modulation envelope's shape as edited.
     * @param[in] index  0 .. NumModEnvs - 1, clamped
     * @return the pending shape
     */
    const ModEnv &envShape( int index ) const
    {
        return m_envPending[index < 0 ? 0 : ( index >= NumModEnvs ? NumModEnvs - 1 : index )];
    }
    /**
     * @brief Each source's own envelope shape, for a slot whose Env is Own: the same text form, read as a
     *        level from 0 (silent) to 1.
     *
     * Travels after the six in a preset's envelope field (Presets.h).
     * @param[in] slot  0 .. Slots - 1
     * @param[in] text  the shape (ModEnv::parse)
     * @return false for a slot outside the four or a text that does not parse
     */
    bool setSrcEnvShape( int slot, const char *text );
    /**
     * @brief One source's edited shape as text.
     * @param[in]     slot  0 .. Slots - 1
     * @param[in,out] buf   the buffer
     * @param[in]     cap   its size in bytes
     * @return characters written; 0 for a slot outside the four or a text that did not fit
     */
    int writeSrcEnvShape( int slot, char *buf, size_t cap ) const;
    /**
     * @brief One source's shape as edited.
     * @param[in] slot  0 .. Slots - 1, clamped
     * @return the pending shape
     */
    const ModEnv &srcEnvShape( int slot ) const
    {
        return m_srcEnvPending[slot < 0 ? 0 : ( slot >= Slots ? Slots - 1 : slot )];
    }
    /**
     * @brief For the editor's playhead: where the loudest voice is reading a slot's entrance shape
     *        (seconds of the shape) and the gain the slot has from its entrance.
     *
     * The gain is written
     * whenever a voice sounds; the result says whether the slot is following a shape at all.
     * @param[in]  slot          0 .. Slots - 1
     * @param[out] shapeSeconds  receives the time in the shape, in the shape's own seconds (negative when no shape is
     *                           followed)
     * @param[out] gain          receives the slot's entrance gain, 0 .. 1
     * @return true when a voice sounds and the slot follows a shape
     */
    bool displaySlotEnv( int slot, float &shapeSeconds, float &gain ) const;
    /**
     * @brief For the displays: the current value of every source, and each LFO's phase.
     * @param[in] source  a ModSource as an int; anything out of range reads as 0
     * @return the source's value this block, -1..1
     */
    float modSource( int source ) const { return ( source >= 0 && source < NumModSources ) ? m_modSrc[source] : 0.0f; }
    /**
     * @brief How fast the Beat source is turning, in hertz: zero when the chord is in tune.
     * @return the followed beat rate, Hz
     */
    float beatRate() const { return m_beatHz; }
    /**
     * @brief One LFO's phase.
     * @param[in] i  0 .. NumLfos - 1, clamped
     * @return 0..1
     */
    float lfoPhase( int i ) const { return m_lfo[i < 0 ? 0 : ( i >= NumLfos ? NumLfos - 1 : i )].phase(); }
    /**
     * @brief One running LFO, for shapeAt() with its live random material.
     * @param[in] i  0 .. NumLfos - 1, clamped
     * @return the LFO
     */
    const Lfo &lfo( int i ) const { return m_lfo[i < 0 ? 0 : ( i >= NumLfos ? NumLfos - 1 : i )]; }
    /**
     * @brief Loudness of what is leaving the instrument, to BS.1770.
     *
     * Any thread; the numbers are
     * written once a block and read as a snapshot.
     *
     * @return the meter's reading (LoudnessMeter::read, which computes the gated figures on the spot)
     */
    LoudnessReading loudness() const { return m_loudness.read(); }
    /** @brief Starts the loudness measurement over. */
    void resetLoudness() { m_loudness.reset(); }
    /**
     * @brief One modulation envelope's clock, for the editor's playhead.
     *
     * Each modulation envelope has its own clock, because Sustain Loop stops one of them where
     * the others keep running. Index-safe like the rest of these display accessors.
     * @param[in] i  0 .. NumModEnvs - 1, clamped
     * @return seconds since the phrase began, before the envelope's Time scaling
     */
    float envTime( int i = 0 ) const
    {
        return static_cast<float>( m_envTime[i < 0 ? 0 : ( i >= NumModEnvs ? NumModEnvs - 1 : i )] );
    }
    /**
     * @brief How much the matrix is currently adding to a parameter, in that parameter's own units.
     * @param[in] id  the parameter
     * @return the offset this block, 0 when nothing is routed at it
     */
    float modAmount( ParamIdE id ) const { return m_modOut[static_cast<int>( id )]; }
    /**
     * @brief Partial amplitudes of the loudest sounding voice, for the oscillator display.
     *
     * Returns how
     * many were written, 0 when nothing sounds. Message thread, no synchronisation (see Voice.h).
     * @param[out] out       receives the amplitudes
     * @param[in]  maxCount  room in out
     * @return how many were written, 0 when nothing sounds
     * @pre called on the message thread
     */
    int displayPartials( float *out, int maxCount ) const;
    /** @brief The loudest voice's pitch. @return that voice's frequency in Hz, 0 when nothing sounds */
    float displayFrequency() const;
    /**
     * @brief The same voice's slot bank (Additive / Wavetable in a slot) and its grains (Texture).
     * @param[in]  slot      0 .. Slots - 1
     * @param[out] out       receives the slot's partial amplitudes
     * @param[in]  maxCount  room in out
     * @return how many were written, 0 when nothing sounds
     */
    int displaySlotPartials( int slot, float *out, int maxCount ) const;
    /**
     * @brief Where that slot is reading its table right now -- the knob, the matrix and the slot's own
     *        Pos Drift together.
     *
     * -1 when nothing sounds or the slot plays no table: the display then
     * falls back to the knob, which is all it ever knew before.
     * @param[in] slot  0 .. Slots - 1
     * @return the table position 0..1, or -1
     */
    float displaySlotPosition( int slot ) const;
    /**
     * @brief The loudest voice's grains in a Texture slot, for the display.
     * @param[in]  slot      0 .. Slots - 1, clamped
     * @param[out] out       receives one entry per live grain
     * @param[in]  maxCount  room in out
     * @return how many were written; 0 when nothing sounds or the slot has no clip
     */
    int displayGrains( int slot, SourceSlot::GrainInfo *out, int maxCount ) const;
    /** @var float VoiceStage::m_pan
     *  @brief pan -1..1 */
    /** @var float VoiceStage::m_distance
     *  @brief distance 0 near .. 1 far */
    /** @var float VoiceStage::m_level
     *  @brief envelope level */
    /** @var int VoiceStage::m_note
     *  @brief the MIDI note */
    /** @var int VoiceStage::m_owner
     *  @brief owner (0 keys, 1 brain; 2 the second conductor, 3 a near event) */
    /** @brief One voice's place for the stage picture, as voiceStage() fills it. */
    struct VoiceStage
    {
        float m_pan, m_distance, m_level;
        int   m_note, m_owner;
    };
    /**
     * @brief Every sounding voice's place, for the stage picture: pan -1..1, distance 0 near .. 1 far,
     *        envelope level, note, owner (0 keys, 1 brain, 2 the second conductor, 3 a near event).
     *
     * Returns how many were written.
     * @param[out] out       receives the places
     * @param[in]  maxCount  room in out
     * @return how many were written
     */
    int voiceStage( VoiceStage *out, int maxCount ) const;
    /** @brief The parts of the sound a visualiser is told about (scoreLayers()), in the protocol's order. */
    enum ScorePartE
    {
        SCORE_CONDUCTOR = 0,   ///< the first conductor's voices
        SCORE_SECOND,          ///< the second's
        SCORE_KEYS,            ///< the played notes
        SCORE_NEAR,            ///< the near layer's events
        SCORE_FOUNDATION,      ///< the Foundation and the Floor
        SCORE_CLOUD,           ///< the Cloud
        SCORE_COSMOS,          ///< the Cosmos
        SCORE_PARTS            ///< how many there are
    };
    /**
     * @brief The Foundation as a pedal (30.12.2026): under the harmonic frame it stands on the frame's centre whatever
     *        its Source says, and goes to a new centre in a dip instead of a slide.
     *
     * Two presets in three of the library have the Source Lowest, whose Foundation slides after the lowest voice with
     * its Glide (a median of 6.4 s). Over 118 three-hour logs of such presets' conductors it stood more than 35 cents
     * from its own tone 25 % of the time, in some 90 %, and on the centre 66 %, where the rule for the bass asks for
     * the centre alone under 100 Hz. On since that evening, by Rene's ear; off for comparisons. The Source speaks
     * where there is no frame.
     * @param[in] on  true: a pedal; false: the Source and the Glide as they are
     */
    void setGroundPedal( bool on ) { m_groundPedal = on; }
    /**
     * @brief The kinds of piece the conductors play (30.12.2026): ordinary ones, or the figures written out for deep and
     *        for mystic pieces (ClusterBrain::Figure), as far as the tuning holds them. From the next piece on; the
     *        first after reset() too.
     * @param[in] kind    0 ordinary, 1 Deep, 2 Mystic
     * @param[in] figure  only this one, 1 .. ClusterBrain::Figures, for tests and samples; 0: drawn
     */
    void setPieces( int kind, int figure = 0 )
    {
        m_pieceKindForced = kind;   // over the knob (Harmony)
        m_bp.m_pieceKind = m_bp2.m_pieceKind = kind;
        m_bp.m_figure = m_bp2.m_figure = figure;
    }
    /**
     * @brief How long this instrument is still heard before a journey's next step has taken over (JourneyPlayer::stay();
     *        31.12.2026): a piece that begins is cut to it, so that a step does not end in the middle of one. Audio
     *        thread, every block while a journey plays.
     * @param[in] seconds  that long from now; 0: nothing is known, the pieces are as long as they are drawn
     */
    void setStay( double seconds ) { m_bp.m_stay = m_bp2.m_stay = seconds; }
    /**
     * @brief Listens to the parts of the sound for scoreNotes() and scoreLayers(), or stops. Any thread. It changes not
     *        a sample; while it is off it costs nothing.
     * @param[in] on  whether to listen
     */
    void setScoreMeters( bool on )
    {
        if ( on && !m_scoreOn.load( std::memory_order_relaxed ) )   // no note before a block has said what it is heard at
            for ( auto &mul : m_scoreMul ) mul.store( 0.0f, std::memory_order_relaxed );
        m_scoreOn.store( on, std::memory_order_relaxed );
    }
    /**
     * @brief The notes that sound, for a visualiser (25.12.2026, ScoreNotes.h): the voices', and the Foundation's. Read
     *        like voiceStage(), without a lock.
     * @param[out] out   receives them
     * @param[in]  most  room in out
     * @return how many were written
     */
    int scoreNotes( ScoreNote *out, int most ) const;
    /**
     * @brief The parts of the sound as they stand, for the same.
     * @param[out] out  receives ScoreLayers entries
     */
    void scoreLayers( ScoreLayer *out ) const;
    /**
     * @brief A note begun or let go, as the stage's ticker shows it ("who plays", recentNotes(); 20.11.2026).
     *
     * Rene could not tell which part of the instrument had played a note he disliked: the conductor,
     * the second conductor or the near layer. The engine knows the owner of every note it starts.
     */
    struct TickerNote
    {
        double m_seconds = 0.0;   ///< when, on the engine's clock (seconds of audio since prepare())
        int    m_owner = 0;       ///< 0 a key, 1 the conductor, 2 the second conductor, 3 the near layer
        bool   m_on = false;      ///< it began (false: it was let go)
        int    m_note = -1;       ///< the MIDI note (a slide: where it goes)
        int    m_from = -1;       ///< a near Phrase's slide: the note it leaves; -1 for an onset or a release
        int    m_kind = -1;       ///< the near layer's: 0 a Note, 1 a Phrase, 2 a sequence step, 3 a ghost; -1 others
    };
    static constexpr int TickerSize = 32;   ///< notes the ticker's ring keeps (a power of two)
    /**
     * @brief The last notes begun, slid and let go, newest first: the stage's ticker. Any thread: the render
     *        thread writes them into a ring of atomics where the notes begin and end (startNote, startNearNote,
     *        stopNote, a slide, allNotesOff) and never locks or allocates; the same places feed the MIDI-out tap.
     * @param[out] out   receives them
     * @param[in]  most  room in `out` (at most TickerSize are kept)
     * @return how many were written
     */
    int recentNotes( TickerNote *out, int most ) const;
    /**
     * @brief Notes written into the ticker's ring since prepare(), for a reader that wants only the new ones.
     * @return the count
     */
    int tickerCount() const { return m_tickCount.load( std::memory_order_acquire ); }
    /**
     * @brief The last n (<= 4096) samples of the Cosmos return, mono, oldest first -- for its spectrum.
     * @param[out] out  receives the samples
     * @param[in]  n    how many, clamped to 0 .. 4096
     * @return how many were written
     */
    int cosmosTap( float *out, int n ) const;
    /**
     * @brief The same for the finished output, after the master gain and the clipper.
     * @param[out] out  receives the samples, mono, oldest first
     * @param[in]  n    how many, clamped to 0 .. OutTapLen
     * @return how many were written
     */
    int outputTap( float *out, int n ) const;

    /** @brief The scale in force, as the Scale parameter chose it. @return the scale */
    const FixedScale &scale() const { return *m_scale; }
    /**
     * @brief The Scala slot itself, whatever the Scale parameter happens to be pointing at: a preset
     *        chooses its own scale, and that must not be read as "the tuning the player loaded is gone".
     * @return the User (Scala) scale
     */
    const FixedScale &userScale() const { return m_scales[UserScaleIndex]; }
    /**
     * @brief The frequency a note is tuned to right now: the scale blended with 12-TET by Purity, the
     *        note's adaptive offset and the shared comma, the transpose, and the stretched octave
     *        (Engine.cpp explains each).
     * @param[in] note  MIDI note, 0 .. 127
     * @return Hz
     */
    double frequencyOf( int note ) const;
    /**
     * @brief The first conductor's harmonic frame, for the audit (25.11.2026, ClusterBrain::Frame).
     * @return the chord above the centre (bit k for k semitones), 0 without a frame
     */
    int frameChord() const { return m_brain.frameChord(); }
    /** @brief The leading conductor (ClusterBrain), for the audit's questions about its pieces. @return it */
    const ClusterBrain &conductor() const { return m_brain; }
    /**
     * @brief The frame's centre, for the audit.
     * @return MIDI, -1 without a frame
     */
    int frameCentre() const { return m_brain.frameCentre(); }
    /** @brief The rate prepare() was given. @return Hz */
    double sampleRate() const { return m_sr; }

    /**
     * @name Observers for the GUI (approximate, lock-free).
     * @{ */
    /** @brief Voices sounding at the end of the last block. @return 0 .. MaxVoices */
    int activeVoices() const { return m_activeVoices.load( std::memory_order_relaxed ); }
    /**
     * @brief Every strike the instrument has played since it was prepared, keys and conductor together.
     * @return the count, summed over the voices
     */
    unsigned strikesFired() const
    {
        unsigned n = 0;
        for ( const auto &v : m_voices ) n += v.strikes();
        return n;
    }
    /** @brief The first conductor's root at the end of the last block. @return the MIDI note */
    int brainRoot() const { return m_brainRoot.load( std::memory_order_relaxed ); }
    /** @} */
    /**
     * @brief Both conductors fill their clusters now rather than at their event rate.
     *
     * Used when this
     * engine takes over from one that was already sounding; see ClusterBrain::requestFill.
     */
    void requestBrainFill()
    {
        m_brain.requestFill();
        m_brain2.requestFill();
    }
    /**
     * @brief Read out and hand over what the conductors are holding; see ClusterBrain::adopt.
     *
     * The two
     * are kept apart: the background conductor's cluster belongs to the background.
     * @param[out] notes   receives the cluster's notes
     * @param[out] vels    receives their velocities
     * @param[in]  second  false for the first conductor, true for the background one
     * @return how many notes were written
     */
    int soundingCluster( int *notes, float *vels, bool second = false ) const
    {
        return ( second ? m_brain2 : m_brain ).soundingNotes( notes, vels );
    }
    /**
     * @brief Takes a cluster over from the engine that is leaving (message thread, before this one is
     *        heard): the notes are started as the conductor's own would be, already a minute old so
     *        their Bloom and source delays are past, and the conductor keeps filling when the cluster
     *        is thinner than its density asks (EngineRender.cpp).
     * @param[in] notes   the notes soundingCluster() read out
     * @param[in] vels    their velocities
     * @param[in] count   how many
     * @param[in] second  false for the first conductor, true for the background one
     * @param[in] hz      the pitch each note sounds at in the engine that is leaving, or nullptr: then every note is
     *                    taken as it is. With it (28.11.2026) only the common tones are: the notes this engine's
     *                    tuning plays within 15 cents of that pitch, decided at this engine's first block (its tuning
     *                    is read there); the rest is not taken, and the conductor fills its own chord instead.
     * @pre called on the message thread
     */
    void adoptCluster( const int *notes, const float *vels, int count, bool second = false,
                       const double *hz = nullptr );
    /**
     * @brief The key the conductor has found itself in, measured from what has been sounding and
     *        for how long.
     *
     * Read on the message thread for the panel; never set from outside.
     * @return the estimate (ClusterBrain::estimatedKey)
     * @pre called on the message thread
     */
    KeyEstimate brainKey() const { return m_brain.estimatedKey(); }
    /**
     * @brief The arc's value when it follows the clock instead of its own drift: the night's bottom at
     *        four in the morning, its top at four in the afternoon, a cosine between.
     *
     * Pure, so the
     * selftest can hold it to that.
     * @param[in] hourOfDay  0 .. 24
     * @return -1 at four in the morning, 1 at four in the afternoon
     */
    static float clockArcValue( double hourOfDay )
    {
        return static_cast<float>( -std::cos( TwoPiD * ( hourOfDay - 4.0 ) / 24.0 ) );
    }
    /** @brief The arc as the engine reads it this block, before the Amount. @return -1..1 */
    float arcNow() const { return m_arcOut; }
    /**
     * @name The beat rate, the arc's lean and the guard
     * The beat rate the BEAT source is following, the arc's current lean on the harmony, and the
     * factor the fluctuation guard is applying to the purity drift. For the panel and the tests.
     * @{ */
    /** @brief The beat rate the BEAT source follows. @return Hz, 0 when the chord is in tune */
    float beatHz() const { return m_beatHz; }
    /** @brief The arc's lean on the harmony. @return arc times Arc Harmony, -1..1 */
    float arcLean() const { return m_arcLean; }
    /** @brief What the fluctuation guard is doing to the purity drift. @return the factor, 0 .. 2, 1 for nothing */
    float guardFactor() const { return m_guardFactor; }
    /** @} */
    /**
     * @name The conductor's homeostat and the comma
     * The conductor's homeostat lean and its measured interval entropy, and the adaptive
     * intonation's common offset in cents. For the panel and the tests.
     * @{ */
    /** @brief The homeostat's lean. @return ClusterBrain::lean */
    float brainLean() const { return m_brain.lean(); }
    /** @brief The measured interval entropy. @return bits (ClusterBrain::entropyBits) */
    float brainEntropyBits() const { return m_brain.entropyBits(); }
    /** @brief The adaptive intonation's shared offset. @return cents */
    double commaCents() const { return m_commaCents; }
    /** @} */
    /**
     * @name For the panel's Tuning and Coherence displays
     * For the panel's Tuning and Coherence displays: the timbre's partial template (the roughness
     * curve is drawn from it), the tide's current offset in cents, the conductor's deja-vu ring
     * and its cascade excitation.
     * @{ */
    /** @brief The partial template the conductor judges intervals with. @return amplitudes and ratios of the current timbre */
    const BrainSpectrum &brainSpectrum() const { return m_brainSpec; }
    /**
     * @brief Which of the two conductors an address is, for a tool reading ClusterBrain::M_Ear (plan B1).
     * @param[in] b  the conductor a report came from
     * @return 1 for the foreground conductor (m_brain), 2 for Brain 2, 0 for neither
     */
    int conductorIndex( const ClusterBrain *b ) const { return b == &m_brain ? 1 : ( b == &m_brain2 ? 2 : 0 ); }
    /** @brief The tide's current offset. @return cents */
    float tideNow() const { return m_tide * m_tideDrift.value(); }
    /**
     * @brief One entry of the conductor's deja-vu ring.
     * @param[in] i  the slot
     * @return the note (ClusterBrain::ringNote)
     */
    int brainRingNote( int i ) const { return m_brain.ringNote( i ); }
    /** @brief Where the deja-vu ring is writing. @return the slot (ClusterBrain::ringPos) */
    int brainRingPos() const { return m_brain.ringPos(); }
    /** @brief The cascade's excitation right now. @return the Hawkes intensity, 0 and up */
    float brainExcitation() const { return static_cast<float>( m_brain.excitation() ); }
    /** @} */
    /** @brief Whether the arc follows the clock. @return the Arc Clock parameter as read this block */
    bool arcClockOn() const { return m_arcClock; }
    /** @brief The hour the arc is following. @return 0 .. 24, fractional */
    double clockHour() const { return m_clockHour; }
    /**
     * @brief Pin the hour the arc follows instead of asking the operating system.
     *
     * An instrument that
     * knows what time it is cannot be measured: five hundred presets in the library have the arc
     * clock on, and their descriptors came out different every time the pass ran, because the
     * sound really was different at four in the afternoon and at midnight. The measurement pins
     * it; playing does not (-1 = the wall clock, as always).
     * @param[in] h  the hour, 0 .. 24, or -1 for the wall clock
     */
    void setClockHourOverride( double h ) { m_clockHourOverride = h; }
    /**
     * @brief The offset, in cents, that tunes `note` pure against what is sounding now (0 if nothing is).
     *
     * Against every sounding voice the interval is reduced to an octave and matched to the nearest
     * small-integer ratio, the offsets weighted by the ratio's simplicity, capped at thirty cents
     * (Engine.cpp). Raw: frequencyOf() scales it by the Adapt amount.
     * @param[in] note  MIDI note, 0 .. 127
     * @return cents, -30 .. 30
     */
    float adaptiveOffset( int note ) const;
    /**
     * @brief What Match would make of partial h (1-based) against the current scale: the ratio to f0.
     *
     * The degree of the scale nearest to the partial, counted in periods from the fundamental; the
     * plain harmonic for the timbre scale, which is itself computed from the spectrum.
     * @param[in] h  the partial, 1-based
     * @return its ratio to the fundamental
     */
    double matchedPartialRatio( int h ) const;
    /** @brief The arc times its Amount, as the panel draws it (any thread). @return -1..1 */
    float arcValue() const { return m_arcValue.load( std::memory_order_relaxed ); }
    /**
     * @brief Which notes were sounding at the end of the last block (any thread, from two 64-bit masks).
     * @param[in] out  receives a flag per MIDI note
     */
    void soundingNotes( bool ( &out )[128] ) const;
    /**
     * @brief Distance (0 near .. 1 far) of the voice sounding `note`, or -1 if none.
     * @param[in] note  MIDI note, 0 .. 127
     * @return the distance, or -1
     */
    float noteDistance( int note ) const;
    /**
     * @brief Envelope level (0..1) of the loudest voice on `note`, 0 if none.
     * @param[in] note  MIDI note, 0 .. 127
     * @return the level, 0 for none or a note out of range
     */
    float noteLevel( int note ) const
    {
        return ( note >= 0 && note < 128 ) ? m_noteLevel[note].load( std::memory_order_relaxed ) : 0.0f;
    }

private:
    /**
     * @brief Who started a voice: the keys, the first conductor, the background conductor or a near
     *        event (OwnerMidi 0, OwnerBrain 1, OwnerBrain2 2, OwnerNear 3). A note is stopped by its
     *        owner alone, and the slot roles reckon the keys, the two conductors and the near
     *        events as three separate groups.
     */
    enum OwnerE
    {
        OWNER_MIDI = 0,
        OWNER_BRAIN = 1,
        OWNER_BRAIN2 = 2,
        OWNER_NEAR = 3
    };
    /**
     * @brief The voice a note goes into: the one already sounding that note for that owner, else a
     *        free one, else the quietest releasing one, else the oldest.
     * @param[in] note   MIDI note
     * @param[in] owner  an Owner
     * @return never null
     */
    Voice *allocate( int note, int owner );
    /**
     * @name The near layer
     * The near layer: an event's note started on the near source, what the scheduler asks for,
     * the places of the notes for the slot roles, and the scheduler stepped with what it needs
     * to know -- from the render and from the audit alike.
     * @{ */
    /**
     * @brief A near event's note: on the near source, with the event's shape, never a strike unless the
     *        section has one, and placed by the scheduler rather than by the dice; the event's clip is
     *        picked from the pool here, never the one just played.
     * @param[in] e  the event (type On)
     */
    void startNearNote( const NearNote &e );
    /**
     * @brief Carries out one scheduler event: On starts a near note, Off stops it, Glide slides every
     *        held near voice to the new note, Move sends them to a new distance.
     * @param[in] e  the event
     */
    void nearEmit( const NearNote &e );
    /**
     * @brief Every sounding note's place in its group, for the slot roles.
     *
     * Releasing notes hand theirs on: they are left out of the reckoning, so the note above a bass
     * that is fading becomes the lowest while the bass is still audible, which is when the ear
     * wants the cello to move up to it (Engine.cpp).
     */
    void updatePlaces();
    /**
     * @brief Steps the near scheduler with what it needs to know -- the root, the cluster, the
     *        excitation, the silence, the root's age, the tempo, the time since the last onset and
     *        whether a background voice is releasing -- and passes what the foreground asks of the
     *        background on: no new onset while a Note or a Phrase speaks, the root held and the pace
     *        halved under a sequence.
     * @param[in] dt    seconds in this control block
     * @param[in] emit  receives the scheduler's events (nearEmit() in the render, a recorder in the audit)
     * @tparam EmitFn  callable as emit(const NearNote&)
     */
    template <class EmitFnT>
    void stepNear( double dt, EmitFnT &&emit )
    {
        NearInputs in;
        in.m_root = m_brain.root();
        float vels[ClusterBrain::Slots];
        in.m_count = m_brain.soundingNotes( in.m_cluster, vels );
        {
            // The second conductor's notes are part of the chord too (19.11.2026). Only the first's were
            // handed over, and under Steel Span, whose second conductor holds the low fifth, 42 % of a
            // sequence's notes rubbed against it: a B chosen as the fourth over F# was a whole tone from
            // the C# below it, which the scheduler never saw.
            int       more[ClusterBrain::Slots];
            const int n2 = m_brain2.soundingNotes( more, vels );
            for ( int i = 0; i < n2 && in.m_count < ClusterBrain::Slots; ++i )
            {
                bool have = false;
                for ( int k = 0; k < in.m_count; ++k ) have = have || in.m_cluster[k] == more[i];
                if ( !have ) in.m_cluster[in.m_count++] = more[i];
            }
        }
        in.m_excitation = m_brain.excitation();
        // one soloist at a time: neither preset of an album step begins a near event while the other one has the lead
        in.m_silence = m_brain.inSilence() || m_stepPart != StepPartE::NONE;
        in.m_rootAge = m_brain.rootAgeSeconds();
        in.m_bpm = m_bpm;
        in.m_sinceOnset = m_brain.sinceOnset();
        in.m_frameCentre = m_brain.frameCentre();   // the harmonic frame (25.11.2026)
        in.m_frameChord = m_brain.frameChord();
        in.m_welcome = m_brain.pieceNear();   // the foreground comes in episodes (31.12.2026)
        in.m_fadeCount = std::min( m_fadeHeardCount, 24 );   // a crossfade's leaving notes (setFadeHeard, 27.11.2026)
        for ( int k = 0; k < in.m_fadeCount; ++k ) in.m_fadeHz[k] = m_fadeHeard[k];
        {   // where the near source plays a note: its ratio and its octave (27.11.2026)
            const SlotParams &ns = m_vpNear.m_slot[Slots - 1];
            in.m_sourceRatio = SlotRatios[clampv( ns.m_ratio, 0, NumSlotRatios - 1 )] *
                               std::pow( 2.0, static_cast<double>( clampv( ns.m_octave, -2, 2 ) ) );
        }
        for ( const auto &v : m_voices )
            if ( v.isActive() && v.isReleasing() && v.owner() != OWNER_NEAR && v.owner() != OWNER_MIDI )
            {
                in.m_releasing = true;
                break;
            }
        m_near.update(
            dt, m_np, in, [this]( int n ) { return frequencyOf( n ); },
            [this]( double fa, double fb ) { return m_bp.consonanceOf( fa, fb ); }, emit );
        // What the foreground asks of the background: no new onset while a Note or a Phrase
        // speaks (and for a moment after), the root held and the pace halved under a sequence.
        const bool onsets = m_near.holding(), seq = m_near.sequenceRunning();
        m_brain.holdOnsets( onsets || m_stepHolds[0] );
        m_brain2.holdOnsets( onsets || m_stepHolds[1] );
        const bool follows = m_stepPart == StepPartE::FOLLOWS && m_threadTaken;   // the root is the leaving engine's
        m_brain.holdRoot( seq || follows );
        m_brain2.holdRoot( seq || follows );
    }
    /** @} */
    /**
     * @brief Starts a voice on a note for an owner: the phrase clock and Retrigger LFOs restart when it
     *        arrives into silence, the adaptive offset is decided, the strike coin thrown for the
     *        conductor's notes, the place among the owner's notes set, and portamento applied to a key.
     *
     * `ageSeconds` is how long this note is to be treated as having been sounding already. It is
     * zero for a note that is played and only set where a cluster is handed from one engine to
     * another at a preset change: the note is not new there, it is the same note on another
     * instrument, and starting its Bloom and its source delays from zero would make the arriving
     * preset take half a minute to become itself.
     * @param[in] note        MIDI note, 0 .. 127
     * @param[in] velocity    0 .. 1
     * @param[in] owner       an Owner
     * @param[in] distance    0 near .. 1 far, the voice's plane
     * @param[in] ageSeconds  see above; 0 for a new note
     */
    void startNote( int note, float velocity, int owner, float distance, float ageSeconds = 0.0f );
    /**
     * @brief Releases every voice sounding a note for an owner, and hands its place on.
     * @param[in] note   MIDI note
     * @param[in] owner  an Owner
     */
    void stopNote( int note, int owner );
    /**
     * @brief Turns the parameter atomics into this block's structures: every effective parameter through
     *        the Inertia glide and the matrix offset into m_vp, m_bp, m_bp2, m_np, m_vpNear and the effects'
     *        setters; the Match ratios, the conductor's spectrum, the timbre scale, the tuning, the seed.
     *        Once per block, after stepModulation() (EngineControl.cpp).
     */
    void readParams();
    /**
     * @brief The signal path for one chunk of at most m_maxBlock samples: the conductors and the near
     *        scheduler stepped per control block, the voices rendered onto the two planes, and the
     *        planes through blur, ensemble, delays, cloud, Cosmos, Memory, reverbs, room, feedback,
     *        Foundation, body, mid/side, DC blockers, Patina, subsonic, master and clipper into L/R,
     *        the stems and the output tap alongside (EngineRender.cpp).
     * @param[in,out] L  left output for this chunk
     * @param[in,out] R  right output for this chunk
     * @param[in]     n  samples in the chunk
     */
    void renderChunk( float *L, float *R, int n );

    std::atomic<float> m_params[NumParams];   ///< the parameters as the host set them, in their own units
    /** @var std::atomic\<float\> m_slotA[NumParams]
     *  @brief morph slot A's snapshot */
    std::atomic<float> m_slotA[NumParams], m_slotB[NumParams];   ///< m_slotB: morph slot B's snapshot
    std::atomic<bool>  m_slotSet[2]{ false, false };             ///< chosen, or still following the knobs
    std::atomic<float> m_morphCur{ 0.0f };                       ///< the gliding morph position, 0 (A) .. 1 (B)
    /**
     * @name Preset map blend
     * Preset map blend (audio thread writes, host reads)
     * @{ */
    std::atomic<float> m_blendCur[NumParams];   ///< where each parameter's glide towards the blend stands
    std::atomic<bool>  m_blendActive{
        false
    };   ///< the map is on and its vectors are ready: the blend overrides the parameters
    float m_blendTarget
        [NumParams] = {};   ///< the blend of the presets around the cursor, recomputed when the cursor moves
    /**
     * @brief The map's step, once per block: engages when MapActive is on and the map is ready (starting
     *        from what sounds now), recomputes the blended target when the cursor moved, and glides every
     *        parameter towards it with the Morph Glide time constant, in the skewed domain.
     * @param[in] n  samples in the block
     */
    void updateBlend( int n );
    /** @} */
    Voice m_voices[MaxVoices];   ///< the voices
    /** @var ClusterBrain m_brain
     *  @brief the first conductor */
    ClusterBrain m_brain,
        m_brain2;              ///< m_brain2: the background conductor, its root a fixed interval from the first's
    BrainParams       m_bp2;   ///< the background conductor's parameters, filled by readParams()
    float             m_brain2Depth = 0.9f;       ///< the background conductor's plane as a share of Depth
    float             m_layerDepth = 0.0f;        ///< how much of a note's plane comes from its role, not the draw
    float             m_cloudToNear = 0.0f;       ///< how much of the cloud comes back in front rather than behind
    int               m_brain2Interval = 0;       ///< keys between the two conductors' roots (Interval, in semitones)
    bool              m_brain2On = false;         ///< the background conductor runs
    int               m_brainQuant = 0;           ///< SyncDiv: the conductor's decisions land on the grid
    std::atomic<bool> m_autoStepAsked{ false };   ///< the Step trigger, from the panel or a controller
    bool              m_autoStepWas = false;      ///< the parameter's previous state, for the rising edge
    /** @var double m_quantAcc
     *  @brief seconds held back for the quantised conductor, handed over at the next tick */
    double   m_quantAcc = 0.0,
             m_lastBeat = 0.0;     ///< m_lastBeat: the beat position at the previous control block, for the tick
    float    m_bendRange = 2.0f;   ///< semitones a full bend moves
    Ensemble m_ensemble;           ///< the near bus's ensemble
    /** @var StereoDelay m_delay
     *  @brief the first delay on the near bus */
    StereoDelay m_delay, m_delay2;   ///< m_delay2: the second, in series after the first
    LongLoop    m_loop;              ///< the long loop (loop_*, 20.10.2026)
    float       m_loopMix = 0.0f;    ///< its mix onto the near plane
    float       m_loopToFar = 0.0f;  ///< and its send into the far plane
    Smoother    m_smLoopMix;         ///< smooths m_loopMix
    Smoother    m_smLoopToFar;       ///< smooths m_loopToFar
    GrainCloud  m_cloud;             ///< the granular cloud, fed from the near bus
    /** @var float m_delay2Mix
     *  @brief the second delay's share into the near bus */
    /** @var float m_delay2ToFar
     *  @brief the second delay's share into the far bus */
    float m_delay2Mix = 0.0f, m_delay2ToFar = 0.5f,
          m_cloudSend = 0.0f;   ///< m_cloudSend: the near bus's share into the cloud
    /** @brief The Memory: a parallel send off the near bus like the Cosmos, with its own two returns. */
    Memory m_memory;
    /** @var float m_memSend
     *  @brief the near bus's share into the Memory */
    /** @var float m_memReturn
     *  @brief the Memory's return into the near bus */
    float m_memSend = 0.0f, m_memReturn = 0.5f,
          m_memToFar = 0.4f;   ///< m_memToFar: the Memory's return into the far bus
    /** @var Smoother m_smMemSend
     *  @brief per-sample smoothing of m_memSend */
    /** @var Smoother m_smMemReturn
     *  @brief per-sample smoothing of m_memReturn */
    Smoother m_smMemSend, m_smMemReturn, m_smMemToFar;   ///< m_smMemToFar: per-sample smoothing of m_memToFar
    /** @var std::vector\<float\> m_memL
     *  @brief the Memory's send and return, left */
    std::vector<float> m_memL, m_memR;   ///< m_memR: the same, right
    /** @var Reverb m_nearReverb
     *  @brief the small room of the near plane */
    Reverb             m_nearReverb, m_farReverb;   ///< m_farReverb: the dark, wide hall of the far plane
    Diffuser           m_diffuser;                  ///< the diffusion ahead of the far reverb
    std::vector<float> m_coupleBuf;                 ///< the previous block's foreground, for the sympathetic coupling
    float              m_sympathy = 0.0f;           ///< how much of the foreground the voices hear of each other
    Unmask             m_unmask;                    ///< the background giving way to the foreground band by band
    /// The same for the convolution room's return (25.09.2026): the production guide ducks the
    /// main room under the near bus as well as the far hall, on the one Unmask knob.
    Unmask m_roomUnmask;
    /**
     * @name The guide's second round (25.09.2026)
     * The serial rooms, the far return's mid high-pass, the Foundation's ceiling, and the two
     * saturations of the master path that run at four times the rate.
     * @{ */
    float    m_roomToFar = 0.15f;       ///< To Far: the room's return into the far hall, 0 .. 0.5
    Smoother m_smRoomToFar;             ///< per-sample smoothing of m_roomToFar
    float    m_farMidLowcut = 300.0f;   ///< Mid Low Cut, Hz; at or below 21 it is off
    Svf      m_farMidHp;                ///< the far return's mid high-pass, second order
    float    m_subCeiling = -6.0f;      ///< Ceiling, dBFS at the output
    float    m_subPeak = 0.0f,          ///< the sub's peak envelope, instant up and half a second down
        m_subLimGain = 1.0f;            ///< the limiter's gain on the sub, smoothed
    Oversampler4 m_airOsL,              ///< @brief the air saturation ahead of the far hall, oversampled, left
        m_airOsR,                       ///< and right
        m_fbOsL,                        ///< @brief the feedback loop's saturation, oversampled, left
        m_fbOsR;                        ///< and right
    bool m_airOsOn = false,             ///< the air saturation ran in the last block
        m_fbOsOn = false;               ///< the feedback loop ran in the last block
    /** @} */
    HaasBand  m_haas;     ///< the Haas widening of the foreground
    EarlyRoom m_early;    ///< the room's early reflections, on the near bus
    Body      m_body;     ///< the resonant body the whole mix passes through
    Patina    m_patina;   ///< the master's age: wow, lost highs, a noise floor
    /** @var float m_bodyLevel
     *  @brief how much of the body's answer is added */
    float    m_bodyLevel = 0.0f, m_bodyPitch = 1.0f;   ///< m_bodyPitch: the body's pitch as a factor on the root
    Smoother m_smBody;                                 ///< per-sample smoothing of m_bodyLevel
    MidSide  m_midSide;                                ///< the mid/side stage: bass mono, side air, width, tilt
    ImageMatch m_image;   ///< the width per band toward Ultimae's and Polymorph's masters (image, Image.h)
    /** @brief The balance's ranges, dB of the whole (where they come from: prepare()): the lower edges. */
    static constexpr float BalanceLo[BalanceMatch::Bands] = { -14.2f, -8.2f, -10.0f, -14.0f, -21.2f, -30.2f };
    /** @brief And the upper ones. */
    static constexpr float BalanceHi[BalanceMatch::Bands] = { -7.6f, -5.4f, -5.6f, -9.3f, -14.9f, -19.5f };
    BalanceMatch m_balance;   ///< the tonal balance toward them (balance, Balance.h)
    TameHighs          m_tame;   ///< the highs over Robert Rich's calm recordings taken down (tame, Tame.h, 25.11.2026)
    /// The mids as the user chose them by ear (29.11.2026, hoerprobe2911 C): a bell at 775 Hz, Q 1.1, -6 dB after the
    /// tonal balance, which weighs power and by power found them only 1 .. 4 dB too loud -- by ear they carried
    /// 52 .. 61 % of the loudness against Robert Rich's 44 %.
    ToneEq             m_midDip;
    ToneEq::State      m_midDipState;   ///< its filters' memory
    float              m_midDipDb = -6.0f;   ///< its gain now: -6 dB times Balance (readParams)
    float              m_tameAmount = 1.0f;   ///< tame, read with the rest of the master
    FloorMatch   m_floorMatch;          ///< the Foundation's two voices set by the music (floor, Balance.h)
    float        m_floor = 0.0f;        ///< the Floor knob (0: the Foundation as its knobs set it)
    double       m_floorPhaseL = 0.0;   ///< the voice above the Foundation: its phase, left
    double       m_floorPhaseR = 0.0;   ///< and right
    double       m_floorOctave = 2.0;   ///< its frequency over the Foundation's (a power of two)
    float        m_floorSpread = 0.0f;        ///< Spread: how far the bass voice shares its power with fifth and octave
    float        m_floorFifthShare = 0.0f;    ///< the fifth's share of the bass voice's power now (glided)
    float        m_floorOctaveShare = 0.0f;   ///< the octave's
    double       m_floorSpreadTime = 0.0;     ///< seconds the spread has run: the clock of its wander
    double       m_floorFifthFold = 1.0;      ///< the power of two that puts the fifth between 100 and 215 Hz
    double       m_floorFifthPhaseL = 0.0;    ///< the fifth's phase, left
    double       m_floorFifthPhaseR = 0.0;    ///< and right
    double       m_floorOctavePhaseL = 0.0;   ///< the octave's phase, left
    double       m_floorOctavePhaseR = 0.0;   ///< and right
    int          m_controlPhase = 0;          ///< samples into the control step in progress, 0 .. ControlBlock - 1
    int          m_subWalk = 0;               ///< semitones the Foundation stands from the centre's tone (Bass Move)
    int          m_subWalkWanted = 0;         ///< where the frame wants it (ClusterBrain::frameBassOffset())
    bool         m_subWalkSet = false;        ///< m_subWalk has been read once
    bool         m_subJump = false;           ///< the Foundation takes its new tone at once: it is down
    bool         m_groundPedal = true;        ///< setGroundPedal()
    bool         m_subMoves = false;          ///< the pedal waits for the dip to take another tone
    float        m_subDuck = 1.0f;            ///< the dip's gain, 1 at rest
    float        m_floorPresence = 0.0f;   ///< it fades in when the floor is first heard (0 .. 1)
    std::vector<float> m_floorAL;       ///< the Foundation at a level of one, left
    std::vector<float> m_floorAR;       ///< and right
    std::vector<float> m_floorBL;       ///< the voice above it at a level of one, left
    std::vector<float> m_floorBR;       ///< and right
    std::vector<float> m_floorOL;       ///< the floor, both voices at their levels, left
    std::vector<float> m_floorOR;       ///< and right
    /**
     * @name Room (convolution) on the far plane
     * Room (convolution) on the far plane: level, source, pre-delay ring, tail low-pass
     * @{ */
    Convolver m_room;   ///< the convolution reverb
    /** @var bool m_userImpulse
     *  @brief a loaded impulse plays rather than the generated hall */
    bool  m_userImpulse = false, m_hasImpulseB = false;   ///< m_hasImpulseB: a second impulse is loaded for Room Morph
    float m_roomMorph = 0.0f;            ///< Room Morph as read this block (0 without a second impulse)
    Smoother m_smRoomMorph;              ///< the morph's glide, moved a block at a time
    float    m_masterGain = -6.0f;       ///< Master Gain in dB, through the matrix
    float    m_roomMaxSeconds = 60.0f;   ///< the longest impulse the room keeps, set before prepare()
    /** @} */
    /**
     * @name modulation
     * @{ */
    Lfo     m_lfo[NumLfos];       ///< the eight LFOs
    LfoSpec m_lfoSpec[NumLfos];   ///< their settings this block
    /** @var ModEnv m_envShape[NumModEnvs]
     *  @brief the six envelope shapes the audio thread reads */
    ModEnv m_envShape[NumModEnvs],
        m_envPending[NumModEnvs];       ///< m_envPending: the six as edited, copied over under the lock
    ModEnvSpec m_envSpec[NumModEnvs];   ///< the six envelopes' settings this block
    /**
     * @brief The sources' own envelopes, published with the six under the same lock.
     *
     * A fresh one rises to
     * the source's level over its first second (times Time) and stays there.
     */
    static constexpr const char *SrcEnvDefault = "0:0/1:1";
    /** @var ModEnv m_srcEnvShape[Slots]
     *  @brief the four sources' own shapes the audio thread reads */
    ModEnv     m_srcEnvShape[Slots], m_srcEnvPending[Slots];   ///< m_srcEnvPending: the four as edited
    ModEnvSpec m_srcEnvSpec[Slots];                            ///< the four sources' envelope settings this block
    /** @var ModMatrix m_matrix
     *  @brief the matrix the audio thread sums */
    ModMatrix        m_matrix, m_matrixPending;   ///< m_matrixPending: the matrix as edited
    std::atomic<int> m_modVersion{
        0
    };   ///< bumped by publishModulation(); the audio thread copies when it differs from m_modSeen
    /**
     * @brief Held by whoever is touching the pending matrix and shapes.
     *
     * The message thread waits for
     * it; the audio thread only tries, and leaves an edit in progress alone until the next block.
     */
    std::atomic_flag m_modLock = ATOMIC_FLAG_INIT;
    int              m_modSeen = 0;                  ///< the m_modVersion the audio thread last copied
    float            m_modSrc[NumModSources] = {};   ///< every source's value this block, -1..1
    float  m_modOut[NumParams] = {};     ///< what the matrix adds to each parameter this block, in its own units
    double m_envTime[NumModEnvs] = {};   ///< each envelope's clock, seconds since the phrase began
    bool   m_envHeld = false;            ///< a non-releasing voice sounds: the envelopes count as held
    float  m_randomPerNote = 0.0f;       ///< the RandomPerNote source: one draw per note
    bool   m_phraseStart = false;        ///< a note arrived into silence: envelopes and Retrigger LFOs restart
    /**
     * @brief The wheel: where it was put, and where the modulation has got to.
     *
     * A controller sends 128
     * steps and a step on a cutoff is audible, so what the matrix reads is the smoothed one.
     * m_wheelTarget is what setWheel() stored.
     */
    float         m_wheelTarget = 0.0f, m_wheel = 0.0f;   ///< m_wheel: the smoothed value the matrix reads (30 ms)
    BrainSpectrum m_brainSpec;   ///< the partial template the conductor judges intervals with (Timbre)
    /** @brief The stretched octave, in cents per octave away from the reference pitch (0 = exact 2:1). */
    float m_stretchCents = 0.0f;
    bool  m_stretchChanged = false;   ///< the stretch moved this block: the sounding voices retune
    /**
     * @brief The head's yaw in degrees, for the Headphones binaural mode: the whole field turns the
     *        other way so a source stays where it is in the room.
     *
     * Written from any thread.
     */
    std::atomic<float> m_headYawDeg{ 0.0f };
    /** @var std::atomic\<unsigned\> m_srcMute
     *  @brief The sources' mixer (setSourceMix): the muted slots as bits; m_srcSolo the soloed ones. Written from any
     *         thread, turned into VoiceParams::m_mix once per block (readParams). */
    std::atomic<unsigned> m_srcMute{ 0u }, m_srcSolo{ 0u };   ///< m_srcSolo: the soloed slots as bits
    /// The parts' gains from Mute and Solo (MixPartE), one step a block towards 0 or 1; the slots' entries stay 1,
    /// their fade is the voices' (VoiceParams::m_mix).
    float m_partGain[MIX_PARTS] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    /** @brief Moves m_partGain towards what Mute and Solo ask for; once per block, before the levels are read. */
    void stepMixParts();
    /**
     * @brief One step of every modulator, then the matrix summed into m_modOut.
     *
     * Once per block, before readParams(), so the values the parameters are read with already
     * carry the modulation: picks up a published edit (tried, never waited for), reads each LFO's
     * and envelope's settings with the previous block's modulation on them, steps them, fills the
     * rest of the source table (the Beat, the Lenia field and the attractors only when routed, the
     * cascade, the hands, the piece's own shape), and applies the matrix -- the performance
     * parameters excepted (EngineControl.cpp).
     * @param[in] dt  seconds in the block
     */
    void stepModulation( float dt );
    /** @} */
    /**
     * @name clock
     * clock: the three candidates and the one resolved for this block
     * @{ */
    /** @var double m_hostBpm
     *  @brief the host's tempo, from setHostClock() */
    double m_hostBpm = 0.0, m_hostBeat = 0.0;   ///< m_hostBeat: the host's beat position
    /** @var bool m_hostPlaying
     *  @brief the host's transport is running */
    bool m_hostPlaying = false, m_hostSeen = false;   ///< m_hostSeen: setHostClock() has been called at all
    /** @var double m_midiBpm
     *  @brief the tempo the MIDI clock ticks imply, smoothed */
    /** @var double m_midiBeat
     *  @brief the beat position counted from the ticks */
    double m_midiBpm = 0.0, m_midiBeat = 0.0,
           m_midiSilence =
               0.0;           ///< m_midiSilence: seconds since the last tick; past two the MIDI clock is not trusted
    int    m_midiTicks = 0;   ///< ticks received; the MIDI clock counts from twenty-four on
    bool   m_midiRunning = true;   ///< between Start/Continue and Stop
    double m_intBeat = 0.0;        ///< the internal clock's beat position
    /** @var double m_bpm
     *  @brief the tempo resolved for this block */
    double m_bpm = 90.0, m_beat = 0.0;   ///< m_beat: the beat position resolved for this block
    bool   m_running = true;             ///< whether the resolved clock runs
    /** @var std::atomic\<double\> m_tempoOut
     *  @brief m_bpm for the displays */
    std::atomic<double> m_tempoOut{ 90.0 }, m_beatOut{ 0.0 };   ///< m_beatOut: m_beat for the displays
    std::atomic<bool>   m_runningOut{ true };                   ///< m_running for the displays
    /**
     * @brief Resolves the clock for this block: the host's while ClockSource says so and one has been
     *        seen, the MIDI clock while it says so and ticks are arriving, otherwise the Tempo knob
     *        counting while Run is on; then publishes the three for the displays.
     * @param[in] dt  seconds in the block
     */
    void stepClock( double dt );
    /** @} */

    /** @var Route m_route
     *  @brief the route the audio thread walks */
    Route            m_route, m_routePending;   ///< m_routePending: the route as edited
    std::atomic<int> m_routeVersion{
        0
    };   ///< bumped by every edit; the audio thread copies when it differs from m_routeSeen
    int  m_routeSeen = 0;            ///< the m_routeVersion last copied
    bool m_routeWasActive = false;   ///< RouteActive at the previous block, for the start and stop edges
    /** @var float m_roomLevel
     *  @brief Room Level as read this block */
    /** @var float m_roomLevelCur
     *  @brief the same, glided per sample (50 ms) */
    float m_roomLevel = 0.0f, m_roomLevelCur = 0.0f,
          m_roomHighcut = 5000.0f;   ///< m_roomHighcut: the tail's low-pass corner, Hz
    float m_roomLowcut = 20.0f;      ///< the room's high-pass corner, Hz; at or below 21 it is off
    /** @var float m_roomHpL1
     *  @brief the room's high-pass, first stage, left */
    /** @var float m_roomHpR1
     *  @brief first stage, right */
    /** @var float m_roomHpL2
     *  @brief second stage, left */
    float m_roomHpL1 = 0.0f, m_roomHpR1 = 0.0f, m_roomHpL2 = 0.0f,
          m_roomHpR2 = 0.0f;   ///< m_roomHpR2: second stage, right
    /// Send Low Cut (25.09.2026) in front of the convolution room: the same second-order high-pass
    /// the two FDN reverbs carry on their inputs (Reverb::setSendLowcut), here on the room's send
    /// after its pre-delay, so that no reverb of the three is ever fed under it.
    Svf m_roomSendHpL,             ///< @brief the room send's high-pass, left
        m_roomSendHpR;             ///< the room send's high-pass, right
    float m_sendLowcut = 150.0f;   ///< Send Low Cut as read this block, Hz; 20 or less is off
    /**
     * @name Subsonic
     * Subsonic: two cascaded one-pole high-passes on the finished output, 24 dB/oct with the
     * master DC blocker in front of them. Zero hertz means the whole thing is skipped.
     * @{ */
    LoudnessMeter m_loudness;            ///< the meter on the finished output (loudness())
    float         m_subsonicHz = 25.0f;   ///< the -3 dB corner, Hz; 0 = off
    // The Subsonic, a fourth-order Butterworth high-pass: two second-order stages (29.11.2026; four one-poles before)
    Svf   m_subHpL[2];             ///< its two stages, left
    Svf   m_subHpR[2];             ///< its two stages, right
    float m_subHpHz = -1.0f;       ///< the corner the stages are set for (-1: to be set at the next readParams)
    /** @} */
    /** @var int m_roomSource
     *  @brief what the room hears: 0 the far sends, 1 the finished near bus */
    int  m_roomSource = 0,
         m_roomPreDelay = 0;   ///< m_roomPreDelay: the pre-delay in samples (the convolver's latency comes off it)
    long m_roomTailLeft = 0;   ///< samples the room keeps running after its level reached zero, so the tail can finish
    /** @var std::vector\<float\> m_roomInL
     *  @brief the room's input after the pre-delay, left */
    /** @var std::vector\<float\> m_roomInR
     *  @brief the room's input, right */
    /** @var std::vector\<float\> m_roomOutL
     *  @brief the convolver's output, left */
    /** @var std::vector\<float\> m_roomOutR
     *  @brief the convolver's output, right */
    /** @var std::vector\<float\> m_roomDelayL
     *  @brief the pre-delay ring, left (at least 320 ms) */
    std::vector<float> m_roomInL, m_roomInR, m_roomOutL, m_roomOutR, m_roomDelayL,
        m_roomDelayR;   ///< m_roomDelayR: the pre-delay ring, right
    /** @var int m_roomDelayW
     *  @brief the pre-delay ring's write position */
    int m_roomDelayW = 0, m_roomDelayMask = 0;   ///< m_roomDelayMask: the ring's length minus one
    /** @var float m_roomLpL
     *  @brief the tail low-pass's state, left */
    float m_roomLpL = 0.0f, m_roomLpR = 0.0f;   ///< m_roomLpR: the same, right
    /**
     * @name Cosmos path
     * Cosmos path (parallel send from the near bus) and the shimmer loop around the far reverb.
     * @{ */
    FreqShifter   m_shifter;     ///< the Cosmos frequency shifter
    CombResonator m_resonator;   ///< the Cosmos comb resonator on the root
    VowelFilter   m_vowel;       ///< the Cosmos vowel filter
    Nebula        m_nebula;      ///< the Cosmos spectral smear
    /** @} */
    /**
     * @name Blur, the tide, the turning far field
     * Blur on the near bus (a second Nebula), the pitch tide, the turning far field. Their
     * drifters run on a side stream so enabling them never moves the brain's dice.
     * @{ */
    Nebula   m_blur;             ///< the near bus's spectral smear
    float    m_blurMix = 0.0f;   ///< how much of the smeared near bus replaces the plain one
    Smoother m_smBlur;           ///< per-sample smoothing of m_blurMix
    /** @var Drifter m_tideDrift
     *  @brief the pitch tide's slow drift */
    Drifter m_tideDrift, m_rotDrift;   ///< m_rotDrift: the far field's slow rotation
    /** @var float m_tide
     *  @brief the tide's depth in cents */
    /** @var float m_tidePeriod
     *  @brief the tide's period in minutes */
    /** @var float m_farRotate
     *  @brief how far the far field turns */
    float m_tide = 0.0f, m_tidePeriod = 12.0f, m_farRotate = 0.0f,
          m_farWidth = 1.0f;   ///< m_farWidth: the far plane's width alone, 1 = as the reverb made it
    /** @} */
    /** @brief Envelopment: the far bus's low-mid side channel, between Bass Mono and 500 Hz. */
    float    m_envelop = 0.0f;
    Svf      m_envBell;     ///< the side channel's band, from Bass Mono to 500 Hz
    Smoother m_smEnvelop;   ///< per-sample smoothing of m_envelop
    /**
     * @brief Comodulation.
     *
     * The background's gain follows one slow random envelope, shared by every
     * band of it at once. Hall, Haggard and Fernandes (1984): a tone in a noise whose bands
     * rise and fall together is heard ten to fifteen decibels further down than in a noise
     * whose bands move independently -- comodulation masking release. The ear groups what
     * moves together into one object and hears past it. Nothing in the foreground follows
     * the envelope, so the foreground is what is heard past it.
     */
    float    m_comod = 0.0f;
    Smoother m_smComod;             ///< per-sample smoothing of m_comod
    Drifter  m_comodDrift;          ///< the shared random envelope, about nine new targets a second
    Rng      m_comodRng;            ///< the envelope's own stream
    bool     m_comodInit = false;   ///< the stream and the drifter have been seeded (on first use)
    Rng      m_auxRng;              ///< the side stream for the tide, the rotation and the Vector's wander
    /**
     * @brief The strike's own coin, on its own stream: drawn only when a chance below one asks for it,
     *        so an instrument that strikes on every note renders exactly as it did before there was a
     *        chance at all.
     *
     * (A draw taken from a shared stream would move every preset that follows.)
     */
    Rng m_strikeRng;
    /** @var float m_strikeChance
     *  @brief Strike Chance: the probability a conductor's note strikes */
    float m_strikeChance = 1.0f,
          m_strikeCluster = 0.0f;   ///< m_strikeCluster: how much the cascade's excitation weights that coin
    /**
     * @name The near layer (13.09.2026)
     * The near layer (13.09.2026): the scheduler, its parameters, and the voice parameters a near
     * event's voice renders with -- the sound preset's, with the four slots put out and the Near
     * Source in the last of them, and the section's own envelope, filter and strike.
     * @{ */
    NearEvents  m_near;                ///< the scheduler
    NearParams  m_np;                  ///< its parameters this block
    float       m_nearGain = 1.0f;     ///< fore_gain as a factor, read with the rest of the near layer
    bool        m_nightOn = true;      ///< fore_night, read with the rest of the near layer (on by default)
    std::atomic<float> m_guardFade{ 0.0f },   ///< @brief the night guard's row (setNearGuard): seconds of fade-in
        m_guardGainDb{ 0.0f };                ///< and the gain in dB
    int   m_guardEvent = -1;      ///< the event (m_near.events()) the guard below was decided for, -1 none yet
    bool  m_guardEvOn = false;    ///< @brief that event is guarded
    float m_guardEvFade = 0.0f,   ///< @brief its fade-in in seconds
        m_guardEvLevel = 1.0f;    ///< and its level, linear
    VoiceParams m_vpNear;            ///< what a near event's voice renders with
    bool        m_rolesUsed = false;   ///< any slot with a role other than All: the places are then kept
    /** @} */
    /**
     * @brief The excitation the cascade has been running at lately, so Cluster can weigh a note against
     *        the piece's own average rather than an absolute number: above it the strike grows likelier,
     *        below it rarer, and the count over an hour still follows Chance.
     *
     * Without this the lift
     * saturated -- at any excitation worth having, every note struck, which is what Chance is for.
     */
    double m_strikeExcAvg = 0.0;
    /**
     * @brief The same excitation as a smoothed signal (the modulation source `cascade`) and its slow
     *        average: the Cosmos swells with it by default, and anything else can be routed from it.
     *
     * m_cascadeNow is the smoothed signal (two seconds).
     */
    float m_cascadeNow = 0.0f, m_cascadeAvg = 0.0f;   ///< m_cascadeAvg: its slow average (ninety seconds)
    float m_cosmosSwell = 0.5f;   ///< how much the Cosmos send follows the cascade above and below its average
    /** @var PitchShifter m_shimmerL
     *  @brief the grain shimmer's shifter, left */
    PitchShifter    m_shimmerL, m_shimmerR;   ///< m_shimmerR: the same, right
    SpectralShifter m_shimmerSpec;            ///< the shimmer's shifter in the spectrum (Shimmer Mode = Spectral)
    int             m_shimmerMode = 0;        ///< 0 spectral, 1 grain
    bool    m_shimmerWasOn = false;   ///< the shimmer ran last block; the spectral shifter starts empty when it opens
    Drifter m_shiftDrift;             ///< the Cosmos shift's drift
    /** @var Drifter m_vecDriftX
     *  @brief the Vector's wander in x (its rate the golden ratio off the y's) */
    Drifter m_vecDriftX, m_vecDriftY;   ///< the Vector's point wandering on its own (m_vecDriftY: the wander in y)
    /** @var float m_cosmosSend
     *  @brief the near bus's share into the Cosmos */
    /** @var float m_cosmosReturn
     *  @brief the Cosmos return into the near bus */
    /** @var float m_cosmosToFar
     *  @brief the Cosmos return into the far bus */
    float m_cosmosSend = 0.0f, m_cosmosReturn = 0.5f, m_cosmosToFar = 0.5f,
          m_cosmosNebula = 0.0f;   ///< m_cosmosNebula: how much of the Cosmos goes through its smear
    /** @var float m_cosmosShimmer
     *  @brief the shimmer's feedback amount */
    /** @var float m_shimmerLpL
     *  @brief the shimmer loop's 4 kHz low-pass, left */
    /** @var float m_shimmerLpR
     *  @brief the same, right */
    float m_cosmosShimmer = 0.0f, m_shimmerLpL = 0.0f, m_shimmerLpR = 0.0f,
          m_shimmerEnv = 0.0f;   ///< m_shimmerEnv: the far reverb's level follower that throttles the shimmer loop
    /** @var std::vector\<float\> m_cosL
     *  @brief the Cosmos (and the cloud's send) scratch, left */
    /** @var std::vector\<float\> m_cosR
     *  @brief the same, right */
    /** @var std::vector\<float\> m_nebL
     *  @brief the smear's output, left (the blur's as well) */
    /** @var std::vector\<float\> m_nebR
     *  @brief the same, right */
    /** @var std::vector\<float\> m_shimL
     *  @brief the shimmer's feedback for the next block, left */
    std::vector<float> m_cosL, m_cosR, m_nebL, m_nebR, m_shimL, m_shimR;   ///< m_shimR: the same, right
    /** @var std::vector\<float\> m_cloudL
     *  @brief the cloud's own output, left, when it is shared between the planes */
    std::vector<float> m_cloudL,
        m_cloudR;                ///< the cloud on its own, when it is shared between planes (m_cloudR: right)
    float m_cosTap[4096] = {};   ///< ring of the cosmos return for the display (torn reads cost a pixel)
    int   m_cosTapW = 0;         ///< the cosmos ring's write position
    /**
     * @brief The same for the finished output, but four times as long.
     *
     * A spectrum of a drone is only
     * worth drawing if it can tell one partial from the next, and 4096 samples cannot: measured
     * on a 40 Hz tone with its octave, the trough between the two peaks is 14 dB down at 4096 and
     * 58 dB down at 16384 -- one hump against two lines. A low just fifth (60 and 90 Hz) behaves
     * the same way. The signal is stationary for seconds at a time, so the long window costs
     * nothing but 64 kB.
     */
    float m_outTap[OutTapLen] = {};
    int   m_outTapW = 0;   ///< the output ring's write position
    /**
     * @name Feedback loop
     * Feedback loop: the previous chunk's output mix, low-passed, saturated and throttled,
     * kept in a ring so any chunk length reads back exactly the samples just written.
     * @{ */
    /** @var std::vector\<float\> m_fbRingL
     *  @brief the loop's ring, left */
    /** @var std::vector\<float\> m_fbRingR
     *  @brief the loop's ring, right */
    /** @var std::vector\<float\> m_fbInL
     *  @brief what comes back into the near bus this chunk, throttled, left */
    /** @var std::vector\<float\> m_fbInR
     *  @brief the same, right */
    std::vector<float> m_fbRingL, m_fbRingR, m_fbInL, m_fbInR,
        m_fbMono;   ///< m_fbMono: the mono sum for the phase modulation, unthrottled
    /** @var int m_fbW
     *  @brief the ring's write position */
    int m_fbW = 0, m_fbMask = 0;   ///< m_fbMask: the ring's length minus one
    /** @var float m_fbBus
     *  @brief Feedback Bus: how much comes back as signal */
    /** @var float m_fbFm
     *  @brief Feedback FM: how much comes back as phase modulation of the partials */
    /** @var float m_fbTone
     *  @brief the loop's low-pass corner, Hz */
    float m_fbBus = 0.0f, m_fbFm = 0.0f, m_fbTone = 1500.0f,
          m_fbDrive = 0.5f;   ///< m_fbDrive: the loop's saturation drive
    /** @var float m_fbLpL
     *  @brief the loop low-pass's state, left */
    /** @var float m_fbLpR
     *  @brief the same, right */
    /** @var float m_fbEnv
     *  @brief the mix's level follower that throttles the bus path */
    float m_fbLpL = 0.0f, m_fbLpR = 0.0f, m_fbEnv = 0.0f,
          m_fbReg = 1.0f;   ///< m_fbReg: the throttle, 1 quiet .. 0 at a mean level of 0.1
    /** @var float m_fbHpXL
     *  @brief loop DC blocker, previous input, left */
    /** @var float m_fbHpXR
     *  @brief loop DC blocker, previous input, right */
    /** @var float m_fbHpYL
     *  @brief loop DC blocker, previous output, left */
    float m_fbHpXL = 0.0f, m_fbHpXR = 0.0f, m_fbHpYL = 0.0f,
          m_fbHpYR = 0.0f;   ///< loop DC blocker (m_fbHpYR: previous output, right)
    /** @} */
    VoiceParams m_vp;   ///< what the voices render with this block
    /**
     * @brief Fills the part of a VoiceParams that one note's timbre is made of from a parameter getter: home's with
     *        the glide and the matrix (readParams), a guest's from its raw values (the cast).
     * @param[in,out] vp   the parameters to fill
     * @param[in]     g    the value of a parameter, as the block is to hear it
     * @param[in]     raw  the value of a choice that is read unglided (the slots' sync)
     * @tparam GetT  callable as float( ParamIdE )
     * @tparam RawT  callable as float( ParamIdE )
     */
    template <class GetT, class RawT>
    void readSound( VoiceParams &vp, GetT &&g, RawT &&raw );
    /** @brief The guests' VoiceParams for this block, built on home's (readParams, after home's). */
    void readCast();
    /** @brief Takes up a guest that was set (setCastGuest) where its place is free, and a new cast per piece. */
    void stepCast();
    /**
     * @brief Which sound a conductor's note takes (plan M3), from the cast's own stream.
     * @param[in] note   MIDI note
     * @param[in] owner  an Owner
     * @return 0 home, 1 .. 3 a guest
     */
    int castPick( int note, int owner );
    /**
     * @brief Whether a voice is playing a sound (or ringing out its strike).
     * @param[in] sound  1 .. 3
     * @return true while any voice renders with it
     */
    bool castPlaying( int sound ) const;
    /** @brief A new cast when the first conductor has begun a new piece (plan M2); the opening cast first. */
    void castFollowPiece();
    /**
     * @brief What a conductor's note of a sound is given as it starts (Voice::shapeNote): a guest's level.
     * @param[in] sound  0 home, 1 .. 3 a guest
     * @return the shape
     */
    NoteShape castShape( int sound ) const;
    std::atomic<unsigned> m_castWant[CastGuests] = { 0u, 0u, 0u };   ///< the request each place is asked for
    unsigned              m_castSerial = 0;   ///< numbers the requests (message thread, under m_castLock)
    /** @brief One guest's place: the preset's values and shapes, and the caches built from them. */
    struct CastGuest
    {
        float    m_raw[NumParams] = {};   ///< the preset's values in each parameter's own units
        ModEnv   m_env[NumModEnvs];       ///< its six modulation envelopes' shapes (a slot may borrow one)
        ModEnv   m_srcEnv[Slots];         ///< its sources' own shapes
        float    m_levelDb = 0.0f;        ///< its notes against home's
        int      m_preset = -1;           ///< the preset's index, -1 unknown
        Texture    m_tex[Slots];           ///< its clips, one per slot (empty: none)
        Wavetable  m_table;                ///< its own wavetable as spectra (m_hasTable)
        CycleTable m_cycles;               ///< and as single cycles
        bool       m_hasTable = false;     ///< it brought a wavetable
        bool     m_set = false;           ///< the place holds a guest
        unsigned m_version = 0;           ///< which request this is (setCastGuest counts them)
    };
    CastGuest             m_castPending[CastGuests];             ///< what the message thread asks for, under m_castLock
    CastGuest             m_cast[CastGuests];                    ///< what the audio thread plays
    std::atomic_flag      m_castLock = ATOMIC_FLAG_INIT;         ///< guards m_castPending
    std::atomic<unsigned> m_castAsked{ 0 };                      ///< bumped by every setCastGuest
    unsigned              m_castTaken = 0;                       ///< the last m_castAsked every place was taken up for
    std::atomic<int> m_castShown[CastGuests] = { -1, -1, -1 };   ///< the presets in the places, for castGuestPreset
    VoiceParams      m_vpCast[CastGuests];                       ///< what a guest's voices render with this block
    ModEnvSpec       m_castEnvSpec[CastGuests][NumModEnvs];      ///< the guests' envelope settings
    ModEnvSpec       m_castSrcSpec[CastGuests][Slots];           ///< the guests' sources' own envelope settings
    bool             m_castReady[CastGuests] = {};               ///< m_vpCast was built this block
    /** @var float m_castMatchRatio
     *  @brief the guests' Match ratios, cached like home's (m_matchRatio) */
    float m_castMatchRatio[CastGuests][MaxPartials] = {};
    float m_castMatchKey[CastGuests][4] = {};   ///< what the cache was built for: match, stiffness, scale, root
    Rng   m_castRng;                            ///< the cast's own stream: no other draw moves (seeded in reset)
    int   m_castSection = 0;                    ///< the section of the piece the cast's B was drawn for (M34)
    /** @var int m_castA
     *  @brief the piece's first sound (plan M2): 0 home, 1 .. 3 a guest */
    int         m_castA = 0, m_castB = 1;   ///< m_castB: the piece's second sound
    // A crossfade's cluster, waiting for this engine's first block to know its tuning (adoptCluster, 28.11.2026)
    int               m_adoptNote[2][ClusterBrain::Slots] = {};    ///< per conductor: the notes handed over
    float             m_adoptVel[2][ClusterBrain::Slots] = {};     ///< their velocities
    double            m_adoptHz[2][ClusterBrain::Slots] = {};      ///< the pitch each sounded at in the engine leaving
    int               m_adoptCount[2] = { 0, 0 };                  ///< how many
    std::atomic<bool> m_adoptWaits{ false };                       ///< a cluster waits for the first block
    /**
     * @brief Takes a cluster over at once (the body of adoptCluster).
     * @param[in] notes   the notes
     * @param[in] vels    their velocities
     * @param[in] count   how many
     * @param[in] second  the background conductor's
     */
    void adoptNow( const int *notes, const float *vels, int count, bool second );
    /** @brief At a block's start: the waiting cluster's common tones taken over (audio thread). */
    void takeAdoption();
    std::atomic<int>   m_picHead{ 0 };       ///< castPicture(): A, B, the grade + 1 and the cast on, packed
    std::atomic<int>   m_picPiece{ 0 };      ///< castPicture(): the piece
    std::atomic<float> m_picPhase{ 0.0f };   ///< castPicture(): its phase
    std::atomic<float> m_picArc{ 0.0f };     ///< castPicture(): its form's height
    std::atomic<int>   m_picCount{ 0 };      ///< castPicture(): notes
    std::atomic<std::uint32_t> m_picNotes[CastPicture::MaxNotes] = {};   ///< castPicture(): packed notes
    /** @brief Publishes castPicture()'s values (audio thread, every block). */
    void publishCastPicture();
    int         m_castPiece = -1;           ///< the first conductor's piece the cast was drawn for, -1 none yet
    bool        m_castAWaits = false;       ///< A changes sides in this piece, at m_castAAt (27.11.2026)
    float       m_castAAt = 0.5f;           ///< the piece's phase where it does
    bool        m_castLive = false;         ///< Cast on and a guest present: the cast plays this block
    bool        m_castOn = true;            ///< @brief cast_on
    bool        m_castPieces = true;        ///< cast_pieces
    float       m_castSplit = 0.35f;        ///< @brief cast_split
    float       m_castLevelDb = 0.0f;       ///< cast_level
    float m_noteVary = 0.0f;                     ///< note_vary (plan M6)
    float m_pieceForm = 0.0f;                    ///< piece_form (plan M4)
    int   m_pieceKindForced = -1;                ///< setPieces()'s kind; -1: the Harmony knob's
    PieceTone m_pieceTone;                       ///< the piece's light and width on the whole mix
    BassRest m_bassRest;                         ///< the Foundation and the floor without their lows, while the bass rests
    CastLevelS m_castLvl[CastGuests + 1];        ///< the level measure per sound (castLevel)
    float m_castLvlSeconds[CastGuests + 1] = {};   ///< seconds of blocks with a holding note, per sound
    std::atomic<unsigned> m_castHomeAsked{ 0 };  ///< bumped by castNewHome
    unsigned m_castHomeTaken = 0;                ///< the last m_castHomeAsked the measure was reset for
    /**
     * @brief Resets one sound's level measure and sets its trim to the static estimate.
     * @param[in] sound  0 .. CastGuests
     */
    void castLevelReset( int sound );
    /**
     * @brief One block of the level measure: each sound's power per holding note, then the guests' trims.
     * @param[in] pw     per sound, the block's summed power of its holding notes, shape taken out
     * @param[in] heard  per sound, the same as heard
     * @param[in] count  per sound, how many holding notes
     * @param[in] dt     the block's length in seconds
     */
    void castLevelStep( const double *pw, const double *heard, const int *count, float dt );
    /**
     * @brief One block of the prominence guard (29.11.2026): each conductor voice's share of what the conductor voices
     *        give the ear (Voice::Guard::m_heard, A-weighted); one over GuardShare for GuardSeconds, while at least
     *        three sound, recedes at 0.5 dB a second to GuardMaxDb, and comes back under GuardRelease. Far Relay's F
     *        had carried 38 .. 49 % of all the power for a minute and a half -- one pure tone over everything.
     * @param[in] dt  the block's length in seconds
     */
    void guardStep( float dt );
    static constexpr float GuardShare = 0.4f;     ///< the share of the heard power over which a voice counts
    static constexpr float GuardRelease = 0.3f;   ///< the share under which its trim comes back
    static constexpr float GuardSeconds = 15.0f;  ///< how long it may stand over GuardShare before it recedes
    static constexpr float GuardMaxDb = 6.0f;     ///< how far it recedes at most
    int         m_castForce = -1;           ///< setCastForce: every conductor's note on this sound, -1 off
    BrainParams m_bp;                       ///< the first conductor's parameters this block
    /**
     * @brief The arrival repairs both conductors play with (BrainParams::m_arrive, plan F1b, 20.11.2026): all four
     *        (BrainParams::ArriveAll), decided by Rene after the listening comparison on 20.11.2026. Only the tools
     *        set anything else (setArriveMask(); 0 is the conductor as it was); README.md, "Arrival repairs".
     */
    int m_arriveMask = BrainParams::ArriveAll;
    Drifter     m_arc;   ///< the hour-scale arc's own drift
    /** @var float m_arcAmount
     *  @brief how far the arc leans on density, brightness and depth */
    float m_arcAmount = 0.0f,
          m_arcPeriodMin = 40.0f;   ///< m_arcPeriodMin: the arc's period in minutes (or the synced division's)
    /** @var float m_arcHarmony
     *  @brief how far the arc leans on the harmony */
    float m_arcHarmony = 0.0f, m_arcLean = 0.0f;   ///< how far the arc is leaning the harmony right now
    /**
     * @brief The arc as the rest of the engine reads it: the drifter's value, or the clock's, and for
     *        twenty seconds after a switch between them a glide from one to the other.
     *
     * m_arcClock is Arc Clock as read this block.
     */
    bool m_arcClock = false, m_arcClockWas = false;   ///< m_arcClockWas: its previous state, for the switch
    /** @var float m_arcOut
     *  @brief the arc as read, -1..1 */
    float  m_arcOut = 0.0f, m_arcGlide = 0.0f;   ///< m_arcGlide: seconds of glide left after a switch
    double m_clockHour = 12.0;                   ///< the hour the arc follows, 0 .. 24
    double m_clockHourOverride = -1.0;           ///< >= 0: use this hour, do not read the clock
    int    m_clockCheck = 0;                     ///< blocks since the wall clock was last asked (once a second)
    float  m_guardFactor = 1.0f;                 ///< what the fluctuation guard last did to the drift
    /**
     * @name Foundation sub voice
     * @{ */
    /** @var double m_subPhaseL
     *  @brief the sub's phase, left ear, 0..1 */
    /** @var double m_subPhaseR
     *  @brief the sub's phase, right ear */
    double m_subPhaseL = 0.0, m_subPhaseR = 0.0,
           m_subFreqCur = 0.0;   ///< m_subFreqCur: the sub's frequency, glided in the log domain (0 = not started)
    /** @var float m_subLevel
     *  @brief Sub Level as read this block */
    /** @var float m_subLevelCur
     *  @brief the same, glided per sample (2 s) */
    /** @var float m_subGlide
     *  @brief the pitch glide's time constant, seconds */
    /** @var float m_subBinaural
     *  @brief Hz between the two ears */
    float m_subLevel = 0.0f, m_subLevelCur = 0.0f, m_subGlide = 8.0f, m_subBinaural = 0.0f,
          m_subTone = 0.2f;   ///< m_subTone: sine (0) to triangle (1)
    /// The sub's residue and its beat (25.09.2026). Harmonics adds the second and third partial
    /// at -24 and -27 dB at full: on a small speaker that cannot move at 40 Hz the ear still hears
    /// the note from them (the residue pitch), which is the difference between "nothing there"
    /// and "felt on a laptop". Beat sums a second sine Beat Hz above the first, the same in both
    /// ears, so the level swells and fades over 1/Beat seconds -- the slow breath of a Lustmord
    /// sub, which the Binaural offset (a different frequency per ear) is not.
    float m_subHarmonics = 0.6f,   ///< @brief Harmonics as read this block, 0 .. 1
        m_subBeat = 0.0f,          ///< @brief Beat as read this block, Hz
        m_subBeatCur = 0.0f;       ///< Beat glided per sample, so the second sine fades in
    double m_subBeatPhase = 0.0;   ///< the second sine's phase, 0 .. 1
    /**
     * @brief Pulse: the Foundation amplitude-modulated at the Binaural rate, a raised cosine.
     *
     * The
     * binaural offset alone makes a beat only inside the brainstem, where the two ears' phases
     * are compared; an amplitude modulation is a beat on the basilar membrane itself, and it
     * drives the auditory steady-state response several times harder (the hybrid "isochronic"
     * stimulation of the entrainment literature). Whether that entrains anything worth the name
     * is a separate and less settled question; what is built here is the modulation.
     * m_subPulse is the depth as read this block.
     */
    float  m_subPulse = 0.0f, m_subPulseCur = 0.0f;   ///< m_subPulseCur: the depth, glided
    double m_subPulsePhase = 0.0;                     ///< the pulse's phase, 0..1
    int    m_subOctave = 1;                           ///< octaves under the root: 1 or 2
    /**
     * @brief Where the Foundation takes its pitch: 0 the conductor's root, 1 the ghost tone of the two
     *        lowest voices, 2 the lowest voice that is actually sounding.
     */
    int m_subSource = 0;
    /** @} */
    bool m_hold = false;   ///< Hold: the keys latch
    /** @var float m_depth
     *  @brief Depth: how far back the conductor's notes are placed */
    float m_depth = 0.7f, m_keysDepth = 0.0f;   ///< m_keysDepth: the plane the keys play on
    /** @var float m_delayMix
     *  @brief the first delay's share into the near bus */
    /** @var float m_delayToFar
     *  @brief the first delay's share into the far bus */
    float m_delayMix = 0.25f, m_delayToFar = 0.4f,
          m_farLevel = 0.8f;   ///< m_farLevel: the far plane's level into the mix

    FixedScale m_scales
        [NumScaleChoices];      ///< every scale the Scale parameter can choose, the Scala and Timbre slots among them
    FixedScale m_userPending;   ///< the Scala scale as set, waiting to be copied at the top of a block
    double     m_timbreScaleSig = 0.0;   ///< what the spectrum was when the scale was last built
    int m_timbreScaleWait = 96;   ///< blocks since the timbre scale was last rebuilt; at most a few times a second
    std::atomic<int> m_userVersion{
        0
    };   ///< bumped by setUserScale(); the audio thread copies when it differs from m_userSeen
    std::atomic<bool> m_userBusy{ false };   ///< the audio thread is copying the pending scale
    int               m_userSeen = 0;        ///< the m_userVersion last copied
    /**
     * @brief User wavetable: pending copy + version (8 KB, copied by the audio thread).
     *
     * m_userTable is the copy the audio thread reads.
     */
    static constexpr int SharedTable =
        Slots;   ///< the table every source without one of its own plays; 0 .. Slots - 1 are theirs
    Wavetable         m_userTable[Slots + 1];           ///< the tables the audio thread reads
    Wavetable         m_userTablePending[Slots + 1];    ///< the tables as set, waiting to be copied
    std::atomic<int>  m_tableVersion[Slots + 1] = {};   ///< bumped by setUserWavetable()
    std::atomic<bool> m_tableBusy{ false };             ///< the audio thread is copying the pending table
    int               m_tableSeen[Slots + 1] = {};      ///< the m_tableVersion last copied
    std::atomic<int>  m_userTableFrames{ 0 };   ///< the shared pending table's frame count, for userWavetableFrames()
    /** @brief User cycles: two buffers per table, the audio thread reads the active one (see setUserCycles). */
    CycleTable       m_userCycles[Slots + 1][2];
    std::atomic<int> m_cyclesActive[Slots + 1] = { -1, -1, -1, -1, -1 };   ///< which of the two is active, -1 for none
    /** @brief Texture: two buffers per slot, the audio thread reads the active one and publishes which. */
    Texture          m_textures[Slots][2];
    std::atomic<int> m_textureActive[Slots] = { -1, -1, -1, -1 };   ///< per slot, which buffer is active; -1 for none
    std::vector<Texture> m_nearPools[2];                            ///< the near source's own clips, the same way
    std::atomic<int>     m_nearPoolActive{ -1 };                    ///< which pool is active, -1 for none
    int                  m_nearPick = 0;    ///< which of them the current event plays (audio thread)
    uint32_t m_nearPickRng = 0x9E3779B9u;   ///< the pick's own xorshift stream, seeded from the seed, never zero
    /**
     * @brief Blocks begun and blocks finished.
     *
     * Two counters rather than one, because the question a
     * loader has to answer is not "how many have gone by" but "is anything still holding what it
     * picked up before I looked" -- and those differ exactly while a block is in flight. Reading
     * `started` and then waiting for `finished` to reach it answers it without guessing: when
     * nothing is rendering the two are already equal and there is no wait at all, and when a
     * block is running the wait is exactly as long as that block, however long that happens to be.
     * m_blocksBegun is incremented as process() enters.
     */
    std::atomic<unsigned long long> m_blocksBegun{ 0 },
        m_blocksDone{ 0 };   ///< m_blocksDone: incremented as process() leaves
    /**
     * @brief message thread: until every block begun before now has ended
     *
     * Spins (50 microseconds at a time, at most 8000 times) until m_blocksDone has reached the
     * m_blocksBegun read on entry; returns at once when nothing is rendering (Engine.cpp).
     */
    void waitForQuiet();
    const FixedScale *m_scale = nullptr;              ///< the scale in force, one of m_scales
    int               m_rootNote = 62;                ///< the key root as a MIDI note, 60 + Root Note
    double            m_refPitch = ConcertA;             ///< the reference pitch of A4, Hz
    bool              m_snapKeys = true;              ///< Key Map: keys snap to the scale's degrees
    float             m_inertiaCur[NumParams] = {};   ///< where each float parameter's Inertia glide stands
    float             m_lastBlockSeconds = 0.005f;    ///< the previous block's length, the glides' dt
    float             m_kuraPhase[4] = { 0.0f, 1.3f, 2.9f, 4.4f };   ///< Kuramoto bank phases
    /**
     * @name The Lenia field
     * The Lenia field. Thirty-two by thirty-two on a torus, a ring kernel of radius five, the
     * update spread over the blocks so that one full step costs a few rows each and never a
     * spike; stepped only while a route in the matrix reads one of its four sources, so a patch
     * that does not use it pays nothing for it. Reseeded with a few soft blobs when it dies out
     * or fills up, which on a grid this small it sometimes does.
     * @{ */
    static constexpr int LeniaRadius = 5;   ///< the ring kernel's radius in cells
    /** @var float m_lenia[LeniaSize * LeniaSize]
     *  @brief the field, row-major, cells 0..1 */
    float m_lenia[LeniaSize * LeniaSize] = {},
                              m_leniaNext[LeniaSize *
                                          LeniaSize] = {};   ///< m_leniaNext: the next field, built a few rows a block
    float m_leniaKernel[( 2 * LeniaRadius + 1 ) * ( 2 * LeniaRadius + 1 )] = {};   ///< the normalised ring kernel
    /** @var float m_leniaTarget[4]
     *  @brief the four corner readings of the last full step */
    float m_leniaTarget[4] = {}, m_leniaOut[4] = {};   ///< m_leniaOut: the readings glided, what the matrix sees
    /** @var float m_leniaRate
     *  @brief full steps per second */
    /** @var float m_leniaMu
     *  @brief the growth rule's centre */
    float m_leniaRate = 4.0f, m_leniaMu = 0.15f,
          m_leniaRowAcc = 0.0f;   ///< m_leniaRowAcc: rows owed, carried between blocks
    /** @var int m_leniaRow
     *  @brief the next row to update */
    /** @var int m_leniaSteps
     *  @brief full steps taken */
    int m_leniaRow = 0, m_leniaSteps = 0, m_leniaReseeds = 0;   ///< m_leniaReseeds: how often the field was reseeded
    /** @var bool m_leniaInit
     *  @brief the kernel is built and the field seeded */
    bool m_leniaInit = false, m_leniaUsed = false;   ///< m_leniaUsed: a route reads one of the four sources
    Rng  m_leniaRng;                                 ///< the field's own stream for the seeding
    /**
     * @brief Advances the field by as many rows as the block owes at m_leniaRate (building the kernel and
     *        seeding on first use), reseeds it when it died or saturated, and glides the four readings.
     * @param[in] dt  seconds in the block
     */
    void stepLenia( float dt );
    /** @brief A few soft blobs on an empty torus. From the field's own random stream, so the sound's is not touched. */
    void seedLenia();
    /** @} */
    /**
     * @brief The attractors' states in their own units, the six readings in -1..1, and the gate.
     *
     * m_lorenz is the Lorenz system's state.
     */
    double m_lorenz[3] = { 1.0, 1.0, 20.0 },
           m_rossler[3] = { 1.0, 1.0, 0.0 };   ///< m_rossler: the Roessler system's state
    float  m_chaosOut[6] = {};                 ///< the six readings, Lorenz x, y, z, Roessler x, y, z, in -1..1
    float  m_chaosPeriod =
        120.0f;   ///< Chaos Period: about the time between lobe changes and about one turn of the spiral, seconds
    int  m_chaosSteps = 0;      ///< blocks the attractors have been stepped
    bool m_chaosUsed = false;   ///< a route reads one of the six sources: the gate
    /**
     * @brief Steps both systems by fourth-order Runge-Kutta in their own time, substepped to at most a
     *        hundredth, reseeds a state that left the finite world, and scales the readings.
     * @param[in] dt  seconds in the block
     */
    void stepChaos( float dt );
    /**
     * @brief The Beat modulation source: the instrument listening to its own tuning.
     *
     * m_beatPhase is the source's phase in radians.
     */
    float m_beatPhase = 0.0f, m_beatHz = 0.0f;   ///< m_beatHz: the followed beat rate, Hz
    /**
     * @brief Finds the two lowest distinct pitches, the simplest ratio near their interval and the beat
     *        of the harmonics that would coincide if it were just, follows that rate over two seconds,
     *        and turns the phase (held below a fiftieth of a hertz).
     * @param[in] dt  seconds in the block
     * @return the source's value, the sine of its phase
     */
    float updateBeat( float dt );
    /** @brief The followed beat rate. @return Hz -- for the card's readout */
    float beatRateHz() const { return m_beatHz; }
    float m_farDiffuse = 0.0f;   ///< how hard the air ahead of the far reverb saturates
    /** @var float m_portamento
     *  @brief Portamento: seconds a key slides in from the previous key, 0 = off */
    float  m_portamento = 0.0f, m_portaGravity = 0.5f;   ///< m_portaGravity: the glide's curve
    double m_lastKeyHz = 0.0;                            ///< frequency of the last key pressed, for portamento
    float  m_fbTape = 0.0f;   ///< Feedback Tape: wow, flutter, asymmetry and hiss in the loop
    /**
     * @var float m_fbBias
     * @brief Bias: the feedback shaper's operating point follows the level of the bass going into it.
     *
     * A static curve makes the same harmonics whatever came before; a transformer or a
     * capacitor-coupled tube stage does not -- low-frequency energy charges the coupling and
     * shifts where the curve is being used, so a bass swell changes how the highs distort (the
     * reactive nonlinearities of the wave-digital literature, Chowdhury among others). This is
     * the cheapest honest form of that: the loop's content below sixty hertz, rectified and
     * followed at five hertz, pushes the shaper's input off centre as it rises, in the curve's units after Drive, saturating at 1.2 once the bass is a hundredth of full scale.
     * m_fbBias is Feedback Bias as read this block.
     */
    /** @var float m_fbBiasLpL
     *  @brief the 60 Hz low-pass of the loop, left */
    /** @var float m_fbBiasLpR
     *  @brief the same, right */
    /** @var float m_fbBiasEnvL
     *  @brief the rectified bass followed at 5 Hz, left */
    float   m_fbBias = 0.0f, m_fbBiasLpL = 0.0f, m_fbBiasLpR = 0.0f, m_fbBiasEnvL = 0.0f,
            m_fbBiasEnvR = 0.0f;        ///< m_fbBiasEnvR: the same, right
    Drifter m_tapeWow;                  ///< the tape wow's slow irregular drift
    double  m_tapeFlutterPhase = 0.0;   ///< the 6 Hz flutter's phase, 0..1
    double  m_purityCur = 1.0;          ///< Purity plus its drift, evaluated per block
    Drifter m_purityDrift;              ///< Purity Drift's drifter, advanced in process()
    bool    m_retune = false;           ///< purity below 1 or drifting: sounding voices follow
    /**
     * @brief Adaptive: a note that starts is tuned pure against the notes already sounding, not against
     *        the root, and the offset it was given is kept for as long as it sounds.
     *
     * Those offsets
     * accumulate -- a progression through pure fifths and thirds walks the pitch away by a
     * syntonic comma (81/80, 21.5 cents) per cycle -- so a common offset shared by every voice
     * pays the drift back at three cents a minute, which is far below the ear's threshold for a
     * pitch change and leaves every interval exactly as pure as it was, because all the voices
     * move together.
     * m_adaptAmt is Tune Adapt, the amount, 0..1.
     */
    float m_adaptAmt = 0.0f;
    float m_adaptCents[128] = {};   ///< the offset each note was given when it started
    /** @var double m_commaCents
     *  @brief the shared offset, cents, moving three cents a minute */
    double m_commaCents = 0.0,
           m_commaTarget = 0.0;   ///< m_commaTarget: minus the mean of the sounding notes' offsets, where it is heading
    /**
     * @brief Transpose: a pure interval on everything that sounds, in log2 units, glided at an octave
     *        per two seconds so that a press is a slide and never a jump (SOMA Terra's interval keys).
     *
     * m_transposeTarget is the interval the parameter chose.
     */
    double m_transposeTarget = 0.0, m_transposeCur = 0.0;   ///< m_transposeCur: where the glide stands
    /**
     * @brief Sleep: after two seconds of silence (no voice, output below -90 dBFS) the effects sleep
     *
     * 64-bit: a long is 32 bits here and wrapped after twelve hours
     */
    long long m_silentSamples = 0;
    bool      m_asleep = false;   ///< the effects are being skipped
    /**
     * @var float m_blendX
     * @brief The map cursor the blend target was computed for, so a cursor that stands still is not
     *        searched for and blended again on every block.
     *
     * m_blendX is its x.
     */
    /** @var float m_blendY
     *  @brief its y */
    float m_blendX = 0.0f, m_blendY = 0.0f, m_blendR = 0.0f;   ///< m_blendR: its radius
    bool  m_blendHave = false;                                 ///< a target has been computed at all
    /** @brief The matched partial ratios and what they were computed for (see readParams). */
    float m_matchRatio[MaxPartials] = {};
    /** @var float m_matchLast
     *  @brief the Match amount they were computed for */
    float m_matchLast = -1.0f, m_matchB = -1.0f;   ///< m_matchB: the inharmonicity they were computed for
    /** @var int m_matchScale
     *  @brief the scale index they were computed for */
    int  m_matchScale = -1, m_matchRoot = -1;   ///< m_matchRoot: the root they were computed for
    bool m_matchHave = false;                   ///< they have been computed at all

    /** @var std::vector\<float\> m_nearL
     *  @brief the near bus (dry plane), left */
    /** @var std::vector\<float\> m_nearR
     *  @brief the near bus, right */
    /** @var std::vector\<float\> m_farL
     *  @brief the far bus (reverb send), left */
    /** @var std::vector\<float\> m_farR
     *  @brief the far bus, right */
    /** @var std::vector\<float\> m_wetL
     *  @brief the delays' output and general scratch, left */
    std::vector<float> m_nearL, m_nearR, m_farL, m_farR, m_wetL, m_wetR;   ///< m_wetR: the same, right
    /** @var std::vector\<float\> m_dryL
     *  @brief the near layer's Dry share, left */
    std::vector<float> m_dryL,
        m_dryR;   ///< the near layer's Dry share: past every reverb and delay, straight to the output (m_dryR: right)
    /**
     * @var std::vector\<float\> m_foreD2L
     * @brief The foreground's two sends, gathered per event and added where the effect takes its input:
     *        into the second delay's, and into the Cosmos'.
     *
     * Empty buffers cost nothing when both are 0.
     * m_foreD2L is the send into the second delay, left.
     */
    /** @var std::vector\<float\> m_foreD2R
     *  @brief the send into the second delay, right */
    /** @var std::vector\<float\> m_foreCoL
     *  @brief the send into the Cosmos, left */
    std::vector<float> m_foreD2L, m_foreD2R, m_foreCoL, m_foreCoR;   ///< m_foreCoR: the send into the Cosmos, right
    float *const      *m_stems = nullptr;     ///< eight pointers or null; valid for one process() call
    int                m_stemPos = 0;         ///< where in them this chunk starts
    NoteTap           *m_noteTap = nullptr;   ///< where the conductors' notes go for MIDI out (setNoteTap), or null
    std::atomic<bool>  m_scoreOn{ false };       ///< a visualiser listens (setScoreMeters)
    ScoreMeter         m_scoreMeter[SCORE_PARTS];   ///< the parts, listened to by the render thread
    std::atomic<float> m_scoreMul[CastGuests + 2];   ///< each sound's multiple, then the near's: where a note is heard;
                                                     ///< 0 not known yet
    std::atomic<float> m_scoreGroundHz{ 0.0f };   ///< the Foundation's pitch, or its Floor's; 0: neither sounds
    std::vector<float> m_scoreL;                  ///< a plane before a part joined it, left
    std::vector<float> m_scoreR;                  ///< likewise, right
    int                m_tapPos = 0;   ///< where in the block the chunk being rendered starts (0 outside process())
    std::array<std::atomic<uint64_t>, TickerSize> m_tick{};           ///< the ticker's ring, packed (tickNote)
    std::atomic<int>                              m_tickCount{ 0 };   ///< notes written into it since prepare()
    uint64_t m_tickSamples = 0;   ///< samples processed since prepare(): the ticker's clock (render thread)
    /**
     * @brief Writes a note into the ticker's ring (render thread; two atomic stores, no lock, no allocation).
     * @param[in] owner  0 a key, 1 the conductor, 2 the second conductor, 3 the near layer
     * @param[in] on     it begins (or slides)
     * @param[in] note   MIDI
     * @param[in] kind   the near layer's kind (TickerNote::m_kind), -1 for the others
     * @param[in] from   a slide's note of departure, -1 otherwise
     */
    void tickNote( int owner, bool on, int note, int kind = -1, int from = -1 );
    /**
     * @brief The MIDI channel of an owner's notes for MIDI out: 1 the first conductor, 2 the second, 3 near; 0 a key.
     * @param[in] owner  the notes' owner
     * @return the MIDI channel, 0 for a key
     */
    static int tapChannel( int owner ) { return owner == 1 ? 1 : owner == 2 ? 2 : owner == 3 ? 3 : 0; }
    double   m_sr = DefaultSampleRate;   ///< the sample rate
    int      m_maxBlock = 512;           ///< the chunk size renderChunk() is given at most; the buffers' length
    uint64_t m_order = 0;                ///< a running count of note starts, so allocate() can find the oldest voice
    Rng      m_rng;                      ///< the engine's main stream, seeded from Seed: voices, conductor, depth draws
    int      m_seed = -1;                ///< the Seed parameter as last read; a change reseeds
    int      m_lastRootPc = -1;          ///< the Root Note pitch class last handed to the conductor
    int      m_periodKeys = 12;          ///< keys to a period of the scale: 12, or its degrees where the keys walk them
    int      m_lastPeriodKeys = 12;      ///< m_periodKeys when the conductor was last handed its root
    bool     m_midiHeld[128] = {};       ///< which keys are down (or latched under Hold)
    Smoother m_masterSmooth;             ///< per-sample smoothing of the master gain
    /**
     * @brief What a conducted preset is louder by than the same preset under held keys, dB. The library is levelled with
     *        three keys held (-20 LUFS); the conductor plays fewer notes and softer ones, and its presets stood at
     *        -25.7 LUFS at the median, the journeys at -25 to -30, where recordings of dark and space ambient stand at
     *        -13 to -17 (02.01.2027, measured alike). So quiet a bass is under what the ear has for it: the user heard
     *        the foundation as "praktisch verschwunden". A fixed gain before the clip, no compressor.
     */
    static constexpr float ConductedDb = 7.0f;
    Smoother m_conducted;                ///< that gain, gliding when a conductor begins or ends
    bool     m_conductedNew = true;      ///< nothing has sounded yet: it stands where it belongs at once
    /** @var float m_dcXL
     *  @brief output DC blocker, previous input, left */
    /** @var float m_dcXR
     *  @brief previous input, right */
    /** @var float m_dcYL
     *  @brief previous output, left */
    float m_dcXL = 0.0f, m_dcXR = 0.0f, m_dcYL = 0.0f,
          m_dcYR = 0.0f;   ///< output DC blocker (m_dcYR: previous output, right)
    /** @var float m_pdcXL
     *  @brief the DC blocker ahead of the Patina, previous input, left */
    /** @var float m_pdcXR
     *  @brief previous input, right */
    /** @var float m_pdcYL
     *  @brief previous output, left */
    float m_pdcXL = 0.0f, m_pdcXR = 0.0f, m_pdcYL = 0.0f,
          m_pdcYR = 0.0f;   ///< the same ahead of the Patina's clipper (m_pdcYR: previous output, right)
    /**
     * @var Smoother m_smDelayMix
     * @brief Per-sample smoothing of the level-type parameters in the effect chain (20 ms), so
     *        automation, gestures, morph and map blend never step a gain by a whole block.
     *
     * m_smDelayMix smooths m_delayMix.
     */
    /** @var Smoother m_smDelayToFar
     *  @brief smooths m_delayToFar */
    /** @var Smoother m_smDelay2Mix
     *  @brief smooths m_delay2Mix */
    /** @var Smoother m_smDelay2ToFar
     *  @brief smooths m_delay2ToFar */
    /** @var Smoother m_smCloudSend
     *  @brief smooths m_cloudSend */
    /** @var Smoother m_smCosmosSend
     *  @brief smooths the swelled Cosmos send */
    /** @var Smoother m_smCosmosReturn
     *  @brief smooths m_cosmosReturn */
    /** @var Smoother m_smCosmosToFar
     *  @brief smooths m_cosmosToFar */
    /** @var Smoother m_smFarLevel
     *  @brief smooths m_farLevel */
    Smoother m_smDelayMix, m_smDelayToFar, m_smDelay2Mix, m_smDelay2ToFar, m_smCloudSend, m_smCosmosSend,
        m_smCosmosReturn, m_smCosmosToFar, m_smFarLevel, m_smFarWidth;   ///< m_smFarWidth: smooths m_farWidth

    std::atomic<uint64_t> m_mask[2]{
        0, 0
    };   ///< which notes sounded at the end of the last block, a bit each: 0 .. 63 and 64 .. 127
    /** @brief The active voice with the highest envelope level, for the displays. @return the voice, or null when nothing sounds */
    const Voice *loudestVoice() const;
    std::atomic<int> m_activeVoices{ 0 };   ///< voices active at the end of the last block
    std::atomic<int> m_brainRoot{ 50 };     ///< the first conductor's root at the end of the last block
    int              m_jamRoot = -1;        ///< the family jam's root (setJam), a pitch class; -1: none
    float            m_jamEnergy = -1.0f;   ///< the family jam's energy (setJam); negative: none
    float m_jamCutoff = 1.0f;   ///< the factor on the voices' cutoff the jam's energy asks for, glided (readParams)
    double m_jamHeard[ClusterBrain::HeardMax] = {};   ///< the jam leader's notes, Hz (setJamHeard)
    int    m_jamHeardCount = 0;                       ///< how many; 0 unless a follower hears the leader
    double m_fadeHeard[2 * ClusterBrain::Slots] = {};   ///< a crossfade's leaving notes, Hz (setFadeHeard)
    int    m_fadeHeardCount = 0;                        ///< how many; 0 outside a crossfade
    /** @brief This engine's part in an album step (walkWith, ringOut). */
    enum class StepPartE
    {
        NONE,       ///< no step, or this engine leads
        FOLLOWS,    ///< arriving, before the middle
        RINGS_OUT   ///< leaving, after it
    };
    /** @brief The arriving engine's block of an album step: the thread taken up, both conductors kept over the bass. */
    void                 followStep();
    StepPartE            m_stepPart = StepPartE::NONE;     ///< this engine's part
    ClusterBrain::Thread m_thread;                         ///< the leaving conductor's harmony, this block's
    bool                 m_threadWanted = false;           ///< still to be followed: nothing has been refused
    bool                 m_threadTaken = false;            ///< followed at the last block
    bool                 m_bassComes = false;              ///< the bass is this engine's now, no conductor asked yet
    bool                 m_stepHolds[2] = { false, false };   ///< a conductor that has only the bass to play waits
    /** @brief The family jam: the first conductor's root moved onto the leader's pitch class (setJam), the nearest. */
    void followJamRoot();
    std::atomic<float> m_arcValue{ 0.0f };    ///< the arc times its Amount, for arcValue()
    std::atomic<float> m_noteDistance[128];   ///< per note, the distance of the voice sounding it, -1 for none
    std::atomic<float> m_noteLevel[128];      ///< per note, the loudest sounding voice's envelope level, 0 for none
};

}   // namespace ambient
