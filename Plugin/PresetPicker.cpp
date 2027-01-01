/**
 * @file PresetPicker.cpp
 * @brief The preset picker and its window (PresetPicker.h).
 * @author Rene Weller
 */
#include "PresetPicker.h"
#include "EditorCommon.h"
#include "PluginEditor.h"

using namespace ambient;

// Makes a window an owned window of the editor's top-level window; documented where it is defined (PopOutOwner.cpp).
void noctuarySetNativeOwner( void *window, void *owner );

namespace
{
constexpr int          RowH = 24;             ///< the height of a row of either list
constexpr int          NameX = 32;            ///< where a preset's name begins, right of its star
constexpr unsigned     RestMs = 280;          ///< how long the arrow keys rest on a preset before it plays
constexpr const char  *BoundsKey = "pickerBounds";   ///< the window's place, in the settings
const juce::Colour     Gold{ 0xffe0c070 };    ///< the star's, as in the browser
}   // namespace

std::vector<FoundPresetS> presetsFound( NoctuaryProcessor &proc, const juce::String &words )
{
    constexpr float           NotHere = 0.6f;   // what a preset without its recordings stands behind one that has them
    std::vector<FoundPresetS> found = PresetSearch::index().find( words.toStdString() );
    for ( FoundPresetS &f : found )
        if ( !proc.library().playable( f.m_preset ) ) f.m_fit = std::max( 0.0f, f.m_fit - NotHere );
    std::stable_sort( found.begin(), found.end(),
                      []( const FoundPresetS &a, const FoundPresetS &b ) { return a.m_fit > b.m_fit; } );
    return found;
}

// ---------------------------------------------------------------- the lists' rows

void PresetPicker::ListsModel::paintListBoxItem( int row, juce::Graphics &g, int w, int h, bool selected )
{
    if ( row < 0 || row >= getNumRows() ) return;
    const ListS &l = m_owner.m_lists[static_cast<size_t>( row )];
    const bool   shown = selected && m_owner.m_search.isEmpty();   // while searching the whole library is shown
    if ( shown ) g.fillAll( Accent.withAlpha( 0.18f ) );
    if ( l.m_kind == KindE::FAMILY && ( row == 0 || m_owner.m_lists[static_cast<size_t>( row - 1 )].m_kind != KindE::FAMILY ) )
    {
        g.setColour( Dim.withAlpha( 0.35f ) );
        g.fillRect( 8, 0, w - 16, 1 );
    }
    g.setColour( l.m_count > 0 ? Text : Dim );
    g.setFont( juce::FontOptions( 13.0f, l.m_kind == KindE::FAMILY ? juce::Font::plain : juce::Font::bold ) );
    g.drawText( l.m_name, 10, 0, w - 62, h, juce::Justification::centredLeft );
    g.setColour( Dim );
    g.setFont( juce::FontOptions( 11.0f ) );
    g.drawText( juce::String( l.m_count ), w - 52, 0, 44, h, juce::Justification::centredRight );
}

void PresetPicker::RowsModel::paintListBoxItem( int row, juce::Graphics &g, int w, int h, bool selected )
{
    if ( row < 0 || row >= getNumRows() ) return;
    RowS      &r = m_owner.m_rows[static_cast<size_t>( row )];
    const int  p = m_owner.presetOf( r );
    const bool plays = r.m_id == m_owner.m_playing;
    if ( plays || selected ) g.fillAll( Accent.withAlpha( plays ? 0.16f : 0.08f ) );
    if ( plays )
    {
        g.setColour( Gold );
        g.fillRect( 0, 2, 3, h - 4 );
    }
    if ( p >= 0 )
    {
        g.setColour( m_owner.m_proc.isFavourite( p ) ? Gold : SectionFill.brighter( 0.10f ) );
        g.setFont( juce::FontOptions( 14.0f ) );
        g.drawText( juce::String( juce::CharPointer_UTF8( "\xe2\x98\x85" ) ), 9, 0, 18, h, juce::Justification::centred );
    }
    if ( !r.m_noted )
    {
        r.m_noted = true;
        r.m_note = juce::String::fromUTF8( PresetSearch::index().why( p, m_owner.m_search.getText().toStdString() ).c_str() );
    }
    const bool   never = p >= 0 && m_owner.m_proc.isNeverAgain( p );
    const bool   here = p < 0 || m_owner.m_proc.library().playable( p );
    juce::String note = r.m_note;
    if ( !here ) note = "its recordings are not here";
    if ( never ) note = "never again";
    g.setColour( never || !here ? Dim.withAlpha( 0.7f ) : Text );
    g.setFont( juce::FontOptions( 13.5f, plays ? juce::Font::bold : juce::Font::plain ) );
    g.drawText( r.m_name, NameX, 0, w - NameX - 8, h, juce::Justification::centredLeft );
    const int from = NameX + juce::GlyphArrangement::getStringWidthInt( g.getCurrentFont(), r.m_name ) + 16;
    if ( note.isNotEmpty() && w - 10 - from > 40 )
    {
        g.setColour( Dim.withAlpha( never || !here ? 0.7f : 1.0f ) );
        g.setFont( juce::FontOptions( 11.0f ) );
        g.drawText( note, from, 0, w - 10 - from, h, juce::Justification::centredRight );
    }
}

