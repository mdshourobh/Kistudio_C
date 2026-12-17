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

#ifndef KISTUDIO_SHELL_SCH_H
#define KISTUDIO_SHELL_SCH_H

class SCH_EDIT_FRAME;

namespace KISTUDIO
{

/**
 * Let the schematic editor answer requests to show a particular sheet.
 *
 * The Projects pane lists the schematic files of the project.  Opening one of them stores
 * its path as a request (see PENDING_SHEET_VARIABLE); this finds the sheet of the open
 * hierarchy that is kept in that file and switches the editor to it with KiCad's own
 * "change sheet" action, exactly as a double click in the Schematic Hierarchy panel does.
 */
void AttachSheetNavigator( SCH_EDIT_FRAME* aFrame );

} // namespace KISTUDIO

#endif // KISTUDIO_SHELL_SCH_H
