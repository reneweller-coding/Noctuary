/**
 * @file Journey.h
 * @brief A journey: presets in a row, each held for a while, each crossfaded into the
 *        next, round and round if it is meant to be endless (13.09.2026, Rene's sets).
 *
 * The score (Score.h) writes parameter ramps down; the map route walks a path between presets by
 * morphing; neither says "this preset for five to ten minutes, then that one over a minute, and
 * when the last is done, the first again". That is a journey -- a plain text file, one preset a
 * line, with the dwell and the crossfade as ranges the player draws from, so the same journey
 * never runs the same way twice and an evening on it does not repeat:
 *
 * @code{.unparsed}
 *   # a comment
 *   journey Sleep Concert: First Night
 *   cyclic on
 *   Somnus Bed    | 5:00-10:00 | 0:30-1:30
 *   Somnus Vigil  | 4:00-8:00  | 0:20-1:00 | near=Quiet, Please
 *   Glacier Bloom | 6:00       | 1:00      | near=auto
 * @endcode
 *
 * A line is \<preset\> | \<dwell\> | \<fade\> [| near=\<near preset, auto or keep\>]. Times are m:ss,
 * h:mm:ss or plain seconds; a range is two times with a dash between them, one time is a fixed
 * value. Without a near field the sound preset's own Auto decides the foreground (or what the
 * player pinned stays); near=keep leaves the foreground as it is; a name sets that near preset.
 *
 * Journey holds the file's content and its text form, JourneyPlayer plays it; both are
 * header-only and framework-free, so the plugin, the standalone, the Quest app and the render
 * tool share them.
 * @author Rene Weller
 */