void PresetPicker::RowsModel::listBoxItemClicked( int row, const juce::MouseEvent &e )
{
    if ( row < 0 || row >= getNumRows() ) return;
    m_owner.m_resting = -1;   // the press has selected the row; what it means is decided here, not by the keys' rule
    const int p = m_owner.presetOf( m_owner.m_rows[static_cast<size_t>( row )] );
    if ( p >= 0 && e.x < NameX - 2 )
    {   // the star. The row stays where it is, in the favourites too, until the list is opened again: a slip is undone
        // with a second click.
        m_owner.m_proc.setFavourite( p, !m_owner.m_proc.isFavourite( p ) );
        return;   // the timer draws it, as it does a star set in the browser
    }
    m_owner.play( row, false );
}

juce::String PresetPicker::RowsModel::getTooltipForRow( int row )
{
    if ( row < 0 || row >= getNumRows() ) return {};
    const int p = m_owner.presetOf( m_owner.m_rows[static_cast<size_t>( row )] );
    if ( p < 0 ) return "A preset of your own. Click to play it; Return loads it again.";
    return "Click to play it, the star to keep it as a favourite; Return loads it again as it was written.";
}

// ---------------------------------------------------------------- the picker

PresetPicker::PresetPicker( NoctuaryProcessor &proc, HostS host )
    : m_proc( proc ), m_host( std::move( host ) ), m_listsModel( *this ), m_rowsModel( *this ), m_stepKeys( *this )
{
    for ( int i = 0; i < numPresets(); ++i ) m_indexOf.emplace( juce::String( preset( i ).m_name ), i );
    m_search.setTextToShowWhenEmpty( "Search: a name, or what it sounds like (rain, choir, dark piano, Klavier ...)", Dim );
    m_search.setFont( juce::FontOptions( 14.0f ) );
    m_search.setSelectAllWhenFocused( true );
    m_search.onTextChange = [this]
    {
        fillRows();
        m_rowsBox.scrollToEnsureRowIsOnscreen( 0 );
        m_listsBox.repaint();
    };
    m_search.onReturnKey = [this]
    { play( juce::jmax( 0, m_rowsBox.getSelectedRow() ), true ); };
    m_search.onEscapeKey = [this]
    {
        if ( m_search.isEmpty() )
        {
            if ( auto *w = findParentComponentOfClass<juce::DocumentWindow>() ) w->closeButtonPressed();
            return;
        }
        m_search.clear();
        fillRows();
        showPlaying( true );
    };
    m_search.addKeyListener( &m_stepKeys );
    addAndMakeVisible( m_search );
    m_listsBox.setModel( &m_listsModel );
    m_rowsBox.setModel( &m_rowsModel );
    for ( juce::ListBox *b : { &m_listsBox, &m_rowsBox } )
    {
        b->setRowHeight( RowH );
        b->setColour( juce::ListBox::backgroundColourId, GroupFill );
        addAndMakeVisible( *b );
    }
    m_keys.setText( "Click: play     Up, Down: step and play     Return: load again     Star: favourite     Esc: close",
                    juce::dontSendNotification );
    m_keys.setFont( juce::FontOptions( 11.0f ) );
    m_keys.setColour( juce::Label::textColourId, Dim );
    addAndMakeVisible( m_keys );
    setSize( 740, 620 );
    startTimerHz( 15 );
}

PresetPicker::~PresetPicker()
{
    m_search.removeKeyListener( &m_stepKeys );
    m_listsBox.setModel( nullptr );
    m_rowsBox.setModel( nullptr );
}

