/*
 * KiStudio shell for KiCad: ribbon UI and docked 3D view.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef KISTUDIO_EMBED_H
#define KISTUDIO_EMBED_H

#include <functional>

#include <wx/gdicmn.h>

class wxColour;
class wxTopLevelWindow;
class wxWindow;

namespace KISTUDIO
{
struct PALETTE;

/**
 * Provided by the workspace: the part of aContainer, in its client coordinates, that an
 * attached frame is to fill.  An empty rectangle means all of it, which is what every
 * frame gets unless two documents are shown side by side or one above the other.
 */
wxRect DocumentArea( wxTopLevelWindow* aFrame, wxWindow* aContainer );

/**
 * Hosting KiCad's top-level frames inside another window.
 *
 * KiCad's programs are top-level frames and stay that way; what changes is where their
 * native window lives.  An attached frame's window is a child of the workspace window's
 * container, the way a window manager places a client inside its own frame window, so the
 * frame is drawn inside the workspace and has no decorations of its own.  Detaching hands
 * the window back to the desktop as an ordinary window.
 *
 * This is platform code.  It is implemented for X11 (Linux, including WSLg) and for
 * Windows; elsewhere Available() is false and the shell falls back to keeping the frames
 * stacked.
 */
namespace EMBED
{
    /// True when frames can be hosted on this platform (and KISTUDIO_EMBED is not 0).
    bool Available();

    /// True where a drawing has to be looked after while its window changes size (see
    /// kistudio_canvas.h): the display resizes windows before the program has drawn
    /// them again.  Windows shows a window's new size and its new picture together.
    bool SteadiesDrawings();

    /// Give the container a native window that other windows can be placed in.
    ///
    /// aBackdrop is what the display itself fills the container with wherever no frame
    /// covers it.  While the workspace window is being resized the display uncovers new
    /// area a moment before the frame inside has grown into it; with the backdrop set
    /// that area is the shell's colour at once and not a flash of the toolkit's default.
    bool PrepareContainer( wxWindow* aContainer, const wxColour& aBackdrop );

    /// Let a text field be lower than the desktop's theme makes it, for a place in a row
    /// of small buttons.
    void MakeCompact( wxWindow* aTextField );

    /// Set what the display itself fills a window with wherever the program has not
    /// drawn (yet).  Does nothing for a window that has no native window of its own.
    void SetBackdrop( wxWindow* aWindow, const wxColour& aBackdrop );

    /// Give a window's native window the position and size the window has been told to
    /// have, now.  The toolkit otherwise does that when it next lays its windows out, and
    /// a canvas that is drawn in before then is drawn for a size it does not have yet.
    void ApplyGeometry( wxWindow* aWindow );

    /// The colour a window shows at a point, as the display has it.  This also works for a
    /// canvas drawn with OpenGL, which the toolkit cannot read.  False when it is not known.
    bool SampleColour( wxWindow* aWindow, const wxPoint& aPoint, wxColour& aColour );

    /// Ask the display to keep what a window shows while part of it is covered, so that
    /// the part comes back by itself when it is uncovered and need not be drawn again.
    void KeepContents( wxWindow* aWindow );

    /// Place a frame inside the container.  Works before the frame is first shown, in which
    /// case it never appears as a separate window, and for a frame that is already visible.
    bool Attach( wxTopLevelWindow* aFrame, wxWindow* aContainer );

    /// Hand a frame back to the desktop as an ordinary window at the given screen rectangle.
    bool Detach( wxTopLevelWindow* aFrame, const wxRect& aScreenRect );

    bool IsAttached( wxTopLevelWindow* aFrame, wxWindow* aContainer );

    /// Make an attached frame fill the container, or the part of it that DocumentArea()
    /// gives it.  With aAnnouncePosition the frame is
    /// also told where it now is on the screen, which it needs to place its menus,
    /// tooltips and drop-downs; that is required after the workspace window has moved.
    /// Returns true when the frame's geometry had to be corrected.  With aArea the frame
    /// is given that rectangle of the container instead (container coordinates; it may
    /// reach past the container, for a frame that is scrolled in it).
    bool Fit( wxTopLevelWindow* aFrame, wxWindow* aContainer, bool aAnnouncePosition,
              const wxRect* aArea = nullptr );

    /// Bring an attached frame in front of the other frames in the container.
    void Raise( wxTopLevelWindow* aFrame );

    /// Give a top-level window the position and size that make what is seen of it cover
    /// aArea (screen coordinates) exactly.  Windows draws a window's resize borders
    /// outside the part that is seen; elsewhere this is SetSize().
    void PlaceOver( wxTopLevelWindow* aWindow, const wxRect& aArea );

    /// True when the frame is the front-most window of the container.
    bool IsFrontmost( wxTopLevelWindow* aFrame, wxWindow* aContainer );

    /// Give an attached frame the keyboard.  A frame that has not chosen which of its
    /// controls takes the keys gets its first one chosen, unless aChooseControl is false
    /// (a dialog chooses its own when it is first drawn).
    void Focus( wxTopLevelWindow* aFrame, bool aChooseControl = true );

    /// True when the keyboard is with the workspace window itself and not with one of the
    /// frames inside it (the desktop hands it to the outer window: after Alt+Tab, when a
    /// dialog closes, after a click on the document tabs).
    bool KeyboardIsOnHost( wxTopLevelWindow* aHost, wxWindow* aContainer );

