/**
 * @file Tape.cpp
 * @brief The instrument's tape (see Tape.h).
 * @author Rene Weller
 */
#include "Tape.h"

#include <juce_events/juce_events.h>

#include <algorithm>

namespace frame
{

Tape::Tape() : juce::Thread( "tape" ) {}

Tape::~Tape()
{
    m_running.store( false );
    stop();
    signalThreadShouldExit();
    notify();
    stopThread( 5000 );
}

void Tape::prepare( double sampleRate )
{
    if ( sampleRate == m_rate ) return;
    stop();
    m_running.store( false );
    ask(
        [this, sampleRate]
        {
            m_kept.clear();
            m_keptSamples = 0;
            m_keptSeconds.store( 0.0 );
            m_ring.setSize( 0, 0 );
            m_ringIn.store( 0 );
            m_ringOut.store( 0 );
            m_rate = sampleRate;
        } );
}

void Tape::setMinutes( int minutes )
{
    m_minutes.store( juce::jlimit( 0, 60, minutes ) );
    if ( m_minutes.load() == 0 )
        ask(
            [this]
            {
                m_kept.clear();
                m_keptSamples = 0;
                m_keptSeconds.store( 0.0 );
            } );
    updateRunning();
}

void Tape::updateRunning()
{
    const bool on = m_rate > 0.0 && ( m_minutes.load() > 0 || m_recording.load() );
    if ( on && m_ring.getNumSamples() == 0 )
    {   // made while push() is still kept out, and there until the rate changes
        ask(
            [this]
            {
                m_piece.setSize( 2, static_cast<int>( PieceSeconds * m_rate ) );
                m_ring.setSize( 2, static_cast<int>( RingSeconds * m_rate ) );
                m_ring.clear();
            } );
        if ( !isThreadRunning() ) startThread( juce::Thread::Priority::low );
    }
    m_running.store( on, std::memory_order_release );
}

void Tape::push( const float *L, const float *R, int n )
{
    if ( !m_running.load( std::memory_order_acquire ) ) return;
    const std::int64_t in = m_ringIn.load( std::memory_order_relaxed );
    const int          size = m_ring.getNumSamples();
    if ( in + n - m_ringOut.load( std::memory_order_acquire ) > size )
    {
        m_dropped.fetch_add( n, std::memory_order_relaxed );
        return;
    }
    const int at = static_cast<int>( in % size ), first = std::min( n, size - at );
    const float *from[2] = { L, R };
    for ( int c = 0; c < 2; ++c )
    {
        juce::FloatVectorOperations::copy( m_ring.getWritePointer( c, at ), from[c], first );
        if ( n > first ) juce::FloatVectorOperations::copy( m_ring.getWritePointer( c ), from[c] + first, n - first );
    }
    m_ringIn.store( in + n, std::memory_order_release );
}

void Tape::drain( bool cut )
{
    const int size = m_ring.getNumSamples(), whole = m_piece.getNumSamples();
    if ( size == 0 ) return;
    for ( ;; )
    {
        const std::int64_t out = m_ringOut.load( std::memory_order_relaxed );
        const int n = static_cast<int>( std::min<std::int64_t>( whole, m_ringIn.load( std::memory_order_acquire ) - out ) );
        if ( n <= 0 || ( n < whole && !cut ) ) return;
        const int at = static_cast<int>( out % size ), first = std::min( n, size - at );
        for ( int c = 0; c < 2; ++c )
        {
            m_piece.copyFrom( c, 0, m_ring, c, at, first );
            if ( n > first ) m_piece.copyFrom( c, first, m_ring, c, 0, n - first );
        }
        m_ringOut.store( out + n, std::memory_order_release );
        take( n );
    }
}

void Tape::take( int n )
{
    write( m_piece, n );
    const int minutes = m_minutes.load();
    if ( minutes > 0 )
    {
        Packed p;
        p.m_samples = n;
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::MemoryOutputStream>( p.m_flac, false );
        juce::FlacAudioFormat               flac;
        const auto options = juce::AudioFormatWriterOptions{}
                                 .withSampleRate( m_rate )
                                 .withNumChannels( 2 )
                                 .withBitsPerSample( 24 )
                                 .withQualityOptionIndex( 2 );
        if ( auto w = flac.createWriterFor( out, options ) )
        {
            w->writeFromAudioSampleBuffer( m_piece, 0, n );
            w.reset();   // the stream's end goes into the block here
            m_kept.push_back( std::move( p ) );
            m_keptSamples += n;
        }
    }
    const auto most = static_cast<std::int64_t>( minutes * 60.0 * m_rate );
    while ( !m_kept.empty() && m_keptSamples - m_kept.front().m_samples >= most )
    {
        m_keptSamples -= m_kept.front().m_samples;
        m_kept.pop_front();
    }
    m_keptSeconds.store( static_cast<double>( m_keptSamples ) / m_rate );
}

void Tape::write( const juce::AudioBuffer<float> &audio, int n )
{
    if ( m_writer == nullptr || n <= 0 ) return;
    if ( !m_writer->writeFromAudioSampleBuffer( audio, 0, n ) )
    {
        {
            const juce::ScopedLock hold( m_asks );
            m_problem = "the recording stopped after " + juce::String( juce::roundToInt( m_written / m_rate ) ) +
                        " s: the file could not be written on (is the disk full?)";
        }
        close();
        m_recording.store( false );
        return;
    }
    m_written += n;
    m_recordedSeconds.store( static_cast<double>( m_written ) / m_rate );
    if ( static_cast<double>( m_written - m_flushed ) > 30.0 * m_rate )
    {   // half a minute is the most a crash or a power cut can take
        m_writer->flush();
        m_flushed = m_written;
    }
}

void Tape::close()
{
    m_writer.reset();
}

void Tape::unpackAll( const std::function<bool( juce::AudioBuffer<float> &, int )> &each ) const
{
    juce::FlacAudioFormat    flac;
    juce::AudioBuffer<float> audio;
    for ( const Packed &p : m_kept )
    {
        std::unique_ptr<juce::AudioFormatReader> r(
            flac.createReaderFor( new juce::MemoryInputStream( p.m_flac, false ), true ) );
        if ( r == nullptr ) continue;
        audio.setSize( 2, p.m_samples, false, false, true );
        r->read( &audio, 0, p.m_samples, 0, true, true );
        if ( !each( audio, p.m_samples ) ) return;
    }
}

std::unique_ptr<juce::AudioFormatWriter> Tape::writerFor( const juce::File &file, double sampleRate, bool floating )
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream>( file );
    if ( !stream->openedOk() ) return nullptr;
    const bool                          wav = file.hasFileExtension( "wav" );
    std::unique_ptr<juce::OutputStream> out = std::move( stream );
    auto options = juce::AudioFormatWriterOptions{}.withSampleRate( sampleRate ).withNumChannels( 2 );
    if ( wav )
        return juce::WavAudioFormat().createWriterFor( out, options.withBitsPerSample( floating ? 32 : 24 ) );
    return juce::FlacAudioFormat().createWriterFor( out, options.withBitsPerSample( 24 ).withQualityOptionIndex( 5 ) );
}

