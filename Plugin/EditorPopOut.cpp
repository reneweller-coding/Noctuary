/**
 * @file EditorPopOut.cpp
 * @brief A section of the panel in a window of its own (09.12.2026, after a submitted patch, Mail 09.12.2026).
 *
 * On a large screen the panel is a small thing, and one section of it is what the player is turning: that section can
 * stand in a resizable window of its own, as large as the player likes, on a second screen or beside the panel. Its
 * knobs are the panel's own components, moved into the window and back again -- so the host link, the undo hook, the
 * help line, MIDI learn, the knob's menu and the modulation arcs travel with them; the panel is laid out without the
 * section while it is out (no hole where it stood). The window keeps the section's shape on its content, not on the
 * frame with its title bar, so its content fills it. Which sections are out, and where, is kept in the settings.
 * The modulation strip goes out the same way into a window of any shape (StripPopOut, 23.12.2026).
 * @author Rene Weller
 */
#include "PluginEditor.h"
#include "EditorCommon.h"

using namespace ambient;

// Makes a window an owned window of the editor's top-level window; documented where it is defined (PopOutOwner.cpp).
void noctuarySetNativeOwner( void *window, void *owner );

/** @brief The pieces of a pop-out window (members of NoctuaryEditor::PopOutWindow, so not in an anonymous namespace). */
namespace popout
{
/**
 * @brief What a pop-out window shows: the section's box and title in its group's colour, its knobs on top, in design
 *        pixels -- and, while a modulation card is dragged over the window, the ring on the knob it would land on and
 *        the card under the cursor (the editor's overlay ends at the editor's edge).
 */
class PopOutPanel final : public juce::Component, public juce::SettableTooltipClient
{
public:
    /**
     * @brief The panel of one section.
     * @param[in] title   the section's name
     * @param[in] colour  its group's colour, for the title
     */
    PopOutPanel( juce::String title, juce::Colour colour ) : m_title( std::move( title ) ), m_colour( colour ) {}
    /**
     * @brief The box and the title, as the panel paints a section, and "off" while its switch is off.
     * @param[in,out] g  the graphics
     */
    void paint( juce::Graphics &g ) override
    {
        g.fillAll( SectionFill );
        g.setColour( m_colour.withAlpha( 0.85f ) );
        g.setFont( sectionTitleFont() );
        g.drawText( m_title.toUpperCase(), Pad, 1, getWidth() - 2 * Pad - 15, TitleH, juce::Justification::centredLeft );
        if ( m_onSwitch ) drawPowerSwitch( g, titleMark( getLocalBounds(), 0 ), m_colour, !m_off );
        if ( m_off )
        {
            const int tw = juce::GlyphArrangement::getStringWidthInt( sectionTitleFont(), m_title.toUpperCase() );
            g.setColour( Dim.withAlpha( 0.8f ) );
            g.setFont( juce::FontOptions( 10.5f ) );
            g.drawText( "off -- its switch brings it in", Pad + tw + 14, 1, juce::jmax( 0, getWidth() - tw - 3 * Pad - 15 ),
                        TitleH, juce::Justification::centredLeft );
        }
    }
    /**
     * @brief The power switch in the title, as on the panel.
     * @param[in] e  the press
     */
    void mouseDown( const juce::MouseEvent &e ) override
    {
        if ( m_onSwitch && !e.mods.isPopupMenu() && titleMark( getLocalBounds(), 0 ).expanded( 2 ).contains( e.getPosition() ) )
            m_onSwitch();
    }
    /**
     * @brief The drag in flight over this window: the ring and name on the target knob, the card under the cursor.
     * @param[in,out] g  the graphics
     */
    void paintOverChildren( juce::Graphics &g ) override
    {
        if ( !m_dragging ) return;
        if ( !m_target.isEmpty() )
        {
            g.setColour( m_dragColour.withAlpha( 0.22f ) );
            g.fillRoundedRectangle( m_target.expanded( 5.0f ), 6.0f );
            g.setColour( m_dragColour.withAlpha( 0.95f ) );
            g.drawRoundedRectangle( m_target.expanded( 5.0f ), 6.0f, 2.0f );
            g.setFont( ui::title( 11.0f ) );
            g.setColour( m_dragColour.brighter( 0.4f ) );
            g.drawText( m_targetName,
                        juce::Rectangle<float>( m_target.getCentreX() - 90.0f, m_target.getY() - 20.0f, 180.0f, 16.0f ),
                        juce::Justification::centred, false );
        }
        const juce::Rectangle<float> card( m_at.x + 12.0f, m_at.y - 13.0f, 74.0f, 26.0f );
        g.setColour( ui::CardColour.withAlpha( 0.96f ) );
        g.fillRoundedRectangle( card, 5.0f );
        g.setColour( m_dragColour.withAlpha( 0.9f ) );
        g.drawRoundedRectangle( card.reduced( 0.5f ), 5.0f, 1.4f );
        g.setColour( m_dragColour.brighter( 0.5f ) );
        g.setFont( ui::title( 10.5f ) );
        g.drawText( m_dragName, card, juce::Justification::centred, false );
    }

