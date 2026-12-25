/**
 * @file PresetSearch.cpp
 * @brief The index of what every preset is made of, the words that stand for other words, and the search
 *        (PresetSearch.h).
 * @author Rene Weller
 */
#include "ambient/PresetSearch.h"
#include "ambient/LibraryFiles.h"
#include "ambient/PresetMeta.h"
#include "ambient/Presets.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string_view>
#include <unordered_map>

namespace ambient
{

namespace
{
/** @brief A word that stands for others: what the player types, and what the library calls it. */
struct SynonymS
{
    const char *m_word;    ///< as plain() writes it; German endings and the plural are taken for granted
    const char *m_means;   ///< '|' between the possibilities, each a word or several in one text; '*': or longer
};

/**
 * @brief German, and the English words the library has another one for.
 *
 * The library's vocabulary is small -- 49 kinds of recording, 36 of field recording, eleven rooms, 92 phrases -- so
 * the table names those and the words the presets are called by.
 */
constexpr SynonymS Synonyms[] = {
    // clang-format off
    // instruments and voices
    { "klavier", "piano" }, { "fluegel", "piano" }, { "rhodes", "electric piano" }, { "wurlitzer", "electric piano" },
    { "epiano", "electric piano" }, { "keyboard", "piano|electric piano|tape keyboard" },
    { "keys", "piano|electric piano|tape keyboard" }, { "mellotron", "tape keyboard" },
    { "glocke", "bell" }, { "glockenspiel", "bell|tine|mallet" }, { "spieluhr", "tine" }, { "kalimba", "tine" },
    { "marimba", "mallet" }, { "vibraphone", "mallet" }, { "vibraphon", "mallet" }, { "xylophone", "mallet" },
    { "xylophon", "mallet" }, { "chor", "choir|choral" }, { "choere", "choir|choral" }, { "choral", "choir" },
    { "stimme", "voice|vocal|vowel|choir|chant|murmur" }, { "voice", "vocal|vowel|choir|chant|murmur" },
    { "vocal", "voice|vowel|choir|chant|murmur" }, { "singer", "solo voice|vocal|choir" },
    { "gesang", "solo voice|vocal|choir|chant" }, { "saenger", "solo voice|vocal|choir" },
    { "obertongesang", "overtone voice|throat" }, { "kehlkopfgesang", "overtone voice|throat" },
    { "throat", "overtone voice" }, { "oberton", "overtone" }, { "obertoene", "overtone" },
    { "moench", "chant" }, { "monk", "chant" }, { "floete", "flute" }, { "harfe", "harp" }, { "gitarre", "guitar" },
    { "orgel", "organ" }, { "kirchenorgel", "pipe organ" }, { "harmonium", "reed organ" },
    { "akkordeon", "reed organ" }, { "accordion", "reed organ" }, { "geige", "violin|string|bowed" },
    { "violine", "violin|string|bowed" }, { "violin", "string ensemble|bowed" }, { "viola", "string ensemble|bowed" },
    { "bratsche", "string|bowed" }, { "cello", "bowed low string" }, { "streicher", "string|bowed" },
    { "saite", "string" }, { "blech", "brass" }, { "blechblaeser", "brass" }, { "blaeser", "brass|flute" },
    { "trompete", "brass" }, { "trumpet", "brass" }, { "posaune", "brass" }, { "trombone", "brass" },
    { "tuba", "brass" }, { "horn", "brass" }, { "trommel", "drum" }, { "klangschale", "singing bowl|crystal bowl" },
    { "schale", "bowl" }, { "synthesizer", "analog pad|modular" }, { "synth", "analog pad|modular" },
    { "tonband", "tape" }, { "schleife", "loop" }, { "blechtrommel", "drum" },
    // weather, water, places
    { "regen", "rain*" }, { "regenwald", "rainforest" }, { "jungle", "rainforest" }, { "dschungel", "rainforest" },
    { "meer", "sea|ocean|waves" }, { "ozean", "sea|ocean|waves" }, { "ocean", "sea|waves" }, { "surf", "sea|waves" },
    { "brandung", "sea|waves" }, { "welle", "waves|sea" }, { "wave", "sea" }, { "strand", "beach|sea" },
    { "beach", "sea" }, { "wasser", "water*|underwater|river|sea|wetland" }, { "water", "underwater|river|sea|wetland" },
    { "unterwasser", "underwater" }, { "fluss", "river" }, { "bach", "river" }, { "stream", "river" },
    { "sumpf", "wetland" }, { "moor", "wetland" }, { "swamp", "wetland" }, { "schlamm", "mud" },
    { "sturm", "storm|wind|thunder" }, { "storm", "wind|thunder" }, { "donner", "thunder" },
    { "gewitter", "thunder*|storm" }, { "schnee", "snow*" }, { "eis", "ice" }, { "nebel", "fog|mist" },
    { "wueste", "desert" }, { "wald", "forest|rainforest|foliage" }, { "forest", "rainforest|foliage" },
    { "laub", "foliage" }, { "leaves", "foliage" }, { "vogel", "bird" }, { "voegel", "bird" }, { "insekt", "insect" },
    { "grille", "insect" }, { "crickets", "insect" }, { "feuer", "fire" }, { "knistern", "crackle" },
    { "natur", "field recording" }, { "nature", "field recording" }, { "hoehle", "cave|cavern" }, { "cave", "cavern" },
    { "cavern", "cave" }, { "kirche", "church|cathedral" }, { "church", "cathedral" },
    { "kathedrale", "cathedral|church" }, { "dom", "cathedral|church" }, { "stadt", "city" }, { "town", "city" },
    { "hafen", "harbour|port" }, { "harbour", "port" }, { "harbor", "harbour|port" }, { "schiff", "ship" },
    { "erdbeben", "seismic|marsquake" }, { "earthquake", "seismic|marsquake" }, { "vulkan", "geothermal" },
    { "volcano", "geothermal" }, { "erde", "earth" }, { "stein", "stone" }, { "holz", "wood*" },
    { "metall", "metal*" }, { "glas", "glass" },
    // machines and signals
    { "maschine", "machine*|engine|factory" }, { "machine", "engine|factory" }, { "motor", "engine" },
    { "fabrik", "factory" }, { "lueftung", "ventilation" }, { "luefter", "ventilation|fan" }, { "fan", "ventilation" },
    { "strom", "electric*" }, { "brummen", "hum" }, { "rauschen", "noise|hiss" }, { "zug", "train|transport" },
    { "eisenbahn", "train|transport" }, { "train", "transport" }, { "traffic", "transport|city" },
    { "verkehr", "transport|city" }, { "funk", "radio|shortwave" }, { "rundfunk", "radio|shortwave" },
    { "kurzwelle", "shortwave|radio" }, { "shortwave", "radio" }, { "raumschiff", "hull|ship|station" },
    { "spaceship", "hull|ship|station" },
    // how it is
    { "dunkel", "dark|deep" }, { "hell", "bright" }, { "tief", "deep|low|sub" }, { "ruhig", "calm|still|quiet" },
    { "quiet", "calm|still|hushed" }, { "stille", "silence|still" }, { "silence", "still" }, { "bewegt", "moving" },
    { "weit", "wide|far" }, { "fern", "far|distant" }, { "distant", "far" }, { "nah", "near|close" },
    { "rau", "rough" }, { "sanft", "smooth|gentle|soft" }, { "weich", "smooth|gentle|soft" },
    { "soft", "smooth|gentle" }, { "kalt", "cold|frozen|ice" }, { "leer", "empty|sparse" }, { "dicht", "dense" },
    // what presets are called
    { "nacht", "night*" }, { "weltraum", "space|cosmos|cosmic" }, { "weltall", "space|cosmos|cosmic" },
    { "kosmos", "cosmos|cosmic|space" }, { "stern", "star*" }, { "sonne", "sun*|solar" }, { "mond", "moon*|lunar" },
    { "himmel", "sky|heaven" }, { "traum", "dream*" }, { "schlaf", "sleep*" }, { "schatten", "shadow" },
    { "licht", "light" }, { "morgen", "morning|dawn" }, { "abend", "evening|dusk" }, { "fruehling", "spring" },
    { "sommer", "summer" }, { "herbst", "autumn" },
    // clang-format on
};

/** @brief Words that narrow nothing: a list of "piano in the rain" is one of piano and rain. */
constexpr const char *LittleWords[] = { "a",   "an",  "and", "at",   "by",   "for", "from", "in",  "of",
                                        "on",  "or",  "the", "to",   "with", "am",  "auf",  "aus", "das",
                                        "der", "die", "ein", "eine", "im",   "mit", "und",  "von" };

/** @brief The endings a German noun or adjective may carry behind a word of the table. */
constexpr const char *Endings[] = { "", "n", "en", "e", "er", "es", "em", "s", "ne" };

constexpr float  BeginningOf = 0.9f;     ///< a word typed that only begins one there, against a whole word
constexpr float  StandsFor = 0.9f;       ///< a word that stands for the one typed, against the word itself
constexpr size_t ShortestBegun = 4;      ///< letters from which the beginning of a word of the table counts as it
constexpr size_t ShortestInside = 3;     ///< letters from which a word is looked for inside the words of a name
constexpr float  AtTitle = 4.0f;         ///< the fit of a name that begins with the word (the palette's scale)
constexpr float  AtWord = 3.0f;          ///< of a name one word of which does
constexpr float  InsideWord = 1.4f;      ///< of a name that has it inside a word
constexpr float  FurtherPlace = 0.05f;   ///< for every further place the word stands in

/**
 * @brief The words of a plain() text.
 * @param[in] plain  the text
 * @return its words, without blanks
 */
std::vector<std::string> wordsOf( const std::string &plain )
{
    std::vector<std::string> out;
    size_t                   at = 0;
    while ( at < plain.size() )
    {
        const size_t from = plain.find_first_not_of( ' ', at );
        if ( from == std::string::npos ) break;
        const size_t to = std::min( plain.find( ' ', from ), plain.size() );
        out.push_back( plain.substr( from, to - from ) );
        at = to;
    }
    return out;
}

/**
 * @brief Whether a typed word is one of the table, in a German ending of it.
 * @param[in] typed  the word
 * @param[in] key    the table's
 * @return whether it is; three letters and fewer only as they are ("dom" is no dome)
 */
bool isWord( const std::string &typed, std::string_view key )
{
    if ( typed.compare( 0, key.size(), key ) != 0 ) return false;
    const std::string_view rest = std::string_view( typed ).substr( key.size() );
    if ( key.size() < 4 ) return rest.empty();
    return std::find( std::begin( Endings ), std::end( Endings ), rest ) != std::end( Endings );
}

/**
 * @brief How a word stands in a text.
 * @param[in]  text    a plain() text
 * @param[in]  word    the word with a blank before it
 * @param[in]  begun   whether it may be only the beginning of one there
 * @param[out] atHead  receives whether the text begins with it
 * @return 1 as a whole word or its plural, BeginningOf where one begins with it, 0 when it is not there
 */
float standsIn( const std::string &text, const std::string &word, bool begun, bool &atHead )
{
    float best = 0.0f;
    atHead = false;
    for ( size_t at = text.find( word ); at != std::string::npos; at = text.find( word, at + 1 ) )
    {
        const size_t end = at + word.size();   // a plain() text ends with a blank, so there is always a letter here
        const bool   whole = text[end] == ' ' || ( text[end] == 's' && text[end + 1] == ' ' );
        if ( !whole && !begun ) continue;
        const float fit = whole ? 1.0f : BeginningOf;
        if ( at == 0 && fit >= best ) atHead = true;
        best = std::max( best, fit );
    }
    return best;
}

/**
 * @brief The fit of a text by where it stands.
 * @param[in] in     its FoundInE bit
 * @param[in] share  the share of the preset's recordings it is; for a phrase 1 the first, 0 the second
 * @return the table in the header's file comment
 */
float fitOf( std::uint32_t in, float share )
{
    switch ( in )
    {
    case IN_RECORDING: return 1.8f + 0.4f * share;
    case IN_WAVETABLE: return 1.3f;
    case IN_ROOM: return 1.25f;
    case IN_FOREGROUND: return 1.1f;
    case IN_MEASURED: return 1.0f;
    case IN_PHRASE: return 0.85f + 0.1f * share;
    case IN_GROUP: return 0.75f;
    default: return 0.7f;   // its pack
    }
}

/**
 * @brief A phrase without what it says is not there: "a snowfield with no wind at all" is not found by wind.
 * @param[in] plain  the phrase as plain() writes it
 * @return the same without "no" and the word behind it
 */
std::string withoutNoes( std::string plain )
{
    for ( size_t at = plain.find( " no " ); at != std::string::npos; at = plain.find( " no " ) )
        plain.erase( at, plain.find( ' ', at + 4 ) - at );
    return plain;
}
}   // namespace

/** @brief One word asked for. */
struct PresetSearch::WordS
{
    /** @brief What may stand there for it: a word, or several that must stand in one text. */
    struct AltS
    {
        std::vector<std::string> m_words;           ///< each with a blank before it
        bool                     m_begun = true;    ///< whether the beginning of a word there is enough
        float                    m_weight = 1.0f;   ///< StandsFor for a word that was not typed
    };
    std::string       m_typed;   ///< as typed, plain, without blanks
    std::vector<AltS> m_alts;    ///< the word itself first
};

std::string PresetSearch::plain( const std::string &text )
{
    std::string out = " ";
    auto        blank = [&out]
    {
        if ( out.back() != ' ' ) out += ' ';
    };
    for ( size_t i = 0; i < text.size(); ++i )
    {
        const unsigned char c = static_cast<unsigned char>( text[i] );
        if ( c < 0x80 )
        {
            if ( std::isalnum( c ) )
                out += static_cast<char>( std::tolower( c ) );
            else if ( c != '\'' )
                blank();
            continue;
        }
        if ( c != 0xC3 || i + 1 >= text.size() )
        {
            out += text[i];   // another script: compared as it is
            continue;
        }
        // U+00C0 .. U+00FF: the capital 0x20 before the small letter, sharp s in the capitals' half
        const unsigned char d = static_cast<unsigned char>( text[++i] );
        const unsigned char small = d < 0xA0 && d != 0x9F ? static_cast<unsigned char>( d + 0x20 ) : d;
        out += small == 0xA4 || small == 0xA6   ? "ae"
               : small == 0xB6                  ? "oe"
               : small == 0xBC                  ? "ue"
               : small == 0x9F                  ? "ss"
               : small >= 0xA0 && small <= 0xA5 ? "a"
               : small == 0xA7                  ? "c"
               : small >= 0xA8 && small <= 0xAB ? "e"
               : small >= 0xAC && small <= 0xAF ? "i"
               : small == 0xB1                  ? "n"
               : small >= 0xB2 && small <= 0xB8 ? "o"
               : small >= 0xB9 && small <= 0xBB ? "u"
                                                : "y";
    }
    blank();
    return out.size() > 1 ? out : std::string();
}

std::vector<PresetSearch::WordS> PresetSearch::parse( const std::string &words )
{
    std::vector<std::string> typed = wordsOf( plain( words ) );
    auto                     little = []( const std::string &w )
    { return std::find( std::begin( LittleWords ), std::end( LittleWords ), w ) != std::end( LittleWords ); };
    // only little ones ("am", on the way to "ambient") are looked for like any other
    if ( !std::all_of( typed.begin(), typed.end(), little ) )
        typed.erase( std::remove_if( typed.begin(), typed.end(), little ), typed.end() );
    std::vector<WordS> out;
    for ( std::string &t : typed )
    {
        WordS w;
        w.m_alts.push_back( { { " " + t }, true, 1.0f } );
        // English plurals typed: "bells" is "bell"; not "glass"
        if ( t.size() > 3 && t.back() == 's' && t[t.size() - 2] != 's' )
            w.m_alts.push_back( { { " " + t.substr( 0, t.size() - 1 ) }, false, 1.0f } );
        auto add = [&w]( const char *means )
        {
            std::string_view all( means );
            while ( !all.empty() )
            {
                const size_t     bar = all.find( '|' );
                std::string_view one = all.substr( 0, bar );
                all = bar == std::string_view::npos ? std::string_view() : all.substr( bar + 1 );
                WordS::AltS a;
                a.m_begun = one.back() == '*';
                a.m_weight = StandsFor;
                if ( a.m_begun ) one.remove_suffix( 1 );
                for ( const std::string &part : wordsOf( std::string( one ) ) ) a.m_words.push_back( " " + part );
                w.m_alts.push_back( std::move( a ) );
            }
        };
        const std::string single = t.size() > 3 && t.back() == 's' ? t.substr( 0, t.size() - 1 ) : t;
        bool              known = false;
        for ( const SynonymS &s : Synonyms )
            if ( isWord( t, s.m_word ) || single == s.m_word )
            {
                add( s.m_means );
                known = true;
            }
        // on the way to a word of the table: "Klavi" finds what "Klavier" will
        if ( !known && t.size() >= ShortestBegun )
            for ( const SynonymS &s : Synonyms )
                if ( std::string_view( s.m_word ).substr( 0, t.size() ) == t ) add( s.m_means );
        w.m_typed = std::move( t );
        out.push_back( std::move( w ) );
    }
    return out;
}

float PresetSearch::hit( const TermS &term, const WordS &w )
{
    float best = 0.0f;
    for ( const WordS::AltS &a : w.m_alts )
    {
        float fit = a.m_weight;
        bool  head = false;
        for ( const std::string &word : a.m_words )
        {
            const float f = standsIn( term.m_plain, word, a.m_begun, head );
            if ( f <= 0.0f )
            {
                fit = 0.0f;
                break;
            }
            fit *= f;
        }
        best = std::max( best, fit );
    }
    return best;
}

float PresetSearch::nameHit( const std::string &name, const WordS &w, std::uint32_t &in )
{
    float best = 0.0f;
    in = 0;
    for ( const WordS::AltS &a : w.m_alts )
    {
        float fit = a.m_weight;
        bool  head = false;
        for ( size_t k = 0; k < a.m_words.size() && fit > 0.0f; ++k )
        {
            bool at = false;
            fit *= standsIn( name, a.m_words[k], a.m_begun, at );
            if ( k == 0 ) head = at;
        }
        best = std::max( best, fit * ( head ? AtTitle : AtWord ) );
    }
    if ( best > 0.0f )
        in = IN_NAME;
    else if ( w.m_typed.size() >= ShortestInside && name.find( w.m_typed ) != std::string::npos )
    {
        in = IN_NAME_INSIDE;
        best = InsideWord;
    }
    return best;
}

std::uint64_t PresetSearch::sourceMark()
{
    std::uint64_t h = 1469598103934665603ull;
    auto          mix = [&h]( std::uint64_t v ) { h = ( h ^ v ) * 1099511628211ull; };
    const int     n = numPresets();
    mix( static_cast<std::uint64_t>( n ) );
    mix( static_cast<std::uint64_t>( numPresetPacks() ) );
    mix( n > 0 ? reinterpret_cast<std::uintptr_t>( preset( n - 1 ).m_name ) : 0u );   // other packs, as many presets
    for ( int k = 0; k < numNearPresets(); ++k ) mix( static_cast<std::uint64_t>( nearTaste( k ) ) + 1u );
    return h;
}

const PresetSearch &PresetSearch::index()
{
    static PresetSearch s;
    const std::uint64_t mark = sourceMark();
    if ( s.m_mark != mark )
    {
        s.build();
        s.m_mark = mark;
    }
    return s;
}

void PresetSearch::build()
{
    m_names.clear();
    m_terms.clear();
    m_first.clear();
    m_refs.clear();
    std::unordered_map<std::string, int> known;
    auto term = [&]( std::uint32_t in, const std::string &words, const std::string &show )
    {
        const auto [at, fresh] = known.try_emplace( std::to_string( in ) + show, static_cast<int>( m_terms.size() ) );
        if ( fresh ) m_terms.push_back( { in, plain( words ), show } );
        return at->second;
    };
    const int n = numPresets();
    const int measured = numPresetMeta();
    m_names.reserve( static_cast<size_t>( n ) );
    m_first.reserve( static_cast<size_t>( n ) + 1 );
    m_refs.reserve( static_cast<size_t>( n ) * 12 );
    std::vector<int> foreground( static_cast<size_t>( numNearPresets() ), -1 );   // near preset -> its text
    // a file's words once: 8,000 names are read, of some four hundred kinds
    std::unordered_map<std::string, int> ofFile;
    auto                                 fileTerm = [&]( const std::string &path, int which )
    {
        const auto [at, fresh] = ofFile.try_emplace( path, -1 );
        if ( fresh )
        {
            const LibraryNameS name = libraryFileName( path, which );
            if ( !name.m_words.empty() ) switch ( name.m_kind )
                {
                case LibraryKindE::RECORDING:
                    at->second = term( IN_RECORDING, name.m_words, "plays " + name.m_show );
                    break;
                case LibraryKindE::FIELD:
                    at->second = term( IN_RECORDING, name.m_words, "plays a field recording: " + name.m_show );
                    break;
                case LibraryKindE::WAVETABLE:
                    at->second = term( IN_WAVETABLE, name.m_words, "wavetable: " + name.m_show );
                    break;
                case LibraryKindE::ROOM: at->second = term( IN_ROOM, name.m_words, "room: " + name.m_show ); break;
                }
        }
        return at->second;
    };
    std::vector<int> recordings;
    for ( int p = 0; p < n; ++p )
    {
        const Preset &pr = preset( p );
        m_names.push_back( plain( pr.m_name ) );
        m_first.push_back( static_cast<int>( m_refs.size() ) );
        recordings.clear();
        std::string_view all( presetFilePath( p, 0 ) );
        while ( !all.empty() )
        {
            const size_t      semi = all.find( ';' );
            const std::string file( all.substr( 0, semi ) );
            all = semi == std::string_view::npos ? std::string_view() : all.substr( semi + 1 );
            if ( !file.empty() ) recordings.push_back( fileTerm( file, 0 ) );
        }
        for ( size_t k = 0; k < recordings.size(); ++k )
        {
            if ( std::find( recordings.begin(), recordings.begin() + static_cast<std::ptrdiff_t>( k ),
                            recordings[k] ) != recordings.begin() + static_cast<std::ptrdiff_t>( k ) )
                continue;   // two sources with the same kind of recording: one text, a larger share
            const auto same = std::count( recordings.begin(), recordings.end(), recordings[k] );
            if ( recordings[k] >= 0 )
                m_refs.push_back(
                    { recordings[k], static_cast<float>( same ) / static_cast<float>( recordings.size() ) } );
        }
        for ( int which = 1; which < PresetFiles; ++which )
            if ( const char *file = presetFilePath( p, which ); *file != 0 )
                if ( const int t = fileTerm( file, which ); t >= 0 ) m_refs.push_back( { t, 1.0f } );
        float rate = 1.0f;
        if ( const int fore = nearAutoPick( presetPackName( presetPack( p ) ), pr.m_name, rate ); fore > 0 )
        {
            int &t = foreground[static_cast<size_t>( fore )];
            if ( t < 0 )
            {
                const Preset     &np = nearPreset( fore );
                const std::string kind = nearPresetFamily( nearPresetCategory( fore ) );
                t = term( IN_FOREGROUND, std::string( np.m_name ) + " " + kind,
                          "foreground: " + std::string( np.m_name ) + ( kind.empty() ? "" : " (" + kind + ")" ) );
            }
            m_refs.push_back( { t, 1.0f } );
        }
        if ( p >= measured ) continue;
        const PresetMeta &m = presetMeta( p );
        for ( int bit = 0; bit < NumPresetTags; ++bit )
            if ( ( m.m_tags & ( 1u << bit ) ) != 0 )
            {
                const std::string name =
                    ( 1u << bit ) == TAG_JUST_INTONATION ? "Just Intonation" : presetTagName( bit );
                m_refs.push_back( { term( IN_MEASURED, name, "tag: " + name ), 1.0f } );
            }
        for ( int k = 0; k < 2; ++k )
            if ( const std::string phrase = presetPhrase( m.m_phrase[k] ); !phrase.empty() )
            {
                const int t = term( IN_PHRASE, phrase, "sounds like " + phrase );
                m_terms[static_cast<size_t>( t )].m_plain = withoutNoes( m_terms[static_cast<size_t>( t )].m_plain );
                m_refs.push_back( { t, k == 0 ? 1.0f : 0.0f } );
            }
        if ( const std::string group = presetClusterName( presetClusterOf( m ) ); !group.empty() )
            m_refs.push_back( { term( IN_GROUP, group, "group: " + group ), 1.0f } );
        if ( const std::string pack = presetFamilyName( m.m_family ); !pack.empty() )
            m_refs.push_back( { term( IN_PACK, pack, ( presetPack( p ) < 0 ? "family: " : "pack: " ) + pack ), 1.0f } );
    }
    m_first.push_back( static_cast<int>( m_refs.size() ) );
}

std::vector<FoundPresetS> PresetSearch::find( const std::string &words ) const
{
    const std::vector<WordS>  asked = parse( words );
    std::vector<FoundPresetS> out;
    const int                 n = static_cast<int>( m_names.size() );
    std::vector<float>        fits( m_terms.size() * asked.size() );   // every text once per word
    for ( size_t w = 0; w < asked.size(); ++w )
        for ( size_t t = 0; t < m_terms.size(); ++t ) fits[w * m_terms.size() + t] = hit( m_terms[t], asked[w] );
    for ( int p = 0; p < n; ++p )
    {
        FoundPresetS f;
        f.m_preset = p;
        bool all = true;
        for ( size_t w = 0; w < asked.size() && all; ++w )
        {
            std::uint32_t in = 0;
            float         best = nameHit( m_names[static_cast<size_t>( p )], asked[w], in );
            float         share = 0.0f, recording = 0.0f;
            const float  *fit = fits.data() + w * m_terms.size();
            for ( int r = m_first[static_cast<size_t>( p )]; r < m_first[static_cast<size_t>( p ) + 1]; ++r )
            {
                const RefS &ref = m_refs[static_cast<size_t>( r )];
                const float q = fit[ref.m_term];
                if ( q <= 0.0f ) continue;
                const std::uint32_t where = m_terms[static_cast<size_t>( ref.m_term )].m_in;
                in |= where;
                if ( where == IN_RECORDING )
                {   // rain on a roof in one source and on land in another: both rain
                    share += ref.m_share;
                    recording = std::max( recording, q );
                }
                else
                    best = std::max( best, q * fitOf( where, ref.m_share ) );
            }
            if ( recording > 0.0f ) best = std::max( best, recording * fitOf( IN_RECORDING, std::min( share, 1.0f ) ) );
            all = best > 0.0f;
            int places = 0;
            for ( std::uint32_t bits = in; bits != 0; bits &= bits - 1 ) ++places;
            f.m_fit += best + FurtherPlace * static_cast<float>( std::max( places - 1, 0 ) );
            f.m_in |= in;
        }
        if ( all ) out.push_back( f );
    }
    std::stable_sort( out.begin(), out.end(),
                      []( const FoundPresetS &a, const FoundPresetS &b ) { return a.m_fit > b.m_fit; } );
    return out;
}

std::string PresetSearch::why( int preset, const std::string &words ) const
{
    if ( preset < 0 || preset >= static_cast<int>( m_names.size() ) ) return {};
    std::vector<int> said;
    std::string      out;
    for ( const WordS &w : parse( words ) )
    {
        std::uint32_t in = 0;
        float         best = nameHit( m_names[static_cast<size_t>( preset )], w, in );
        int           term = -1;   // the name says it
        for ( int r = m_first[static_cast<size_t>( preset )]; r < m_first[static_cast<size_t>( preset ) + 1]; ++r )
        {
            const RefS  &ref = m_refs[static_cast<size_t>( r )];
            const TermS &t = m_terms[static_cast<size_t>( ref.m_term )];
            const float  fit = hit( t, w ) * fitOf( t.m_in, ref.m_share );
            if ( fit <= best ) continue;
            best = fit;
            term = ref.m_term;
        }
        if ( term < 0 || std::find( said.begin(), said.end(), term ) != said.end() ) continue;
        out += ( said.empty() ? "" : ", " ) + m_terms[static_cast<size_t>( term )].m_show;
        said.push_back( term );
    }
    return out;
}

}   // namespace ambient