void Tape::ask( std::function<void()> what )
{
    if ( !isThreadRunning() )
    {   // standing still: nothing to wait for, and nobody else there
        what();
        return;
    }
    auto done = std::make_shared<juce::WaitableEvent>();
    {
        const juce::ScopedLock hold( m_asks );
        m_work.push_back( [what = std::move( what ), done] {
            what();
            done->signal();
        } );
    }
    notify();
    done->wait( 20000 );
}

void Tape::keep( const juce::File &file, std::function<void( double )> done )
{
    if ( m_rate <= 0.0 || !isThreadRunning() )
    {
        if ( done ) done( 0.0 );
        return;
    }
    const juce::ScopedLock hold( m_asks );
    m_work.push_back(
        [this, file, done]
        {
            drain( true );
            std::int64_t at = 0;
            const auto   total = m_keptSamples, ramp = static_cast<std::int64_t>( m_rate );
            if ( total > 0 )
                if ( auto w = writerFor( file, m_rate, false ) )
                    unpackAll(
                        [&]( juce::AudioBuffer<float> &a, int n )
                        {
                            for ( int i = 0; i < n; ++i )
                            {
                                const std::int64_t edge = std::min( at + i, total - 1 - at - i );
                                if ( edge >= ramp ) continue;
                                const float x = static_cast<float>( edge ) / static_cast<float>( ramp );
                                const float g = x * x * ( 3.0f - 2.0f * x );
                                for ( int c = 0; c < 2; ++c ) a.getWritePointer( c )[i] *= g;
                            }
                            if ( !w->writeFromAudioSampleBuffer( a, 0, n ) )
                            {
                                at = 0;
                                return false;
                            }
                            at += n;
                            return true;
                        } );
            const double seconds = static_cast<double>( at ) / m_rate;
            if ( seconds <= 0.0 ) file.deleteFile();
            if ( done ) juce::MessageManager::callAsync( [done, seconds] { done( seconds ); } );
        } );
    notify();
}

bool Tape::record( const juce::File &file, bool fromBack )
{
    stop();
    if ( m_rate <= 0.0 ) return false;
    auto made = std::make_shared<std::unique_ptr<juce::AudioFormatWriter>>( writerFor( file, m_rate, true ) );
    if ( *made == nullptr ) return false;
    m_file = file;
    {
        const juce::ScopedLock hold( m_asks );
        m_problem.clear();
    }
    ask(
        [this, made, fromBack]
        {
            drain( true );   // what has sounded until now is not the recording's, unless it is asked for
            m_written = m_flushed = 0;
            m_dropped.store( 0 );
            m_recordedSeconds.store( 0.0 );
            m_recording.store( true );
            m_writer = std::move( *made );
            if ( fromBack )
                unpackAll(
                    [this]( juce::AudioBuffer<float> &a, int n )
                    {
                        write( a, n );
                        return m_writer != nullptr;
                    } );
        } );
    updateRunning();
    return true;
}

void Tape::stop()
{
    if ( m_recording.load() )
        ask(
            [this]
            {
                drain( true );
                close();
                m_recording.store( false );
                if ( const int lost = m_dropped.load(); lost > 0 )
                {
                    const juce::ScopedLock hold( m_asks );
                    m_problem = juce::String( lost / m_rate, 1 ) + " s are missing in the recording: the disk or the "
                                                                   "computer did not keep up";
                }
            } );
    updateRunning();
}

juce::String Tape::problem() const
{
    const juce::ScopedLock hold( m_asks );
    return m_problem;
}

void Tape::run()
{
    for ( ;; )
    {
        std::vector<std::function<void()>> work;
        {
            const juce::ScopedLock hold( m_asks );
            work.swap( m_work );
        }
        for ( auto &w : work ) w();
        drain( false );
        if ( threadShouldExit() ) return;
        wait( 250 );
    }
}

}   // namespace frame
