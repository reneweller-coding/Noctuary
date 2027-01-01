/**
 * @file PresetPicker.h
 * @brief The preset picker (01.01.2027, after a patch by Barry at Maximum Movement Theatre): a window with the whole
 *        library in two lists, in the place of the Sound box's menu of thousands of rows.
 *
 * On the left the lists: the player's own presets, the favourites, the recently played, all of them, one per family,
 * each with its count. On the right the presets of the one chosen, a gold bar at the one that plays. A search on top
 * goes over the whole library, by name and by what a preset sounds like (ambient::PresetSearch, as Ctrl+K and the
 * browser). The window stays open while one listens: a click plays a preset, the arrow keys step through the list and
 * play where they rest, Return loads the preset again as it was written.
 *
 * It keeps nothing of its own but its place on the screen. The favourites are the browser's stars, "never again" its
 * rings, what has no recordings here is dimmed as there, and the recent list is the one the editor keeps of everything
 * that has played (NoctuaryEditor::followPreset).
 * @author Rene Weller
 */
#pragma once
#include "PluginProcessor.h"
#include "ambient/PresetSearch.h"

/**
 * @brief The presets that fit typed words, the best first, those without their recordings behind those that have them.
 *
 * What the command palette and the picker list.
 * @param[in] proc   the processor, whose library knows which recordings are here
 * @param[in] words  what was typed
 * @return the presets found
 */
std::vector<ambient::FoundPresetS> presetsFound( NoctuaryProcessor &proc, const juce::String &words );

/** @brief The picker itself: the search, the lists, the presets (see the file comment). Message thread only. */
class PresetPicker final : public juce::Component, private juce::Timer
{
public:
    /** @brief The bank and name under which the settings keep what has played (frame::PresetBrowser::played). */
    static constexpr const char *RecentKey = "sound";
    /** @brief Before the name of one of the player's own presets in the recent list. */
    static constexpr const char *YoursMark = "yours: ";

    /** @brief What the picker asks of the editor. A preset's id is the Sound box's: a library preset's index + 1. */
    struct HostS
    {
        std::function<void( int id, bool again )>          m_choose;    ///< loads it; again: even if it is what plays
        std::function<int()>                               m_playing;   ///< the id of what plays, 0 for none
        std::function<const juce::Array<juce::File> &()>   m_yours;     ///< the player's own presets as they are now
        int                                                m_yoursBase = 0;   ///< own preset k has the id this + k + 1
    };
    /**
     * @brief Builds the lists.
     * @param[in] proc  the processor: stars, rings, the library
     * @param[in] host  what the editor does for it
     */
    PresetPicker( NoctuaryProcessor &proc, HostS host );
    /** @brief The lists let go of their models. */
    ~PresetPicker() override;
    /**
     * @brief Up to date and at what plays, the search ready to be typed into.
     * @param[in] words  what the search holds, empty for none
     */
    void open( const juce::String &words = {} );
    /** @brief The ground. @param[in,out] g  the graphics */
    void paint( juce::Graphics &g ) override;
    /** @brief The search over the two lists, the line of keys below. */
    void resized() override;

private:
    /** @brief What a list on the left holds. */
    enum class KindE
    {
        YOURS,        ///< the player's own
        FAVOURITES,   ///< the starred
        RECENT,       ///< the recently played, the last first
        ALL,          ///< every one
        FAMILY        ///< one family's
    };
    /** @brief A list on the left. */
    struct ListS
    {
        KindE        m_kind = KindE::ALL;   ///< what it holds
        int          m_family = -1;         ///< the family, for FAMILY
        juce::String m_name;                ///< as it is called
        int          m_count = 0;           ///< how many presets it holds
    };
    /** @brief A row on the right. */
    struct RowS
    {
        int          m_id = 0;         ///< the preset's id (HostS)
        juce::String m_name;           ///< its name
        juce::String m_note;           ///< at the right, dim: its family, or why the search found it
        bool         m_noted = true;   ///< m_note is filled in; the search's reasons are, once the row is drawn
    };
    /** @brief The model of the lists on the left. */
    struct ListsModel final : juce::ListBoxModel
    {
        explicit ListsModel( PresetPicker &owner ) : m_owner( owner ) {}   ///< @brief Of a picker. @param[in] owner  it
        int  getNumRows() override { return static_cast<int>( m_owner.m_lists.size() ); }   ///< @brief How many. @return it
        /** @brief One list: its name, its count. @param[in] row  which @param[in,out] g  the graphics @param[in] w  the
         *         width @param[in] h  the height @param[in] selected  whether it is the one shown */
        void paintListBoxItem( int row, juce::Graphics &g, int w, int h, bool selected ) override;
        void selectedRowsChanged( int row ) override { m_owner.showList( row ); }   ///< @brief Shows it. @param[in] row  which
        PresetPicker &m_owner;   ///< the picker
    };
    /** @brief The model of the presets on the right. */
    struct RowsModel final : juce::ListBoxModel
    {
        explicit RowsModel( PresetPicker &owner ) : m_owner( owner ) {}   ///< @brief Of a picker. @param[in] owner  it
        int  getNumRows() override { return static_cast<int>( m_owner.m_rows.size() ); }   ///< @brief How many. @return it
        /** @brief One preset: the bar, the star, the name, the note. @param[in] row  which @param[in,out] g  the graphics
         *         @param[in] w  the width @param[in] h  the height @param[in] selected  whether it is selected */
        void paintListBoxItem( int row, juce::Graphics &g, int w, int h, bool selected ) override;
        void listBoxItemClicked( int row, const juce::MouseEvent &e ) override;   ///< @brief Star or play. @param[in] row  which @param[in] e  the press
        void selectedRowsChanged( int row ) override { m_owner.restOn( row ); }   ///< @brief The arrow keys' step. @param[in] row  where to
        void returnKeyPressed( int row ) override { m_owner.play( row, true ); }  ///< @brief Loads it again. @param[in] row  which
        juce::String getTooltipForRow( int row ) override;   ///< @brief What its marks mean. @param[in] row  which @return the text
        PresetPicker &m_owner;   ///< the picker
    };
    /** @brief The search's Up and Down, which step through the presets. */
    struct StepKeys final : juce::KeyListener
    {
        explicit StepKeys( PresetPicker &owner ) : m_owner( owner ) {}   ///< @brief Of a picker. @param[in] owner  it
        bool keyPressed( const juce::KeyPress &key, juce::Component * ) override { return m_owner.stepKey( key ); }   ///< @brief A key. @param[in] key  it @return used
        PresetPicker &m_owner;   ///< the picker
    };