    std::function<void()>  m_onSwitch;           ///< the power switch was pressed; empty for a section without one
    bool                   m_off = false;        ///< the section's switch is off: the title says so
    bool                   m_dragging = false;   ///< a modulation card is over this window
    juce::Point<float>     m_at;                 ///< the cursor, in the panel's coordinates
    juce::Rectangle<float> m_target;             ///< the knob it would land on, empty over nothing
    juce::String           m_dragName,           ///< the modulator's label
        m_targetName;                            ///< the parameter under the cursor
    juce::Colour m_dragColour{ 0xffffffff };     ///< the modulator's colour

private:
    juce::String m_title;    ///< the section's name
    juce::Colour m_colour;   ///< the title's colour
};

/**
 * @brief The window's content: scales the panel to the largest size it holds, centred, on the section's own fill --
 *        so a pixel the shape could not match is the box's colour, never a dark band.
 */
class PopOutHolder final : public juce::Component
{
public:
    /**
     * @brief Holds the panel.
     * @param[in,out] panel  the panel, owned by the window
     */
    explicit PopOutHolder( PopOutPanel &panel ) : m_panel( panel ) { addAndMakeVisible( m_panel ); }
    /**
     * @brief The section's fill behind the panel.
     * @param[in,out] g  the graphics
     */
    void paint( juce::Graphics &g ) override { g.fillAll( SectionFill ); }
    /** @brief The panel scaled to fit, centred. */
    void resized() override
    {
        const float pw = static_cast<float>( juce::jmax( 1, m_panel.getWidth() ) );
        const float ph = static_cast<float>( juce::jmax( 1, m_panel.getHeight() ) );
        const float s = juce::jmax( 0.05f, juce::jmin( static_cast<float>( getWidth() ) / pw,
                                                       static_cast<float>( getHeight() ) / ph ) );
        m_panel.setTransform( juce::AffineTransform::scale( s ).translated(
            0.5f * ( static_cast<float>( getWidth() ) - pw * s ), 0.5f * ( static_cast<float>( getHeight() ) - ph * s ) ) );
    }

private:
    PopOutPanel &m_panel;   ///< the panel
};

/**
 * @brief Keeps the section's shape on the window's CONTENT.
 *
 * A fixed aspect ratio on the window itself (the first version) held the shape of content and title bar together,
 * and with a section a few knobs tall the title bar is a large part of it: the window came out far wider than its
 * content, with a dark band at the right. The bounds this is given are the window's with its frame where Windows
 * asks (the native border being dragged, the window moved or sized), and the component's own where JUCE asks; the
 * frame is taken off, the ratio and the limits applied to what is left, and the frame put back.
 */
class ContentAspectConstrainer final : public juce::ComponentBoundsConstrainer
{
public:
    /**
     * @brief Constrains @p bounds as above.
     * @param[in,out] bounds              the bounds asked for, changed to the bounds allowed
     * @param[in]     previousBounds      the bounds before
     * @param[in]     limits              the area the window must stay in
     * @param[in]     isStretchingTop     the top edge is being dragged
     * @param[in]     isStretchingLeft    the left edge is being dragged
     * @param[in]     isStretchingBottom  the bottom edge is being dragged
     * @param[in]     isStretchingRight   the right edge is being dragged
     */
    void checkBounds( juce::Rectangle<int> &bounds, const juce::Rectangle<int> &previousBounds,
                      const juce::Rectangle<int> &limits, bool isStretchingTop, bool isStretchingLeft,
                      bool isStretchingBottom, bool isStretchingRight ) override
    {
        juce::BorderSize<int> frame;
        if ( m_window != nullptr )
        {
            frame = m_window->getContentComponentBorder();
            // The peer's call passes the bounds with the native frame; the component's own are without it.
            if ( previousBounds != m_window->getBounds() )
                if ( auto *peer = m_window->getPeer() )
                {
                    const auto f = peer->getFrameSize();
                    frame = { frame.getTop() + f.getTop(), frame.getLeft() + f.getLeft(),
                              frame.getBottom() + f.getBottom(), frame.getRight() + f.getRight() };
                }
        }
        auto       content = frame.subtractedFrom( bounds );
        const auto before = frame.subtractedFrom( previousBounds );
        juce::ComponentBoundsConstrainer::checkBounds( content, before, limits, isStretchingTop, isStretchingLeft,
                                                       isStretchingBottom, isStretchingRight );
        bounds = frame.addedTo( content );
    }
    juce::ResizableWindow *m_window = nullptr;   ///< the window whose content keeps the shape
};
}   // namespace popout

