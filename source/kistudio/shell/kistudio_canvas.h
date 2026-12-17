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

#ifndef KISTUDIO_CANVAS_H
#define KISTUDIO_CANVAS_H

class EDA_DRAW_PANEL_GAL;
class wxWindow;

namespace KISTUDIO
{
/**
 * Keep a drawing canvas still while its size is being changed.
 *
 * KiCad answers every change of a canvas' size at once: the frame buffers are allocated
 * again, the whole view is drawn again, and the view keeps its centre, so the drawing
 * moves by half of the change.  While a panel border or the window is dragged that
 * happens for every step of the mouse; the drawing swims and arrives late, and the panel
 * being dragged waits for it.
 *
 * With this the drawing is left alone for as long as the size keeps changing: its window
 * stays as it is and where it is on the screen, the panels slide over it or uncover the
 * canvas' background beside it.  When the size has settled the canvas is resized once,
 * with the view moved so that the drawing is where it was on the screen.  A single change
 * of size (maximising, showing a panel) is applied at once, in the same way.
 */
void SteadyCanvas( EDA_DRAW_PANEL_GAL* aCanvas );

/**
 * The same for a canvas that is drawn by its own window, such as the 3D view: it is not
 * drawn again while its size keeps changing, and once when the size has settled.
 */
void SteadyPainting( wxWindow* aCanvas );

} // namespace KISTUDIO

#endif // KISTUDIO_CANVAS_H
