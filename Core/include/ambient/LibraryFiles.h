/**
 * @file LibraryFiles.h
 * @brief The files the presets name: what each is in words, and which of them are on this disk.
 *
 * A pack's preset names up to seven files: a recording for each source, a wavetable, a room or two. The library they
 * lie in is 103 GB, and since 25.12.2026 the setup's first choice is a starter of 2 GB, so most presets of a new
 * installation name something that is not there. Until then nothing said so: such a preset sat in the browser like any
 * other and played without its recordings.
 *
 * libraryFileName() turns a file's name into words ("fr-rain-roof-0012_loop.flac" is rain on a roof); the search
 * (PresetSearch.h) and the line about what is missing both speak with it. LibraryCheck answers whether everything a
 * preset names is there. It lists the folders once, on a thread of its own, instead of asking for 8,000 files one by
 * one: four listings, about 20 ms on an SSD, and on a slow disk nobody waits for them -- until they are read, every
 * preset counts as playable.
 *
 * No JUCE. The names are gathered on the message thread (the packs belong to it); the listing touches only copies.
 * @author Rene Weller
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ambient
{

/** @brief What a file named by a preset is: the field of presetFilePath() it stands in, B's room counted as a room. */
enum class LibraryKindE
{
    RECORDING,   ///< @brief a texture, played by a source
    FIELD,       ///< @brief a texture that is a field recording ("fr-...")
    WAVETABLE,   ///< @brief the User wavetable
    ROOM         ///< @brief an impulse response of the convolution room
};

/** @brief A library file in words. */
struct LibraryNameS
{
    LibraryKindE m_kind = LibraryKindE::RECORDING;   ///< what it is
    std::string  m_show;                             ///< how it is called in a line: "rain on a roof"
    std::string  m_words;                            ///< everything it is found by, words separated by blanks
};

/**
 * @brief What a file is, read from its name.
 *
 * The library's names carry it: a family and a number ("steel-guitar-05258_A#4.flac"), "fr-" before a field recording,
 * the collection before a wavetable ("akwf_eorgan_0003"). A file somebody brought along is called by its own name up to
 * the first number.
 * @param[in] path   the file, with or without its folder
 * @param[in] which  the field it stands in, 0 .. PresetFiles - 1: texture, wavetable, impulse, impulse B
 * @return its words; m_words is empty for a wavetable whose name says nothing (a maker's initials, a number)
 */
LibraryNameS libraryFileName( const std::string &path, int which );

/** @brief Which presets have everything they name on this disk (25.12.2026). */
class LibraryCheck
{
public:
    /** @brief Nothing looked at yet: every preset counts as playable. */
    LibraryCheck() = default;
    /** @brief Ends a listing under way (it stops at the next file) and waits for it. */
    ~LibraryCheck();
    /** @brief One thread and one result: not copied. */
    LibraryCheck( const LibraryCheck & ) = delete;
    /** @brief Not assigned either. */
    LibraryCheck &operator=( const LibraryCheck & ) = delete;

    /**
     * @brief Looks at the disk, on a thread of its own; the message thread.
     *
     * Returns at once. The result of the look before stands until the new one is there. Called while one is under way it
     * does nothing.
     */
    void look();
    /** @brief The same without a thread, for a tool or a test: the result is there when it returns. */
    void lookNow();

    /** @return how many looks have been finished: a window that keeps a list compares it (any thread) */
    int looks() const { return m_looks.load( std::memory_order_acquire ); }
    /**
     * @brief Whether everything the preset names is on the disk.
     * @param[in] preset  the preset, 0 .. numPresets() - 1
     * @return true as well before the first look, for a preset that names no file and for one the look did not know
     */
    bool playable( int preset ) const;
    /** @return how many presets cannot be played as they are, 0 before the first look */
    int unplayable() const;
    /**
     * @brief What a preset misses, in one line.
     * @param[in] preset  the preset
     * @return "2 of its 5 files are not on this computer: choir, rain on a roof", "" when nothing is missing
     */
    std::string missing( int preset ) const;

private:
    /** @brief What the presets name (gathered on the message thread) and which of it is there (filled by the listing). */
    struct ResultS
    {
        std::vector<std::string>   m_files;   ///< every file named, once
        std::vector<unsigned char> m_kinds;   ///< the field it stands in, 0 .. PresetFiles - 1
        std::vector<int>           m_first;   ///< per preset where its files begin in m_named, and one past the last
        std::vector<int>           m_named;   ///< indices into m_files
        std::vector<unsigned char> m_there;   ///< per file: 1 on the disk
        std::vector<unsigned char> m_whole;   ///< per preset: 1 when all of its files are
        int                        m_unplayable = 0;   ///< presets that miss something
    };
    /** @brief Gathers what the presets name. @return the names, nothing looked up yet */
    static std::shared_ptr<ResultS> gather();
    /**
     * @brief Lists the folders and marks what is there; ends early when m_stop is set.
     * @param[in,out] r  the names; receives m_there, m_whole and m_unplayable
     * @return false when it was stopped
     */
    bool list( ResultS &r ) const;
    /** @brief Makes a finished look the one that answers. @param[in] r  it */
    void publish( std::shared_ptr<const ResultS> r );
    /** @return the last finished look, null before the first */
    std::shared_ptr<const ResultS> result() const;

    mutable std::mutex             m_lock;            ///< guards m_result
    std::shared_ptr<const ResultS> m_result;          ///< the last finished look
    std::atomic<int>               m_looks{ 0 };      ///< looks finished
    std::atomic<bool>              m_busy{ false };   ///< one is under way
    std::atomic<bool>              m_stop{ false };   ///< end it
    std::thread                    m_thread;          ///< the listing's
};

}   // namespace ambient