using popout::ContentAspectConstrainer;
using popout::PopOutHolder;
using popout::PopOutPanel;

/**
 * @brief The window of a section taken out of the panel (NoctuaryEditor::popOutSection).
 *
 * The native title bar and border, resizable with the section's shape kept on the content, owned by the plugin's
 * window where the system has owned windows. Closing it puts the section back (the editor does, after the close
 * button's call has returned). Keys go on to the editor, so Ctrl+Z, F1 and the rest work with the window in front.
 */
class NoctuaryEditor::PopOutWindow final : public juce::DocumentWindow
{
public:
    /**
     * @brief The window, not yet on the desktop (open).
     * @param[in,out] editor   the editor whose section it shows
     * @param[in]     section  the section's name
     * @param[in]     colour   the section's group colour
     */
    PopOutWindow( NoctuaryEditor &editor, const juce::String &section, juce::Colour colour )
        : juce::DocumentWindow( section + " - Noctuary", SectionFill, juce::DocumentWindow::closeButton, false ),
          m_editor( editor ),
          m_section( section ),
          m_panel( section, colour ),
          m_holder( m_panel )
    {
        m_holder.setLookAndFeel( &editor.m_laf );   // the knobs drawn as on the panel
        setUsingNativeTitleBar( true );
        setContentNonOwned( &m_holder, false );
        m_constrainer.m_window = this;
        setConstrainer( &m_constrainer );
        setResizable( true, false );   // the native border, whose calls the constrainer knows to carry the frame
    }
    /** @brief The holder lets go of the look and feel, and the window of its content, before the members go. */
    ~PopOutWindow() override
    {
        clearContentComponent();
        m_holder.setLookAndFeel( nullptr );
    }
    /**
     * @brief The section's name.
     * @return the name the window was made for
     */
    const juce::String &section() const { return m_section; }
    /**
     * @brief The panel the knobs are moved into.
     * @return the panel, in design pixels
     */
    PopOutPanel &panel() { return m_panel; }
    /**
     * @brief Where the content stands on the screen, the bounds the settings keep.
     * @return the content's screen bounds
     */
    juce::Rectangle<int> contentScreenBounds() const { return m_holder.getScreenBounds(); }
    /**
     * @brief Takes the section's design size: the panel's size, the content's shape, and -- once the window has a size
     *        -- the window follows at the zoom it had (a type changed, a cell more or less).
     * @param[in] design  the section's size in design pixels
     */
    void setDesign( juce::Point<int> design )
    {
        if ( design.x < 1 || design.y < 1 ) design = { 300, 120 };
        if ( design == m_design ) return;
        const float zoom = m_design.x > 0 ? static_cast<float>( m_holder.getWidth() ) / static_cast<float>( m_design.x )
                                          : 0.0f;
        m_design = design;
        m_panel.setSize( design.x, design.y );
        m_constrainer.setFixedAspectRatio( static_cast<double>( design.x ) / static_cast<double>( design.y ) );
        m_constrainer.setSizeLimits( design.x / 3, design.y / 3, design.x * 5, design.y * 5 );
        if ( zoom > 0.0f )
            setContentComponentSize( juce::roundToInt( design.x * zoom ), juce::roundToInt( design.y * zoom ) );
        m_holder.resized();
    }
    /**
     * @brief The size the window opens at with nothing remembered: as large as half the screen holds, between the
     *        panel's size and two and a half times it, centred on @p centre.
     * @param[in] area    the screen's user area
     * @param[in] centre  where the content's centre goes
     */
    void placeDefault( juce::Rectangle<int> area, juce::Point<int> centre )
    {
        const float s = juce::jlimit( 1.0f, 2.5f,
                                      juce::jmin( area.getWidth() * 0.5f / static_cast<float>( m_design.x ),
                                                  area.getHeight() * 0.45f / static_cast<float>( m_design.y ) ) );
        const juce::Rectangle<int> r( juce::roundToInt( m_design.x * s ), juce::roundToInt( m_design.y * s ) );
        setBounds( r.withCentre( centre ).constrainedWithin( area ) );
    }
    /**
     * @brief Puts the window where it was: the content's bounds as remembered, its height from the section's shape.
     * @param[in] content  the content's screen bounds
     */
    void placeAt( juce::Rectangle<int> content )
    {
        setBounds( content.withHeight(
            juce::roundToInt( content.getWidth() * static_cast<double>( m_design.y ) / static_cast<double>( m_design.x ) ) ) );
    }
    /**
     * @brief On the desktop, owned by the editor's window, in front of it (always on top only where a window of this
     *        process already is, as JUCE's own dialogs do), and shown.
     * @param[in] ownerPeer  the editor's peer, or null while it has none
     */
    void open( juce::ComponentPeer *ownerPeer )
    {
        addToDesktop();
        if ( automated() ) return;   // a test or a picture: a window, but none on the screen (23.12.2026)
        if ( ownerPeer != nullptr )
            if ( auto *mine = getPeer() ) noctuarySetNativeOwner( mine->getNativeHandle(), ownerPeer->getNativeHandle() );
        setAlwaysOnTop( juce::WindowUtils::areThereAnyAlwaysOnTopWindows() );
        setVisible( true );
        toFront( false );
    }
    /** @brief Closing puts the section back: the editor does it once this call has returned (it deletes the window). */
    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync(
            [ed = juce::Component::SafePointer<NoctuaryEditor>( &m_editor ), n = m_section]
            {
                if ( ed != nullptr ) ed->popBackSection( n );
            } );
    }
    /**
     * @brief The editor's keys with this window in front: undo, redo, help.
     * @param[in] k  the key
     * @return true if the editor used it
     */
    bool keyPressed( const juce::KeyPress &k ) override { return m_editor.keyPressed( k ); }
    /**
     * @brief The window's style: the DocumentWindow's, without a button of its own on the taskbar -- it belongs to the
     *        plugin's window.
     * @return the style flags
     */
    int getDesktopWindowStyleFlags() const override
    {
        return juce::DocumentWindow::getDesktopWindowStyleFlags() & ~juce::ComponentPeer::windowAppearsOnTaskbar;
    }