void PresetPicker::open( const juce::String &words )
{
    m_search.setText( words, juce::dontSendNotification );
    m_playing = m_host.m_playing();
    readLists();
    fillRows();
    if ( words.isEmpty() ) showPlaying( true );
    if ( words.isEmpty() && m_rows.empty() )   // nothing plays yet, and no preset of the player's own: all of them
        for ( size_t k = 0; k < m_lists.size(); ++k )
            if ( m_lists[k].m_kind == KindE::ALL ) m_listsBox.selectRow( static_cast<int>( k ) );
    if ( m_search.isShowing() ) m_search.grabKeyboardFocus();
}

void PresetPicker::paint( juce::Graphics &g )
{
    g.fillAll( Bg );
}

void PresetPicker::resized()
{
    auto r = getLocalBounds().reduced( 10 );
    m_search.setBounds( r.removeFromTop( 30 ) );
    r.removeFromTop( 8 );
    m_keys.setBounds( r.removeFromBottom( 20 ) );
    r.removeFromBottom( 4 );
    m_listsBox.setBounds( r.removeFromLeft( juce::jlimit( 150, 240, getWidth() * 3 / 10 ) ) );
    r.removeFromLeft( 8 );
    m_rowsBox.setBounds( r );
}

void PresetPicker::readLists()
{
    m_yours = m_host.m_yours();
    m_stars = m_proc.favouriteCount();
    std::vector<ListS> lists{ { KindE::YOURS, -1, "Your presets", m_yours.size() },
                              { KindE::FAVOURITES, -1, "Favourites", m_stars },
                              { KindE::RECENT, -1, "Recently played", 0 },
                              { KindE::ALL, -1, "All presets", numPresets() } };
    for ( const juce::String &name : juce::StringArray::fromLines(
              frame::Settings::of( "Noctuary" ).value( juce::String( "recent." ) + RecentKey ) ) )
        if ( m_indexOf.count( name ) != 0 || name.startsWith( YoursMark ) ) ++lists[2].m_count;
    if ( numPresetMeta() >= numPresets() && numPresetFamilies() > 1 )
    {
        std::vector<int> count( static_cast<size_t>( numPresetFamilies() ), 0 );
        for ( int i = 0; i < numPresets(); ++i )
            if ( const int f = presetMeta( i ).m_family; f >= 0 && f < numPresetFamilies() ) ++count[static_cast<size_t>( f )];
        for ( int f = 0; f < numPresetFamilies(); ++f )
            if ( count[static_cast<size_t>( f )] > 0 )
                lists.push_back( { KindE::FAMILY, f, presetFamilyName( f ), count[static_cast<size_t>( f )] } );
    }
    m_lists = std::move( lists );
    m_list = juce::jlimit( 0, static_cast<int>( m_lists.size() ) - 1, m_list );
    m_quiet = true;
    m_listsBox.updateContent();
    m_listsBox.selectRow( m_list );
    m_quiet = false;
    m_listsBox.repaint();
}

void PresetPicker::showList( int list )
{
    if ( m_quiet || list < 0 || list >= static_cast<int>( m_lists.size() ) ) return;
    m_list = list;
    m_search.setText( {}, juce::dontSendNotification );
    fillRows();
    showPlaying( false );
    m_listsBox.repaint();
}

PresetPicker::RowS PresetPicker::libraryRow( int p ) const
{
    RowS r;
    r.m_id = p + 1;
    r.m_name = preset( p ).m_name;
    if ( numPresetMeta() > p ) r.m_note = presetFamilyName( presetMeta( p ).m_family );
    return r;
}

