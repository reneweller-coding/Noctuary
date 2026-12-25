/**
 * @file Handover.h
 * @brief What one preset hands to the next at a step: the key, the chord, the near layer, the crossfade (25.12.2026).
 *
 * A step is played by three programs -- the instrument (NoctuaryProcessor::beginTransition), the command line
 * (ambient_render --journey) and the render program (Tools/renderapp) -- and each had it written down by itself; they
 * had drifted apart, and the render program's journeys kept neither the key nor the chord as the instrument does. This
 * is the one place. The files a preset brings stay with each program; everything about the music is here.
 * @author Rene Weller
 */
#pragma once

#include "ambient/Engine.h"

#include <atomic>
#include <string>

namespace ambient
{

/**
 * @brief The key an engine stands in: its Root knob, not the root its conductor has wandered to (decided 27.11.2026).
 * @param[in] engine  the engine
 * @return 0 .. 11
 */
int stepKey( const Engine &engine );
/**
 * @brief Puts a preset just applied into a key that goes with the one before it: the same, or a fifth or a fourth from
 *        it, its own where that does (journeyKey).
 * @param[in,out] engine  the engine the preset was applied to
 * @param[in]     from    the key before it, 0 .. 11 (stepKey of the engine that is leaving)
 */
void keepKey( Engine &engine, int from );
/**
 * @brief Hands a step's music from the preset that is leaving to the one arriving: the conductors' common tones (or a
 *        fill, where there is nothing to inherit) and the near layer's state. Message thread, the arriving engine
 *        complete and not yet heard.
 * @param[in]     out  the engine that is leaving
 * @param[in,out] in   the engine that arrives
 */
void handOver( const Engine &out, Engine &in );
/**
 * @brief What the player set by hand and goes with the instrument rather than with a preset: the night guard's row and
 *        the Morph snapshots.
 * @param[in]     out  the engine that is leaving
 * @param[in,out] in   the engine that arrives
 */
void carrySettings( const Engine &out, Engine &in );

/**
 * @brief Near Auto through a journey (25.12.2026): what a step's near field makes of the switch, and the player's own
 *        setting afterwards. A step with near=keep or a name had turned Auto off and nothing turned it on again, so the
 *        rest of the night had no foreground of its own.
 */
class StepAuto
{
public:
    /**
     * @brief A step begins.
     * @param[in] near  its near field: "" (the player's setting), "auto" (on), "keep" or a near preset's name (off)
     * @param[in] now   how the switch stands; if a hand has moved it since the last step, that is the player's setting
     * @return how it is to stand
     */
    bool step( const std::string &near, bool now );
    /**
     * @brief The journey is over.
     * @param[in] now  how the switch stands
     * @return the player's setting
     */
    bool leave( bool now );
    /** @brief Whether a step has set the switch and leave() has yet to give it back. @return true then */
    bool moved() const { return m_moved; }

private:
    bool m_moved = false;   ///< a step has set the switch
    bool m_own = true;      ///< the player's setting before it did
    bool m_set = true;      ///< what it was set to
};

/**
 * @brief The crossfade of a step, on the audio thread: its clock, its gains, and what the two presets do meanwhile.
 *
 * The ramp waits for the arriving preset to be audible, eight seconds at most; then a sine against a cosine, so that the
 * sum keeps its power. With @em album (a journey's step of 20 s or more) the two are led as on an album: the arriving
 * preset takes the leaving one's harmony up and leads from the middle on, the leaving one begins nothing after the
 * middle and lets its voices go one by one, and the bass changes hands there (Engine::walkWith, Engine::ringOut).
 * AMBIENT_ALBUM_STEP=0 in the environment keeps every step as it was before.
 */
class StepFade
{
public:
    static constexpr double HeadStart = 8.0;       ///< s waited at most for the arriving preset to be audible
    static constexpr double AlbumSeconds = 20.0;   ///< a fade at least this long can be led as on an album
    static constexpr double AlbumMiddle = 0.5;     ///< where in the fade the lead and the bass change hands
    static constexpr double AlbumRingOut = 0.35;   ///< the leaving voices go over this part of the fade after it
    /**
     * @brief Begins a step.
     * @param[in] album  led as on an album, if the fade is long enough
     */
    void begin( bool album );
    /** @brief No step is running (the engines were reset). */
    void stop();
    /**
     * @brief Before the arriving engine's block: it hears what the leaving one sounds, and its harmony.
     * @param[in,out] out      the engine that is leaving
     * @param[in,out] in       the engine that arrives
     * @param[in]     seconds  the fade's length as it stands now
     */
    void lead( Engine &out, Engine &in, double seconds );
    /**
     * @brief Mixes the leaving engine's block into the arriving one's and moves the clock on.
     * @param[in,out] left      the arriving block, left; receives the mix
     * @param[in,out] right     ... right
     * @param[in]     outLeft   the leaving block, left
     * @param[in]     outRight  ... right
     * @param[in]     n         samples
     * @param[in]     sr        the rate
     * @param[in]     seconds   the fade's length as it stands now
     * @return whether the step has arrived: the leaving engine is silent and can go to sleep
     */
    bool mix( float *left, float *right, const float *outLeft, const float *outRight, int n, double sr, double seconds );
    /** @brief Where the ramp stands. @return 0 .. 1; any thread */
    float position() const { return m_position.load( std::memory_order_relaxed ); }

private:
    std::atomic<float> m_position{ 0.0f };   ///< the ramp, 0 .. 1 (the map reads it)
    double             m_head = 0.0;         ///< seconds waited for the arriving preset
    bool               m_album = false;      ///< led as on an album, if long enough
    bool               m_walking = false;    ///< the arriving one is following the leaving one
    bool               m_fresh = false;      ///< begun, and not a block yet
};

/**
 * @brief What sounds while one engine may be crossing into another, for a visualiser (ScoreNotes.h): the notes and the
 *        layers of both, each as loud as the crossfade leaves it. Any thread.
 * @param[in]  live     the engine that is there, or arrives
 * @param[in]  liveTag  its number, 0 or 1: a note keeps its engine's when the engine begins to leave
 * @param[in]  leaving  the engine on its way out, or null
 * @param[in]  position where the crossfade stands (StepFade::position())
 * @param[out] notes    receives the notes
 * @param[in]  most     room in notes
 * @param[out] layers   receives ScoreLayers layers
 * @return how many notes were written
 */
int scoreOfBoth( const Engine &live, int liveTag, const Engine *leaving, float position, ScoreNote *notes, int most,
                 ScoreLayer *layers );

}   // namespace ambient
