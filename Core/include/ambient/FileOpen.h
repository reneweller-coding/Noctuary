/**
 * @file FileOpen.h
 * @brief Opening a file by a name that is UTF-8 (01.01.2027): the plug-in's names are, a command line's are not.
 *
 * On Windows the C library reads a name in the system's code page. The plug-in hands over UTF-8, so a folder with an
 * umlaut or an accent in its name -- a library put into one, a user who is called so -- was not found, and a set or a
 * journey could not be saved there. Here a name is read as UTF-8 when it is valid UTF-8 and in
 * the code page otherwise, which is what a command line gives; plain ASCII is both.
 * @author Rene Weller
 */
#pragma once

#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>
#if defined( _WIN32 )
  #include <share.h>   // _SH_DENYNO
#endif

namespace ambient
{

/**
 * @brief Whether a text is valid UTF-8 (the length and the leading bits of every sequence; no more is needed to tell it
 *        from a code page, where a letter with an accent stands alone).
 * @param[in] s  the text
 * @return true for valid UTF-8, plain ASCII and an empty text
 */
inline bool isUtf8( const std::string &s )
{
    for ( size_t i = 0; i < s.size(); )
    {
        const unsigned char c = static_cast<unsigned char>( s[i] );
        const size_t        more = c < 0x80 ? 0 : ( c >> 5 ) == 6 ? 1 : ( c >> 4 ) == 14 ? 2 : ( c >> 3 ) == 30 ? 3 : 4;
        if ( more == 4 || i + more >= s.size() ) return false;
        for ( size_t k = 1; k <= more; ++k )
            if ( ( static_cast<unsigned char>( s[i + k] ) >> 6 ) != 2 ) return false;
        i += more + 1;
    }
    return true;
}

/**
 * @brief A name as a path: UTF-8, or the system's code page when it is not valid UTF-8.
 * @param[in] name  the file's or folder's name
 * @return the path
 */
inline std::filesystem::path pathOfText( const std::string &name )
{
    return isUtf8( name ) ? std::filesystem::path( std::u8string( name.begin(), name.end() ) ) : std::filesystem::path( name );
}

/**
 * @brief A path as UTF-8 text, as every name this library hands out is.
 * @param[in] path  the path
 * @return its text
 */
inline std::string textOfPath( const std::filesystem::path &path )
{
    const std::u8string u = path.u8string();
    return std::string( u.begin(), u.end() );
}

/**
 * @brief std::fopen for a name that may be UTF-8.
 * @param[in] name  the file's name
 * @param[in] mode  "rb", "wb" ..., as fopen takes it
 * @return the stream, or null
 */
inline std::FILE *openFile( const char *name, const char *mode )
{
    if ( name == nullptr || *name == 0 ) return nullptr;
#if defined( _WIN32 )
    try
    {
        const std::wstring wide( mode, mode + std::char_traits<char>::length( mode ) );
        return _wfsopen( pathOfText( name ).c_str(), wide.c_str(), _SH_DENYNO );   // shared, as fopen does it
    }
    catch ( const std::exception & )
    {
        return nullptr;
    }
#else
    return std::fopen( name, mode );
#endif
}

}   // namespace ambient