void PresetPicker::fillRows()
{
    m_rows.clear();
    m_resting = -1;
    auto yours = [this]( int k ) { return RowS{ m_host.m_yoursBase + k + 1, m_yours[k].getFileNameWithoutExtension(), "yours", true }; };
    const juce::String words = m_search.getText().trim();
    if ( words.isNotEmpty() )
    {
        const auto each = juce::StringArray::fromTokens( words, " ", "" );
        for ( int k = 0; k < m_yours.size(); ++k )
        {
            bool all = true;
            for ( const auto &w : each ) all = all && m_yours[k].getFileNameWithoutExtension().containsIgnoreCase( w );
            if ( all ) m_rows.push_back( yours( k ) );
        }
        for ( const FoundPresetS &f : presetsFound( m_proc, words ) )
        {
            RowS r = libraryRow( f.m_preset );
            r.m_noted = false;
            m_rows.push_back( std::move( r ) );
        }
    }
    else
    {
        const ListS &l = m_lists[static_cast<size_t>( m_list )];
        if ( l.m_kind == KindE::YOURS )
            for ( int k = 0; k < m_yours.size(); ++k ) m_rows.push_back( yours( k ) );
        else if ( l.m_kind == KindE::RECENT )
        {
            for ( const juce::String &name : juce::StringArray::fromLines(
                      frame::Settings::of( "Noctuary" ).value( juce::String( "recent." ) + RecentKey ) ) )
                if ( name.startsWith( YoursMark ) )
                {
                    for ( int k = 0; k < m_yours.size(); ++k )
                        if ( YoursMark + m_yours[k].getFileNameWithoutExtension() == name ) m_rows.push_back( yours( k ) );
                }
                else if ( const auto at = m_indexOf.find( name ); at != m_indexOf.end() )
                    m_rows.push_back( libraryRow( at->second ) );
        }
        else
            for ( int i = 0; i < numPresets(); ++i )
            {
                if ( l.m_kind == KindE::FAVOURITES && !m_proc.isFavourite( i ) ) continue;
                if ( l.m_kind == KindE::FAMILY && presetMeta( i ).m_family != l.m_family ) continue;
                m_rows.push_back( libraryRow( i ) );
                if ( l.m_kind == KindE::FAMILY ) m_rows.back().m_note.clear();   // the list says it
            }
    }
    m_quiet = true;
    m_rowsBox.deselectAllRows();
    m_rowsBox.updateContent();
    m_quiet = false;
    m_rowsBox.repaint();
}

void PresetPicker::showPlaying( bool elsewhere )
{
    auto rowOf = [this]
    {
        for ( size_t k = 0; k < m_rows.size(); ++k )
            if ( m_rows[k].m_id == m_playing ) return static_cast<int>( k );
        return -1;
    };
    int row = rowOf();
    if ( row < 0 && elsewhere && m_playing > 0 && m_search.isEmpty() )
    {   // the list it stands in: the player's own, or its family, or all
        const int p = m_playing <= m_host.m_yoursBase ? m_playing - 1 : -1;
        int       to = p < 0 ? 0 : 3;
        for ( size_t k = 0; k < m_lists.size(); ++k )
            if ( p >= 0 && p < numPresetMeta() && m_lists[k].m_kind == KindE::FAMILY && m_lists[k].m_family == presetMeta( p ).m_family )
                to = static_cast<int>( k );
        m_list = to;
        m_quiet = true;
        m_listsBox.selectRow( to );
        m_quiet = false;
        fillRows();
        row = rowOf();
    }
    m_quiet = true;
    if ( row >= 0 )
    {
        m_rowsBox.selectRow( row, true );
        // a little below the top rather than at the edge, so what is around it can be seen
        m_rowsBox.scrollToEnsureRowIsOnscreen( juce::jmin( static_cast<int>( m_rows.size() ) - 1, row + 6 ) );
        m_rowsBox.scrollToEnsureRowIsOnscreen( juce::jmax( 0, row - 3 ) );
    }
    else
        m_rowsBox.deselectAllRows();
    m_quiet = false;
    m_rowsBox.repaint();
}

void PresetPicker::play( int row, bool again )
{
    m_resting = -1;
    if ( row < 0 || row >= static_cast<int>( m_rows.size() ) ) return;
    const int id = m_rows[static_cast<size_t>( row )].m_id;
    m_quiet = true;
    m_rowsBox.selectRow( row );
    m_quiet = false;
    m_host.m_choose( id, again );
    m_playing = m_host.m_playing();
    m_rowsBox.repaint();
}

void PresetPicker::restOn( int row )
{
    if ( m_quiet || row < 0 ) return;
    m_resting = row;
    m_restSince = juce::Time::getMillisecondCounter();
}

bool PresetPicker::stepKey( const juce::KeyPress &key )
{
    const int page = juce::jmax( 1, m_rowsBox.getHeight() / RowH - 1 );
    int       step = 0;
    if ( key.isKeyCode( juce::KeyPress::downKey ) ) step = 1;
    if ( key.isKeyCode( juce::KeyPress::upKey ) ) step = -1;
    if ( key.isKeyCode( juce::KeyPress::pageDownKey ) ) step = page;
    if ( key.isKeyCode( juce::KeyPress::pageUpKey ) ) step = -page;
    if ( step == 0 || m_rows.empty() ) return false;
    const int at = m_rowsBox.getSelectedRow();
    m_rowsBox.selectRow( juce::jlimit( 0, static_cast<int>( m_rows.size() ) - 1, at < 0 ? 0 : at + step ) );   // restOn
    return true;
}

