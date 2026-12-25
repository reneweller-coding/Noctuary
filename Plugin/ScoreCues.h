/**
 * @file ScoreCues.h
 * @brief The score cues for a visualiser (02.10.2026 in Noctuary, 25.12.2026 for the family): what the instrument plays,
 *        said over OSC to KaleidoscopeEnhanced on this computer. Shared by the family.
 *
 * Off until the player switches them on (Settings > Score cues; the port is "cuePort" in the settings, 9000). Then thirty
 * times a second the instrument is asked what sounds, and what has changed goes out: the bar line of its clock, its key,
 * a scene for a new preset, and since 25.12.2026 every note and every layer (ScoreNotes.h, the protocol of
 * docs/score-notes.md in Kaleidoscope's repository). When the audio stands still nothing sounds, whatever the engine
 * last said; when the cues are switched off or the program ends, every note is ended.
 * @author Rene Weller
 */
#pragma once

#include "ambient/ScoreNotes.h"
#include <juce_events/juce_events.h>
#include <juce_osc/juce_osc.h>

#include <atomic>
#include <functional>

namespace frame
{

/** @brief Says what the instrument plays to a visualiser. alive() is any thread's, everything else the message thread's. */
class ScoreCues final : private juce::Timer, private ambient::ScoreNotes::Sink
{
public:
    /** @brief What the instrument plays now. */
    struct Now
    {
        int                 m_bar = -1;     ///< the bar its clock is in, -1 without a clock
        int                 m_root = -1;    ///< the pitch class of its key, -1 none
        juce::String        m_tuning;       ///< the key's tuning or mode
        juce::String        m_scene;        ///< the preset's name: a new one is a new scene
        int                 m_count = 0;    ///< the notes that sound
        ambient::ScoreNote  m_notes[ambient::ScoreHeardMost];   ///< them
        ambient::ScoreLayer m_layers[ambient::ScoreLayers];     ///< the parts of the sound
    };
    /** @brief The instrument. */
    struct Host
    {
        juce::String                m_app;      ///< whose settings say whether and where to
        juce::String                m_prefix;   ///< its addresses: "/noct", or "/phos" for one without a prefix of its own
        std::function<void( Now & )> m_ask;     ///< says what it plays
        std::function<void( bool )> m_listen;   ///< the engine listens to its parts, or need not any longer
    };

    /**
     * @brief Starts looking at the settings.
     * @param[in] host  the instrument; it outlives this
     */
    explicit ScoreCues( Host host );
    /** @brief Ends every note. */
    ~ScoreCues() override;
    ScoreCues( const ScoreCues & ) = delete;
    ScoreCues &operator=( const ScoreCues & ) = delete;

    /** @brief The audio thread has rendered a block. */
    void alive() { m_blocks.fetch_add( 1, std::memory_order_relaxed ); }
    /** @brief The state for the settings' menu. @return "off", "no socket" or how much has been sent */
    juce::String status() const;

private:
    /** @brief What sounds now, said as far as it is new. */
    void timerCallback() override;
    void note( int id, float pitch, float velocity, const char *voice ) override;
    void layer( int number, float level, float brightness, const char *name ) override;
    /** @brief The socket as the settings ask for it: opened, moved to another port, closed. */
    void follow();
    /** @brief The bar, the key and the scene, if they are new. @param[in] now  what plays */
    void frameOfIt( const Now &now );
    /** @brief One more message has gone, or not. @param[in] sent  whether it has @return the same */
    bool counted( bool sent );

    Host                       m_host;                    ///< the instrument
    juce::OSCSender            m_out;                     ///< the socket
    ambient::ScoreNotes        m_score{ *this, true };    ///< which notes and layers to say
    Now                        m_now;                     ///< what played at the last tick
    int                        m_port = 0;                ///< the port it is open to, 0 none
    int                        m_sent = 0;                ///< messages since it was opened
    int                        m_bar = -1;                ///< the last bar said
    juce::String               m_key;                     ///< the last key said
    juce::String               m_scene;                   ///< the last scene said
    std::atomic<std::uint32_t> m_blocks{ 0 };             ///< blocks the audio thread has rendered
    std::uint32_t              m_seen = 0;                ///< as many at the last tick
    double                     m_movedAt = 0.0;           ///< when they last grew, s
};

}   // namespace frame
