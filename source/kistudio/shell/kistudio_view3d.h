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

#ifndef KISTUDIO_VIEW3D_H
#define KISTUDIO_VIEW3D_H

class wxWindow;

namespace KISTUDIO
{
/**
 * Make the mouse wheel of a 3D canvas zoom about the pointer, as it does in the schematic
 * and PCB editors: what is under the pointer stays under it.
 *
 * KiCad's 3D view zooms about the middle of the canvas.  The zoom itself is left to
 * KiCad (its limits, the wheel's direction and modifiers); afterwards the view is panned
 * so that the point of the board that was under the pointer is there again.  This follows
 * KiCad's "Center and warp cursor on zoom" preference: with it switched on, the view is
 * left as KiCad zooms it.
 *
 * Does nothing for a window that is not one of KiCad's 3D canvases.
 */
void ZoomAboutPointer( wxWindow* a3DCanvas );

} // namespace KISTUDIO

#endif // KISTUDIO_VIEW3D_H
