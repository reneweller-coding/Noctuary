/**
 * @file Constants.h
 * @brief The values that hold everywhere, each written once: the sample rate, the reference pitch, pi, the roots, the speed of sound.
 *
 * Nothing else in the repository writes these numbers (24.12.2026; the sample rate since 11.11.2026, then in Rate.h):
 * Tools/family/check_constants.py looks for them and is one of the tests. Where a value exists in both precisions the
 * short name is the single one, which the audio code computes in, and the name with a D the double one.
 *
 * The Python tools read this file as well (Tools/family/family_constants.py), so they cannot differ from it.
 * @author Rene Weller
 */
#pragma once

namespace ambient
{

/**
 * @brief The sample rate before prepare() names the host's, and the tools' and tests' own, Hz.
 *
 * The instrument runs at the host's rate: prepare() hands it to every stage. This is the rate they stand at until
 * then, the rate taken when a host names none, and the rate of what has no host.
 */
constexpr double DefaultSampleRate = 48000.0;

constexpr double ConcertA = 440.0;             ///< A4 (MIDI note 69) where no Reference Pitch is asked for, Hz
constexpr double MiddleC = 261.6255653005986;  ///< C4 (MIDI note 60) in equal temperament at ConcertA, Hz

constexpr float  MixGateDb = 8.0f;             ///< a block counts in the master's measures within this of the loudest, dB
constexpr double PlayedLufs = -13.8;           ///< what the family's factory presets are levelled to as they play (their loudest 3 s), LUFS; -16.8 until 02.01.2027

constexpr double PiD = 3.14159265358979323846;             ///< pi in double precision: phases that add up, filter design
constexpr double TwoPiD = 2.0 * PiD;                       ///< 2 pi in double precision: radians per cycle
constexpr float  Pi = static_cast<float>( PiD );           ///< pi in single precision
constexpr float  TwoPi = static_cast<float>( TwoPiD );     ///< 2 pi in single precision: radians per cycle

constexpr double Sqrt2D = 1.41421356237309504880;          ///< the square root of 2: one side's weight in an equal-power pan
constexpr double SqrtHalfD = 0.5 * Sqrt2D;                 ///< the square root of 1/2: -3 dB, and the Q of a Butterworth pair
constexpr float  Sqrt2 = static_cast<float>( Sqrt2D );     ///< the square root of 2 in single precision
constexpr float  SqrtHalf = static_cast<float>( SqrtHalfD );   ///< the square root of 1/2 in single precision

constexpr double Ln1000D = 6.907755278982137;              ///< ln 1000, a fall of 60 dB: exp( -Ln1000D * t / T60 )
constexpr float  Ln1000 = static_cast<float>( Ln1000D );   ///< ln 1000 in single precision

constexpr float  SpeedOfSound = 343.0f;                    ///< in air at 20 degrees Celsius, m/s

}   // namespace ambient
