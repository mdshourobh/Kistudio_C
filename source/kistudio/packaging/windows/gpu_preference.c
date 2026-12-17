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

/*
 * The graphics processor KiStudio is drawn with on a PC that has two: a laptop with the
 * processor's own graphics and an NVIDIA or AMD one.  Windows starts programs on the
 * one that uses less power unless the program asks otherwise; the drivers of both makers
 * look for these two values in the program (not in its libraries).  On a PC with one
 * graphics processor they change nothing.  The choice can still be made per program in
 * Windows' Settings > System > Display > Graphics.
 */

#include <windows.h>

__declspec( dllexport ) DWORD NvOptimusEnablement = 0x00000001;
__declspec( dllexport ) int   AmdPowerXpressRequestHighPerformance = 1;