private:
    NoctuaryEditor          &m_editor;        ///< the editor whose section this is
    juce::String             m_section;       ///< the section's name
    PopOutPanel              m_panel;         ///< the box and the knobs, in design pixels
    PopOutHolder             m_holder;        ///< scales the panel to the window
    ContentAspectConstrainer m_constrainer;   ///< the section's shape, on the content
    juce::Point<int>         m_design;        ///< the panel's design size now
};

void NoctuaryEditor::PopOutDeleter::operator()( PopOutWindow *w ) const
{
    delete w;
}

/**
 * @brief The modulation strip's window (NoctuaryEditor::popOutStrip): any shape, the strip scaled to its height and laid
 *        out over its whole width, so there is no band beside it.
 */
class NoctuaryEditor::StripPopOut final : public juce::DocumentWindow
{
public:
    /**
     * @brief The window with the strip in it, not yet on the desktop.
     * @param[in,out] editor  the editor whose strip it is
     */
    explicit StripPopOut( NoctuaryEditor &editor )
        : juce::DocumentWindow( "Modulation - Noctuary", ui::Bg1, juce::DocumentWindow::closeButton, false ),
          m_editor( editor ),
          m_holder( *editor.m_mod )
    {
        m_holder.setLookAndFeel( &editor.m_laf );
        setUsingNativeTitleBar( true );
        setContentNonOwned( &m_holder, false );
        setResizable( true, false );
        setResizeLimits( 480, 160, 8000, 4000 );
    }
    /** @brief The strip leaves the holder and the holder the window, before the members go. */
    ~StripPopOut() override
    {
        clearContentComponent();
        m_holder.setLookAndFeel( nullptr );
    }
    /**
     * @brief Where the content stands on the screen, the bounds the settings keep.
     * @return the content's screen bounds
     */
    juce::Rectangle<int> contentScreenBounds() const { return m_holder.getScreenBounds(); }
    /**
     * @brief On the desktop and owned by the editor's window, as a section's window (PopOutWindow::open).
     * @param[in] ownerPeer  the editor's peer, or null while it has none
     */
    void open( juce::ComponentPeer *ownerPeer )
    {
        addToDesktop();
        if ( automated() ) return;
        if ( ownerPeer != nullptr )
            if ( auto *mine = getPeer() ) noctuarySetNativeOwner( mine->getNativeHandle(), ownerPeer->getNativeHandle() );
        setAlwaysOnTop( juce::WindowUtils::areThereAnyAlwaysOnTopWindows() );
        setVisible( true );
        toFront( false );
    }
    /** @brief Closing puts the strip back along the bottom, once this call has returned (it deletes the window). */
    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync(
            [ed = juce::Component::SafePointer<NoctuaryEditor>( &m_editor )]
            {
                if ( ed != nullptr ) ed->popBackStrip();
            } );
    }
    /**
     * @brief The editor's keys with this window in front: undo, redo, help.
     * @param[in] k  the key
     * @return true if the editor used it
     */
    bool keyPressed( const juce::KeyPress &k ) override { return m_editor.keyPressed( k ); }
    /**
     * @brief The window's style, without a button of its own on the taskbar.
     * @return the style flags
     */
    int getDesktopWindowStyleFlags() const override
    {
        return juce::DocumentWindow::getDesktopWindowStyleFlags() & ~juce::ComponentPeer::windowAppearsOnTaskbar;
    }

