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

#include "shell/kistudio_canvas.h"

#include "shell/kistudio_embed.h"
#include "shell/kistudio_theme.h"

#include <algorithm>

#include <class_draw_panel_gal.h>
#include <gal/graphics_abstraction_layer.h>
#include <math/vector2d.h>
#include <view/view.h>

#include <wx/brush.h>
#include <wx/dc.h>
#include <wx/dcclient.h>
#include <wx/pen.h>
#include <wx/longlong.h>
#include <wx/timer.h>
#include <wx/utils.h>
#include <wx/window.h>

using namespace KISTUDIO;

namespace
{
// Changes of size that follow each other more closely than this belong to one resizing.
const int BURST_MS = 200;

// The size has settled when it has not changed for this long.
const int SETTLE_MS = 120;


/// Position of a window in its top-level window.
wxPoint positionInFrame( const wxWindow* aWindow )
{
    wxPoint position;

    for( const wxWindow* window = aWindow; window && !window->IsTopLevel();
         window = window->GetParent() )
    {
        position += window->GetPosition();
    }

    return position;
}


/**
 * Tells one change of size from a run of them.  It is an invisible child of the frame,
 * so it lives as long as the frame; the canvas it looks after tells it when it goes.
 */
class RESIZE_WATCH : public wxWindow
{
public:
    explicit RESIZE_WATCH( wxWindow* aCanvas ) :
            wxWindow( wxGetTopLevelParent( aCanvas ), wxID_ANY, wxDefaultPosition, wxSize( 0, 0 ) ),
            m_window( aCanvas ),
            m_held( false ),
            m_lastChange( 0 )
    {
        Hide();

        m_settle.SetOwner( this );
        Bind( wxEVT_TIMER, &RESIZE_WATCH::onSettle, this, m_settle.GetId() );

        m_window->Bind( wxEVT_SIZE, &RESIZE_WATCH::onSize, this );
        m_window->Bind( wxEVT_IDLE, &RESIZE_WATCH::onIdle, this );
        m_window->Bind( wxEVT_DESTROY, &RESIZE_WATCH::onWindowDestroy, this );
    }

    ~RESIZE_WATCH() override { m_settle.Stop(); }

protected:
    /// True when the canvas is in a state in which it can be looked after.
    virtual bool ready() const { return m_window->IsShownOnScreen(); }

    /// The size keeps changing: leave the canvas as it is.
    virtual void hold() = 0;

    /// The size has changed once, or has settled: bring the canvas up to date.
    virtual void apply() = 0;

    /// Nothing is going on; called whenever the program has caught up with its events.
    virtual void rest() {}

    /// The desktop asks for the canvas while it is left alone.
    virtual void paintHeld( wxDC& aDc ) {}

    wxWindow* m_window;
    bool      m_held;

private:
    void onSize( wxSizeEvent& aEvent )
    {
        if( !m_window || !ready() )
        {
            // Before the canvas is on screen there is nothing to keep still.
            aEvent.Skip();
            return;
        }

        const wxLongLong now = wxGetLocalTimeMillis();

        // A mouse button that is down means a border is being dragged, from its first step.
        const bool running = ( now - m_lastChange ) < BURST_MS || wxGetMouseState().LeftIsDown();

        m_lastChange = now;

        if( running )
        {
            if( !m_held )
            {
                m_held = true;

                // Bound again each time, so that it is asked before KiCad's own handler,
                // which KiCad connects again whenever it restarts drawing.
                m_window->Unbind( wxEVT_PAINT, &RESIZE_WATCH::onPaint, this );
                m_window->Bind( wxEVT_PAINT, &RESIZE_WATCH::onPaint, this );
            }

            hold();
            m_settle.StartOnce( SETTLE_MS );
        }
        else
        {
            m_settle.Stop();
            m_held = false;
            apply();
        }
    }

    void onPaint( wxPaintEvent& aEvent )
    {
        if( !m_held )
        {
            aEvent.Skip();
            return;
        }

        // Only a request from the desktop comes with something to paint on; KiCad also
        // passes the requests of the drawing's own window on to the canvas.
        if( aEvent.GetEventObject() == m_window )
        {
            wxPaintDC dc( m_window );
            paintHeld( dc );
        }
    }

    void onIdle( wxIdleEvent& aEvent )
    {
        if( m_window && !m_held )
            rest();

        aEvent.Skip();
    }

    void onSettle( wxTimerEvent& aEvent )
    {
        if( !m_window || !m_held )
            return;

        m_held = false;
        apply();
    }

    void onWindowDestroy( wxWindowDestroyEvent& aEvent )
    {
        // Destruction is announced up the window tree; only the canvas itself matters.
        if( aEvent.GetEventObject() == m_window )
        {
            m_settle.Stop();
            m_window = nullptr;
        }

        aEvent.Skip();
    }

    wxTimer    m_settle;
    wxLongLong m_lastChange;
};


class STEADY_CANVAS : public RESIZE_WATCH
{
public:
    explicit STEADY_CANVAS( EDA_DRAW_PANEL_GAL* aCanvas ) :
            RESIZE_WATCH( aCanvas ),
            m_canvas( aCanvas ),
            m_position( positionInFrame( aCanvas ) )
    {
    }

protected:
    bool ready() const override
    {
        return RESIZE_WATCH::ready() && m_canvas->GetGAL() && m_canvas->GetView()
               && m_canvas->GetGAL()->IsInitialized();
    }