#pragma once
#include "ambient/FileOpen.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ambient
{

/**
 * @brief One line of a journey: the preset, how long it is held, how long the crossfade into it
 *        takes, and what the foreground should do.
 *
 * Dwell and fade are ranges; JourneyPlayer draws a value from each when the step begins, so two
 * runs of the same journey differ. A single time in the file sets the two ends equal.
 */
struct JourneyStep
{
    std::string m_preset;   ///< the sound preset's name, as the bank spells it
    /** @var double m_dwellLo
     *  @brief the shortest dwell, in seconds */
    double m_dwellLo = 300.0, m_dwellHi = 600.0;   ///< seconds the preset is held (drawn between)
    /** @var double m_fadeLo
     *  @brief the shortest crossfade, in seconds */
    double      m_fadeLo = 30.0, m_fadeHi = 90.0;   ///< seconds of the crossfade into it (drawn between)
    std::string m_nearPreset;                       ///< "", "auto", "keep", or a near preset's name
};

/**
 * @brief A whole journey: its name, whether it cycles, and its steps in order -- with the text
 *        form it is read from and written to.
 *
 * A plain value: copy it, edit the steps, hand it to a JourneyPlayer. The static helpers parse
 * and print the times the file uses (m:ss, h:mm:ss or plain seconds, a range as two with a dash).
 */
struct Journey
{
    std::string              m_name;            ///< the "journey" line, "" when the file has none
    bool                     m_cyclic = true;   ///< the "cyclic" line (on, 1, true or yes); on when the file has none
    std::vector<JourneyStep> m_steps;           ///< the preset lines, in file order

    /**
     * @brief Seconds as the file writes them: m:ss, or h:mm:ss from an hour up.
     * @param[in] s  seconds, rounded to the nearest whole one
     * @return "5:00", "1:02:03" and the like
     */
    static std::string timeText( double s )
    {
        char      buf[32];
        const int t = static_cast<int>( s + 0.5 );
        if ( t >= 3600 )
            std::snprintf( buf, sizeof( buf ), "%d:%02d:%02d", t / 3600, ( t / 60 ) % 60, t % 60 );
        else
            std::snprintf( buf, sizeof( buf ), "%d:%02d", t / 60, t % 60 );
        return buf;
    }
    /**
     * @brief A range as the file writes it: one time when the ends agree, else the two with a dash.
     * @param[in] lo  the lower end in seconds
     * @param[in] hi  the upper end in seconds
     * @return timeText(lo), or timeText(lo) + "-" + timeText(hi)
     */
    static std::string rangeText( double lo, double hi )
    {
        return lo == hi ? timeText( lo ) : timeText( lo ) + "-" + timeText( hi );
    }
    /**
     * @brief m:ss, h:mm:ss or seconds; false when it is none of them.
     * @param[in]  s    the token, already trimmed
     * @param[out] out  receives the seconds it names; on failure what it holds is not to be trusted
     * @return true when the token parsed
     */
    static bool parseTime( const std::string &s, double &out )
    {
        int       h = 0, m = 0;
        double    sec = 0.0;
        const int colons = static_cast<int>( std::count( s.begin(), s.end(), ':' ) );
        if ( colons == 2 )
        {
            if ( std::sscanf( s.c_str(), "%d:%d:%lf", &h, &m, &sec ) != 3 ) return false;
            out = h * 3600.0 + m * 60.0 + sec;
            return true;
        }
        if ( colons == 1 )
        {
            if ( std::sscanf( s.c_str(), "%d:%lf", &m, &sec ) != 2 ) return false;
            out = m * 60.0 + sec;
            return true;
        }
        char *end = nullptr;
        out = std::strtod( s.c_str(), &end );
        return end != nullptr && end != s.c_str();
    }
    /**
     * @brief A dwell or fade field: one time, or two with a dash between them (swapped if reversed).
     * @param[in]  s   the field; trimmed here
     * @param[out] lo  receives the lower end in seconds
     * @param[out] hi  receives the upper end; equal to lo for a single time
     * @return false when either time fails to parse
     */
    static bool parseRange( std::string s, double &lo, double &hi )
    {
        s = trim( s );
        const size_t dash = s.find( '-', 1 );   // not a leading minus
        if ( dash == std::string::npos )
        {
            if ( !parseTime( s, lo ) ) return false;
            hi = lo;
            return true;
        }
        if ( !parseTime( trim( s.substr( 0, dash ) ), lo ) || !parseTime( trim( s.substr( dash + 1 ) ), hi ) )
            return false;
        if ( hi < lo ) std::swap( lo, hi );
        return true;
    }
    /**
     * @brief Strips spaces, tabs and line ends from both ends.
     * @param[in] s  any text
     * @return the trimmed copy
     */
    static std::string trim( const std::string &s )
    {
        size_t a = 0, b = s.size();
        while ( a < b && ( s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n' ) ) ++a;
        while ( b > a && ( s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n' ) ) --b;
        return s.substr( a, b - a );
    }

    /**
     * @brief The text form; false on the first bad line (the journey is then what was read up to it).
     *
     * Empty lines and lines beginning with the hash sign are skipped; "journey ..." and
     * "cyclic ..." set the two fields; everything else is a step, its fields split on '|': the
     * first the preset, the second the dwell, the third the fade (either may be empty and keeps
     * its default), and any later "near=..." field the foreground. Clears the journey first.
     * @param[in] text  the whole file
     * @return true when every line was understood
     */
    bool parse( const char *text )
    {
        m_name.clear();
        m_cyclic = true;
        m_steps.clear();
        std::istringstream in( text );
        std::string        line;
        while ( std::getline( in, line ) )
        {
            line = trim( line );
            if ( line.empty() || line[0] == '#' ) continue;
            if ( line.compare( 0, 8, "journey " ) == 0 )
            {
                m_name = trim( line.substr( 8 ) );
                continue;
            }
            if ( line.compare( 0, 7, "cyclic " ) == 0 )
            {
                const std::string v = trim( line.substr( 7 ) );
                m_cyclic = v == "on" || v == "1" || v == "true" || v == "yes";
                continue;
            }
            std::vector<std::string> fields;
            size_t                   start = 0;
            while ( true )
            {
                const size_t bar = line.find( '|', start );
                fields.push_back(
                    trim( line.substr( start, bar == std::string::npos ? std::string::npos : bar - start ) ) );
                if ( bar == std::string::npos ) break;
                start = bar + 1;
            }
            if ( fields.empty() || fields[0].empty() ) return false;
            JourneyStep st;
            st.m_preset = fields[0];
            if ( fields.size() > 1 && !fields[1].empty() && !parseRange( fields[1], st.m_dwellLo, st.m_dwellHi ) )
                return false;
            if ( fields.size() > 2 && !fields[2].empty() && !parseRange( fields[2], st.m_fadeLo, st.m_fadeHi ) )
                return false;
            for ( size_t k = 3; k < fields.size(); ++k )
                if ( fields[k].compare( 0, 5, "near=" ) == 0 ) st.m_nearPreset = trim( fields[k].substr( 5 ) );
            m_steps.push_back( st );
        }
        return true;
    }
    /**
     * @brief The journey as a file: a comment line naming the format, the name, the cyclic flag
     *        and one line per step.
     * @return text that parse() reads back to the same journey
     */
    std::string text() const
    {
        std::string out =
            "# Noctuary journey: <preset> | <dwell m:ss or a range> | <fade> [| near=<near preset, auto or keep>]\n";
        out += "journey " + m_name + "\n";
        out += std::string( "cyclic " ) + ( m_cyclic ? "on" : "off" ) + "\n";
        for ( const JourneyStep &st : m_steps )
        {
            out += st.m_preset + " | " + rangeText( st.m_dwellLo, st.m_dwellHi ) + " | " +
                   rangeText( st.m_fadeLo, st.m_fadeHi );
            if ( !st.m_nearPreset.empty() ) out += " | near=" + st.m_nearPreset;
            out += "\n";
        }
        return out;
    }
    /**
     * @brief Reads a journey file.
     * @param[in] path  the file
     * @return false when it cannot be opened or a line fails to parse
     */
    bool load( const char *path )
    {
        std::ifstream f( pathOfText( path ), std::ios::binary );
        if ( !f ) return false;
        std::stringstream ss;
        ss << f.rdbuf();
        return parse( ss.str().c_str() );
    }
    /**
     * @brief Writes text() to a file.
     * @param[in] path  the file, overwritten
     * @return false when it cannot be opened or written
     */
    bool save( const char *path ) const
    {
        std::ofstream f( pathOfText( path ), std::ios::binary );
        if ( !f ) return false;
        const std::string t = text();
        f.write( t.data(), static_cast<std::streamsize>( t.size() ) );
        return static_cast<bool>( f );
    }
    /**
     * @brief The dwell of a whole pass, at the middle of every range.
     * @return seconds; the fades are part of the dwells they belong to
     */
    double meanLength() const
    {
        double s = 0.0;
        for ( const JourneyStep &st : m_steps ) s += 0.5 * ( st.m_dwellLo + st.m_dwellHi );
        return s;
    }
};

/**
 * @brief A journey without the steps whose preset the player never wants again (20.11.2026, plan C2): what a
 *        JourneyPlayer with setSkip plays, as a journey of its own -- for a host that lays the whole run out before
 *        it plays it (the render app: its length, its chapters). Unless every step names one: then the journey as
 *        written (the player asked for this journey).
 * @param[in] j      the journey
 * @param[in] names  the presets passed over, by name
 * @return the journey with those steps left out
 */
inline Journey journeyPassingOver( const Journey &j, const std::vector<std::string> &names )
{
    if ( names.empty() ) return j;
    Journey out = j;
    out.m_steps.clear();
    for ( const JourneyStep &st : j.m_steps )
        if ( std::find( names.begin(), names.end(), st.m_preset ) == names.end() ) out.m_steps.push_back( st );
    return out.m_steps.empty() ? j : out;
}

/**
 * @brief The key a journey's step comes in (27.11.2026): the preset's own, unless it lies a semitone or a tritone from
 *        the key of the step before -- then the nearest key that does not, the same key before the whole tone and the
 *        fifth before the fourth. A preset moves by a semitone at most.
 *
 * Rene's 56 measured albums run their pieces into each other, and from piece to piece the centre goes anywhere: the
 * same 15 %, a semitone 13, a whole tone 15, a third 31, a fourth or fifth 18, a tritone 7 of a hundred. A journey
 * crossfades where an album mostly lets one piece thin out before the next, and for its length both presets sound;
 * the semitone and the tritone share the fewest tones, and Dream Depth's journey, which went G, D sharp, D, D, G, E,
 * E, A, A sharp, A, D, C sharp, rubbed at those steps (Rene: "kein mir bekannter Akkord ... sehr viele Sekunden"). The
 * register a preset plays in stays its own; only the key moves.
 * @param[in] from  the key of the step before, 0 .. 11 (C .. B)
 * @param[in] own   the preset's own key, 0 .. 11
 * @return the key to play the preset in, 0 .. 11
 */
inline int journeyKey( int from, int own )
{
    from = ( ( from % 12 ) + 12 ) % 12;
    own = ( ( own % 12 ) + 12 ) % 12;
    const int d = ( own - from + 12 ) % 12;
    if ( d == 1 || d == 11 ) return from;            // a semitone: the same key
    if ( d == 6 ) return ( from + 7 ) % 12;          // a tritone: the fifth
    return own;
}

/**
 * @brief Plays a journey: which step is on, how long it has left, and what the next one asks for.
 *
 * The
 * host advances it with the seconds that passed (a timer, or the render's blocks) and acts on
 * the step it is handed -- the preset to bring up, over how many seconds, and what the
 * foreground should do. Dwell and fade are drawn from their ranges with the player's own
 * generator, so a seed makes a run repeatable and no seed makes an evening. A step whose preset
 * the player never wants again (setSkip) is passed over: the journey crossfades from the step
 * before it into the one after it.
 */
class JourneyPlayer
{
public:
    /**
     * @brief The presets passed over (20.11.2026: the player's "never again"): a step that names one is not played,
     *        the next one that does not is -- crossfaded into from what sounds, as any step. Unless every step names
     *        one: then they are played as written (the player asked for this journey). May be called while it runs;
     *        it counts from the next step on.
     * @param[in] names  the presets' names, as the bank spells them
     */
    void setSkip( std::vector<std::string> names ) { m_skip = std::move( names ); }
    /**
     * @brief Whether a step is passed over (setSkip).
     * @param[in] i  the step's index
     * @return true when its preset is one of those passed over
     */
    bool skips( int i ) const
    {
        if ( m_skip.empty() || i < 0 || i >= static_cast<int>( m_journey.m_steps.size() ) ) return false;
        return std::find( m_skip.begin(), m_skip.end(), m_journey.m_steps[static_cast<size_t>( i )].m_preset ) !=
               m_skip.end();
    }
    /**
     * @brief How many of the journey's steps are played in a pass (setSkip): all of them when every one is passed over.
     * @return the count
     */
    int playedSteps() const
    {
        const int n = static_cast<int>( m_journey.m_steps.size() );
        int       played = 0;
        for ( int i = 0; i < n; ++i ) played += skips( i ) ? 0 : 1;
        return played > 0 ? played : n;
    }
    /**
     * @brief Begins a journey from its first step (or another), with the generator seeded.
     *
     * The first advance() after this begins the step at once, whatever dt it is given. A seed of
     * zero is replaced by a fixed constant, so the run is still repeatable; a host that wants an
     * evening passes something that differs every time.
     * @param[in] j          the journey, copied
     * @param[in] seed       the xorshift generator's seed; 0 selects the default constant
     * @param[in] startStep  the index of the step to begin with, taken modulo the step count
     */
    void start( const Journey &j, uint64_t seed, int startStep = 0 )
    {
        m_journey = j;
        m_rng = seed ? seed : 0x9E3779B97F4A7C15ull;
        m_running = !m_journey.m_steps.empty();
        m_left = 0.0;
        m_passes = 0;
        m_pending = m_running;
        // The step before the first one asked for: the first advance() moves on to it, and a
        // journey that is not cyclic must not see that first move as its end (it did once).
        const int n = static_cast<int>( m_journey.m_steps.size() );
        m_step = m_running ? ( ( startStep % n + n ) % n ) - 1 : -1;
    }
    /** @brief Ends the journey; advance() then returns false until start() is called again. */
    void stop()
    {
        m_running = false;
        m_pending = false;
    }
    /**
     * @brief Makes the journey under way begin again at its end, or end there: the listener's word over the file's
     *        (NightDesk::goesRound()). Counts from its next step on; start() takes the journey's own again.
     * @param[in] on  true: round and round
     */
    void setCyclic( bool on ) { m_journey.m_cyclic = on; }
    /** @brief Whether a journey is under way: started, not stopped, and not run off the end of a non-cyclic one. @return true while running */
    bool running() const { return m_running; }
    /** @brief The index of the current step. @return 0 .. steps - 1, or -1 before the first has begun */
    int step() const { return m_step; }
    /** @brief How many times a cyclic journey has wrapped round to its first step. @return the count of completed passes */
    int passes() const { return m_passes; }
    /** @brief Seconds left in the current step's dwell (the crossfade included). @return seconds, 0 or below once it is due */
    double remaining() const { return m_left; }
    /**
     * @brief How long the step that plays is still heard (31.12.2026): its dwell, and the crossfade into the step after
     *        it at its longest. What the conductor cuts its last piece to (Engine::setStay), so that a step does not
     *        end in the middle of one.
     * @return seconds; 0 while no journey runs, and in the last step of a journey that ends (it plays on)
     */
    double stay() const
    {
        const int n = static_cast<int>( m_journey.m_steps.size() );
        if ( !m_running || n == 0 || m_step < 0 ) return 0.0;
        const int next = m_step + 1 < n ? m_step + 1 : m_journey.m_cyclic ? 0 : -1;
        if ( next < 0 ) return 0.0;
        return std::max( 0.0, m_left ) + std::max( 0.0, m_journey.m_steps[static_cast<size_t>( next )].m_fadeHi );
    }
    /** @brief The journey being played, as start() copied it. @return the copy */
    const Journey &journey() const { return m_journey; }

    /**
     * @brief Advance by dt.
     *
     * Returns true when a step begins: `step` is it, `fade` the seconds drawn for
     * its crossfade. The first call after start() begins the first step at once.
     * @param[in]  dt    seconds since the previous call
     * @param[out] step  receives the step that begins, when one does
     * @param[out] fade  receives the crossfade seconds drawn for it, when one does
     * @return true when a step begins; false while the current one is still held, and once a non-cyclic journey has run
     *         off its end (running() is then false)
     */
    bool advance( double dt, JourneyStep &step, double &fade )
    {
        if ( !m_running ) return false;
        if ( !m_pending )
        {
            m_left -= dt;
            if ( m_left > 0.0 ) return false;
        }
        m_pending = false;
        const int  n = static_cast<int>( m_journey.m_steps.size() );
        const bool passOver = playedSteps() < n;   // some step is passed over (and not every one)
        int        next = m_step;
        do
        {
            next = next + 1;
            if ( next >= n )
            {
                if ( !m_journey.m_cyclic )
                {
                    m_running = false;
                    return false;
                }
                next = 0;
                ++m_passes;
            }
        } while ( passOver && skips( next ) );
        m_step = next;
        const JourneyStep &st = m_journey.m_steps[static_cast<size_t>( m_step )];
        fade = draw( st.m_fadeLo, st.m_fadeHi );
        // The dwell counts from now: the crossfade is part of the stay.
        m_left = draw( st.m_dwellLo, st.m_dwellHi );
        step = st;
        return true;
    }

private:
    /**
     * @brief One draw from a range, from the player's own xorshift64 generator.
     * @param[in] lo  lower end
     * @param[in] hi  upper end
     * @return lo + (hi - lo) * u, u uniform in [0, 1)
     */
    double draw( double lo, double hi )
    {
        m_rng ^= m_rng << 13;
        m_rng ^= m_rng >> 7;
        m_rng ^= m_rng << 17;
        const double u = static_cast<double>( m_rng >> 11 ) * ( 1.0 / 9007199254740992.0 );
        return lo + ( hi - lo ) * u;
    }
    Journey                  m_journey;                       ///< the journey being played, copied in start()
    std::vector<std::string> m_skip;                          ///< presets passed over (setSkip)
    uint64_t                 m_rng = 0x9E3779B97F4A7C15ull;   ///< xorshift64 state; never zero
    /** @var int m_step
     *  @brief index of the current step, -1 before the first (start() puts it one before the step asked for) */
    int    m_step = -1, m_passes = 0;   ///< m_passes: completed cycles of a cyclic journey
    double m_left = 0.0;                ///< seconds left in the current dwell
    /** @var bool m_running
     *  @brief a journey is under way */
    bool
        m_running = false,
        m_pending =
            false;   ///< m_pending: the first step has been asked for but not begun; the next advance() begins it whatever its dt
};

}   // namespace ambient
