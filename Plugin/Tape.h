/**
 * @file Tape.h
 * @brief The instrument's tape: the last minutes kept in memory and written when somebody asks for them, and a recording
 *        to a file (25.12.2026). Shared by the family.
 *
 * The best moment of a night is over before a hand has found Record. So the tape always runs: the audio thread writes a
 * ring of twenty seconds, a thread of its own takes it out in pieces and packs them (FLAC, 24 bit, in memory) and lets go of what is older than the
 * minutes asked for -- ten of them take some 60 to 90 MB and a hundredth of a core. A recording is the same tape
 * written on to a file, from now or from the oldest minute kept.
 * @author Rene Weller
 */
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

namespace frame
{

/** @brief A tape that always runs. push() is the audio thread's, everything else the message thread's. */
class Tape final : private juce::Thread
{
public:
    /** @brief A tape standing still: prepare() and setMinutes() or record() start it. */
    Tape();
    /** @brief Finishes a recording and lets go of what was kept. */
    ~Tape() override;
    /**
     * @brief The device's rate. Another one than before ends a recording and forgets what was kept.
     * @param[in] sampleRate  the rate
     * @pre push() is not being called
     */
    void prepare( double sampleRate );
    /**
     * @brief How many minutes are kept.
     * @param[in] minutes  0 (none) .. 60
     */
    void setMinutes( int minutes );
    /** @brief How many minutes are kept. @return 0 .. 60 */
    int minutes() const { return m_minutes.load( std::memory_order_relaxed ); }
    /** @brief How much is there to be kept now. @return seconds */
    double keptSeconds() const { return m_keptSeconds.load( std::memory_order_relaxed ); }
    /**
     * @brief A block of the instrument's output. Audio thread; allocates nothing and waits for nobody.
     * @param[in] L  left
     * @param[in] R  right
     * @param[in] n  samples
     */
    void push( const float *L, const float *R, int n );
    /**
     * @brief Writes the minutes kept to a file (.flac, or .wav: 24 bit), with a second's fade at either end. Returns at
     *        once; the tape runs on.
     * @param[in] file  the file; replaced
     * @param[in] done  called on the message thread: the seconds written (0: nothing there, or it could not be written)
     */
    void keep( const juce::File &file, std::function<void( double )> done );
    /**
     * @brief Records to a file from now on (.flac 24 bit, .wav 32 bit float), or from the oldest minute kept.
     * @param[in] file      the file; replaced
     * @param[in] fromBack  with what is kept in front
     * @return false when the file cannot be written
     */
    bool record( const juce::File &file, bool fromBack = false );
    /** @brief Ends the recording and closes its file; returns when it is closed. */
    void stop();
    /** @brief Whether a recording runs. @return true between record() and stop(), unless writing failed (problem()) */
    bool recording() const { return m_recording.load( std::memory_order_relaxed ); }
    /** @brief The recording's length, what was kept in front of it included. @return seconds */
    double recordedSeconds() const { return m_recordedSeconds.load( std::memory_order_relaxed ); }
    /** @brief How far the packing is behind the audio thread. @return samples pushed and not taken yet */
    std::int64_t behind() const
    {
        return m_ringIn.load( std::memory_order_relaxed ) - m_ringOut.load( std::memory_order_relaxed );
    }
    /** @brief What went wrong with the last recording, in words. @return "" when nothing did */
    juce::String problem() const;
    /** @brief The file of the recording that runs or ran last. @return the file */
    juce::File file() const { return m_file; }

private:
    /** @brief A piece packed. */
    struct Packed
    {
        juce::MemoryBlock m_flac;          ///< a FLAC file of 24 bit
        int               m_samples = 0;   ///< its length
    };
    static constexpr double PieceSeconds = 5.0;   ///< a piece's length
    static constexpr double RingSeconds = 20.0;   ///< how far the audio thread can be ahead of the packing
    /** @brief The tape's thread: packs what the ring holds and does what ask() brings. */
    void run() override;
    /** @brief Takes whole pieces out of the ring, and with @p cut all there is. @param[in] cut  all */
    void drain( bool cut );
    /** @brief Keeps m_piece packed and writes it on to a recording. @param[in] n  samples in it */
    void take( int n );
    /** @brief Writes samples to the recording; a failure ends it. @param[in] audio  two channels @param[in] n  samples */
    void write( const juce::AudioBuffer<float> &audio, int n );
    /**
     * @brief Every piece kept, unpacked one after the other.
     * @param[in] each  receives a buffer and its length; false ends it
     */
    void unpackAll( const std::function<bool( juce::AudioBuffer<float> &, int )> &each ) const;
    /** @brief Closes the recording's file. */
    void close();
    /** @brief Has the tape's thread do something and waits for it. @param[in] what  the work */
    void ask( std::function<void()> what );
    /** @brief Starts or ends the taking of blocks as somebody needs them. */
    void updateRunning();
    /**
     * @brief A writer for a file by its ending.
     * @param[in] file        the file; replaced
     * @param[in] sampleRate  the rate
     * @param[in] floating    a .wav in 32 bit float rather than 24 bit
     * @return the writer, or null
     */
    static std::unique_ptr<juce::AudioFormatWriter> writerFor( const juce::File &file, double sampleRate, bool floating );

    double                              m_rate = 0.0;           ///< the device's rate
    std::atomic<bool>                   m_running{ false };     ///< push() takes blocks
    std::atomic<int>                    m_minutes{ 0 };         ///< minutes kept
    std::atomic<bool>                   m_recording{ false };   ///< a recording runs
    std::atomic<double>                 m_keptSeconds{ 0.0 };       ///< seconds kept, for the panel
    std::atomic<double>                 m_recordedSeconds{ 0.0 };   ///< seconds recorded, for the panel
    std::atomic<int>                    m_dropped{ 0 };   ///< samples the packing was too slow for
    juce::AudioBuffer<float>            m_ring;           ///< the audio thread writes it, the tape's thread reads it
    std::atomic<std::int64_t>           m_ringIn{ 0 };    ///< samples ever written into the ring
    std::atomic<std::int64_t>           m_ringOut{ 0 };   ///< samples ever read from it
    juce::AudioBuffer<float>            m_piece;                         ///< a piece on its way (the tape's thread)
    std::deque<Packed>                  m_kept;           ///< the last minutes (the tape's thread)
    std::int64_t                        m_keptSamples = 0;   ///< their length (the tape's thread)
    std::unique_ptr<juce::AudioFormatWriter> m_writer;       ///< the recording's (the tape's thread)
    std::int64_t                             m_written = 0;   ///< samples in it
    std::int64_t                             m_flushed = 0;   ///< samples in it at the last flush
    juce::CriticalSection                    m_asks;      ///< guards m_work and m_problem
    std::vector<std::function<void()>>       m_work;      ///< what the message thread asked for
    juce::String                             m_problem;   ///< what went wrong with the recording
    juce::File                               m_file;      ///< the recording's file
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( Tape )
};

}   // namespace frame
