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

#include "shell/kistudio_theme.h"

#include <algorithm>

#include <kiplatform/ui.h>

#include <wx/graphics.h>
#include <wx/aui/aui.h>
#include <wx/control.h>
#include <wx/dc.h>
#include <wx/ribbon/art.h>
#include <wx/ribbon/bar.h>
#include <wx/ribbon/buttonbar.h>
#include <wx/ribbon/page.h>
#include <wx/ribbon/panel.h>
#include <wx/utils.h>
#include <wx/window.h>

using namespace KISTUDIO;

namespace
{
PALETTE lightPalette()
{
    PALETTE palette;
    palette.dark = false;
    palette.surface = wxColour( 238, 242, 247 );
    palette.window = wxColour( 255, 255, 255 );
    palette.base = wxColour( 255, 255, 255 );
    palette.hover = wxColour( 222, 229, 238 );
    palette.border = wxColour( 203, 213, 225 );
    palette.text = wxColour( 15, 23, 42 );
    palette.textMuted = wxColour( 71, 85, 105 );
    palette.textFaint = wxColour( 148, 163, 184 );
    palette.accent = wxColour( 37, 99, 235 );
    palette.accentSoft = wxColour( 219, 234, 254 );
    return palette;
}


/// Dark variant: deep navy chrome with slate-blue raised parts.
PALETTE darkPalette()
{
    PALETTE palette;
    palette.dark = true;
    palette.surface = wxColour( 15, 23, 42 );
    palette.window = wxColour( 30, 41, 59 );
    palette.base = wxColour( 11, 18, 33 );
    palette.hover = wxColour( 45, 60, 87 );
    palette.border = wxColour( 44, 58, 82 );
    palette.text = wxColour( 226, 232, 240 );
    palette.textMuted = wxColour( 159, 176, 200 );
    palette.textFaint = wxColour( 98, 116, 144 );
    palette.accent = wxColour( 79, 156, 249 );
    palette.accentSoft = wxColour( 29, 58, 99 );
    return palette;
}


/**
 * Flat ribbon drawing on top of the stock provider, which keeps doing all the measuring:
 * no gradients, no boxes around groups, an accent line on the active tab and rounded
 * highlights on buttons.
 */
class FLAT_RIBBON_ART : public wxRibbonMSWArtProvider
{
public:
    FLAT_RIBBON_ART() :
            wxRibbonMSWArtProvider( true )
    {
        const PALETTE& palette = Theme();

        // Seed every colour the stock provider derives (scroll buttons, disabled states),
        // then pin the ones that are read through GetColour() or used for text.
        SetColourScheme( palette.window, palette.accent, palette.text );

        SetColour( wxRIBBON_ART_BUTTON_BAR_LABEL_COLOUR, palette.text );
        SetColour( wxRIBBON_ART_BUTTON_BAR_LABEL_DISABLED_COLOUR, palette.textFaint );
        SetColour( wxRIBBON_ART_PANEL_LABEL_COLOUR, palette.textMuted );
        SetColour( wxRIBBON_ART_TAB_LABEL_COLOUR, palette.textMuted );
        SetColour( wxRIBBON_ART_PAGE_BACKGROUND_COLOUR, palette.window );
        SetColour( wxRIBBON_ART_PAGE_BACKGROUND_GRADIENT_COLOUR, palette.window );
        SetColour( wxRIBBON_ART_PAGE_BACKGROUND_TOP_COLOUR, palette.window );
        SetColour( wxRIBBON_ART_PAGE_BACKGROUND_TOP_GRADIENT_COLOUR, palette.window );

        wxFont groupFont = m_panel_label_font;
        groupFont.SetPointSize( std::max( 7, groupFont.GetPointSize() - 1 ) );
        m_panel_label_font = groupFont;
    }

    wxRibbonArtProvider* Clone() const override
    {
        FLAT_RIBBON_ART* copy = new FLAT_RIBBON_ART();
        CloneTo( copy );
        return copy;
    }

    void DrawTabCtrlBackground( wxDC& aDc, wxWindow* aWindow, const wxRect& aRect ) override
    {
        aDc.SetPen( *wxTRANSPARENT_PEN );
        aDc.SetBrush( wxBrush( Theme().surface ) );
        aDc.DrawRectangle( aRect );
    }

    void DrawTabSeparator( wxDC& aDc, wxWindow* aWindow, const wxRect& aRect,
                           double aVisibility ) override
    {
    }

