/**
 * @file LibraryFolder.h
 * @brief Where the sample library was put (01.01.2027): a folder of the player's choice, on any drive.
 *
 * The library is a hundred gigabytes, and the folder the setup writes to lies on the system drive ("C: has little space",
 * a player, 24.12.2026). So the setup asks where it goes, and Noctuary's settings can name another folder later. Either
 * writes the answer into a small text file, library.folder, in one of the three folders the instruments have always
 * looked in: the player's Documents/Noctuary (what the settings write), ProgramData/Noctuary or LocalAppData/Noctuary
 * (what the setup writes, for everybody or for one user). Everything that plays Noctuary's recordings reads it, which is
 * why this file is shared by the three instruments.
 *
 * The file holds one line, the folder in UTF-8; lines that begin with # are left out. The chosen folders come before
 * the default ones and do not replace them: a library may lie half in either, the starter on C: and the rest on D:.
 * @author Rene Weller
 */
#pragma once

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace ambient
{

constexpr const char *LibraryFolderFile = "library.folder";   ///< the file's name, in any of libraryHomes()

/**
 * @brief The folders the library lies in without a choice, and where the choice is written: Documents/Noctuary first, then
 *        the setup's (Windows: ProgramData and LocalAppData; elsewhere /usr/local/share and /usr/share).
 * @return the folders, whether they exist or not
 */
inline std::vector<std::filesystem::path> libraryHomes()
{
    std::vector<std::filesystem::path> homes;
    const char                        *home = std::getenv( "USERPROFILE" );
    if ( home == nullptr ) home = std::getenv( "HOME" );
    if ( home != nullptr ) homes.push_back( std::filesystem::path( home ) / "Documents" / "Noctuary" );
#if defined( _WIN32 )
    if ( const char *shared = std::getenv( "ProgramData" ) ) homes.push_back( std::filesystem::path( shared ) / "Noctuary" );
    if ( const char *local = std::getenv( "LOCALAPPDATA" ) ) homes.push_back( std::filesystem::path( local ) / "Noctuary" );
#else
    homes.emplace_back( "/usr/local/share/Noctuary" );
    homes.emplace_back( "/usr/share/Noctuary" );
#endif
    return homes;
}

/**
 * @brief Whether a folder is a sample library: one of the folders the setup fills is in it.
 * @param[in] folder  the folder
 * @return true when it holds Textures, FieldRecordings, Wavetables, Impulses or Archive
 */
inline bool isLibraryFolder( const std::filesystem::path &folder )
{
    std::error_code ec;
    for ( const char *part : { "Textures", "FieldRecordings", "Wavetables", "Impulses", "Archive" } )
        if ( std::filesystem::is_directory( folder / part, ec ) ) return true;
    return false;
}

/**
 * @brief The folder a library.folder file names.
 * @param[in] home  the folder the file is in
 * @return the folder as it is written there; empty without a file, with an empty one or one that is not UTF-8
 */
inline std::filesystem::path readLibraryFolder( const std::filesystem::path &home )
{
    std::ifstream in( home / LibraryFolderFile, std::ios::binary );
    for ( std::string line; std::getline( in, line ); )
    {
        if ( line.rfind( "\xEF\xBB\xBF", 0 ) == 0 ) line.erase( 0, 3 );   // the setup may write a byte order mark
        while ( !line.empty() && ( line.back() == '\r' || line.back() == ' ' || line.back() == '\t' ) ) line.pop_back();
        if ( line.empty() || line[0] == '#' ) continue;
        try
        {
            return std::filesystem::path( std::u8string( line.begin(), line.end() ) );
        }
        catch ( const std::exception & )
        {
            return {};
        }
    }
    return {};
}

/**
 * @brief Writes the player's choice into Documents/Noctuary, or takes it back; what the setup wrote stays as it is.
 * @param[in] folder  the folder that holds Textures, FieldRecordings ...; empty takes the choice back
 * @return false when the file could not be written or removed
 */
inline bool writeLibraryFolder( const std::filesystem::path &folder )
{
    const auto homes = libraryHomes();
    if ( homes.empty() ) return false;
    std::error_code             ec;
    const std::filesystem::path file = homes.front() / LibraryFolderFile;
    if ( folder.empty() )
    {
        std::filesystem::remove( file, ec );
        return !ec;
    }
    std::filesystem::create_directories( homes.front(), ec );
    const std::u8string name = folder.u8string();
    std::ofstream       out( file, std::ios::binary | std::ios::trunc );
    out << "# Where Noctuary's sample library lies (Settings, Sample library folder)\n" << std::string( name.begin(), name.end() ) << "\n";
    out.close();
    return !out.fail();
}

/**
 * @brief The chosen folders that are there, in the order of libraryHomes(), each once.
 *
 * A folder on a drive that is not connected is left out, and the default folders answer alone.
 * @return the folders; empty when nobody chose one
 */
inline std::vector<std::filesystem::path> chosenLibraryFolders()
{
    std::vector<std::filesystem::path> out;
    for ( const auto &home : libraryHomes() )
    {
        const std::filesystem::path chosen = readLibraryFolder( home );
        std::error_code             ec;
        if ( !chosen.empty() && chosen.is_absolute() && std::filesystem::is_directory( chosen, ec ) &&
             std::find( out.begin(), out.end(), chosen ) == out.end() )
            out.push_back( chosen );
    }
    return out;
}

/**
 * @brief Everywhere Noctuary's library may lie when no variable says otherwise: the chosen folders, then the default ones.
 * @return the folders, in the order they are to be searched
 */
inline std::vector<std::filesystem::path> libraryPlaces()
{
    std::vector<std::filesystem::path> out = chosenLibraryFolders();
    for ( auto &home : libraryHomes() )
        if ( std::find( out.begin(), out.end(), home ) == out.end() ) out.push_back( std::move( home ) );
    return out;
}

}   // namespace ambient
