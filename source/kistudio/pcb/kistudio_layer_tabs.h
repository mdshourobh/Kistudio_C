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

#ifndef KISTUDIO_LAYER_TABS_H
#define KISTUDIO_LAYER_TABS_H

#include <array>
#include <vector>

#include <layer_ids.h>

#include <wx/timer.h>
#include <wx/window.h>

class PCB_EDIT_FRAME;
class wxDC;

namespace KISTUDIO
{

/**
 * The strip of layer tabs under the PCB canvas.
 *
 * It shows the board's enabled layers in KiCad's own order, each with its colour.  A click
 * makes a layer the active one and a right-click shows or hides it.  To the left of the
 * tabs are the active layer's colour, a button that steps the opacity of the other layers
 * (KiCad's "inactive layers" display mode: normal, dimmed by the preferred amount, hidden)
 * the "LS" box for showing the active layer only and a button that opens the physical
 * stackup in Board Setup.  A pair of arrows at each end of the
 * tabs makes the previous or the next layer active, going round from the last layer to
 * the first.
 *
 * The strip owns no state: it reads the board, the colour theme and the display options,
 * and it polls them so that it follows changes made anywhere else, such as in the
 * Appearance panel.
 */
class LAYER_TABS : public wxWindow
{
public:
    explicit LAYER_TABS( PCB_EDIT_FRAME* aFrame );
    ~LAYER_TABS() override;

    int GetPreferredHeight() const;

    /// Make the layers other than the active one more (aDirection > 0) or less
    /// transparent, one step of the opacity button (also the shortcuts Alt+[ and Alt+]).
    void StepOtherLayersOpacity( int aDirection );

    /// Make the previous or next layer of the strip active, going round (also [ and ]).
    void StepActiveLayer( int aDirection );

    /// Open Board Setup on the physical stackup.
    void ShowStackup();

private:
    enum class PART
    {
        NONE,
        SWATCH,
        OPACITY,
        SINGLE_LAYER,
        STACKUP,
        PREVIOUS,
        NEXT,
        TAB
    };

    struct TAB
    {
        PCB_LAYER_ID layer = UNDEFINED_LAYER;
        wxString     name;
        wxColour     colour;
        bool         visible = true;
        int          offset = 0; ///< left edge, relative to the start of the scrolled tab area
        int          width = 0;
    };

    /// Read the board state; returns true when something shown by the strip has changed.
    bool readBoardState();

    void     layout( wxDC& aDc );
    void     scrollToActive();
    PART     partAt( const wxPoint& aPosition, int& aTab ) const;
    wxString tipFor( PART aPart ) const;
    void     drawButton( wxDC& aDc, const wxRect& aRect, PART aPart, bool aChecked,
                         const wxString& aLabel );
    void     returnFocusToCanvas();

    /// How much of their own colour the layers other than the active one show, in percent.
    int  otherLayersOpacity() const;
    void setOtherLayersOpacity( int aPercent );

    void onPaint( wxPaintEvent& aEvent );
    void onLeftDown( wxMouseEvent& aEvent );
    void onRightDown( wxMouseEvent& aEvent );
    void onWheel( wxMouseEvent& aEvent );
    void onMotion( wxMouseEvent& aEvent );
    void onLeave( wxMouseEvent& aEvent );
    void onSize( wxSizeEvent& aEvent );
    void onPollTimer( wxTimerEvent& aEvent );

    PCB_EDIT_FRAME*       m_frame;
    std::vector<TAB>      m_tabs;
    PCB_LAYER_ID          m_activeLayer;
    int                   m_otherOpacity;
    wxString              m_signature;
    wxRect                m_swatchRect;
    wxRect                m_opacityRect;
    wxRect                m_singleLayerRect;
    wxRect                m_stackupRect;
    std::array<wxRect, 2> m_leftArrows;   ///< previous, next
    std::array<wxRect, 2> m_rightArrows;  ///< previous, next
    int                   m_tabsStart;    ///< x of the scrolled tab area
    int                   m_tabsEnd;      ///< x just past the scrolled tab area
    int                   m_tabsWidth;    ///< total width of all tabs
    int                   m_scroll;
    PART                  m_hoverPart;
    int                   m_hoverTab;
    wxPoint               m_hoverPosition;
    bool                  m_needScrollToActive;
    wxTimer               m_pollTimer;
};

/// The strip's commands as KiCad actions, so that they have shortcuts that can be changed
/// in Preferences > Hotkeys.  Called once for the PCB editor's tool manager.
void RegisterLayerTabsTool( PCB_EDIT_FRAME* aFrame, LAYER_TABS* aTabs );

} // namespace KISTUDIO

#endif // KISTUDIO_LAYER_TABS_H