    void DrawTab( wxDC& aDc, wxWindow* aWindow, const wxRibbonPageTabInfo& aTab ) override
    {
        const PALETTE& palette = Theme();
        const wxRect&  rect = aTab.rect;

        aDc.SetPen( *wxTRANSPARENT_PEN );

        const int radius = aWindow->FromDIP( CORNER_RADIUS_DIP );

        if( aTab.active )
        {
            // The active tab is part of the page below it.
            aDc.SetBrush( wxBrush( palette.window ) );
            DrawTabShape( aDc, wxRect( rect.x, rect.y + aWindow->FromDIP( 3 ), rect.width,
                                       rect.height - aWindow->FromDIP( 3 ) ),
                          radius );
        }
        else if( aTab.hovered )
        {
            aDc.SetBrush( wxBrush( Veil( palette.text, 22 ) ) );
            DrawGlass( aDc, wxRect( rect.x + 1, rect.y + aWindow->FromDIP( 4 ), rect.width - 2,
                                    rect.height - aWindow->FromDIP( 7 ) ),
                       radius );
        }

        wxString label = aTab.page ? aTab.page->GetLabel() : wxString();

        aDc.SetFont( aTab.active ? m_tab_label_font.Bold() : m_tab_label_font );
        aDc.SetTextForeground( aTab.active ? palette.accent : palette.textMuted );

        wxSize textSize = aDc.GetTextExtent( label );
        aDc.DrawText( label, rect.x + ( rect.width - textSize.x ) / 2,
                      rect.y + ( rect.height - textSize.y ) / 2 + 1 );
    }

    void DrawPageBackground( wxDC& aDc, wxWindow* aWindow, const wxRect& aRect ) override
    {
        const PALETTE& palette = Theme();

        aDc.SetPen( *wxTRANSPARENT_PEN );
        aDc.SetBrush( wxBrush( palette.window ) );
        aDc.DrawRectangle( aRect );

        aDc.SetPen( wxPen( palette.border ) );
        aDc.DrawLine( aRect.x, aRect.GetBottom(), aRect.GetRight() + 1, aRect.GetBottom() );
    }

    void DrawPanelBackground( wxDC& aDc, wxRibbonPanel* aPanel, const wxRect& aRect ) override
    {
        const PALETTE& palette = Theme();

        aDc.SetPen( *wxTRANSPARENT_PEN );
        aDc.SetBrush( wxBrush( palette.window ) );
        aDc.DrawRectangle( aRect );

        wxRect inner( aRect );
        RemovePanelPadding( &inner );

        // Group name under the buttons; no box, only a hairline towards the next group.
        wxString label = aPanel->GetLabel();

        aDc.SetFont( m_panel_label_font );
        aDc.SetTextForeground( palette.textMuted );

        wxSize textSize = aDc.GetTextExtent( label.IsEmpty() ? wxString( wxS( "Ag" ) ) : label );

        if( !label.IsEmpty() && textSize.x <= inner.width )
        {
            aDc.DrawText( label, inner.x + ( inner.width - textSize.x ) / 2,
                          inner.GetBottom() - textSize.y );
        }

        aDc.SetPen( wxPen( palette.border ) );
        aDc.DrawLine( inner.GetRight(), inner.y + aPanel->FromDIP( 4 ), inner.GetRight(),
                      inner.GetBottom() - aPanel->FromDIP( 3 ) );
    }

    void DrawButtonBarBackground( wxDC& aDc, wxWindow* aWindow, const wxRect& aRect ) override
    {
        aDc.SetPen( *wxTRANSPARENT_PEN );
        aDc.SetBrush( wxBrush( Theme().window ) );
        aDc.DrawRectangle( aRect );
    }

    void DrawButtonBarButton( wxDC& aDc, wxWindow* aWindow, const wxRect& aRect,
                              wxRibbonButtonKind aKind, long aState, const wxString& aLabel,
                              const wxBitmap& aBitmapLarge, const wxBitmap& aBitmapSmall ) override
    {
        const PALETTE& palette = Theme();
        const bool     disabled = ( aState & wxRIBBON_BUTTONBAR_BUTTON_DISABLED ) != 0;
        const bool     toggled = ( aState & wxRIBBON_BUTTONBAR_BUTTON_TOGGLED ) != 0;
        const bool     pressed = ( aState & wxRIBBON_BUTTONBAR_BUTTON_ACTIVE_MASK ) != 0;
        const bool     hovered = ( aState & wxRIBBON_BUTTONBAR_BUTTON_HOVER_MASK ) != 0;

        if( !disabled && ( toggled || pressed || hovered ) )
        {
            wxRect highlight( aRect );
            highlight.Deflate( 1 );

            // Glass highlights: a veil of the text colour under the pointer, of the accent
            // colour while pressed or switched on.
            if( toggled || pressed )
                aDc.SetBrush( wxBrush( Veil( palette.accent, pressed ? 70 : 48 ) ) );
            else
                aDc.SetBrush( wxBrush( Veil( palette.text, 22 ) ) );

            aDc.SetPen( toggled ? wxPen( palette.accent ) : *wxTRANSPARENT_PEN );
            DrawGlass( aDc, highlight, aWindow->FromDIP( CORNER_RADIUS_DIP ) );
        }

        aDc.SetFont( m_button_bar_label_font );
        aDc.SetTextForeground( disabled ? m_button_bar_label_disabled_colour
                                        : m_button_bar_label_colour );

        // A toggle button looks like a normal one (no drop-down arrow); its state is
        // shown by the highlight drawn above.
        wxRibbonButtonKind drawnKind = aKind == wxRIBBON_BUTTON_TOGGLE ? wxRIBBON_BUTTON_NORMAL
                                                                       : aKind;

        DrawButtonBarButtonForeground( aDc, aRect, drawnKind, aState, aLabel, aBitmapLarge,
                                       aBitmapSmall );
    }
};
} // namespace