private:
    /** @brief Scales the strip to the window; a window taller than a band has it two across, its cards beside. */
    class Holder final : public juce::Component
    {
    public:
        /**
         * @brief Takes the strip in.
         * @param[in,out] strip  the strip, owned by the editor
         */
        explicit Holder( ModView &strip ) : m_strip( strip )
        {
            addAndMakeVisible( m_strip );
        }
        /** @brief The band's shape again for the panel. */
        ~Holder() override { m_strip.setTall( false ); }
        /** @brief The strip over the whole of it: the scale from the side that is short, the other as long as that leaves. */
        void resized() override
        {
            const float w = static_cast<float>( juce::jmax( 1, getWidth() ) );
            const float h = static_cast<float>( juce::jmax( 1, getHeight() ) );
            const bool  tall = h > 0.5f * w;
            const float needsW = tall ? TallW : MinW, needsH = tall ? TallH : static_cast<float>( StripH );
            const float s = juce::jlimit( 0.2f, 4.0f, juce::jmin( h / needsH, w / needsW ) );
            m_strip.setTall( tall );
            m_strip.setTransform( juce::AffineTransform::scale( s ) );
            m_strip.setBounds( 0, 0, juce::roundToInt( w / s ), juce::roundToInt( h / s ) );
            m_strip.resized();   // the same bounds in the other shape lay out anew too
        }

    private:
        static constexpr float MinW = 1100.0f;   ///< the least width the rows and the cards read at, design pixels
        static constexpr float TallW = 900.0f;   ///< the least width of the tall shape, two across
        static constexpr float TallH = 520.0f;   ///< and its least height
        ModView               &m_strip;          ///< the strip
    };
    NoctuaryEditor &m_editor;   ///< the editor whose strip this is
    Holder          m_holder;   ///< scales the strip to the window
};

void NoctuaryEditor::StripDeleter::operator()( StripPopOut *w ) const
{
    delete w;
}

void NoctuaryEditor::popOutStrip( juce::Rectangle<int> bounds )
{
    if ( m_mod == nullptr || stripPopped() ) return;
    hideDepthPopup();
    const juce::Rectangle<int> was = m_mod->isShowing() ? m_mod->getScreenBounds() : juce::Rectangle<int>();
    m_stripWindow.reset( new StripPopOut( *this ) );
    m_mod->setVisible( true );
    const juce::Displays          &displays = juce::Desktop::getInstance().getDisplays();
    const juce::Displays::Display *d = nullptr;
    if ( !bounds.isEmpty() )   // where it was last, if that is on a screen still
        for ( const auto &one : displays.displays )
            if ( const auto on = one.userBounds.toNearestInt().getIntersection( bounds );
                 on.getWidth() > 80 && on.getHeight() > 20 )
                d = &one;
    if ( d == nullptr )
    {
        d = isShowing() ? displays.getDisplayForRect( getScreenBounds() ) : displays.getPrimaryDisplay();
        const juce::Rectangle<int> area =
            d != nullptr ? d->userBounds.toNearestInt() : juce::Rectangle<int>( 0, 0, 1600, 900 );
        bounds = was.isEmpty() ? juce::Rectangle<int>( 0, 0, juce::jmin( 1400, area.getWidth() ), StripH ).withCentre( area.getCentre() )
                               : was;
        bounds = bounds.constrainedWithin( area.reduced( 8, 40 ) );
    }
    m_stripWindow->setBounds( bounds );
    m_stripWindow->open( getPeer() );
    rebuildLayout( getHeight() );   // the strip's room is the panel's, as when it is hidden
    rememberPopOut( StripWindow, true, m_stripWindow->contentScreenBounds() );
}

