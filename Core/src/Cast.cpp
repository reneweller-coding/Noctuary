/**
 * @file Cast.cpp
 * @brief The cast's pool (see Cast.h).
 * @author Rene Weller
 */
#include "ambient/Cast.h"
#include "ambient/PresetMeta.h"
#include "ambient/Sources.h"
#include "ambient/WavFile.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace ambient
{

void castValues( int presetIndex, float *out )
{
    for ( const ParamDesc &d : paramTable() ) out[static_cast<int>( d.m_id )] = d.m_def;
    if ( presetIndex < 0 || presetIndex >= numPresets() ) return;
    applyPreset( preset( presetIndex ), [out]( ParamIdE id, float v ) { out[static_cast<int>( id )] = v; } );
}

bool castEligible( int presetIndex )
{
    if ( presetIndex < 0 || presetIndex >= numPresets() ) return false;
    float v[NumParams];
    castValues( presetIndex, v );
    for ( int k = 0; k < Slots; ++k )
    {
        const ParamIdE *ids = slotParamIds( k );
        if ( ids == nullptr ) continue;
        const auto type = static_cast<SourceTypeE>(
            clampv( static_cast<int>( std::lround( v[static_cast<int>( ids[0] )] ) ), 0, NumSourceTypes - 1 ) );
        const float level = v[static_cast<int>( ids[1] )];
        if ( type == SourceTypeE::OFF || level <= 0.0f ) continue;
        const char *tex = presetFilePath( presetIndex, 0 ), *tab = presetFilePath( presetIndex, 1 );
        if ( ( type == SourceTypeE::TEXTURE || type == SourceTypeE::CLIP || type == SourceTypeE::STRETCH ||
               type == SourceTypeE::SPECTRAL ) &&
             ( tex == nullptr || *tex == 0 ) )
            return false;   // a clip it does not name: it would play home's
        if ( ( type == SourceTypeE::HARMONIC || type == SourceTypeE::WAVETABLE ) &&
             std::lround( v[static_cast<int>( ids[5] )] ) >= NumTables - 1 && ( tab == nullptr || *tab == 0 ) )
            return false;   // the user wavetable, likewise
    }
    return true;
}

bool castLoadMedia( int presetIndex, CastMedia &media )
{
    bool        ok = true;
    const char *tex = presetFilePath( presetIndex, 0 ), *tab = presetFilePath( presetIndex, 1 );
    if ( tex != nullptr && *tex )
    {
        // One path for every slot, or up to four separated by ';' (an empty one: that slot has none), as the render
        // tool and the plugin read the field.
        const std::string all( tex );
        const bool        perSlot = all.find( ';' ) != std::string::npos;
        size_t            start = 0;
        for ( int slot = 0; slot < Slots; ++slot )
        {
            std::string one = all;
            if ( perSlot )
            {
                const size_t semi = all.find( ';', start );
                one = all.substr( start, semi == std::string::npos ? std::string::npos : semi - start );
                start = semi == std::string::npos ? all.size() : semi + 1;
            }
            while ( !one.empty() && one.front() == ' ' ) one.erase( one.begin() );
            while ( !one.empty() && one.back() == ' ' ) one.pop_back();
            if ( one.empty() ) continue;
            if ( !perSlot && slot > 0 )
            {
                media.m_tex[slot] = media.m_tex[0];
                continue;
            }
            std::vector<float> l, r;
            int                rate = 0;
            const std::string  path = resolveAudioFile( one.c_str() );
            if ( !readWavStereo( ( path.empty() ? one : path ).c_str(), l, r, rate ) )
            {
                ok = false;
                continue;
            }
            const double base = baseHzFromName( one.c_str() );   // 0 without a pitch in the name: makeTexture says C4
            media.m_tex[slot] = Engine::makeTexture( l.data(), r.empty() ? nullptr : r.data(), static_cast<int>( l.size() ),
                                                     rate, base, loopFromName( one.c_str() ),
                                                     1.0 + static_cast<double>( l.size() ) / std::max( rate, 1 ) );
        }
    }
    if ( tab != nullptr && *tab )
    {
        const std::string path = resolveAudioFile( tab );
        ok = readWavetableFile( ( path.empty() ? std::string( tab ) : path ).c_str(), media.m_table,
                                media.m_tableCycle ) &&
             ok;
    }
    return ok;
}

float castLevelDb( int home, int guest )
{
    if ( home < 0 || home >= numPresets() || guest < 0 || guest >= numPresets() ) return 0.0f;
    float h[NumParams], g[NumParams];
    castValues( home, h );
    castValues( guest, g );
    const int mg = static_cast<int>( ParamIdE::MASTER_GAIN );
    float     db = g[mg] - h[mg];   // the guest's voice goes through home's master, not its own
    // (27.11.2026: inside five homes a guest alone stood -6.9 .. +7.3 LU from home alone, 7 of 15 within 2 LU; the
    // master gain alone or the loudness alone did no better)
    if ( home < numPresetMeta() && guest < numPresetMeta() )
    {
        const float lh = presetMeta( home ).m_loudDb, lg = presetMeta( guest ).m_loudDb;
        auto        measured = []( float l ) { return l < -0.5f && l > -80.0f; };   // 0 means "never measured"
        if ( measured( lh ) && measured( lg ) ) db += lh - lg;
    }
    return clampv( db, -12.0f, 12.0f );
}

int castPoolFromMap( int home, int *out )
{
    const int n = std::min( numPresets(), numPresetMeta() );
    if ( home < 0 || home >= n ) return 0;
    const PresetMeta &hm = presetMeta( home );
    if ( hm.m_x == 0.0f && hm.m_y == 0.0f ) return 0;   // no place on the map
    std::vector<std::pair<float, int>> byDistance;
    byDistance.reserve( static_cast<size_t>( n ) );
    const std::string name = preset( home ).m_name;
    for ( int i = 0; i < n; ++i )
    {
        if ( i == home || name == preset( i ).m_name ) continue;
        const PresetMeta &m = presetMeta( i );
        if ( m.m_x == 0.0f && m.m_y == 0.0f ) continue;
        const float dx = m.m_x - hm.m_x, dy = m.m_y - hm.m_y;
        byDistance.emplace_back( dx * dx + dy * dy, i );
    }
    const size_t want = std::min<size_t>( byDistance.size(), 48 );
    std::partial_sort( byDistance.begin(), byDistance.begin() + static_cast<std::ptrdiff_t>( want ), byDistance.end() );
    // The ranks among the presets that can be guests, so one made of samples leaves no hole.
    constexpr int Ranks[Engine::CastGuests] = { 3, 8, 16 };
    int           rank = 0, found = 0;
    for ( size_t i = 0; i < want && found < Engine::CastGuests; ++i )
    {
        if ( !castEligible( byDistance[i].second ) || std::string( preset( byDistance[i].second ).m_name ) == "Init" )
            continue;   // the empty patch is no one's guest
        ++rank;
        if ( rank == Ranks[found] ) out[found++] = byDistance[i].second;
    }
    return found;
}

namespace
{
/**
 * @brief A preset's index by its name.
 * @param[in] name  as the bank spells it
 * @return the index, or -1
 */
int presetByName( const std::string &name )
{
    for ( int i = 0; i < numPresets(); ++i )
        if ( name == preset( i ).m_name ) return i;
    return -1;
}
/**
 * @brief Adds a guest to a pool unless it is home, already in it, unknown or not fit to be a guest.
 * @param[in]     index  the candidate
 * @param[in]     home   the preset that plays
 * @param[in,out] out    the pool
 * @param[in,out] count  how many it holds
 */
void addGuest( int index, int home, int *out, int &count )
{
    if ( count >= Engine::CastGuests || index < 0 || index == home ) return;
    for ( int i = 0; i < count; ++i )
        if ( out[i] == index ) return;
    if ( home >= 0 && std::string( preset( index ).m_name ) == preset( home ).m_name ) return;
    if ( !castEligible( index ) ) return;
    out[count++] = index;
}
}   // namespace

int castPoolFromJourney( const Journey &journey, int step, int home, int *out )
{
    const int n = static_cast<int>( journey.m_steps.size() );
    int       count = 0;
    if ( n < 2 ) return 0;
    for ( int off : { 1, -1, 2 } )
    {
        int s = step + off;
        if ( journey.m_cyclic )
            s = ( s % n + n ) % n;
        else if ( s < 0 || s >= n )
            continue;
        addGuest( presetByName( journey.m_steps[static_cast<size_t>( s )].m_preset ), home, out, count );
    }
    return count;
}

int castPoolFromNames( const std::string &names, int home, int *out )
{
    std::stringstream ss( names );
    std::string       tok;
    int               count = 0;
    while ( std::getline( ss, tok, ';' ) )
        if ( !tok.empty() ) addGuest( presetByName( tok ), home, out, count );
    return count;
}

void castApply( Engine &engine, int home, const int *pool, int count )
{
    engine.castNewHome();   // the level measure starts again
    for ( int place = 0; place < Engine::CastGuests; ++place )
    {
        if ( place >= count || pool[place] < 0 || pool[place] >= numPresets() )
        {
            engine.setCastGuest( place, nullptr, nullptr, 0.0f, -1 );
            continue;
        }
        float v[NumParams];
        castValues( pool[place], v );
        CastMedia media;
        castLoadMedia( pool[place], media );
        engine.setCastGuest( place, v, preset( pool[place] ).m_envs, castLevelDb( home, pool[place] ), pool[place],
                             &media );
    }
}

}   // namespace ambient
