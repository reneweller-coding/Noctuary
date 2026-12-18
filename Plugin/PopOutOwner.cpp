/**
 * @file PopOutOwner.cpp
 * @brief The one native call of the pop-out windows (EditorPopOut.cpp): an owner for a top-level window.
 *
 * JUCE puts a window either on the desktop on its own or inside another as a child; a pop-out window is neither, it
 * belongs to the plugin's window -- stands over it, is minimised with it, has no taskbar button. Windows calls that
 * an owned window. Kept in a file of its own so that windows.h meets no other header.
 * @author Rene Weller
 */
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

/**
 * @brief Makes @p window an owned window of @p owner's top-level window; nothing on other systems.
 * @param[in] window  the pop-out window's native handle (an HWND on Windows)
 * @param[in] owner   the editor's native handle; in a host a child window, whose top-level ancestor is taken
 */
void noctuarySetNativeOwner( void *window, void *owner )
{
#ifdef _WIN32
    if ( window == nullptr || owner == nullptr ) return;
    HWND root = GetAncestor( static_cast<HWND>( owner ), GA_ROOT );
    if ( root == nullptr ) root = static_cast<HWND>( owner );
    // GWLP_HWNDPARENT on a top-level window sets its owner (not a parent: it stays a window of its own).
    SetWindowLongPtrW( static_cast<HWND>( window ), GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>( root ) );
#else
    (void)window;
    (void)owner;
#endif
}