    /// Clicking inside an attached frame gives it the keyboard (a window manager does this
    /// for ordinary windows).  Installed once per process.
    void InstallClickToFocus();

    /// Put right the toolkit's record of the window the pointer is in.
    ///
    /// GTK keeps, for the pointer, the toplevel window it is in, and discards motion and
    /// wheel events of every other toplevel.  When a pointer grab ends (each button release,
    /// each menu or drop-down that closes) it looks that window up again from the root of
    /// the display and stops at the first window of its own: the workspace window, not the
    /// frame hosted inside it.  The frame then still gets clicks and keys but no motion and
    /// no wheel until the pointer leaves it and comes back.  A window manager's frame is
    /// not one of the program's windows, so ordinary toplevels never meet this.
    ///
    /// Tells the toolkit that the pointer has entered the hosted frame it is over, when
    /// the two disagree.  Called after every button release and from the workspace
    /// window's periodic check.  Returns true when a correction was sent.
    bool TrackPointer();

    /// Have dialogs placed inside windows of the program.
    ///
    /// aContainerFor is asked about every window of the program at the moment its native
    /// window is created, which is before the desktop has seen it.  It returns the window
    /// the new one is to live in, or nullptr to leave it an ordinary window.  A window
    /// that was placed never appears on the desktop as a window of its own.  aShown is
    /// told when a placed window is shown; that is the moment to make room for it and
    /// to call Fit().  Both are called from inside the toolkit and should do little.
    void WatchDialogs( std::function<wxWindow*( wxTopLevelWindow* )> aContainerFor,
                       std::function<void( wxTopLevelWindow* )>      aShown );

    /// Hand a window that was placed in a container back to the desktop.  A hidden window
    /// stays hidden; one that is showing becomes an ordinary window.
    void Release( wxTopLevelWindow* aWindow );

    /// True when the keyboard is with the window or with a window placed inside it.
    bool HasKeyboard( wxWindow* aWindow );

    /// What the user does in and around a dialog that is placed in a frame, while the
    /// frame waits for the dialog and takes no input itself.  All of these are called
    /// from inside the toolkit's event handling and should only take note.
    struct AROUND
    {
        /// A mouse button (1 to 3) went down in the frame: the position on the screen
        /// and the button.
        std::function<void( const wxPoint&, int )> pressedOutside;

        /// A mouse button or a key went down in the dialog.
        std::function<void()>                      usedDialog;

        /// Escape was pressed while the keyboard was in the frame and not in the dialog.
        std::function<void()>                      escapePressed;

        /// The window the frame is shown in (the workspace window, or the frame itself
        /// when it is detached) was asked to close.
        std::function<void()>                      closeRequested;
    };

    /// Watch a frame and the dialog placed in it.  One pair at a time is watched.
    void WatchAround( wxTopLevelWindow* aFrame, wxTopLevelWindow* aDialog, AROUND aEvents );

    /// To be called regularly while watching: the toolkit's own event handling takes the
    /// place of the watch now and then, and a request to close would then go unseen
    /// while the dialog is modal.
    void KeepWatchingAround();

    void StopWatchingAround();

    /// True while aDialog is the dialog being watched (WatchAround).
    bool IsWatching( wxTopLevelWindow* aDialog );

    /// A dialog placed in aContainer that is shown and waits for an answer the user cannot
    /// give: a window it is in does not take input (the program disabled it while it waits
    /// for the dialog, and nothing keeps it reachable), and no other window of the program
    /// is in front of it.  Null when there is none, and where this cannot happen.
    wxTopLevelWindow* UnreachableDialogIn( wxWindow* aContainer );

    /// Start taking note of the close buttons of the program's windows, for
    /// CloseButtonPressed.
    void NoteCloseButtons();

    /// True while a window is being closed with its own close button (or Alt+F4), as
    /// opposed to being closed by the program.  For a window the desktop looks after;
    /// asked from the window's close handler.
    bool CloseButtonPressed( wxTopLevelWindow* aWindow );

    /// False while something in front of the window has the input to itself: a dialog
    /// opened from it, a question, an open menu or drop-down list.
    bool HasInput( wxTopLevelWindow* aWindow );

    /// Ask the window a frame is shown in to close, as its close button does.
    void RequestClose( wxTopLevelWindow* aFrame );

    /// Press and release a mouse button where the pointer is, for the window under it.
    /// Does nothing when the pointer is further than aTolerance from aScreenPosition:
    /// the click belongs to the place where it was made.  Returns true when sent.
    bool ReplayClick( const wxPoint& aScreenPosition, int aButton, int aTolerance );

    /// Colours and rounded corners for the toolkit's own widgets, to match the shell.
    void ApplyWidgetStyle( const PALETTE& aPalette );

    /// The identity the desktop groups a window under (its taskbar button and the icon on
    /// it, what pinning it starts).  KiCad gives its programs KiCad's; a KiStudio window
    /// gets KiStudio's, so that it is not grouped under an installed KiCad's button.  Only
    /// Windows has such an identity; elsewhere this does nothing.
    void ClaimTaskbarIdentity( wxTopLevelWindow* aWindow );
} // namespace EMBED

} // namespace KISTUDIO

#endif // KISTUDIO_EMBED_H
