/**
 * @file TestRate.h
 * @brief The rate the tests run at -- the instrument's own (Constants.h) -- in the types they count and compute in.
 *
 * A test that means another rate, or several, names them itself.
 * @author Rene Weller
 */
#pragma once
#include "ambient/Constants.h"

constexpr int   TestRate = static_cast<int>( ambient::DefaultSampleRate );      ///< the rate as a count of samples
constexpr float TestRateF = static_cast<float>( ambient::DefaultSampleRate );   ///< the rate in single precision, Hz
