/**
 * @file Cast.h
 * @brief The cast's pool (27.11.2026, docs/PLAN_MOTION.md M8): which presets may lend their sound to a preset that
 *        plays, and handing them to an engine (Engine::setCastGuest).
 *
 * The layer above the engine: the plugin and the render tool ask here who the guests are, the engine only plays them.
 * In a journey the guests are its other steps, the nearest first; otherwise three of the preset's neighbours on the
 * preset map, the third, the eighth and the sixteenth nearest (the nearest two are near twins). A preset made of
 * samples or of a wavetable of its own cannot be a guest: the engine holds one set of those, home's.
 * @author Rene Weller
 */
#pragma once
#include "Engine.h"
#include "Journey.h"
#include <string>
#include <vector>

namespace ambient
{

/**
 * @brief A preset's full parameter vector: the defaults with its settings over them, as applyPreset sets them.
 * @param[in]  presetIndex  0 .. numPresets() - 1
 * @param[out] out          NumParams values, indexed by ParamIdE, in each parameter's own units
 */
void castValues( int presetIndex, float *out );
/**
 * @brief Whether a preset can be a guest: a sounding source that reads a clip (Texture, Clip, Stretch, Spectral) or
 *        the user wavetable has a file of the preset's to read it from (a built-in has none).
 * @param[in] presetIndex  0 .. numPresets() - 1
 * @return true when it can
 */
bool castEligible( int presetIndex );
/**
 * @brief Reads a guest's clips and wavetable from its files, as the render tool and the plugin read home's.
 *        Message thread (disk and decoding).
 * @param[in]  presetIndex  0 .. numPresets() - 1
 * @param[out] media        the clips per slot and the wavetable's samples
 * @return false when a file the preset names cannot be read
 */
bool castLoadMedia( int presetIndex, CastMedia &media );
/**
 * @brief How much a guest's notes are to be raised inside home so they stand as loud as home's own: the two
 *        presets' master gains and, where the bank has measured them, their loudness.
 * @param[in] home   the preset that plays
 * @param[in] guest  the preset that lends its sound
 * @return dB, within -12 .. +12
 */
float castLevelDb( int home, int guest );
/**
 * @brief The guests from the preset map: the third, eighth and sixteenth nearest presets that can be guests.
 * @param[in]  home  the preset that plays
 * @param[out] out   up to Engine::CastGuests preset indices
 * @return how many were found (0 without a map or for an index the map does not hold)
 */
int castPoolFromMap( int home, int *out );
/**
 * @brief The guests from a journey: its next step, the one before and the one after next, those that can be guests.
 * @param[in]  journey  the journey
 * @param[in]  step     the step that plays (0-based)
 * @param[in]  home     the preset that plays
 * @param[out] out      up to Engine::CastGuests preset indices
 * @return how many were found
 */
int castPoolFromJourney( const Journey &journey, int step, int home, int *out );
/**
 * @brief The guests by name ("Name;Name;Name"), those that exist and can be guests.
 * @param[in]  names  preset names separated by ';'
 * @param[in]  home   the preset that plays (left out if named)
 * @param[out] out    up to Engine::CastGuests preset indices
 * @return how many were found
 */
int castPoolFromNames( const std::string &names, int home, int *out );
/**
 * @brief Hands a pool to an engine: each guest's values, shapes and level; the places beyond the pool emptied.
 *        Message thread.
 * @param[in,out] engine  the engine that plays (or is about to)
 * @param[in]     home    the preset it plays, for the level
 * @param[in]     pool    preset indices
 * @param[in]     count   how many, 0 .. Engine::CastGuests (0 empties every place)
 */
void castApply( Engine &engine, int home, const int *pool, int count );

}   // namespace ambient