    void hold() override
    {
        // The drawing is a window of its own inside the canvas.  It keeps its size, and is
        // moved against the canvas so that it stays where it is on the screen; what the
        // canvas shows beside it is the drawing's own background colour.
        wxWindow* drawing = drawingWindow();

        if( !drawing )
            return;

        // Where a panel slides over the drawing and back, the display keeps the drawing.
        EMBED::KeepContents( drawing );
        EMBED::SetBackdrop( drawing, background() );

        drawing->Move( m_position - positionInFrame( m_canvas ) );
    }

    void paintHeld( wxDC& aDc ) override
    {
        // What the canvas has beside the drawing: the drawing's own background.
        aDc.SetBackground( wxBrush( background() ) );
        aDc.Clear();
    }

    void apply() override
    {
        KIGFX::GAL*  gal = m_canvas->GetGAL();
        KIGFX::VIEW* view = m_canvas->GetView();

        const wxPoint  position = positionInFrame( m_canvas );
        const VECTOR2D oldSize = gal->GetScreenPixelSize();
        const VECTOR2D oldCentre = view->GetCenter();

        if( wxWindow* drawing = drawingWindow() )
            drawing->Move( 0, 0 );

        m_canvas->ResizeGal();

        // The drawing's window has its new size before anything is drawn in it.
        EMBED::ApplyGeometry( drawingWindow() );

        const VECTOR2D newSize = gal->GetScreenPixelSize();

        // What was at a place on the screen is there again: the centre of the canvas has
        // moved by the canvas' own move plus half of its change in size.
        const VECTOR2D shift( position.x - m_position.x + ( newSize.x - oldSize.x ) / 2.0,
                              position.y - m_position.y + ( newSize.y - oldSize.y ) / 2.0 );

        if( shift.x != 0.0 || shift.y != 0.0 )
            view->SetCenter( oldCentre + view->ToWorld( shift, false ) );

        m_position = position;
        m_canvas->Refresh();
    }

    void rest() override
    {
        // Layouts made before the canvas was looked after, and moves without a change of
        // size, are picked up here, so that a resizing always starts from the right place.
        m_position = positionInFrame( m_canvas );
    }

private:
    wxColour background() const { return m_canvas->GetGAL()->GetClearColor().ToColour(); }

    /// The window the graphics layer draws in (it is one for both of KiCad's backends).
    wxWindow* drawingWindow() const { return dynamic_cast<wxWindow*>( m_canvas->GetGAL() ); }

    EDA_DRAW_PANEL_GAL* m_canvas;

    /// Where the canvas was in its frame when its drawing was last brought up to date.
    wxPoint m_position;
};


class STEADY_PAINTING : public RESIZE_WATCH
{
public:
    explicit STEADY_PAINTING( wxWindow* aCanvas ) :
            RESIZE_WATCH( aCanvas ),
            m_kept( aCanvas->GetSize() )
    {
    }

protected:
    void hold() override
    {
        // The picture that is there stays where it is in the canvas, as far as the canvas
        // has reached all the while; the display drops what a window loses when it shrinks.
        const wxSize size = m_window->GetSize();

        if( !m_sampled )
        {
            // What is uncovered beside the picture gets the colour the picture has near
            // its edge, which is its background unless the view is close up.
            m_edge = Theme().surface;
            EMBED::SampleColour( m_window, wxPoint( 2, std::min( size.y, m_kept.y ) / 3 ), m_edge );
            m_sampled = true;
        }

        m_kept.x = std::min( m_kept.x, size.x );
        m_kept.y = std::min( m_kept.y, size.y );
    }

    void paintHeld( wxDC& aDc ) override
    {
        const wxSize size = m_window->GetSize();

        aDc.SetPen( *wxTRANSPARENT_PEN );
        aDc.SetBrush( wxBrush( m_edge ) );

        if( size.x > m_kept.x )
            aDc.DrawRectangle( m_kept.x, 0, size.x - m_kept.x, size.y );

        if( size.y > m_kept.y )
            aDc.DrawRectangle( 0, m_kept.y, size.x, size.y - m_kept.y );
    }

    void rest() override { m_kept = m_window->GetSize(); }

    void apply() override
    {
        // The canvas' own handler is not asked for the changes in between, so tell it now.
        wxSizeEvent event( m_window->GetSize(), m_window->GetId() );
        event.SetEventObject( m_window );
        m_passing = true;
        m_window->HandleWindowEvent( event );
        m_passing = false;

        m_window->Refresh();
        m_sampled = false;
        m_kept = m_window->GetSize();
    }

    bool ready() const override { return !m_passing && RESIZE_WATCH::ready(); }

private:
    bool     m_passing = false;
    bool     m_sampled = false;
    wxColour m_edge;

    /// The part of the canvas, from its top left corner, that still shows its picture.
    wxSize   m_kept;
};
} // namespace


void KISTUDIO::SteadyCanvas( EDA_DRAW_PANEL_GAL* aCanvas )
{
    if( aCanvas && EMBED::SteadiesDrawings() )
        new STEADY_CANVAS( aCanvas );
}


void KISTUDIO::SteadyPainting( wxWindow* aCanvas )
{
    if( aCanvas && EMBED::SteadiesDrawings() )
        new STEADY_PAINTING( aCanvas );
}
