/**
 * @file Simd.h
 * @brief The loops worth vectorising by hand.
 *
 * Every voice is a bank of rotating phasors: per sample and per partial, one complex multiply to
 * turn the phasor, one multiply-add into the sum, one add to ramp the amplitude. With up to six
 * strands of thirty-two partials in sixteen voices, plus three source slots that run the same
 * bank, this loop is most of the instrument's arithmetic. The compiler vectorises parts of it,
 * but not the reduction, because floating-point addition is not associative and it may not
 * reorder the sum on its own. Doing it here is the one place where saying so explicitly pays.
 *
 * The bank has THREE of these loops, and until 13.09.2026 only the first was written out:
 *
 *   phasorBankStep        the plain one: one sum, every partial in the middle.
 *   phasorBankStepStereo  a left and a right weight per partial -- Partial Spread, which gives
 *                         every partial its own place between the ears. Two sums.
 *   phasorBankStepFm      the feedback loop phase-modulating every partial: one more rotation by
 *                         a clamped angle, and two Newton steps to put the phasor back on the
 *                         unit circle.
 *
 * Measured on one additive source at 32 partials and six strands, everything else shut: the plain
 * loop 4.9 % of a core, the stereo one 10.3 % (+111 %), the FM one 16.7 % (+241 %). 2332 presets
 * of the 2.0 library carry Partial Spread and 1038 carry feedback FM -- about a quarter of it --
 * so two of the three hot loops were scalar for most of the presets that are dear to begin with.
 * They are the same arithmetic as the first, with two accumulators or one more rotation.
 *
 * The scalar path stays, and is what any platform without AVX2 or NEON compiles: the same
 * arithmetic in a different order, and the difference between them is the last bit or two of the
 * sum. The Quest's arm64 now takes the NEON path here rather than the scalar one -- four lanes
 * instead of eight, and a horizontal add that is written out because AArch64's vaddvq is not in
 * the test shim.
 *
 * Every loop here takes the bank as flat arrays -- cos and sin of each phasor, cos and sin of its
 * per-sample rotation, its amplitude and the amplitude's per-sample step -- steps all of them in
 * place, and returns the sample. The vector part handles as many whole groups of eight (AVX) or
 * four (NEON) lanes as fit; a scalar tail finishes the rest, so `n` may be anything.
 * @author Rene Weller
 *
 * @par Compile Flags:
 *   @arg @c AMBIENT_AVX - the eight-lane AVX2 paths with MSVC on x64 (Core/CMakeLists.txt sets it)
 *   @arg @c AMBIENT_NEON_SHIM - the NEON paths on x86 through Tests/neonshim, so the four-lane code is tested on the
 *                               desktop
 */
#pragma once
#include "Dsp.h"

/**
 * @def AMBIENT_HAS_AVX
 * @brief 1 when the eight-lane AVX2 paths compile in (GCC/Clang with -mavx2, or MSVC with /arch:AVX
 *        or the AMBIENT_AVX define on x64), else 0 and the scalar tail does everything.
 */
#if defined( __AVX2__ ) || ( defined( _MSC_VER ) && defined( __AVX__ ) ) ||                                            \
    ( defined( _MSC_VER ) && defined( _M_X64 ) && defined( AMBIENT_AVX ) )
  #define AMBIENT_HAS_AVX 1
  #include <immintrin.h>
#else
  #define AMBIENT_HAS_AVX 0
#endif

/**
 * @def AMBIENT_HAS_NEON
 * @brief 1 when the four-lane NEON paths compile in (any arm64, or the x86 test shim), else 0.
 *
 * The other half of the instrument's world: the Quest's arm64. Four lanes rather than eight, and
 * no gather at all -- a grain reads eight different places in a clip, and on NEON those are eight
 * loads whatever else happens. What vectorises there is the window and the two accumulations,
 * which is most of the arithmetic but not the memory.
 * AMBIENT_NEON_SHIM is an x86 test build that runs the NEON paths through Tests/neonshim/arm_neon.h,
 * which spells the few intrinsics out lane by lane (see Tests/CMakeLists.txt).
 */
