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

#include "shell/kistudio_view3d.h"

#include <cmath>

#include <gal/3d/camera.h>
#include <gal/hidpi_gl_3D_canvas.h>
#include <math/util.h>
#include <pgm_base.h>
#include <settings/common_settings.h>

#include <wx/event.h>
#include <wx/utils.h>
#include <wx/window.h>

namespace
{
/// A point is looked for on the board's plane no further away than this many times the
/// distance to what the view is centred on; beyond it the pointer is over empty space.
const float FARTHEST_ANCHOR = 4.0f;


/// Where a point of the scene is on the canvas, in pixels from its top left corner.
bool project( const CAMERA& aCamera, const SFVEC3F& aPoint, const wxSize& aSize, SFVEC2F& aAt )
{
    const glm::vec4 clip = aCamera.GetProjectionMatrix() * aCamera.GetViewMatrix()
                           * glm::vec4( aPoint, 1.0f );

    if( clip.w <= 0.0f )
        return false;

    aAt.x = ( clip.x / clip.w + 1.0f ) * 0.5f * aSize.x;
    aAt.y = ( 1.0f - clip.y / clip.w ) * 0.5f * aSize.y;

    return std::isfinite( aAt.x ) && std::isfinite( aAt.y );
}


/**
 * The point of the scene that is under a pixel of the canvas: where the line of sight meets
 * the plane of the board, or, where it does not meet it within reach, the point at the
 * depth the view is centred on.
 */
bool pointUnder( CAMERA& aCamera, const wxPoint& aPixel, const wxSize& aSize, SFVEC3F& aPoint )
{
    if( aPixel.x <= 0 || aPixel.y <= 0 || aPixel.x >= aSize.x || aPixel.y >= aSize.y )
        return false;

    SFVEC3F origin( 0.0f );
    SFVEC3F direction( 0.0f );
    SFVEC3F middleOrigin( 0.0f );
    SFVEC3F middleDirection( 0.0f );

    // The camera makes its lines of sight for the position it has for the mouse, and
    // leaves them as they are for a position outside the size it was last drawn at.
    aCamera.SetCurMousePosition( wxPoint( aSize.x / 2, aSize.y / 2 ) );
    aCamera.MakeRayAtCurrentMousePosition( middleOrigin, middleDirection );

    aCamera.SetCurMousePosition( aPixel );
    aCamera.MakeRayAtCurrentMousePosition( origin, direction );

    const float towards = glm::dot( direction, middleDirection );

    if( towards < 1e-6f )
        return false;

    // The distance along the line of sight to the depth of the centre of the view.
    float distance = glm::dot( aCamera.GetLookAtPos() - origin, middleDirection ) / towards;

    if( !std::isfinite( distance ) )
        return false;

    // The board lies in the plane z = 0.
    if( std::fabs( direction.z ) > 1e-6f )
    {
        const float toBoard = -origin.z / direction.z;

        if( toBoard > 0.0f && ( distance <= 0.0f || toBoard <= FARTHEST_ANCHOR * distance ) )
            distance = toBoard;
    }

    aPoint = origin + direction * distance;
    return true;
}


/**
 * The shell's presence in a 3D canvas.  It is an invisible child of the frame, so it lives
 * as long as the frame does.
 */
class POINTER_ZOOM : public wxWindow
{
public:
    explicit POINTER_ZOOM( HIDPI_GL_3D_CANVAS* aCanvas ) :
            wxWindow( wxGetTopLevelParent( aCanvas ), wxID_ANY, wxDefaultPosition, wxSize( 0, 0 ) ),
            m_canvas( aCanvas ),
            m_passing( false )
    {
        Hide();

        m_canvas->Bind( wxEVT_MOUSEWHEEL, &POINTER_ZOOM::onWheel, this );
        m_canvas->Bind( wxEVT_DESTROY, &POINTER_ZOOM::onCanvasDestroy, this );
    }

private:
    void onWheel( wxMouseEvent& aEvent )
    {
        COMMON_SETTINGS* settings = Pgm().GetCommonSettings();

        if( m_passing || !m_canvas || !settings || settings->m_Input.center_on_zoom )
        {
            aEvent.Skip();
            return;
        }

        CAMERA&       camera = m_canvas->m_camera;
        const wxSize  size = m_canvas->GetNativePixelSize();
        const wxPoint pointer = m_canvas->GetNativePosition( aEvent.GetPosition() );
        const float   zoomBefore = camera.GetZoom();

        SFVEC3F    anchor( 0.0f );
        SFVEC2F    anchorAt( 0.0f );
        const bool anchored = pointUnder( camera, pointer, size, anchor )
                              && project( camera, anchor, size, anchorAt )
                              && std::fabs( anchorAt.x - pointer.x ) < 2.0f
                              && std::fabs( anchorAt.y - pointer.y ) < 2.0f;

        // KiCad's own handling of the wheel: this handler is asked again and passes it on.
        m_passing = true;
        m_canvas->GetEventHandler()->ProcessEvent( aEvent );
        m_passing = false;
        aEvent.Skip( false );

        if( !m_canvas || !anchored || camera.GetZoom() == zoomBefore )
            return;

        // The camera pans as a drag does: what was at the last pointer position comes to
        // the new one.  That is exact at the depth the view is centred on; a point nearer
        // or further away moves more or less, so the first drag is measured and the
        // second one makes up the difference.
        SFVEC2F before( 0.0f );

        if( project( camera, anchor, size, before ) )
        {
            const wxPoint from( KiROUND( before.x ), KiROUND( before.y ) );

            if( from != pointer )
            {
                camera.SetCurMousePosition( from );
                camera.Pan( pointer );

                SFVEC2F after( 0.0f );

                if( project( camera, anchor, size, after ) )
                {
                    const bool  alongX = std::abs( pointer.x - from.x ) >= std::abs( pointer.y - from.y );
                    const float asked = alongX ? pointer.x - from.x : pointer.y - from.y;
                    const float moved = alongX ? after.x - before.x : after.y - before.y;
                    const float gain = moved / asked;

                    if( std::isfinite( gain ) && gain > 0.05f )
                    {
                        const wxPoint rest( KiROUND( ( pointer.x - after.x ) / gain ),
                                            KiROUND( ( pointer.y - after.y ) / gain ) );

                        if( rest != wxPoint( 0, 0 ) )
                        {
                            camera.SetCurMousePosition( pointer - rest );
                            camera.Pan( pointer );
                        }
                    }
                }
            }
        }

        camera.SetCurMousePosition( pointer );
    }

    void onCanvasDestroy( wxWindowDestroyEvent& aEvent )
    {
        if( aEvent.GetEventObject() == m_canvas )
            m_canvas = nullptr;

        aEvent.Skip();
    }

    HIDPI_GL_3D_CANVAS* m_canvas;
    bool                m_passing;
};
} // namespace


void KISTUDIO::ZoomAboutPointer( wxWindow* a3DCanvas )
{
    if( HIDPI_GL_3D_CANVAS* canvas = dynamic_cast<HIDPI_GL_3D_CANVAS*>( a3DCanvas ) )
        new POINTER_ZOOM( canvas );
}