const PALETTE& KISTUDIO::Theme()
{
    static const PALETTE palette =
            []()
            {
                wxString choice;
                bool     dark = KIPLATFORM::UI::IsDarkTheme();

                if( wxGetEnv( wxS( "KISTUDIO_THEME" ), &choice ) )
                {
                    if( choice.IsSameAs( wxS( "dark" ), false ) )
                        dark = true;
                    else if( choice.IsSameAs( wxS( "light" ), false ) )
                        dark = false;
                }

                return dark ? darkPalette() : lightPalette();
            }();

    return palette;
}


wxColour KISTUDIO::Veil( const wxColour& aColour, int aOpacity )
{
    return wxColour( aColour.Red(), aColour.Green(), aColour.Blue(),
                     (unsigned char) std::max( 0, std::min( 255, aOpacity ) ) );
}


#if defined( __WXMSW__ )
namespace
{
/// Draws one shape on a DC through a graphics context, which knows transparency.
template <typename SHAPE>
bool drawThroughContext( wxDC& aDc, SHAPE aShape )
{
    wxGraphicsContext* context = wxGraphicsContext::CreateFromUnknownDC( aDc );

    if( !context )
        return false;

    context->SetPen( aDc.GetPen() );
    context->SetBrush( aDc.GetBrush() );
    context->EnableOffset( true );
    aShape( context );
    delete context;
    return true;
}
} // namespace
#endif


void KISTUDIO::DrawGlass( wxDC& aDc, const wxRect& aRect, double aRadius )
{
#if defined( __WXMSW__ )
    if( drawThroughContext( aDc,
                            [&]( wxGraphicsContext* aContext )
                            {
                                if( aRadius > 0 )
                                {
                                    aContext->DrawRoundedRectangle( aRect.x, aRect.y, aRect.width - 1,
                                                                    aRect.height - 1, aRadius );
                                }
                                else
                                {
                                    aContext->DrawRectangle( aRect.x, aRect.y, aRect.width - 1,
                                                             aRect.height - 1 );
                                }
                            } ) )
    {
        return;
    }
#endif

    if( aRadius > 0 )
        aDc.DrawRoundedRectangle( aRect, aRadius );
    else
        aDc.DrawRectangle( aRect );
}


void KISTUDIO::DrawGlassEllipse( wxDC& aDc, const wxRect& aRect )
{
#if defined( __WXMSW__ )
    if( drawThroughContext( aDc,
                            [&]( wxGraphicsContext* aContext )
                            {
                                aContext->DrawEllipse( aRect.x, aRect.y, aRect.width - 1,
                                                       aRect.height - 1 );
                            } ) )
    {
        return;
    }
#endif

    aDc.DrawEllipse( aRect );
}


wxRibbonArtProvider* KISTUDIO::NewRibbonArt()
{
    return new FLAT_RIBBON_ART();
}


void KISTUDIO::DrawTabShape( wxDC& aDc, const wxRect& aRect, int aRadius )
{
    // A rounded rectangle that continues below the tab, cut off at the tab's bottom edge.
    wxDCClipper clip( aDc, aRect );
    aDc.DrawRoundedRectangle( aRect.x, aRect.y, aRect.width, aRect.height + aRadius + 1,
                              aRadius );
}


