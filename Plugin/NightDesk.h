/**
 * @file NightDesk.h
 * @brief What an instrument that plays through the night offers the one who listens to it (25.12.2026): a sleep timer, the
 *        night's curve, the bass kept for quiet listening, the last minutes kept, two keys to say what is good and what is
 *        not, and a list in the morning of what has played. Shared by the family.
 *
 * An instrument owns one NightDesk, hands it its output last of all (process()), says what plays (Host) and puts its
 * menu where its settings are (fillMenu()) and its keys behind its own (keyPressed()). Everything stands outside the
 * presets; the tape takes the sound before the listener's shelf and the night's gain, so a recording is the music.
 * @author Rene Weller
 */
#pragma once

#include "Tape.h"
#include "ambient/Listening.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace frame
{

/** @brief A line over the foot of a window for a few seconds: what a key has done. Lets the mouse through. */
class DeskLine final : public juce::Component, private juce::Timer
{
public:
    /**
     * @brief The line of an editor, hidden until show(). Add it to the editor last, so that it lies on top.
     * @param[in] back  its ground
     * @param[in] ink   its text
     */
    DeskLine( juce::Colour back, juce::Colour ink );
    /**
     * @brief Shows a line at the foot of the parent for six seconds.
     * @param[in] text  the line
     */
    void show( const juce::String &text );
    /**
     * @brief Draws it.
     * @param[in,out] g  where
     */
    void paint( juce::Graphics &g ) override;

private:
    /** @brief The seconds are over. */
    void timerCallback() override { setVisible( false ); }
    juce::Colour m_back;   ///< its ground
    juce::Colour m_ink;    ///< its text's colour
    juce::String m_text;          ///< the line
};

/**
 * @brief The listener's desk of an instrument: the sleep timer, the night's curve and quiet listening behind the last
 *        limiter, the tape, the rating keys, and the list of what the night played.
 */
class NightDesk final : private juce::Timer
{
public:
    /** @brief What the instrument tells the desk and does for it. Message thread; an empty function leaves its items out. */
    struct Host
    {
        juce::String                  m_app;        ///< the instrument's name: its settings and its folder
        bool                          m_standalone = false;   ///< it plays by itself: the night is written down
        std::function<juce::String()> m_playing;    ///< the preset that plays, "" for none
        std::function<bool()>         m_journeyRuns;   ///< whether a journey is under way
        std::function<double()>       m_nightLeft;     ///< seconds until its last step is over, negative without one
        std::function<bool()>         m_journeyRound;  ///< whether it begins again then
        std::function<void()>         m_roundChanged;  ///< asks goesRound() again for the journey under way
        std::function<void()>         m_sleep;   ///< the sleep timer is through: stop playing (the output is silent)
        std::function<void( const juce::String & )>      m_play;    ///< bring a preset up
        std::function<int( const juce::String & )>       m_verdict; ///< 1 liked, -1 never again, 0 neither
        std::function<void( const juce::String &, int )> m_rate;    ///< sets that
    };
    /**
     * @brief The desk.
     * @param[in] host       the instrument
     * @param[in] remembers  reads and writes the player's settings and the night's list (false in tests)
     */
    NightDesk( Host host, bool remembers );
    /** @brief Closes a recording. */
    ~NightDesk() override;

    /**
     * @brief The device's rate, before it plays.
     * @param[in] sampleRate  the rate
     */
    void prepare( double sampleRate );
    /**
     * @brief The instrument's finished output, last of all. Audio thread.
     * @param[in,out] L  left
     * @param[in,out] R  right
     * @param[in]     n  samples
     */
    void process( float *L, float *R, int n );

    /**
     * @brief Its items in a menu: "Night and listening" with everything it offers.
     * @param[in,out] menu  the menu
     */
    void fillMenu( juce::PopupMenu &menu );
    /**
     * @brief Its keys: F6 like what plays, F7 never again, F8 keep the last minutes.
     * @param[in] key  the key
     * @return whether it was one of them
     */
    bool keyPressed( const juce::KeyPress &key );
    /** @brief The keys in words, for the help. @return a line each */
    static juce::String keysText();
    /** @brief One line on what is under way: the timer, the curve, a recording. @return "" when nothing is */
    juce::String status() const;

    std::function<void( const juce::String & )> m_onSay;   ///< the open panel's: a line on what a key or a menu has done
    /** @brief The tape, for an instrument's own Record button. @return the tape */
    Tape &tape() { return m_tape; }
    /**
     * @brief Sets the sleep timer.
     * @param[in] minutes  until silence; 0 no timer; negative: at the journey's end (one that goes round: of this pass)
     */
    void setSleep( int minutes );
    /** @brief The sleep timer and the night as they stand, for a process that takes over (Relaunch.h). @return a line */
    juce::String carry() const;
    /** @brief Takes them up, before the journey is started again. @param[in] line  what carry() gave in the other process */
    void takeUp( const juce::String &line );
    /** @brief Keeps the last minutes in a file in the instrument's folder. */
    void keepNow();
    /**
     * @brief Says what is thought of the preset that plays; the same again takes it back.
     * @param[in] verdict  1 liked, -1 never again
     */
    void rateNow( int verdict );
    /** @brief Quiet listening. @return dB taken off what lies above the bass, 0 .. 12 */
    float quiet() const { return m_quiet.load( std::memory_order_relaxed ); }
    /** @brief Sets quiet listening. @param[in] db  0 .. 12 */
    void setQuiet( float db );
    /**
     * @brief Whether a journey begins again at its end: all of them when the listener wants it, or by its own word (the
     *        built-in ones end since 25.12.2026: "With the journey's end" and the night curve's morning need one).
     * @param[in] own  what the journey says
     * @return true: round and round
     */
    bool goesRound( bool own ) const { return m_round || own; }
    /** @brief Chooses that for every journey, the one under way too. @param[in] on  true: round and round */
    void setGoesRound( bool on );
    /** @brief The night's curve. @return its depth, dB, 0 .. 9 */
    int curve() const { return m_curve; }
    /** @brief Sets the night's curve. @param[in] db  0 .. 9 */
    void setCurve( int db );
    /** @brief The folder for what is kept and recorded: Music, then the instrument's name. @return the folder */
    juce::File recordings() const;
    /** @brief The night's list as a file (one line a preset). @return Documents, the instrument, Nights, the evening's date */
    juce::File listFile() const;

private:
    /** @brief A preset of the night. */
    struct Entry
    {
        juce::Time   m_at;     ///< when it began
        juce::String m_name;   ///< the preset
        juce::String m_note;   ///< "kept 03:12.flac"
    };
    /** @brief Once a second: what plays now, and whether the listener is asleep. */
    void timerCallback() override;
    /** @brief The night's list written anew. */
    void writeList() const;
    /** @brief The night's list so far, when the instrument is started again the same night. */
    void readList();
    /** @brief The list as a menu. @return the menu */
    juce::PopupMenu listMenu();
    /** @brief A verdict in the list's words. @param[in] name  the preset @return "", "liked" or "never again" */
    juce::String verdictText( const juce::String &name ) const;
    /** @brief A line for the panel. @param[in] text  the line */
    void say( const juce::String &text ) const;
    /** @brief A setting written, when the desk remembers. @param[in] key  its key @param[in] value  its value */
    void remember( const juce::String &key, const juce::String &value ) const;

    Host                m_host;                 ///< the instrument
    bool                m_remembers = false;    ///< reads and writes the player's files
    Tape                m_tape;                 ///< the last minutes, and recordings
    ambient::QuietShelf m_shelf;                ///< quiet listening
    ambient::Bedtime    m_bedtime;              ///< the timer and the curve
    std::atomic<float>  m_quiet{ 0.0f };        ///< quiet listening, dB
    int                 m_curve = 0;            ///< the night's curve, dB
    bool                m_round = false;        ///< every journey round and round (false: each as it says itself)
    int                 m_fadeMinutes = 30;     ///< the sleep timer's fade
    bool                m_sleepAtEnd = false;   ///< the timer waits for the journey's end
    bool                m_told = false;         ///< the instrument was told to stop at the last tick
    bool                m_nightOn = false;      ///< a journey was under way at the last tick
    double              m_nightSince = 0.0;     ///< when it began, ms
    std::vector<Entry>  m_list;                 ///< the night so far
    juce::String        m_seen;                 ///< what played at the last tick
    double              m_seenSince = 0.0;      ///< since when, ms
    std::shared_ptr<bool> m_alive = std::make_shared<bool>( true );   ///< for what comes back later
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( NightDesk )
};

/**
 * @brief A panel's picture with its settings open and "Night and listening" beside them, for the pictures the programs
 *        take of themselves (the menus are windows of their own, which a panel's snapshot leaves out).
 * @param[in] panel     the panel
 * @param[in] button    the settings' button: the menu hangs under it
 * @param[in] settings  opens the settings' menu
 * @param[in] desk      the desk whose part of the menu is shown beside it
 * @return the picture
 */
juce::Image settingsPicture( juce::Component &panel, juce::Component &button, const std::function<void()> &settings,
                             NightDesk &desk );

}   // namespace frame