    /** @brief The player's own presets, the counts, all of it read again. */
    void readLists();
    /** @brief A list on the left is shown (and the search, if there is one, ends). @param[in] list  into m_lists */
    void showList( int list );
    /** @brief Fills the rows: the search's, or the list's. */
    void fillRows();
    /** @brief Selects what plays, without loading it, and scrolls to it. @param[in] elsewhere  go to its family if this list has it not */
    void showPlaying( bool elsewhere );
    /** @brief Loads a row. @param[in] row  into m_rows @param[in] again  also when it is what plays */
    void play( int row, bool again );
    /** @brief The selection moved by key: the row plays when the keys rest on it. @param[in] row  into m_rows */
    void restOn( int row );
    /** @brief A key in the search. @param[in] key  the key @return true for Up, Down, Page up and Page down */
    bool stepKey( const juce::KeyPress &key );
    /** @brief A library preset's row. @param[in] preset  its index @return the row */
    RowS libraryRow( int preset ) const;
    /** @brief The index of a row's library preset. @param[in] row  the row @return it, -1 for one of the player's own */
    int presetOf( const RowS &row ) const { return row.m_id <= m_host.m_yoursBase ? row.m_id - 1 : -1; }
    /** @brief The selected row, by key; what is playing; stars set elsewhere. */
    void timerCallback() override;

    NoctuaryProcessor      &m_proc;              ///< stars, rings, the library
    HostS                   m_host;              ///< the editor
    ListsModel              m_listsModel;        ///< for m_listsBox
    RowsModel               m_rowsModel;         ///< for m_rowsBox
    StepKeys                m_stepKeys;          ///< for m_search
    juce::TextEditor        m_search;            ///< the words
    juce::ListBox           m_listsBox;          ///< the lists, left
    juce::ListBox           m_rowsBox;           ///< the presets, right
    juce::Label             m_keys;              ///< the line of keys, below
    std::vector<ListS>      m_lists;             ///< the lists on the left
    std::vector<RowS>       m_rows;              ///< the presets on the right
    std::map<juce::String, int> m_indexOf;       ///< a library preset's name to its index
    juce::Array<juce::File> m_yours;             ///< the player's own, as the lists have them
    int                     m_list = 0;          ///< the list shown, into m_lists
    int                     m_playing = -1;      ///< the id of what plays, as it was drawn
    int                     m_stars = -1;        ///< favouriteCount() as it was drawn
    int                     m_resting = -1;      ///< the row the keys rest on, -1 for none
    std::uint32_t           m_restSince = 0;     ///< since when (juce::Time::getMillisecondCounter)
    int                     m_ticks = 0;         ///< of the timer
    bool                    m_quiet = false;     ///< a selection is being set, not made
};

class NoctuaryEditor;

/** @brief The picker's window: the editor's own, over it on the screen; closing it lets the editor delete it. */
class PresetPickerWindow final : public juce::DocumentWindow
{
public:
    /**
     * @brief The window, not on the desktop yet (show).
     * @param[in,out] editor  the editor: its keys, its look
     * @param[in]     proc    the processor
     * @param[in]     host    what the editor does for the picker
     */
    PresetPickerWindow( NoctuaryEditor &editor, NoctuaryProcessor &proc, PresetPicker::HostS host );
    /** @brief The picker lets go of the editor's look; the settings keep the window's place. */
    ~PresetPickerWindow() override;
    /** @brief On the desktop, owned by the editor's window, in front. In an automated run it stays out of sight. */
    void show();
    /** @brief The picker in it. @return the picker */
    PresetPicker &picker() { return m_picker; }
    /** @brief Has the editor delete the window once this call is over. */
    void closeButtonPressed() override;
    /** @brief Escape closes; any other key is the editor's. @param[in] key  the key @return true if it was used */
    bool keyPressed( const juce::KeyPress &key ) override;
    /** @brief No button on the taskbar. @return the style flags */
    int getDesktopWindowStyleFlags() const override
    {
        return juce::DocumentWindow::getDesktopWindowStyleFlags() & ~juce::ComponentPeer::windowAppearsOnTaskbar;
    }

private:
    NoctuaryEditor &m_editor;   ///< the editor
    PresetPicker    m_picker;   ///< the content
};
