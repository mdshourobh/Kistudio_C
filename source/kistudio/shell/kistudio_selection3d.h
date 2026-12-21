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

#ifndef KISTUDIO_SELECTION3D_H
#define KISTUDIO_SELECTION3D_H

#include <cstddef>

class BOARD;
class BOARD_ADAPTER;
class CAMERA;

namespace KISTUDIO
{

/**
 * Draw over the 3D board the copper of what is selected in the PCB editor (tracks, arcs,
 * vias, pads, zones, copper shapes) and of the nets highlighted there, in the colour of the
 * board's copper, a little brighter: solid where it can be seen, and faintly through the parts and the
 * board, so that a net can be followed under the components as it is in the PCB editor.
 *
 * KiCad's 3D view shows a selected footprint by tinting its model, and nothing else of the
 * selection.  Called by the OpenGL renderer once the board and the models are drawn; the
 * shapes are worked out again only when the selection or the board changes.
 */
void DrawSelection3D( const BOARD_ADAPTER& aAdapter, const CAMERA& aCamera );

/**
 * A number that changes when what DrawSelection3D draws changes: the selection, the
 * highlighted nets, or the board.  0 when nothing is selected or highlighted.
 */
size_t Selection3DSignature( const BOARD* aBoard );

} // namespace KISTUDIO

#endif // KISTUDIO_SELECTION3D_H