void PresetPicker::timerCallback()
{
    if ( m_resting >= 0 && juce::Time::getMillisecondCounter() - m_restSince >= RestMs ) play( m_resting, false );
    if ( ++m_ticks % 4 != 0 ) return;
    if ( const int now = m_host.m_playing(); now != m_playing )
    {   // a journey's step, the browser, a program change: the bar follows, the list stays where the player has it
        m_playing = now;
        m_rowsBox.repaint();
    }
    if ( m_proc.favouriteCount() != m_stars )
    {
        m_stars = m_proc.favouriteCount();
        m_lists[1].m_count = m_stars;
        m_listsBox.repaint();
        m_rowsBox.repaint();
    }
    if ( m_ticks % 30 == 0 )   // every two seconds: a preset saved, or put into the folder by hand
        if ( const auto &now = m_host.m_yours(); now != m_yours )
        {
            m_yours = now;
            m_lists[0].m_count = m_yours.size();
            m_listsBox.repaint();
            if ( !m_search.isEmpty() || m_lists[static_cast<size_t>( m_list )].m_kind == KindE::YOURS )
            {
                fillRows();
                showPlaying( false );
            }
        }
}

// ---------------------------------------------------------------- its window

PresetPickerWindow::PresetPickerWindow( NoctuaryEditor &editor, NoctuaryProcessor &proc, PresetPicker::HostS host )
    : juce::DocumentWindow( "Noctuary: presets", Bg, juce::DocumentWindow::closeButton, false ),
      m_editor( editor ),
      m_picker( proc, std::move( host ) )
{
    m_picker.setLookAndFeel( &editor.getLookAndFeel() );
    setUsingNativeTitleBar( true );
    setContentNonOwned( &m_picker, true );
    setResizable( true, false );
    setResizeLimits( 460, 320, 1400, 1600 );
}

PresetPickerWindow::~PresetPickerWindow()
{
    if ( !NoctuaryEditor::automated() )
        frame::Settings::of( "Noctuary" ).setValue( BoundsKey, getBounds().toString() );
    clearContentComponent();
    m_picker.setLookAndFeel( nullptr );
}

void PresetPickerWindow::show()
{
    if ( !isOnDesktop() )
    {   // where it was last if that is on a screen still, else in the middle of the editor's
        const juce::Displays      &displays = juce::Desktop::getInstance().getDisplays();
        const juce::Rectangle<int> last =
            juce::Rectangle<int>::fromString( frame::Settings::of( "Noctuary" ).value( BoundsKey ) );
        bool placed = false;
        for ( const auto &d : displays.displays )
            if ( const auto on = d.userBounds.toNearestInt().getIntersection( last );
                 !placed && on.getWidth() > 120 && on.getHeight() > 60 && last.getY() >= d.userBounds.toNearestInt().getY() )
            {
                setBounds( last );
                placed = true;
            }
        if ( !placed )
        {
            const juce::Displays::Display *d =
                m_editor.isShowing() ? displays.getDisplayForRect( m_editor.getScreenBounds() ) : displays.getPrimaryDisplay();
            const juce::Rectangle<int> area =
                d != nullptr ? d->userBounds.toNearestInt() : juce::Rectangle<int>( 0, 0, 1600, 900 );
            setBounds( getLocalBounds().withCentre( area.getCentre() ).constrainedWithin( area ) );
        }
        addToDesktop();
        if ( !NoctuaryEditor::automated() )
            if ( auto *owner = m_editor.getPeer() )
                if ( auto *mine = getPeer() ) noctuarySetNativeOwner( mine->getNativeHandle(), owner->getNativeHandle() );
    }
    if ( NoctuaryEditor::automated() ) return;   // a test or a picture: a window, but none on the screen
    setAlwaysOnTop( juce::WindowUtils::areThereAnyAlwaysOnTopWindows() );
    setVisible( true );
    toFront( true );
}

void PresetPickerWindow::closeButtonPressed()
{
    juce::MessageManager::callAsync(
        [ed = juce::Component::SafePointer<NoctuaryEditor>( &m_editor )]
        {
            if ( ed != nullptr ) ed->closePicker();
        } );
}

bool PresetPickerWindow::keyPressed( const juce::KeyPress &key )
{
    if ( key == juce::KeyPress( juce::KeyPress::escapeKey ) )
    {
        closeButtonPressed();
        return true;
    }
    return static_cast<juce::Component &>( m_editor ).keyPressed( key );
}
