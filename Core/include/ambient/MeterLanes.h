/**
 * @file MeterLanes.h
 * @brief Sixteen band meters stepped side by side: the matching stages' filters, eight to a register (22.12.2026).
 *
 * The balance, the image and the floor match each listen through ten or twelve meters of four trapezoidal
 * state-variable stages (two high passes, two low passes, Simper 2011), one after another for every sample: some 8 %
 * of a preset's render (VTune over 24 presets). The meters do not depend on each
 * other, so they stand in lanes here. Every lane does the arithmetic of BandMeter::run() in its order, without fused
 * multiply-adds, so the numbers are the serial ones bit for bit.
 *
 * A caller takes its meters into the lanes at the start of a stretch of samples, steps, and gives the memory back.
 * @author Rene Weller
 */
#pragma once
#include "ambient/Simd.h"

namespace ambient
{

/** @brief Sixteen meters in lanes; lanes 0 .. 7 and 8 .. 15 are fed one sample each. */
class MeterLanes
{
public:
    static constexpr int Lanes = 16;   ///< the meters held
    static constexpr int Half = 8;     ///< the meters that share an input: 0 .. 7 the first, 8 .. 15 the second

    /**
     * @brief Copies a meter's factors and memory into a lane.
     * @param[in] lane  0 .. 15
     * @param[in] m     the meter: BandMeter or ImageMatch's
     * @tparam M  its type
     */
    template <typename M>
    void take( int lane, const M &m )
    {
        for ( int s = 0; s < 4; ++s )
        {
            m_a1[s][lane] = m.m_a1[s];
            m_a2[s][lane] = m.m_a2[s];
            m_a3[s][lane] = m.m_a3[s];
            m_s1[s][lane] = m.m_s1[s];
            m_s2[s][lane] = m.m_s2[s];
        }
        m_k[lane] = m.m_k;
        // A band without a lower edge needs no test: g is 0 there, both integrators stay at 0 and the high pass hands
        // its input on. A low pass with g = 0 is silent, so the top band is told to let the sample by.
        m_low[lane] = m.m_low;
    }

    /**
     * @brief Copies a lane's memory back into its meter.
     * @param[in]     lane  0 .. 15
     * @param[in,out] m     the meter
     * @tparam M  its type
     */
    template <typename M>
    void give( int lane, M &m ) const
    {
        for ( int s = 0; s < 4; ++s )
        {
            const bool on = s < 2 ? m.m_high : m.m_low;
            if ( !on ) continue;
            m.m_s1[s] = m_s1[s][lane];
            m.m_s2[s] = m_s2[s][lane];
        }
    }

    /** @brief Readies the pass-through masks; once after the last take(). */
    void ready()
    {
        for ( int l = 0; l < Lanes; ++l ) m_pass[l] = m_low[l] ? 0.0f : -1.0f;   // the sign bit is what blendv reads
    }

    /**
     * @brief One step of all lanes, and the squares of what they pass.
     * @param[in]  a   the sample for lanes 0 .. 7
     * @param[in]  b   the sample for lanes 8 .. 15
     * @param[out] sq  16 doubles, aligned to 32: each lane's output squared
     */
    void step( float a, float b, double *sq )
    {
#if AMBIENT_HAS_AVX
        run( _mm256_set1_ps( a ), 0, sq );
        run( _mm256_set1_ps( b ), Half, sq );
#else
        const float in[6] = { a, a, a, b, b, b };
        run( in, 8, sq );
#endif
    }