void NoctuaryEditor::popBackStrip()
{
    if ( !stripPopped() ) return;
    hideDepthPopup();
    hideModDrag();
    rememberPopOut( StripWindow, m_closingEditor, m_stripWindow->contentScreenBounds() );
    m_mod->setTransform( {} );
    addChildComponent( *m_mod );   // out of the window's holder; the editor's layout places and scales it
    m_stripWindow.reset();
    if ( m_closingEditor ) return;
    m_stripHidden = false;   // closed, it goes back to where it can be seen
    if ( !automated() ) frame::Settings::of( "Noctuary" ).setValue( "stripHidden", "0" );
    m_mod->setVisible( m_viewport.isVisible() );
    rebuildLayout( getHeight() );
}

bool NoctuaryEditor::canPopOut( const juce::String &name ) const
{
    if ( name == "Master" ) return false;   // the header's
    for ( const auto &s : m_sections )
        if ( s.m_name == name ) return pageOfSection( name ) >= 0;   // on the panel, not the modulation strip's
    return false;
}

bool NoctuaryEditor::sectionPopped( const juce::String &name ) const
{
    for ( const auto &s : m_sections )
        if ( s.m_name == name ) return s.m_popped;
    return false;
}

NoctuaryEditor::PopOutWindow *NoctuaryEditor::popOutWindowFor( const juce::String &name ) const
{
    for ( const auto &w : m_popOuts )
        if ( w != nullptr && w->section() == name ) return w.get();
    return nullptr;
}

juce::Component *NoctuaryEditor::popOutPanelFor( const juce::String &name ) const
{
    PopOutWindow *w = popOutWindowFor( name );
    return w != nullptr ? &w->panel() : nullptr;
}

juce::Component *NoctuaryEditor::popOutPanelOf( int param ) const
{
    if ( param < 0 ) return nullptr;
    for ( const auto &s : m_sections )
        if ( s.m_popped )
            for ( int ci : s.m_cells )
                if ( m_cells[static_cast<size_t>( ci )].m_param == param ) return popOutPanelFor( s.m_name );
    return nullptr;
}

int NoctuaryEditor::cellsWithoutParent() const
{
    int n = 0;
    for ( const auto &c : m_cells )
    {
        if ( c.m_comp != nullptr && c.m_comp->getParentComponent() == nullptr ) ++n;
        if ( c.m_label != nullptr && c.m_label->getParentComponent() == nullptr ) ++n;
    }
    return n;
}

juce::Point<int> NoctuaryEditor::layoutPopped( const juce::String &name )
{
    Section *s = findSection( name );
    if ( s == nullptr || !s->m_popped ) return {};
    // Its own shape (Expanded's, else the tabbed page's natural width), the same in every layout: the window does not
    // change shape when the panel's layout does. Every cell open -- a window has the room. Then as narrow as the same
    // number of rows allows, so the rows come out even and the last is not a stub beside an empty band.
    s->m_opened = true;
    const int units = s->m_flowUnits > 0 ? s->m_flowUnits : ( s->m_wideUnits > 0 ? s->m_wideUnits : s->m_maxUnits );
    s->m_maxUnits = juce::jmax( 1, units );
    {
        const int rowsH = sectionHeight( *s );
        int       best = s->m_maxUnits;
        for ( int w = best - 1; w >= 1; --w )
        {
            s->m_maxUnits = w;
            if ( sectionHeight( *s ) != rowsH ) break;
            best = w;
        }
        s->m_maxUnits = best;
    }
    const juce::Rectangle<int> kept = s->m_bounds;
    s->m_popped = false;   // layoutSection places nothing while it is set
    layoutSection( *s, 0, 0 );
    s->m_popped = true;
    s->m_bounds = kept;
    for ( int ci : s->m_cells )
    {
        Cell      &c = m_cells[static_cast<size_t>( ci )];
        const bool show = cellShown( *s, c );
        if ( c.m_comp ) c.m_comp->setVisible( show );
        if ( c.m_label ) c.m_label->setVisible( show );
    }
    if ( PopOutWindow *w = popOutWindowFor( name ) )
    {
        const bool off = sectionCollapsed( *s );
        if ( w->panel().m_off != off )
        {
            w->panel().m_off = off;
            w->panel().repaint();
        }
    }
    return { sectionWidth( *s ), sectionHeight( *s ) };
}

