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

#ifndef KISTUDIO_INPUT_H
#define KISTUDIO_INPUT_H

namespace KISTUDIO
{
/**
 * Keep the mouse wheel from changing values it only passes over.
 *
 * Drop-down lists, spin fields and sliders change their value when the wheel is turned
 * over them, so scrolling a panel or a dialog changes whatever setting happens to come
 * under the pointer.  With the guard the wheel is not given to such a control; it goes to
 * the nearest window around it that scrolls instead.  An open drop-down list still
 * scrolls, and the keyboard and clicks work as before.
 *
 * Installed once for the whole program, whichever of its modules asks first.
 * KISTUDIO_WHEEL_GUARD=0 leaves the wheel as KiCad has it.
 */
void InstallWheelGuard();

} // namespace KISTUDIO

#endif // KISTUDIO_INPUT_H