#if defined( __aarch64__ ) || defined( _M_ARM64 ) || defined( __ARM_NEON ) || defined( __ARM_NEON__ ) ||               \
    defined( AMBIENT_NEON_SHIM )
  #define AMBIENT_HAS_NEON 1
  #include <arm_neon.h>
#else
  #define AMBIENT_HAS_NEON 0
#endif

namespace ambient
{

#if AMBIENT_HAS_AVX
/**
 * @brief The first three stages of a radix-2 transform -- lengths 2, 4 and 8 -- inside a register of eight.
 *
 * Shared by the instrument's Fft and the convolver's (22.12.2026): their spans are shorter than a register, so the
 * loops over whole registers cannot take them. Every lane holds a + t or a - t of its butterfly, computed as the plain
 * loop does it, without fused operations.
 */
struct FftFirstThree
{
    static constexpr float Rest[8] = {};   ///< turns for a transform too short to use this
    __m256 m_c[3],   ///< each stage's cosines, a lane each
        m_s[3];      ///< its sines, with the direction's sign
    /**
     * @brief Spreads the first stages' turns over the lanes.
     * @param[in] c    the cosines, the stage of half length h at h .. 2h - 1
     * @param[in] s    the sines, laid out the same way
     * @param[in] dir  what the sines are multiplied by: 1, or -1 to turn the other way
     */
    FftFirstThree( const float *c, const float *s, float dir )
    {
        const __m256 d = _mm256_set1_ps( dir );
        m_c[0] = _mm256_set1_ps( c[1] );
        m_s[0] = _mm256_mul_ps( d, _mm256_set1_ps( s[1] ) );
        m_c[1] = _mm256_setr_ps( c[2], c[3], c[2], c[3], c[2], c[3], c[2], c[3] );
        m_s[1] = _mm256_mul_ps( d, _mm256_setr_ps( s[2], s[3], s[2], s[3], s[2], s[3], s[2], s[3] ) );
        m_c[2] = _mm256_setr_ps( c[4], c[5], c[6], c[7], c[4], c[5], c[6], c[7] );
        m_s[2] = _mm256_mul_ps( d, _mm256_setr_ps( s[4], s[5], s[6], s[7], s[4], s[5], s[6], s[7] ) );
    }
    /**
     * @brief The three stages over eight neighbouring points.
     * @param[in,out] re  their real parts
     * @param[in,out] im  their imaginary parts
     */
    void run( float *re, float *im ) const
    {
        __m256 r = _mm256_loadu_ps( re ), i = _mm256_loadu_ps( im );
        stage<1>( r, i );
        stage<2>( r, i );
        stage<4>( r, i );
        _mm256_storeu_ps( re, r );
        _mm256_storeu_ps( im, i );
    }
    /**
     * @brief One stage over a run of points.
     * @param[in,out] re    the real parts
     * @param[in,out] im    the imaginary parts
     * @param[in]     from  the first point, a multiple of eight
     * @param[in]     to    one past the last, likewise
     * @tparam H  half the stage's length: 1, 2 or 4
     */
    template <int H>
    void pass( float *re, float *im, int from, int to ) const
    {
        for ( int p = from; p < to; p += 8 )
        {
            __m256 r = _mm256_loadu_ps( re + p ), i = _mm256_loadu_ps( im + p );
            stage<H>( r, i );
            _mm256_storeu_ps( re + p, r );
            _mm256_storeu_ps( im + p, i );
        }
    }

private:
    /**
     * @brief Every lane of one of the two operands of a stage's butterflies.
     * @param[in] v  eight points
     * @return the first operand (B false) or the second (B true) of the butterfly each lane belongs to
     * @tparam H  half the stage's length
     * @tparam B  which operand
     */
    template <int H, bool B>
    static __m256 operand( __m256 v )
    {
        if constexpr ( H == 1 )
            return B ? _mm256_movehdup_ps( v ) : _mm256_moveldup_ps( v );
        else if constexpr ( H == 2 )
            return _mm256_permute_ps( v, B ? 0xee : 0x44 );
        else
            return _mm256_permute2f128_ps( v, v, B ? 0x11 : 0x00 );
    }
    /**
     * @brief One stage inside the register.
     * @param[in,out] r  eight real parts
     * @param[in,out] i  eight imaginary parts
     * @tparam H  half the stage's length
     */
    template <int H>
    void stage( __m256 &r, __m256 &i ) const
    {
        constexpr int K = H == 1 ? 0 : ( H == 2 ? 1 : 2 ), Lower = H == 1 ? 0xaa : ( H == 2 ? 0xcc : 0xf0 );
        const __m256  sign = _mm256_blend_ps( _mm256_setzero_ps(), _mm256_set1_ps( -0.0f ), Lower );
        const __m256  br = operand<H, true>( r ), bi = operand<H, true>( i );
        const __m256  tr = _mm256_sub_ps( _mm256_mul_ps( br, m_c[K] ), _mm256_mul_ps( bi, m_s[K] ) );
        const __m256  ti = _mm256_add_ps( _mm256_mul_ps( br, m_s[K] ), _mm256_mul_ps( bi, m_c[K] ) );
        r = _mm256_add_ps( operand<H, false>( r ), _mm256_xor_ps( tr, sign ) );
        i = _mm256_add_ps( operand<H, false>( i ), _mm256_xor_ps( ti, sign ) );
    }
};

/**
 * @brief The eight lanes added up. Written once: three loops end with it.
 * @param[in] acc  the accumulator
 * @return     the sum of its eight lanes
 */
inline float horizontalSum( __m256 acc )
{
    __m128 lo = _mm256_castps256_ps128( acc ), hi = _mm256_extractf128_ps( acc, 1 );
    lo = _mm_add_ps( lo, hi );
    lo = _mm_add_ps( lo, _mm_movehl_ps( lo, lo ) );
    lo = _mm_add_ss( lo, _mm_shuffle_ps( lo, lo, 1 ) );
    return _mm_cvtss_f32( lo );
}
#elif AMBIENT_HAS_NEON
/**
 * @brief The same for four lanes, through memory rather than through vaddvq: the test shim spells out
 *        only the intrinsics the instrument uses, and one store is not worth another entry in it.
 * @param[in] acc  the accumulator
 * @return     the sum of its four lanes
 */
inline float horizontalSum( float32x4_t acc )
{
    float v[4];
    vst1q_f32( v, acc );
    return ( v[0] + v[1] ) + ( v[2] + v[3] );
}
#endif

/**
 * @brief The same step with a left and a right weight per partial: two sums instead of one, for the
 *        bank whose partials are spread across the field one by one (Partial Spread).
 *
 * See phasorBankStep for the step itself; the only difference is that partial h's sample
 * amp[h] * ps[h] is added into the left sum times wL[h] and into the right sum times wR[h].
 * @param[in,out] pc    cos of each phasor, updated in place
 * @param[in,out] ps    sin of each phasor, updated in place
 * @param[in]     rc    cos of each phasor's per-sample rotation
 * @param[in]     rs    sin of each phasor's per-sample rotation
 * @param[in,out] amp   each partial's amplitude, stepped in place
 * @param[in]     step  each amplitude's per-sample increment (the control-rate ramp)
 * @param[in]     n     partials to process, 0 .. the array length
 * @param[in]     wL    each partial's left weight
 * @param[in]     wR    each partial's right weight
 * @param[out]    outL  receives the left sum
 * @param[out]    outR  receives the right sum
 */
inline void phasorBankStepStereo( float *pc, float *ps, const float *rc, const float *rs, float *amp, const float *step,
                                  int n, const float *wL, const float *wR, float &outL, float &outR )
{
    int   h = 0;
    float sumL = 0.0f, sumR = 0.0f;
#if AMBIENT_HAS_AVX
    __m256 accL = _mm256_setzero_ps(), accR = _mm256_setzero_ps();
    for ( ; h + 8 <= n; h += 8 )
    {
        const __m256 c = _mm256_loadu_ps( pc + h ), s = _mm256_loadu_ps( ps + h );
        const __m256 kc = _mm256_loadu_ps( rc + h ), ks = _mm256_loadu_ps( rs + h );
        const __m256 a = _mm256_loadu_ps( amp + h );
        const __m256 v = _mm256_mul_ps( a, s );
        accL = _mm256_add_ps( accL, _mm256_mul_ps( v, _mm256_loadu_ps( wL + h ) ) );
        accR = _mm256_add_ps( accR, _mm256_mul_ps( v, _mm256_loadu_ps( wR + h ) ) );
        _mm256_storeu_ps( pc + h, _mm256_sub_ps( _mm256_mul_ps( c, kc ), _mm256_mul_ps( s, ks ) ) );
        _mm256_storeu_ps( ps + h, _mm256_add_ps( _mm256_mul_ps( s, kc ), _mm256_mul_ps( c, ks ) ) );
        _mm256_storeu_ps( amp + h, _mm256_add_ps( a, _mm256_loadu_ps( step + h ) ) );
    }
    sumL = horizontalSum( accL );
    sumR = horizontalSum( accR );
#elif AMBIENT_HAS_NEON
    float32x4_t accL = vdupq_n_f32( 0.0f ), accR = vdupq_n_f32( 0.0f );
    for ( ; h + 4 <= n; h += 4 )
    {
        const float32x4_t c = vld1q_f32( pc + h ), s = vld1q_f32( ps + h );
        const float32x4_t kc = vld1q_f32( rc + h ), ks = vld1q_f32( rs + h );
        const float32x4_t a = vld1q_f32( amp + h );
        const float32x4_t v = vmulq_f32( a, s );
        accL = vmlaq_f32( accL, v, vld1q_f32( wL + h ) );
        accR = vmlaq_f32( accR, v, vld1q_f32( wR + h ) );
        vst1q_f32( pc + h, vmlsq_f32( vmulq_f32( c, kc ), s, ks ) );
        vst1q_f32( ps + h, vmlaq_f32( vmulq_f32( s, kc ), c, ks ) );
        vst1q_f32( amp + h, vaddq_f32( a, vld1q_f32( step + h ) ) );
    }
    sumL = horizontalSum( accL );
    sumR = horizontalSum( accR );
#endif
    for ( ; h < n; ++h )
    {
        const float v = amp[h] * ps[h];
        sumL += v * wL[h];
        sumR += v * wR[h];
        const float nc = pc[h] * rc[h] - ps[h] * rs[h];
        ps[h] = ps[h] * rc[h] + pc[h] * rs[h];
        pc[h] = nc;
        amp[h] += step[h];
    }
    outL = sumL;
    outR = sumR;
}

/**
 * @brief One sample of a phasor bank: turns every phasor by its own rotation, sums amp*sin, and steps
 *        the amplitudes. Returns the sum. `n` may be anything from 0 to the array length.
 *
 * The sample is taken BEFORE the turn, so partial h contributes amp[h] * ps[h] as they stand on
 * entry; then (pc, ps) is turned by (rc, rs) as a complex product and amp advanced by step.
 * @param[in,out] pc    cos of each phasor, updated in place
 * @param[in,out] ps    sin of each phasor, updated in place
 * @param[in]     rc    cos of each phasor's per-sample rotation
 * @param[in]     rs    sin of each phasor's per-sample rotation
 * @param[in,out] amp   each partial's amplitude, stepped in place
 * @param[in]     step  each amplitude's per-sample increment (the control-rate ramp)
 * @param[in]     n     partials to process
 * @return the sum of amp[h] * ps[h] over the n partials
 */
inline float phasorBankStep( float *pc, float *ps, const float *rc, const float *rs, float *amp, const float *step,
                             int n )
{
    int   h = 0;
    float sum = 0.0f;
#if AMBIENT_HAS_AVX
    __m256 acc = _mm256_setzero_ps();
    for ( ; h + 8 <= n; h += 8 )
    {
        const __m256 c = _mm256_loadu_ps( pc + h ), s = _mm256_loadu_ps( ps + h );
        const __m256 kc = _mm256_loadu_ps( rc + h ), ks = _mm256_loadu_ps( rs + h );
        const __m256 a = _mm256_loadu_ps( amp + h );
        acc = _mm256_add_ps( acc, _mm256_mul_ps( a, s ) );
        // (c, s) turned by (kc, ks): the complex product, which is two multiplies and a subtract
        // for the real part and the same for the imaginary one.
        _mm256_storeu_ps( pc + h, _mm256_sub_ps( _mm256_mul_ps( c, kc ), _mm256_mul_ps( s, ks ) ) );
        _mm256_storeu_ps( ps + h, _mm256_add_ps( _mm256_mul_ps( s, kc ), _mm256_mul_ps( c, ks ) ) );
        _mm256_storeu_ps( amp + h, _mm256_add_ps( a, _mm256_loadu_ps( step + h ) ) );
    }
    sum = horizontalSum( acc );
#elif AMBIENT_HAS_NEON
    float32x4_t acc = vdupq_n_f32( 0.0f );
    for ( ; h + 4 <= n; h += 4 )
    {
        const float32x4_t c = vld1q_f32( pc + h ), s = vld1q_f32( ps + h );
        const float32x4_t kc = vld1q_f32( rc + h ), ks = vld1q_f32( rs + h );
        const float32x4_t a = vld1q_f32( amp + h );
        acc = vmlaq_f32( acc, a, s );
        vst1q_f32( pc + h, vmlsq_f32( vmulq_f32( c, kc ), s, ks ) );
        vst1q_f32( ps + h, vmlaq_f32( vmulq_f32( s, kc ), c, ks ) );
        vst1q_f32( amp + h, vaddq_f32( a, vld1q_f32( step + h ) ) );
    }
    sum = horizontalSum( acc );
#endif
    for ( ; h < n; ++h )
    {
        sum += amp[h] * ps[h];
        const float nc = pc[h] * rc[h] - ps[h] * rs[h];
        ps[h] = ps[h] * rc[h] + pc[h] * rs[h];
        pc[h] = nc;
        amp[h] += step[h];
    }
    return sum;
}

/**
 * @brief The phasor bank step with the feedback loop's phase modulation on every partial.
 *
 * The bank with the feedback loop phase-modulating every partial: after its own rotation, each
 * phasor is turned again by the modulation angle h*theta -- a small-angle rotation by tan = t,
 * clamped, so deep modulation saturates softly on the high partials instead of tearing -- and
 * then put back on the unit circle by two Newton steps of the inverse square root. `hf` is the
 * partial's harmonic number, `theta` the modulation for this sample, `maxStep` the clamp.
 * @param[in,out] pc       cos of each phasor, updated in place
 * @param[in,out] ps       sin of each phasor, updated in place
 * @param[in]     rc       cos of each phasor's per-sample rotation
 * @param[in]     rs       sin of each phasor's per-sample rotation
 * @param[in,out] amp      each partial's amplitude, stepped in place
 * @param[in]     step     each amplitude's per-sample increment (the control-rate ramp)
 * @param[in]     n        partials to process
 * @param[in]     hf       each partial's harmonic number as a float (1, 2, 3, ...)
 * @param[in]     theta    this sample's modulation angle at the fundamental, in radians
 * @param[in]     maxStep  the clamp on tan of the per-partial angle (Voice.cpp uses 0.4, which keeps the two-step
 *                         normalisation exact)
 * @return the sum of amp[h] * ps[h] over the n partials, taken before the turn
 */
inline float phasorBankStepFm( float *pc, float *ps, const float *rc, const float *rs, float *amp, const float *step,
                               int n, const float *hf, float theta, float maxStep )
{
    int   h = 0;
    float sum = 0.0f;
#if AMBIENT_HAS_AVX
    __m256       acc = _mm256_setzero_ps();
    const __m256 vth = _mm256_set1_ps( theta );
    const __m256 vhi = _mm256_set1_ps( maxStep ), vlo = _mm256_set1_ps( -maxStep );
    const __m256 v15 = _mm256_set1_ps( 1.5f ), v05 = _mm256_set1_ps( 0.5f );
    for ( ; h + 8 <= n; h += 8 )
    {
        const __m256 c = _mm256_loadu_ps( pc + h ), s = _mm256_loadu_ps( ps + h );
        const __m256 kc = _mm256_loadu_ps( rc + h ), ks = _mm256_loadu_ps( rs + h );
        const __m256 a = _mm256_loadu_ps( amp + h );
        acc = _mm256_add_ps( acc, _mm256_mul_ps( a, s ) );
        const __m256 nc = _mm256_sub_ps( _mm256_mul_ps( c, kc ), _mm256_mul_ps( s, ks ) );
        const __m256 ns = _mm256_add_ps( _mm256_mul_ps( s, kc ), _mm256_mul_ps( c, ks ) );
        const __m256 t = _mm256_min_ps( _mm256_max_ps( _mm256_mul_ps( vth, _mm256_loadu_ps( hf + h ) ), vlo ), vhi );
        const __m256 c2 = _mm256_sub_ps( nc, _mm256_mul_ps( ns, t ) );
        const __m256 s2 = _mm256_add_ps( ns, _mm256_mul_ps( nc, t ) );
        const __m256 r2 = _mm256_add_ps( _mm256_mul_ps( c2, c2 ), _mm256_mul_ps( s2, s2 ) );
        __m256       fix = _mm256_sub_ps( v15, _mm256_mul_ps( v05, r2 ) );
        // fix * (1.5 - 0.5 r2 fix fix), multiplied left to right as the scalar path has it.
        fix = _mm256_mul_ps(
            fix, _mm256_sub_ps( v15, _mm256_mul_ps( _mm256_mul_ps( _mm256_mul_ps( v05, r2 ), fix ), fix ) ) );
        _mm256_storeu_ps( pc + h, _mm256_mul_ps( c2, fix ) );
        _mm256_storeu_ps( ps + h, _mm256_mul_ps( s2, fix ) );
        _mm256_storeu_ps( amp + h, _mm256_add_ps( a, _mm256_loadu_ps( step + h ) ) );
    }
    sum = horizontalSum( acc );
#elif AMBIENT_HAS_NEON
    float32x4_t       acc = vdupq_n_f32( 0.0f );
    const float32x4_t vth = vdupq_n_f32( theta );
    const float32x4_t vhi = vdupq_n_f32( maxStep ), vlo = vdupq_n_f32( -maxStep );
    const float32x4_t v15 = vdupq_n_f32( 1.5f ), v05 = vdupq_n_f32( 0.5f );
    for ( ; h + 4 <= n; h += 4 )
    {
        const float32x4_t c = vld1q_f32( pc + h ), s = vld1q_f32( ps + h );
        const float32x4_t kc = vld1q_f32( rc + h ), ks = vld1q_f32( rs + h );
        const float32x4_t a = vld1q_f32( amp + h );
        acc = vmlaq_f32( acc, a, s );
        const float32x4_t nc = vmlsq_f32( vmulq_f32( c, kc ), s, ks );
        const float32x4_t ns = vmlaq_f32( vmulq_f32( s, kc ), c, ks );
        const float32x4_t t = vminq_f32( vmaxq_f32( vmulq_f32( vth, vld1q_f32( hf + h ) ), vlo ), vhi );
        const float32x4_t c2 = vmlsq_f32( nc, ns, t );
        const float32x4_t s2 = vmlaq_f32( ns, nc, t );
        const float32x4_t r2 = vmlaq_f32( vmulq_f32( c2, c2 ), s2, s2 );
        float32x4_t       fix = vmlsq_f32( v15, v05, r2 );
        fix = vmulq_f32( fix, vmlsq_f32( v15, vmulq_f32( vmulq_f32( v05, r2 ), fix ), fix ) );
        vst1q_f32( pc + h, vmulq_f32( c2, fix ) );
        vst1q_f32( ps + h, vmulq_f32( s2, fix ) );
        vst1q_f32( amp + h, vaddq_f32( a, vld1q_f32( step + h ) ) );
    }
    sum = horizontalSum( acc );
#endif
    for ( ; h < n; ++h )
    {
        sum += amp[h] * ps[h];
        const float nc = pc[h] * rc[h] - ps[h] * rs[h];
        const float ns = ps[h] * rc[h] + pc[h] * rs[h];
        const float t = clampv( theta * hf[h], -maxStep, maxStep );
        const float c2 = nc - ns * t, s2 = ns + nc * t;
        const float r2 = c2 * c2 + s2 * s2;
        float       fix = 1.5f - 0.5f * r2;
        fix *= 1.5f - 0.5f * r2 * fix * fix;
        pc[h] = c2 * fix;
        ps[h] = s2 * fix;
        amp[h] += step[h];
    }
    return sum;
}

}   // namespace ambient
