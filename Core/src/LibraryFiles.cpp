/**
 * @file LibraryFiles.cpp
 * @brief The library's file names in words, and the check of what is on this disk (LibraryFiles.h).
 * @author Rene Weller
 */
#include "ambient/LibraryFiles.h"
#include "ambient/FileOpen.h"
#include "ambient/Presets.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <iterator>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace ambient
{

namespace
{
/** @brief A family of the library whose file name is not how one would say it. */
struct SpokenS
{
    const char *m_file;   ///< the family as the file names have it, blanks for the hyphens
    const char *m_show;   ///< how it is said; nullptr: not at all (a name that says nothing about the sound)
};

/** @brief The recordings and rooms that are said otherwise than they are written. */
constexpr SpokenS SpokenFamilies[] = {
    // clang-format off
    { "tapeloop", "tape loop" },
    { "rain land", "rain on land" },
    { "rain roof", "rain on a roof" },
    { "ice snow", "ice and snow" },
    { "radio space", "radio from space" },
    { "night country", "night in the country" },
    { "ship port", "ships in port" },
    { "crackle media", "crackle of old media" },
    { "murmur", "murmur of voices" },
    { "contact structure", "contact microphone on a structure" },
    { "real air aula carolina", "church (Aula Carolina)" },
    // clang-format on
};

/**
 * @brief The wavetables whose names mean something.
 *
 * Most of the 4,383 are called after their maker or by a number ("wavedit_sohler", "akwf_0007"); those are found by
 * nothing, rather than by letters that happen to begin a word.
 */
constexpr SpokenS SpokenTables[] = {
    // clang-format off
    { "eorgan", "electric organ" },   { "epiano", "electric piano" },    { "eguitar", "electric guitar" },
    { "aguitar", "acoustic guitar" }, { "ebass", "electric bass" },      { "dbass", "double bass" },
    { "altosax", "alto saxophone" },  { "alto sax", "alto saxophone" },  { "clarinett", "clarinet" },
    { "hvoice", "human voice" },      { "hvoicea", "human voice" },      { "vowel alto", "alto vowel" },
    { "vowel bass", "bass vowel" },   { "vowel soprano", "soprano vowel" }, { "vowel tenor", "tenor vowel" },
    { "otmorph", "overtone morph" },  { "bbells", "bells" },             { "organ di", "organ" },
    { "organs", "organ" },            { "e guitar", "electric guitar" }, { "vocal fo", "vocal" },
    { "voice a", "voice" },           { "voice cl", "voice" },           { "voice dr", "voice" },
    { "streichf", "strings" },        { "vgame", "video game" },         { "birds", "birds" },
    { "cello", "cello" },             { "clavinet", "clavinet" },        { "flute", "flute" },
    { "oboe", "oboe" },               { "overtone", "overtone" },        { "piano", "piano" },
    { "theremin", "theremin" },       { "violin", "violin" },            { "bowed", "bowed" },
    { "consonant", "consonant" },     { "tube", "tube" },                { "breath", "breath" },
    { "choir", "choir" },             { "chord", "chord" },              { "glass", "glass" },
    { "metal", "metal" },             { "organ", "organ" },              { "pad", "pad" },
    { "pluck", "pluck" },             { "reed", "reed" },                { "resonator", "resonator" },
    { "shimmer", "shimmer" },         { "strings", "strings" },          { "sub", "sub" },
    { "drone", "drone" },             { "sitar", "sitar" },              { "vocal", "vocal" },
    { "feedback", "feedback" },
    // clang-format on
};

/**
 * @brief Looks a family up in one of the two tables.
 * @param[in] table   the table
 * @param[in] count   its entries
 * @param[in] family  the family, blanks for hyphens and underscores
 * @return its entry, or nullptr
 */
const SpokenS *spoken( const SpokenS *table, size_t count, const std::string &family )
{
    for ( size_t i = 0; i < count; ++i )
        if ( family == table[i].m_file ) return &table[i];
    return nullptr;
}

/**
 * @brief Takes a prefix away.
 * @param[in,out] s       the text
 * @param[in]     prefix  what it may begin with
 * @return whether it did
 */
bool drop( std::string &s, std::string_view prefix )
{
    if ( s.compare( 0, prefix.size(), prefix ) != 0 ) return false;
    s.erase( 0, prefix.size() );
    return true;
}

/**
 * @brief A file's name without its folder and ending, small letters: what a listing and a preset's line are compared by
 *        (the packs name the .wav a .flac was made from, resolveAudioFile()).
 * @param[in] name  the path or name, either slash
 * @return the stem
 */
std::string stemOf( const std::string &name )
{
    const size_t slash = name.find_last_of( "/\\" );
    std::string  s = slash == std::string::npos ? name : name.substr( slash + 1 );
    const size_t dot = s.rfind( '.' );
    if ( dot != std::string::npos ) s.resize( dot );
    for ( char &c : s ) c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
    return s;
}
}   // namespace

LibraryNameS libraryFileName( const std::string &path, int which )
{
    LibraryNameS n;
    std::string  s = stemOf( path );
    // up to the number: "steel-guitar-05258_a#4", "room_cathedral_00", "bloom_000a"
    for ( size_t i = 1; i < s.size(); ++i )
        if ( std::isdigit( static_cast<unsigned char>( s[i] ) ) &&
             ( s[i - 1] == '-' || s[i - 1] == '_' || s[i - 1] == ' ' ) )
        {
            s.resize( i - 1 );
            break;
        }
    for ( char &c : s )
        if ( c == '-' || c == '_' ) c = ' ';
    while ( !s.empty() && s.back() == ' ' ) s.pop_back();
    if ( which == 1 )
    {
        n.m_kind = LibraryKindE::WAVETABLE;
        s += ' ';   // "harmonic_0001" is nothing but its collection
        const bool ours =
            drop( s, "akwf " ) || drop( s, "ambient " ) || drop( s, "harmonic " ) || drop( s, "wavedit " );
        if ( !s.empty() ) s.pop_back();
        if ( !ours )
        {   // somebody's own table: called as it is called
            n.m_show = n.m_words = s;
            return n;
        }
        if ( s.size() > 7 && s.compare( s.size() - 7, 7, " hollow" ) == 0 ) s.resize( s.size() - 7 );
        if ( const SpokenS *t = spoken( SpokenTables, std::size( SpokenTables ), s ) ) n.m_show = n.m_words = t->m_show;
        return n;
    }
    n.m_kind = which >= 2 ? LibraryKindE::ROOM : LibraryKindE::RECORDING;
    if ( which >= 2 ) drop( s, "room " );
    if ( which == 0 && drop( s, "fr " ) ) n.m_kind = LibraryKindE::FIELD;
    const SpokenS *t = spoken( SpokenFamilies, std::size( SpokenFamilies ), s );
    n.m_show = t != nullptr ? t->m_show : s;
    n.m_words = t != nullptr ? s + " " + t->m_show : s;
    if ( n.m_kind == LibraryKindE::FIELD ) n.m_words += " field recording";
    return n;
}

LibraryCheck::~LibraryCheck()
{
    m_stop.store( true );
    if ( m_thread.joinable() ) m_thread.join();
}

std::shared_ptr<LibraryCheck::ResultS> LibraryCheck::gather()
{
    auto                                 r = std::make_shared<ResultS>();
    std::unordered_map<std::string, int> seen;
    const int                            n = numPresets();
    r->m_first.reserve( static_cast<size_t>( n ) + 1 );
    for ( int p = 0; p < n; ++p )
    {
        r->m_first.push_back( static_cast<int>( r->m_named.size() ) );
        for ( int which = 0; which < PresetFiles; ++which )
        {
            // up to four recordings in one field, ';' between them, an empty place for a source without one
            std::string_view all( presetFilePath( p, which ) );
            while ( !all.empty() )
            {
                const size_t      semi = all.find( ';' );
                const std::string file( all.substr( 0, semi ) );
                all = semi == std::string_view::npos ? std::string_view() : all.substr( semi + 1 );
                if ( file.empty() ) continue;
                const auto [at, fresh] = seen.try_emplace( file, static_cast<int>( r->m_files.size() ) );
                if ( fresh )
                {
                    r->m_files.push_back( file );
                    r->m_kinds.push_back( static_cast<unsigned char>( which ) );
                }
                const auto from = r->m_named.begin() + r->m_first.back();
                if ( std::find( from, r->m_named.end(), at->second ) == r->m_named.end() )
                    r->m_named.push_back( at->second );
            }
        }
    }
    r->m_first.push_back( static_cast<int>( r->m_named.size() ) );
    return r;
}

bool LibraryCheck::list( ResultS &r ) const
{
    std::unordered_map<std::string, std::unordered_set<std::string>> folders;   // the stems of what lies in each
    r.m_there.assign( r.m_files.size(), 0 );
    for ( size_t i = 0; i < r.m_files.size(); ++i )
    {
        const std::string &file = r.m_files[i];
        const size_t       slash = file.find_last_of( "/\\" );
        const std::string  folder = slash == std::string::npos ? std::string( "." ) : file.substr( 0, slash );
        const auto [at, fresh] = folders.try_emplace( folder );
        if ( fresh )
        {
            std::error_code ec;
            for ( std::filesystem::directory_iterator it( pathOfText( folder ), ec ), end; !ec && it != end; it.increment( ec ) )
            {
                if ( m_stop.load( std::memory_order_relaxed ) ) return false;
                // The size comes with the listing on Windows. An empty file is a fetch that broke off, not a recording.
                std::error_code sizeError;
                if ( it->file_size( sizeError ) == 0 || sizeError ) continue;
                const std::u8string name = it->path().filename().u8string();
                at->second.insert( stemOf( std::string( name.begin(), name.end() ) ) );
            }
        }
        r.m_there[i] = at->second.count( stemOf( file ) ) > 0 ? 1 : 0;
    }
    const size_t presets = r.m_first.size() - 1;
    r.m_whole.assign( presets, 1 );
    r.m_unplayable = 0;
    for ( size_t p = 0; p < presets; ++p )
    {
        for ( int k = r.m_first[p]; k < r.m_first[p + 1]; ++k )
            if ( r.m_there[static_cast<size_t>( r.m_named[static_cast<size_t>( k )] )] == 0 ) r.m_whole[p] = 0;
        if ( r.m_whole[p] == 0 ) ++r.m_unplayable;
    }
    return true;
}

void LibraryCheck::publish( std::shared_ptr<const ResultS> r )
{
    {
        const std::lock_guard<std::mutex> hold( m_lock );
        m_result = std::move( r );
    }
    m_looks.fetch_add( 1, std::memory_order_release );
}

std::shared_ptr<const LibraryCheck::ResultS> LibraryCheck::result() const
{
    const std::lock_guard<std::mutex> hold( m_lock );
    return m_result;
}

void LibraryCheck::look()
{
    if ( m_busy.exchange( true ) ) return;
    if ( m_thread.joinable() ) m_thread.join();   // the look before, long over
    m_thread = std::thread(
        [this, r = gather()]
        {
            try
            {
                if ( list( *r ) ) publish( r );
            }
            catch ( const std::exception & )
            {   // a name no text can hold, a drive that went away: nothing is known, so nothing is called missing
            }
            m_busy.store( false );
        } );
}

void LibraryCheck::lookNow()
{
    auto r = gather();
    if ( list( *r ) ) publish( r );
}

bool LibraryCheck::playable( int preset ) const
{
    const auto r = result();
    return r == nullptr || preset < 0 || preset >= static_cast<int>( r->m_whole.size() ) ||
           r->m_whole[static_cast<size_t>( preset )] != 0;
}

int LibraryCheck::unplayable() const
{
    const auto r = result();
    return r == nullptr ? 0 : r->m_unplayable;
}

std::string LibraryCheck::missing( int preset ) const
{
    const auto r = result();
    if ( r == nullptr || playable( preset ) ) return {};
    std::string              names;
    std::vector<std::string> said;
    int                      gone = 0, more = 0;
    const size_t             p = static_cast<size_t>( preset );
    const int                all = r->m_first[p + 1] - r->m_first[p];
    for ( int k = r->m_first[p]; k < r->m_first[p + 1]; ++k )
    {
        const size_t f = static_cast<size_t>( r->m_named[static_cast<size_t>( k )] );
        if ( r->m_there[f] != 0 ) continue;
        ++gone;
        const LibraryNameS n = libraryFileName( r->m_files[f], r->m_kinds[f] );
        std::string        what = n.m_kind == LibraryKindE::ROOM        ? "the room " + n.m_show
                                  : n.m_kind == LibraryKindE::WAVETABLE ? "a wavetable"
                                                                        : n.m_show;
        if ( std::find( said.begin(), said.end(), what ) != said.end() ) continue;
        if ( said.size() == 3 )
        {   // one line: three names and how many more
            ++more;
            continue;
        }
        names += ( said.empty() ? "" : ", " ) + what;
        said.push_back( std::move( what ) );
    }
    if ( more > 0 ) names += " and " + std::to_string( more ) + " more";
    return ( gone == all
                 ? ( all == 1 ? std::string( "its file is" ) : "none of its " + std::to_string( all ) + " files is" )
                 : std::to_string( gone ) + " of its " + std::to_string( all ) +
                       ( gone == 1 ? " files is" : " files are" ) ) +
           ( gone == all && all > 1 ? " on this computer: " : " not on this computer: " ) + names;
}

}   // namespace ambient
