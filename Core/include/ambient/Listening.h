/**
 * @file Listening.h
 * @brief What the listener's room and hour ask of the finished sound: the bass kept at bedroom level, the night's curve
 *        and the sleep timer (25.12.2026).
 *
 * All three stand behind the instrument -- after the limiter, outside every preset and outside what is recorded -- and
 * none of them ever makes anything louder. At their zero the sound goes through untouched, to the bit.
 * @author Rene Weller
 */
#pragma once

#include "ambient/Constants.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace ambient
{

/**
 * @brief Quiet listening: the lower the level, the less of the bass the ear hears (ISO 226: from 80 to 50 phon a tone of
 *        63 Hz loses about eight decibels against one of 1 kHz), and this music stands on its bass. A shelf of the first
 *        order gives it back as a cut of everything above it: at 10 dB what lies over 500 Hz is about ten down against
 *        the lowest octave, 250 Hz about four and a half against 1 kHz -- close to the contours' own slope, no
 *        corner to hear. The level is then set at the amplifier; nothing can clip.
 */
class QuietShelf
{
public:
    static constexpr double CornerHz = 122.0;   ///< the shelf's pole
    static constexpr float  MostDb = 12.0f;     ///< the most it takes off the upper range
    /**
     * @brief Sets the rate and forgets what passed.
     * @param[in] sr  the sample rate
     */
    void prepare( double sr )
    {
        m_a = static_cast<float>( 1.0 - std::exp( -TwoPiD * CornerHz / std::max( sr, 1.0 ) ) );
        m_low[0] = m_low[1] = 0.0f;
        m_gain = 1.0f;
    }
    /**
     * @brief The shelf over a block, gliding to its amount within a fifth of a second.
     * @param[in,out] L       left
     * @param[in,out] R       right
     * @param[in]     n       samples
     * @param[in]     amount  dB taken off what lies above the bass, 0 .. MostDb; 0 leaves the block as it is
     */
    void process( float *L, float *R, int n, float amount )
    {
        const float aim = std::pow( 10.0f, -0.05f * std::clamp( amount, 0.0f, MostDb ) );
        if ( aim == 1.0f && m_gain == 1.0f )
        {   // out of the way; the low band is started again when it is wanted, so it glides in from the sound itself
            if ( n > 0 )
            {
                m_low[0] = L[n - 1];
                m_low[1] = R[n - 1];
            }
            return;
        }
        for ( int i = 0; i < n; ++i )
        {
            m_gain += ( aim - m_gain ) * m_glide;
            m_low[0] += m_a * ( L[i] - m_low[0] );
            m_low[1] += m_a * ( R[i] - m_low[1] );
            L[i] = m_low[0] + m_gain * ( L[i] - m_low[0] );
            R[i] = m_low[1] + m_gain * ( R[i] - m_low[1] );
        }
        if ( std::fabs( m_gain - aim ) < 1.0e-5f ) m_gain = aim;
    }

private:
    float                  m_a = 0.016f;            ///< the one pole's step
    float                  m_low[2] = {};           ///< what lies under the corner, left and right
    float                  m_gain = 1.0f;           ///< the upper range's gain as it stands
    static constexpr float m_glide = 1.0f / 9600;   ///< per sample: 0.2 s at 48 kHz
};

/** @brief The night's curve: how far a night of many hours stands under its beginning. */
struct NightCurve
{
    static constexpr double FullSeconds = 75.0 * 60.0;     ///< the first part, to fall asleep to, at full level
    static constexpr double RiseSeconds = 45.0 * 60.0;     ///< the morning's way back up, where the end is known
    static constexpr double SecondsPerDb = 450.0;          ///< the way down: never faster than a decibel in five minutes
    static constexpr double LeastNight = 3.0 * 3600.0;     ///< a night shorter than this has no curve
    static constexpr float  MostDb = 9.0f;                 ///< the deepest
    /**
     * @brief The gain at a moment of the night. Robert Rich's three sleep concerts (measured 25.12.2026) play their first
     *        part 2 to 9 dB louder than the hours after it, 6 dB on average; the way there takes them minutes to an hour.
     * @param[in] t      seconds since the night began
     * @param[in] depth  how far under the beginning the deep of the night stands, dB (0: no curve)
     * @param[in] end    seconds the night lasts, or a negative number where nobody knows
     * @return dB, 0 .. -depth
     */
    static double db( double t, double depth, double end )
    {
        depth = std::clamp( depth, 0.0, static_cast<double>( MostDb ) );
        if ( depth <= 0.0 || ( end >= 0.0 && end < LeastNight ) ) return 0.0;
        auto smooth = []( double x )
        {
            x = std::clamp( x, 0.0, 1.0 );
            return x * x * ( 3.0 - 2.0 * x );
        };
        const double down = depth * SecondsPerDb;
        double       under = smooth( ( t - FullSeconds ) / down );
        if ( end >= 0.0 ) under *= 1.0 - smooth( ( t - ( end - RiseSeconds ) ) / RiseSeconds );
        return -depth * under;
    }
};

/**
 * @brief The sleep timer and the night's curve on the output: a gain that only ever goes down slowly. The message thread
 *        asks, the audio thread plays; everything between them is an atomic.
 */
class Bedtime
{
public:
    /**
     * @brief Sets the rate; what was asked for goes on.
     * @param[in] sr  the sample rate
     */
    void prepare( double sr ) { m_sr = std::max( sr, 1.0 ); }
    /**
     * @brief The sleep timer: silence in so many seconds, faded to over the last of them.
     * @param[in] seconds  until silence
     * @param[in] fade     seconds of the fade (at most @p seconds)
     */
    void sleepIn( double seconds, double fade )
    {
        const double now = m_now.load( std::memory_order_relaxed );
        m_fade.store( std::max( 1.0, std::min( fade, seconds ) ), std::memory_order_relaxed );
        m_asleep.store( false, std::memory_order_relaxed );
        m_silentAt.store( now + std::max( 0.0, seconds ), std::memory_order_release );
    }
    /** @brief No sleep timer; what had been faded comes back within a few seconds. */
    void stayAwake()
    {
        m_silentAt.store( -1.0, std::memory_order_release );
        m_asleep.store( false, std::memory_order_relaxed );
    }
    /** @brief Seconds until silence. @return negative without a timer */
    double sleepsIn() const
    {
        const double at = m_silentAt.load( std::memory_order_acquire );
        return at < 0.0 ? -1.0 : std::max( 0.0, at - m_now.load( std::memory_order_relaxed ) );
    }
    /** @brief The timer has run out and the output is silent. @return true until stayAwake() or sleepIn() */
    bool asleep() const { return m_asleep.load( std::memory_order_relaxed ); }
    /**
     * @brief A night begins, or its curve is set anew while it lasts.
     * @param[in] depth  the curve's depth, dB
     * @param[in] end    seconds the whole night lasts, or negative
     * @param[in] since  seconds it has lasted already
     */
    void startNight( double depth, double end, double since = 0.0 )
    {
        m_depth.store( depth, std::memory_order_relaxed );
        m_end.store( end, std::memory_order_relaxed );
        m_nightFrom.store( m_now.load( std::memory_order_relaxed ) - since, std::memory_order_release );
    }
    /**
     * @brief The night's curve taken up where another process has left it (Relaunch.h), before anything sounds: at once,
     *        not in an hour's slope.
     * @param[in] db  the gain it stood at, 0 or less
     */
    void resumeAt( double db ) { m_resume.store( std::min( db, 0.0 ), std::memory_order_release ); }
    /** @brief Where the night's curve stands. @return dB, 0 or less */
    double nightDb() const { return m_nightShown.load( std::memory_order_relaxed ); }
    /** @brief The night is over: the level goes back up as slowly as it went down. */
    void stopNight() { m_depth.store( 0.0, std::memory_order_release ); }
    /** @brief The gain as it stands. @return 0 .. 1 */
    float gain() const { return m_shown.load( std::memory_order_relaxed ); }
    /**
     * @brief The gain over a block. Audio thread.
     * @param[in,out] L  left
     * @param[in,out] R  right
     * @param[in]     n  samples
     */
    void process( float *L, float *R, int n )
    {
        if ( n <= 0 ) return;
        const double dt = n / m_sr, now = m_now.load( std::memory_order_relaxed ) + dt;
        m_now.store( now, std::memory_order_relaxed );
        // the night: towards the curve, never faster than its own slope (a decibel in five minutes)
        const double depth = m_depth.load( std::memory_order_acquire );
        const double want =
            depth > 0.0 ? NightCurve::db( now - m_nightFrom.load( std::memory_order_acquire ), depth,
                                          m_end.load( std::memory_order_relaxed ) )
                        : 0.0;
        const double most = dt / 300.0;
        if ( const double from = m_resume.exchange( 1.0, std::memory_order_acquire ); from <= 0.0 ) m_nightDb = from;
        m_nightDb += std::clamp( want - m_nightDb, -most, most );
        m_nightShown.store( m_nightDb, std::memory_order_relaxed );
        // the timer: 48 dB down in a line that begins gently, and out over the last twentieth
        double       sleep = 1.0;
        const double at = m_silentAt.load( std::memory_order_acquire );
        if ( at >= 0.0 )
        {
            const double fade = m_fade.load( std::memory_order_relaxed );
            const double x = std::clamp( 1.0 - ( at - now ) / fade, 0.0, 1.0 );
            sleep = std::pow( 10.0, -2.4 * std::pow( x, 1.5 ) ) * std::min( 1.0, ( 1.0 - x ) * 20.0 );
        }
        // a timer set, moved or taken back is no step: a second and a half on the way
        const double glide = 1.0 - std::exp( -dt / 1.5 );
        m_sleep += ( sleep - m_sleep ) * glide;
        if ( std::fabs( sleep - m_sleep ) < 1.0e-6 ) m_sleep = sleep;
        const float to = static_cast<float>( m_sleep * ( m_nightDb == 0.0 ? 1.0 : std::pow( 10.0, m_nightDb / 20.0 ) ) );
        if ( to != 1.0f || m_gain != 1.0f )
        {
            const float step = ( to - m_gain ) / static_cast<float>( n );
            for ( int i = 0; i < n; ++i )
            {
                const float g = m_gain + step * static_cast<float>( i + 1 );
                L[i] *= g;
                R[i] *= g;
            }
        }
        m_gain = to;
        m_shown.store( to, std::memory_order_relaxed );
        if ( at >= 0.0 && now >= at && to < 1.0e-5f ) m_asleep.store( true, std::memory_order_relaxed );
    }

private:
    double              m_sr = DefaultSampleRate;   ///< the rate
    std::atomic<double> m_now{ 0.0 };               ///< seconds played, the clock of everything here
    std::atomic<double> m_silentAt{ -1.0 };         ///< when the timer ends, on that clock; negative without one
    std::atomic<double> m_fade{ 1800.0 };           ///< the timer's fade, s
    std::atomic<double> m_nightFrom{ 0.0 };         ///< when the night began, on that clock
    std::atomic<double> m_depth{ 0.0 };             ///< the night's depth, dB; 0 none
    std::atomic<double> m_end{ -1.0 };              ///< the night's length, s, or negative
    std::atomic<bool>   m_asleep{ false };          ///< silent at the timer's end
    std::atomic<float>  m_shown{ 1.0f };            ///< the gain for the panel
    std::atomic<double> m_resume{ 1.0 };            ///< resumeAt()'s dB, above 0 none
    std::atomic<double> m_nightShown{ 0.0 };        ///< the curve as it stands, dB
    double              m_nightDb = 0.0;            ///< the curve as it stands (audio thread)
    double              m_sleep = 1.0;              ///< the timer's gain as it stands (audio thread)
    float               m_gain = 1.0f;              ///< the last block's end (audio thread)
};

}   // namespace ambient