    /**
     * @brief The same with three inputs a side: lanes 0 and 1 hear the first, 2 and 3 the second, 4 to 7 the third.
     * @param[in]  in  six samples: the three for lanes 0 .. 7, the three for lanes 8 .. 15
     * @param[out] sq  16 doubles, aligned to 32: each lane's output squared
     */
    void stepThree( const float *in, double *sq )
    {
#if AMBIENT_HAS_AVX
        run( _mm256_setr_ps( in[0], in[0], in[1], in[1], in[2], in[2], in[2], in[2] ), 0, sq );
        run( _mm256_setr_ps( in[3], in[3], in[4], in[4], in[5], in[5], in[5], in[5] ), Half, sq );
#else
        run( in, 2, sq );
#endif
    }

private:
#if AMBIENT_HAS_AVX
    /**
     * @brief Eight lanes through their four stages.
     * @param[in]  x   the lanes' inputs
     * @param[in]  h   the first lane, 0 or 8
     * @param[out] sq  receives the squares at h .. h + 7
     */
    void run( __m256 x, int h, double *sq )
    {
        const __m256 two = _mm256_set1_ps( 2.0f ), k = _mm256_load_ps( m_k + h ), pass = _mm256_load_ps( m_pass + h );
        for ( int s = 0; s < 4; ++s )
        {
            const __m256 a1 = _mm256_load_ps( m_a1[s] + h ), a2 = _mm256_load_ps( m_a2[s] + h ),
                         a3 = _mm256_load_ps( m_a3[s] + h );
            const __m256 s1 = _mm256_load_ps( m_s1[s] + h ), s2 = _mm256_load_ps( m_s2[s] + h );
            const __m256 v3 = _mm256_sub_ps( x, s2 );
            const __m256 v1 = _mm256_add_ps( _mm256_mul_ps( a1, s1 ), _mm256_mul_ps( a2, v3 ) );
            const __m256 v2 = _mm256_add_ps( _mm256_add_ps( s2, _mm256_mul_ps( a2, s1 ) ), _mm256_mul_ps( a3, v3 ) );
            _mm256_store_ps( m_s1[s] + h, _mm256_sub_ps( _mm256_mul_ps( two, v1 ), s1 ) );
            _mm256_store_ps( m_s2[s] + h, _mm256_sub_ps( _mm256_mul_ps( two, v2 ), s2 ) );
            x = s < 2 ? _mm256_sub_ps( _mm256_sub_ps( x, _mm256_mul_ps( k, v1 ) ), v2 ) : _mm256_blendv_ps( v2, x, pass );
        }
        const __m256d lo = _mm256_cvtps_pd( _mm256_castps256_ps128( x ) ), hi = _mm256_cvtps_pd( _mm256_extractf128_ps( x, 1 ) );
        _mm256_store_pd( sq + h, _mm256_mul_pd( lo, lo ) );
        _mm256_store_pd( sq + h + 4, _mm256_mul_pd( hi, hi ) );
    }
#else
    /**
     * @brief All lanes through their four stages, the plain loop.
     * @param[in]  in    six samples, three a side
     * @param[in]  each  lanes a sample feeds before the next one's turn; the third feeds the rest of its side
     * @param[out] sq    16 doubles: each lane's output squared
     */
    void run( const float *in, int each, double *sq )
    {
        float x[Lanes];
        for ( int l = 0; l < Half; ++l )
        {
            const int from = l / each < 2 ? l / each : 2;
            x[l] = in[from];
            x[l + Half] = in[3 + from];
        }
        for ( int s = 0; s < 4; ++s )
            for ( int l = 0; l < Lanes; ++l )
            {
                const float v3 = x[l] - m_s2[s][l];
                const float v1 = m_a1[s][l] * m_s1[s][l] + m_a2[s][l] * v3;
                const float v2 = m_s2[s][l] + m_a2[s][l] * m_s1[s][l] + m_a3[s][l] * v3;
                m_s1[s][l] = 2.0f * v1 - m_s1[s][l];
                m_s2[s][l] = 2.0f * v2 - m_s2[s][l];
                x[l] = s < 2 ? x[l] - m_k[l] * v1 - v2 : ( m_low[l] ? v2 : x[l] );
            }
        for ( int l = 0; l < Lanes; ++l ) sq[l] = static_cast<double>( x[l] ) * x[l];
    }
#endif

    alignas( 32 ) float m_a1[4][Lanes] = {};   ///< the stages' first factors, a lane a meter
    alignas( 32 ) float m_a2[4][Lanes] = {};   ///< their second
    alignas( 32 ) float m_a3[4][Lanes] = {};   ///< their third
    alignas( 32 ) float m_s1[4][Lanes] = {};   ///< their first integrators
    alignas( 32 ) float m_s2[4][Lanes] = {};   ///< their second
    alignas( 32 ) float m_k[Lanes] = {};       ///< the dampings
    alignas( 32 ) float m_pass[Lanes] = {};    ///< -1 where the low passes let the sample by
    bool m_low[Lanes] = {};                    ///< the band has an upper edge
};

}   // namespace ambient