void NoctuaryEditor::relayoutPopOuts()
{
    for ( auto &w : m_popOuts )
        if ( w != nullptr ) w->setDesign( layoutPopped( w->section() ) );
}

void NoctuaryEditor::rememberPopOut( const juce::String &name, bool out, juce::Rectangle<int> bounds )
{
    if ( automated() ) return;
    frame::Settings   &st = frame::Settings::of( "Noctuary" );
    const juce::String key = "popOut:" + name;
    if ( bounds.isEmpty() )
    {
        const auto t = juce::StringArray::fromTokens( st.value( key ), " ", "" );
        if ( t.size() == 5 ) bounds = { t[1].getIntValue(), t[2].getIntValue(), t[3].getIntValue(), t[4].getIntValue() };
    }
    juce::String v = out ? "1" : "0";
    if ( !bounds.isEmpty() )
        v << " " << bounds.getX() << " " << bounds.getY() << " " << bounds.getWidth() << " " << bounds.getHeight();
    st.setValue( key, v );
}

void NoctuaryEditor::popOutSection( const juce::String &name, juce::Rectangle<int> bounds )
{
    if ( !canPopOut( name ) || sectionPopped( name ) ) return;
    Section *s = findSection( name );
    if ( s == nullptr ) return;
    hideDepthPopup();
    const juce::Colour col = s->m_group >= 0 ? m_groups[static_cast<size_t>( s->m_group )].m_colour : MasterHue;
    std::unique_ptr<PopOutWindow, PopOutDeleter> made( new PopOutWindow( *this, name, col ) );
    PopOutWindow                               &win = *made;
    m_popOuts.push_back( std::move( made ) );
    if ( sectionHasSwitch( name ) )
        win.panel().m_onSwitch = [this, name]
        {
            toggleSectionSwitch( name );
            relayoutPopOuts();   // the title and the switch say it at once
        };
    // The knobs out of the panel into the window's, hidden until the window's layout shows what it holds.
    for ( int ci : s->m_cells )
    {
        Cell &c = m_cells[static_cast<size_t>( ci )];
        if ( c.m_comp )
        {
            c.m_comp->setVisible( false );
            win.panel().addChildComponent( *c.m_comp );
        }
        if ( c.m_label )
        {
            c.m_label->setVisible( false );
            win.panel().addChildComponent( *c.m_label );
        }
    }
    s->m_popped = true;
    s->m_visible = false;   // the panel paints no box for it
    win.setDesign( layoutPopped( name ) );
    // Where it was last, if that is on a screen still; else beside the panel's screen's centre, each window a little
    // off the one before, so a second does not hide the first.
    const juce::Displays &displays = juce::Desktop::getInstance().getDisplays();
    bool                  placed = false;
    if ( !bounds.isEmpty() )
        for ( const auto &d : displays.displays )
            if ( const auto on = d.userBounds.toNearestInt().getIntersection( bounds );
                 on.getWidth() > 80 && on.getHeight() > 20 )
            {
                win.placeAt( bounds );
                placed = true;
                break;
            }
    if ( !placed )
    {
        const juce::Displays::Display *d = isShowing() ? displays.getDisplayForRect( getScreenBounds() ) : nullptr;
        if ( d == nullptr ) d = displays.getPrimaryDisplay();
        const juce::Rectangle<int> area =
            d != nullptr ? d->userBounds.toNearestInt() : juce::Rectangle<int>( 0, 0, 1600, 900 );
        const int                  n = static_cast<int>( m_popOuts.size() ) - 1;
        win.placeDefault( area, area.getCentre() + juce::Point<int>( 40 * n, 30 * n ) );
    }
    win.open( getPeer() );
    rebuildLayout();   // the panel without it: no hole where it stood
    rememberPopOut( name, true, win.contentScreenBounds() );
}

