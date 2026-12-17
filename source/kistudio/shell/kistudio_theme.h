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

#ifndef KISTUDIO_THEME_H
#define KISTUDIO_THEME_H

#include <wx/colour.h>

class wxAuiManager;
class wxDC;
class wxRect;
class wxRibbonArtProvider;

namespace KISTUDIO
{

/**
 * The colours of the shell.  Everything the shell draws itself (ribbon, document tabs,
 * layer tabs, pane captions) takes its colours from here, so the look is defined in one
 * place and comes in a light and a dark variant.
 */
struct PALETTE
{
    bool     dark;
    wxColour surface;    ///< window chrome: strips and backgrounds
    wxColour window;     ///< raised parts: ribbon pages, the active tab, buttons
    wxColour base;       ///< sunken parts: lists and input fields
    wxColour hover;      ///< pointer over a button or tab
    wxColour border;     ///< hairlines
    wxColour text;
    wxColour textMuted;
    wxColour textFaint;  ///< documents that are not open, disabled commands
    wxColour accent;     ///< active tab marker, toggled outline
    wxColour accentSoft; ///< toggled button fill, selection
};

/**
 * The palette in use.  It follows the desktop: the dark, blue-tinted variant when the
 * desktop (and so KiCad's own widgets) is dark, the light one otherwise.
 * KISTUDIO_THEME=light or KISTUDIO_THEME=dark overrides the detection.
 */
const PALETTE& Theme();

/// Corner radius of tabs, buttons and other rounded parts, in DIPs.
const int CORNER_RADIUS_DIP = 7;

/// A colour made see-through: aOpacity is 0 (invisible) to 255 (solid).  Drawn over the
/// chrome it gives the glass-like highlights of hover, pressed and switched-on states.
wxColour Veil( const wxColour& aColour, int aOpacity );

/// A (rounded) rectangle or an ellipse drawn with the DC's pen and brush, honouring the
/// transparency of a Veil().  Windows' own drawing has none; there the shape goes through
/// the graphics context instead.  aRadius 0 is a plain rectangle.
void DrawGlass( wxDC& aDc, const wxRect& aRect, double aRadius );
void DrawGlassEllipse( wxDC& aDc, const wxRect& aRect );

/// A rectangle whose top corners are rounded and whose bottom edge is straight: a tab.
void DrawTabShape( wxDC& aDc, const wxRect& aRect, int aRadius );

/// Flat, rounded ribbon appearance in the colours of Theme().  The caller owns the result.
wxRibbonArtProvider* NewRibbonArt();

/// Pane captions and sashes of an AUI-managed frame in the colours of Theme().
void ApplyDockTheme( wxAuiManager& aAuiManager );

} // namespace KISTUDIO

#endif // KISTUDIO_THEME_H
