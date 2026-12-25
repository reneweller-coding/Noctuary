/**
 * @file PresetSearch.h
 * @brief The search by what a preset sounds like (25.12.2026): its name, the recordings it plays, its wavetable and
 *        room, its foreground, what a listening model said of it, its group and its pack -- in English and German.
 *
 * The browser and Ctrl+K matched names only: "piano" found none of 15,360 presets, although 691 play a recording of
 * one. What a preset is made of is known without listening: the library's files are named after what they are
 * (LibraryFiles.h), so the recordings count for most after the name. The two "sounds like" phrases (PresetMeta.h) are
 * the nearest of 92 written ones and miss now and then; they count for less.
 *
 * A word matches where a word begins ("rain" is in "rainforest", not in "grain"); several words mean and. Little words
 * ("the", "und") narrow nothing. German words and a few English ones stand for the library's ("Klavier" for piano,
 * "ocean" for sea; the table in PresetSearch.cpp).
 *
 * How well a preset fits is a number on the scale of the command palette (Frame.h: 4 where a title begins with the
 * word, 3 where a word of it does), so a preset found by its recording stands behind the ones called so and before
 * those a phrase was written for:
 *
 *  | where the word is                          | fit                                             |
 *  |--------------------------------------------|-------------------------------------------------|
 *  | the name begins with it                    | 3.6, a whole word 4                             |
 *  | a word of the name does                    | 2.7, a whole word 3                             |
 *  | a recording                                | 1.8 .. 2.2 by how many of its recordings are it |
 *  | inside a word of the name ("glow" in "Afterglow") | 1.4                                      |
 *  | the wavetable, the room                    | 1.3, 1.25                                       |
 *  | the foreground Auto gives it               | 1.1                                             |
 *  | what was measured (dark, calm, wide ...)   | 1                                               |
 *  | the phrases                                | 0.95, 0.85                                      |
 *  | its group, its pack                        | 0.75, 0.7                                       |
 *
 * plus 0.05 for every further place the word is in. Several words add up.
 *
 * The index is built once, in some ten milliseconds, at the first question (the packs are read by then), and again
 * when the packs or the taste for the foregrounds have changed. Each of its thousand-odd different texts is held once
 * and asked once per word; then every preset looks up a dozen numbers. Message thread only, as the packs are.
 * No JUCE.
 * @author Rene Weller
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ambient
{

/** @brief Where a word was found; bits, for a preset found in several places. */
enum FoundInE : std::uint32_t
{
    IN_NAME = 1u << 0,          ///< @brief a word of the name begins with it
    IN_NAME_INSIDE = 1u << 1,   ///< @brief it is inside a word of the name
    IN_RECORDING = 1u << 2,     ///< @brief a recording a source plays
    IN_WAVETABLE = 1u << 3,     ///< @brief its User wavetable
    IN_ROOM = 1u << 4,          ///< @brief its convolution room
    IN_FOREGROUND = 1u << 5,    ///< @brief the near preset Auto gives it
    IN_MEASURED = 1u << 6,      ///< @brief its tags
    IN_PHRASE = 1u << 7,        ///< @brief what it sounds like
    IN_GROUP = 1u << 8,         ///< @brief its group on the map
    IN_PACK = 1u << 9           ///< @brief its pack, for a built-in its family
};

/** @brief A preset found. */
struct FoundPresetS
{
    int           m_preset = 0;   ///< the preset, 0 .. numPresets() - 1
    float         m_fit = 0.0f;   ///< how well it fits, the words added up (see the file comment)
    std::uint32_t m_in = 0;       ///< the FoundInE bits of all the words
};

/** @brief The index over every preset loaded. */
class PresetSearch
{
public:
    /** @brief The index over the presets as they are now; built when there is none or the packs have changed. @return it */
    static const PresetSearch &index();

    /**
     * @brief The presets the words fit.
     * @param[in] words  what was typed
     * @return the best first, equal ones in the presets' order; every preset for words that hold no letter
     */
    std::vector<FoundPresetS> find( const std::string &words ) const;

    /**
     * @brief Why a preset was found, in a few words.
     * @param[in] preset  the preset
     * @param[in] words   what was typed
     * @return "plays piano", "field recording: rain on a roof, room: cathedral"; "" when its name says it all
     */
    std::string why( int preset, const std::string &words ) const;

    /** @brief How many different texts the index holds. @return the count */
    int terms() const { return static_cast<int>( m_terms.size() ); }

    /**
     * @brief A text as the search reads it: small letters without accents (a-umlaut as "ae"), one blank between words.
     * @param[in] text  UTF-8
     * @return the words, a blank before the first and behind the last; "" when there are none
     */
    static std::string plain( const std::string &text );

private:
    /** @brief A text several presets share: a kind of recording, a room, a phrase, a pack. */
    struct TermS
    {
        std::uint32_t m_in = 0;   ///< where it stands (one FoundInE bit)
        std::string   m_plain;    ///< its words as plain() writes them
        std::string   m_show;     ///< as it is told
    };
    /** @brief One of a preset's texts. */
    struct RefS
    {
        int   m_term = 0;   ///< into m_terms
        float m_share =
            1.0f;   ///< a recording: its share of the preset's recordings; a phrase: 1 the first, 0 the second
    };
    /** @brief One word asked for, with what may stand for it. */
    struct WordS;

    /** @brief Reads every preset into the index. */
    void build();
    /** @brief What the index was built from. @return a number that changes with the packs and the taste */
    static std::uint64_t sourceMark();
    /** @brief Takes a typed text apart. @param[in] words  it @return its words, the little ones left out */
    static std::vector<WordS> parse( const std::string &words );
    /**
     * @brief How well a word fits a text of the index.
     * @param[in] term  the text
     * @param[in] w     the word
     * @return 0 not at all, 1 a whole word, a little less for the beginning of one or a word standing for it
     */
    static float hit( const TermS &term, const WordS &w );
    /**
     * @brief How well a word fits a preset's name.
     * @param[in]  name  the name, as plain() writes it
     * @param[in]  w     the word
     * @param[out] in    receives IN_NAME, IN_NAME_INSIDE or 0
     * @return the fit, 0 when it does not
     */
    static float nameHit( const std::string &name, const WordS &w, std::uint32_t &in );

    std::uint64_t            m_mark = 0;   ///< sourceMark() when it was built
    std::vector<std::string> m_names;      ///< per preset its name, as plain() writes it
    std::vector<TermS>       m_terms;      ///< every different text once
    std::vector<int>         m_first;      ///< per preset where its texts begin in m_refs, and one past the last
    std::vector<RefS>        m_refs;       ///< the presets' texts, one preset's together
};

}   // namespace ambient