namespace
{
/// Pane captions as rounded bars in the shell's palette.
class ROUNDED_DOCK_ART : public wxAuiDefaultDockArt
{
public:
    void DrawCaption( wxDC& aDc, wxWindow* aWindow, const wxString& aText, const wxRect& aRect,
                      wxAuiPaneInfo& aPane ) override
    {
        const PALETTE& palette = Theme();

        aDc.SetPen( *wxTRANSPARENT_PEN );
        aDc.SetBrush( wxBrush( palette.surface ) );
        aDc.DrawRectangle( aRect );

        wxRect bar( aRect );
        bar.Deflate( aWindow->FromDIP( 2 ), aWindow->FromDIP( 2 ) );

        aDc.SetBrush( wxBrush( palette.window ) );
        aDc.DrawRoundedRectangle( bar, aWindow->FromDIP( CORNER_RADIUS_DIP ) );

        aDc.SetFont( m_captionFont );
        aDc.SetTextForeground( palette.text );

        // Leave room for the pane's buttons on the right.
        int buttons = ( aPane.HasCloseButton() ? 1 : 0 ) + ( aPane.HasMaximizeButton() ? 1 : 0 )
                      + ( aPane.HasPinButton() ? 1 : 0 );
        int textWidth = bar.width - aWindow->FromDIP( 16 ) - buttons * m_buttonSize;

        wxString text = wxControl::Ellipsize( aText, aDc, wxELLIPSIZE_END,
                                              std::max( 0, textWidth ) );
        wxSize   textSize = aDc.GetTextExtent( text );

        aDc.DrawText( text, bar.x + aWindow->FromDIP( 8 ),
                      bar.y + ( bar.height - textSize.y ) / 2 );
    }

    void DrawSash( wxDC& aDc, wxWindow* aWindow, int aOrientation, const wxRect& aRect ) override
    {
        const PALETTE& palette = Theme();

        aDc.SetPen( *wxTRANSPARENT_PEN );
        aDc.SetBrush( wxBrush( palette.surface ) );
        aDc.DrawRectangle( aRect );

        // A short grip in the middle marks the border as one that can be dragged.
        const int length = aWindow->FromDIP( 36 );
        const int thickness = aWindow->FromDIP( 2 );
        wxRect    grip;

        if( aRect.width < aRect.height )
        {
            grip = wxRect( aRect.x + ( aRect.width - thickness ) / 2,
                           aRect.y + ( aRect.height - length ) / 2, thickness, length );
        }
        else
        {
            grip = wxRect( aRect.x + ( aRect.width - length ) / 2,
                           aRect.y + ( aRect.height - thickness ) / 2, length, thickness );
        }

        if( grip.width > 0 && grip.height > 0 && aRect.Contains( grip ) )
        {
            aDc.SetBrush( wxBrush( palette.textFaint ) );
            aDc.DrawRoundedRectangle( grip, thickness / 2.0 );
        }
    }
};
} // namespace


void KISTUDIO::ApplyDockTheme( wxAuiManager& aAuiManager )
{
    wxWindow* window = aAuiManager.GetManagedWindow();

    if( !window )
        return;

    aAuiManager.SetArtProvider( new ROUNDED_DOCK_ART() );

#if !defined( _WIN32 )
    // The panels follow a border while it is dragged.  KiCad turns this on for the PCB
    // editor only (and not on Windows, which redraws too slowly for it); the other
    // editors would show a line and resize when the button is released.
    aAuiManager.SetFlags( aAuiManager.GetFlags() | wxAUI_MGR_LIVE_RESIZE );
#endif

    wxAuiDockArt*  art = aAuiManager.GetArtProvider();
    const PALETTE& palette = Theme();

    art->SetMetric( wxAUI_DOCKART_GRADIENT_TYPE, wxAUI_GRADIENT_NONE );
    art->SetColour( wxAUI_DOCKART_INACTIVE_CAPTION_COLOUR, palette.window );
    art->SetColour( wxAUI_DOCKART_INACTIVE_CAPTION_GRADIENT_COLOUR, palette.window );
    art->SetColour( wxAUI_DOCKART_ACTIVE_CAPTION_COLOUR, palette.window );
    art->SetColour( wxAUI_DOCKART_ACTIVE_CAPTION_GRADIENT_COLOUR, palette.window );
    art->SetColour( wxAUI_DOCKART_INACTIVE_CAPTION_TEXT_COLOUR, palette.text );
    art->SetColour( wxAUI_DOCKART_ACTIVE_CAPTION_TEXT_COLOUR, palette.text );
    art->SetColour( wxAUI_DOCKART_BORDER_COLOUR, palette.border );
    art->SetColour( wxAUI_DOCKART_SASH_COLOUR, palette.surface );
    art->SetColour( wxAUI_DOCKART_BACKGROUND_COLOUR, palette.surface );

    wxFont captionFont = art->GetFont( wxAUI_DOCKART_CAPTION_FONT );
    captionFont.SetWeight( wxFONTWEIGHT_SEMIBOLD );
    art->SetFont( wxAUI_DOCKART_CAPTION_FONT, captionFont );
    art->SetMetric( wxAUI_DOCKART_CAPTION_SIZE, window->FromDIP( 28 ) );
    // Wide enough to find with the pointer, which turns into the resize arrow over it.
    art->SetMetric( wxAUI_DOCKART_SASH_SIZE, window->FromDIP( 7 ) );
    art->SetMetric( wxAUI_DOCKART_PANE_BORDER_SIZE, 0 );
}
