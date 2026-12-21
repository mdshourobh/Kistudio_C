/*
 * KiStudio shell for KiCad: what is selected in the PCB editor, shown in the 3D view.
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

#include <kicad_gl/kiglad.h> // Must be included first

#include "shell/kistudio_selection3d.h"

#include <3d_canvas/board_adapter.h>
#include <3d_viewer/eda_3d_viewer_settings.h>
#include <board.h>
#include <board_design_settings.h>
#include <footprint.h>
#include <gal/3d/camera.h>
#include <geometry/shape_poly_set.h>
#include <lset.h>
#include <pad.h>
#include <pcb_shape.h>
#include <pcb_track.h>
#include <zone.h>

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <functional>
#include <set>
#include <vector>

namespace
{

/// Opacity of the selection where the parts or the board are in front of it.
const float THROUGH_ALPHA = 0.30f;

/// Opacity of the selection where it can be seen.
const float SEEN_ALPHA = 0.85f;

/// How much brighter than the board's copper the selection is drawn (0 the same, 1 white).
const double COPPER_LIFT = 0.30;


/// The triangles of the selection on one copper layer, in 3D units.
struct LAYER_SHAPES
{
    std::vector<float> vertices; ///< x, y, z of each corner
};


struct SELECTION_CACHE
{
    const BOARD*              board = nullptr;
    size_t                    signature = 0;
    std::vector<LAYER_SHAPES> layers;
};


SELECTION_CACHE& cache()
{
    static SELECTION_CACHE theCache;
    return theCache;
}


/// Whether an item of the board is shown: selected, or on a highlighted net.
bool isShown( const BOARD_CONNECTED_ITEM* aItem, const std::set<int>* aNets )
{
    if( aItem->IsSelected() )
        return true;

    return aNets && aItem->GetNetCode() > 0 && aNets->count( aItem->GetNetCode() ) > 0;
}


/// Every copper item of the board that is shown.
void forEachShown( const BOARD* aBoard, const std::function<void( const BOARD_ITEM* )>& aFunction )
{
    const std::set<int>* nets = aBoard->IsHighLightNetON() ? &aBoard->GetHighLightNetCodes()
                                                            : nullptr;

    if( nets && nets->empty() )
        nets = nullptr;

    for( const PCB_TRACK* track : aBoard->Tracks() )
    {
        if( isShown( track, nets ) )
            aFunction( track );
    }

    for( const FOOTPRINT* footprint : aBoard->Footprints() )
    {
        for( const PAD* pad : footprint->Pads() )
        {
            if( isShown( pad, nets ) )
                aFunction( pad );
        }
    }

    for( const ZONE* zone : aBoard->Zones() )
    {
        if( zone->IsOnCopperLayer() && !zone->GetIsRuleArea() && isShown( zone, nets ) )
            aFunction( zone );
    }

    for( const BOARD_ITEM* drawing : aBoard->Drawings() )
    {
        if( drawing->Type() != PCB_SHAPE_T || !drawing->IsOnCopperLayer() )
            continue;

        if( isShown( static_cast<const PCB_SHAPE*>( drawing ), nets ) )
            aFunction( drawing );
    }
}


/// The outline of an item on one copper layer, added to aShapes.
void addOutline( const BOARD_ITEM* aItem, PCB_LAYER_ID aLayer, int aMaxError, SHAPE_POLY_SET& aShapes )
{
    switch( aItem->Type() )
    {
    case PCB_VIA_T:
        if( static_cast<const PCB_VIA*>( aItem )->FlashLayer( aLayer ) )
            aItem->TransformShapeToPolygon( aShapes, aLayer, 0, aMaxError, ERROR_INSIDE );

        break;

    case PCB_TRACE_T:
    case PCB_ARC_T:
        if( aItem->GetLayer() == aLayer )
            aItem->TransformShapeToPolygon( aShapes, aLayer, 0, aMaxError, ERROR_INSIDE );

        break;

    case PCB_PAD_T:
        if( aItem->IsOnLayer( aLayer ) && static_cast<const PAD*>( aItem )->FlashLayer( aLayer ) )
            aItem->TransformShapeToPolygon( aShapes, aLayer, 0, aMaxError, ERROR_INSIDE );

        break;

    case PCB_ZONE_T:
        if( aItem->IsOnLayer( aLayer ) )
        {
            std::shared_ptr<SHAPE_POLY_SET> fill =
                    static_cast<const ZONE*>( aItem )->GetFilledPolysList( aLayer );

            if( fill )
                aShapes.Append( *fill );
        }

        break;

    default:
        if( aItem->IsOnLayer( aLayer ) )
            aItem->TransformShapeToPolygon( aShapes, aLayer, 0, aMaxError, ERROR_INSIDE );

        break;
    }
}


/// The height the selection on a copper layer is drawn at: just outside the board on the
/// outer layers (over the solder mask and the silk screen), in the middle of the copper
/// on the inner ones.
float heightOf( const BOARD_ADAPTER& aAdapter, PCB_LAYER_ID aLayer )
{
    const float clearance = aAdapter.GetNonCopperLayerThickness() * 0.5f;

    if( aLayer == F_Cu )
    {
        float top = aAdapter.GetLayerTopZPos( F_Cu );

        for( PCB_LAYER_ID layer : { F_Mask, F_SilkS, F_Paste } )
            top = std::max( { top, aAdapter.GetLayerTopZPos( layer ), aAdapter.GetLayerBottomZPos( layer ) } );

        return top + clearance;
    }

    if( aLayer == B_Cu )
    {
        float bottom = aAdapter.GetLayerBottomZPos( B_Cu );

        for( PCB_LAYER_ID layer : { B_Mask, B_SilkS, B_Paste } )
            bottom = std::min( { bottom, aAdapter.GetLayerTopZPos( layer ), aAdapter.GetLayerBottomZPos( layer ) } );

        return bottom - clearance;
    }

    return ( aAdapter.GetLayerTopZPos( aLayer ) + aAdapter.GetLayerBottomZPos( aLayer ) ) / 2.0f;
}


/// Work out the triangles of the selection, layer by layer.
void build( const BOARD_ADAPTER& aAdapter, const BOARD* aBoard, SELECTION_CACHE& aCache )
{
    aCache.layers.clear();

    std::vector<const BOARD_ITEM*> items;
    forEachShown( aBoard, [&]( const BOARD_ITEM* aItem ) { items.push_back( aItem ); } );

    if( items.empty() )
        return;

    const int    maxError = aBoard->GetDesignSettings().m_MaxError;
    const double scale = aAdapter.BiuTo3dUnits();

    for( PCB_LAYER_ID layer : aBoard->GetEnabledLayers().CuStack() )
    {
        SHAPE_POLY_SET shapes;

        for( const BOARD_ITEM* item : items )
            addOutline( item, layer, maxError, shapes );

        if( shapes.OutlineCount() == 0 )
            continue;

        shapes.Simplify();
        shapes.CacheTriangulation();

        const float  z = heightOf( aAdapter, layer );
        LAYER_SHAPES result;

        for( unsigned int ii = 0; ii < shapes.TriangulatedPolyCount(); ++ii )
        {
            const SHAPE_POLY_SET::TRIANGULATED_POLYGON* polygon = shapes.TriangulatedPolygon( ii );

            for( size_t jj = 0; jj < polygon->GetTriangleCount(); ++jj )
            {
                VECTOR2I corners[3];
                polygon->GetTriangle( jj, corners[0], corners[1], corners[2] );

                for( const VECTOR2I& corner : corners )
                {
                    // The 3D view's axes: x as on the board, y upwards.
                    result.vertices.push_back( static_cast<float>( corner.x * scale ) );
                    result.vertices.push_back( static_cast<float>( -corner.y * scale ) );
                    result.vertices.push_back( z );
                }
            }
        }

        if( !result.vertices.empty() )
            aCache.layers.push_back( std::move( result ) );
    }
}


void drawTriangles( const SELECTION_CACHE& aCache )
{
    for( const LAYER_SHAPES& layer : aCache.layers )
    {
        glVertexPointer( 3, GL_FLOAT, 0, layer.vertices.data() );
        glDrawArrays( GL_TRIANGLES, 0, static_cast<GLsizei>( layer.vertices.size() / 3 ) );
    }
}

} // namespace


size_t KISTUDIO::Selection3DSignature( const BOARD* aBoard )
{
    if( !aBoard )
        return 0;

    size_t signature = 0;
    size_t count = 0;

    forEachShown( aBoard,
                  [&]( const BOARD_ITEM* aItem )
                  {
                      signature = signature * 1000003u ^ std::hash<const void*>()( aItem );
                      ++count;
                  } );

    if( count == 0 )
        return 0;

    // A moved, changed or refilled item changes the board's time stamp.
    signature = signature * 1000003u ^ static_cast<size_t>( aBoard->GetTimeStamp() );
    return signature == 0 ? 1 : signature;
}


void KISTUDIO::DrawSelection3D( const BOARD_ADAPTER& aAdapter, const CAMERA& aCamera )
{
    const BOARD* board = aAdapter.GetBoard();

    // Not in footprint previews: only the board view has a selection.
    if( !board || !aAdapter.m_IsBoardView )
        return;

    SELECTION_CACHE& shown = cache();
    const size_t     signature = Selection3DSignature( board );

    if( signature == 0 )
    {
        shown.board = board;
        shown.signature = 0;
        shown.layers.clear();
        return;
    }

    if( shown.board != board || shown.signature != signature )
    {
        shown.board = board;
        shown.signature = signature;
        build( aAdapter, board, shown );
    }

    if( shown.layers.empty() )
        return;

    // In the colour of the board's copper, which is what it is, a little brighter than the
    // copper around it so that it stands out from it.
    const SFVEC4F&       copper = aAdapter.m_CopperColor;
    const KIGFX::COLOR4D color( std::min( 1.0, copper.r + ( 1.0 - copper.r ) * COPPER_LIFT ),
                                std::min( 1.0, copper.g + ( 1.0 - copper.g ) * COPPER_LIFT ),
                                std::min( 1.0, copper.b + ( 1.0 - copper.b ) * COPPER_LIFT ), 1.0 );

    glPushAttrib( GL_ALL_ATTRIB_BITS );
    glPushClientAttrib( GL_CLIENT_VERTEX_ARRAY_BIT );

    glMatrixMode( GL_PROJECTION );
    glPushMatrix();
    glLoadMatrixf( glm::value_ptr( aCamera.GetProjectionMatrix() ) );
    glMatrixMode( GL_MODELVIEW );
    glPushMatrix();
    glLoadMatrixf( glm::value_ptr( aCamera.GetViewMatrix() ) );

    glDisable( GL_LIGHTING );
    glDisable( GL_TEXTURE_2D );
    glDisable( GL_CULL_FACE );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    glDepthMask( GL_FALSE );
    glEnableClientState( GL_VERTEX_ARRAY );

    // Through the parts and the board: faint.
    glDisable( GL_DEPTH_TEST );
    glColor4d( color.r, color.g, color.b, THROUGH_ALPHA );
    drawTriangles( shown );

    // Where it can be seen: nearly solid.
    glEnable( GL_DEPTH_TEST );
    glDepthFunc( GL_LEQUAL );
    glEnable( GL_POLYGON_OFFSET_FILL );
    glPolygonOffset( -1.0f, -8.0f );
    glColor4d( color.r, color.g, color.b, SEEN_ALPHA );
    drawTriangles( shown );

    glMatrixMode( GL_MODELVIEW );
    glPopMatrix();
    glMatrixMode( GL_PROJECTION );
    glPopMatrix();
    glMatrixMode( GL_MODELVIEW );

    glPopClientAttrib();
    glPopAttrib();
}
