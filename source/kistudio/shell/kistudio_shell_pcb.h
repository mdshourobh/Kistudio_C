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

#ifndef KISTUDIO_SHELL_PCB_H
#define KISTUDIO_SHELL_PCB_H

class PCB_EDIT_FRAME;
class wxAuiManager;

namespace KISTUDIO
{

/**
 * Add the KiStudio shell (ribbon and docked 3D view) to a fully built PCB editor frame.
 *
 * Called once from the PCB_EDIT_FRAME constructor after its own AUI layout is finished.
 * Setting the environment variable KISTUDIO_UI=0 leaves the stock interface untouched.
 */
void AttachPcbEditor( PCB_EDIT_FRAME* aFrame, wxAuiManager& aAuiManager );

} // namespace KISTUDIO

#endif // KISTUDIO_SHELL_PCB_H