void NoctuaryEditor::popBackSection( const juce::String &name )
{
    Section *s = findSection( name );
    if ( s == nullptr || !s->m_popped ) return;
    size_t at = 0;
    while ( at < m_popOuts.size() && ( m_popOuts[at] == nullptr || m_popOuts[at]->section() != name ) ) ++at;
    if ( at < m_popOuts.size() )
    {
        PopOutWindow &win = *m_popOuts[at];
        if ( m_depthPopup != nullptr && m_depthPopup->getParentComponent() == &win.panel() ) hideDepthPopup();
        // The editor closing keeps it out in the settings, to open it again with the editor; the player's close does not.
        rememberPopOut( name, m_closingEditor, win.contentScreenBounds() );
    }
    s->m_popped = false;
    s->m_opened = false;
    // Home again, hidden: the panel's layout shows what it places.
    for ( int ci : s->m_cells )
    {
        Cell &c = m_cells[static_cast<size_t>( ci )];
        if ( c.m_comp )
        {
            c.m_comp->setVisible( false );
            m_content.addChildComponent( *c.m_comp );
        }
        if ( c.m_label )
        {
            c.m_label->setVisible( false );
            m_content.addChildComponent( *c.m_label );
        }
    }
    if ( at < m_popOuts.size() ) m_popOuts.erase( m_popOuts.begin() + static_cast<std::ptrdiff_t>( at ) );
    if ( !m_closingEditor ) rebuildLayout();   // the section's place in the panel again
}

void NoctuaryEditor::popBackAll()
{
    juce::StringArray names;
    for ( const auto &s : m_sections )
        if ( s.m_popped ) names.add( s.m_name );
    for ( const auto &n : names ) popBackSection( n );
}

void NoctuaryEditor::restorePopOuts( int triesLeft )
{
    if ( m_popRestore.isEmpty() ) return;
    // The windows are owned by the editor's window, so that has to be on the screen first.
    if ( getPeer() == nullptr || !isShowing() )
    {
        if ( triesLeft > 0 )
            juce::Timer::callAfterDelay( 250,
                                         [safe = juce::Component::SafePointer<NoctuaryEditor>( this ), triesLeft]
                                         {
                                             if ( safe != nullptr ) safe->restorePopOuts( triesLeft - 1 );
                                         } );
        return;
    }
    const juce::StringArray names = m_popRestore;
    m_popRestore.clear();
    for ( const auto &n : names )
    {
        juce::Rectangle<int> r;
        if ( !automated() )
        {
            const auto t = juce::StringArray::fromTokens( frame::Settings::of( "Noctuary" ).value( "popOut:" + n ), " ", "" );
            if ( t.size() == 5 ) r = { t[1].getIntValue(), t[2].getIntValue(), t[3].getIntValue(), t[4].getIntValue() };
        }
        // AMBIENT_POPOUT_SIZE=\<width\>x\<height\>: the strip's window at that size, for a picture of its tall shape.
        const juce::String size = juce::SystemStats::getEnvironmentVariable( "AMBIENT_POPOUT_SIZE", "" );
        if ( size.containsChar( 'x' ) )
            r = { 40, 40, size.upToFirstOccurrenceOf( "x", false, true ).getIntValue(),
                  size.fromFirstOccurrenceOf( "x", false, true ).getIntValue() };
        if ( n == StripWindow )
            popOutStrip( r );
        else
            popOutSection( n, r );
    }
}

void NoctuaryEditor::popOutDrag( juce::Point<int> screenTo, int param, const juce::String &name, juce::Colour c,
                                 bool active )
{
    const juce::Component *top = nullptr;
    if ( active )
        if ( auto *hit = juce::Desktop::getInstance().findComponentAt( screenTo ) ) top = hit->getTopLevelComponent();
    for ( auto &w : m_popOuts )
    {
        if ( w == nullptr ) continue;
        PopOutPanel &p = w->panel();
        const bool   here = active && top == w.get();
        if ( !here )
        {
            if ( p.m_dragging )
            {
                p.m_dragging = false;
                p.repaint();
            }
            continue;
        }
        p.m_dragging = true;
        p.m_at = p.getLocalPoint( nullptr, screenTo.toFloat() );
        p.m_dragName = name;
        p.m_dragColour = c;
        p.m_target = {};
        p.m_targetName = {};
        if ( param >= 0 && popOutPanelOf( param ) == &p )
        {
            const juce::Rectangle<int> b = cellScreenBounds( cellForParam( static_cast<ParamIdE>( param ) ) );
            p.m_target = juce::Rectangle<float>( p.getLocalPoint( nullptr, b.getTopLeft().toFloat() ),
                                                 p.getLocalPoint( nullptr, b.getBottomRight().toFloat() ) );
            p.m_targetName = paramDesc( static_cast<ParamIdE>( param ) ).m_name;
        }
        p.repaint();
    }
}
