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


#ifndef KISTUDIO_DIALOG_DOCK_H
#define KISTUDIO_DIALOG_DOCK_H

class EDA_BASE_FRAME;
class wxAuiManager;

namespace KISTUDIO
{
/**
 * Show an editor's property dialogs docked in the editor instead of as pop-up windows.
 *
 * KiCad edits an item in a dialog of its own ("Symbol Properties", "Label Properties",
 * ...).  With the dock such a dialog opens as a panel of the editor, in the column of
 * side panels on the right, under the Inspector: the panel appears with the dialog, the
 * column is made as wide as the dialog needs, and both go back when the dialog is closed.
 * The dialog is KiCad's own, unchanged, and the editor waits for it as before.  So that
 * this does not hold the user up, a click elsewhere in the editor, or the window's close
 * button, finishes the dialog first: with OK when the user has clicked or typed in the
 * dialog (nothing entered is lost), with Cancel when it was only looked at.  The click
 * is then made again, so it selects what it was made on.
 *
 * Which dialogs: those opened from the editor frame itself whose class is a properties
 * dialog (DIALOG_..._PROPERTIES, DIALOG_..._PROPS), so the rule does not depend on the
 * language.  A dialog is left a pop-up window when the editor is too small to give it
 * its minimum size, and when the dock already holds one.
 *
 * Needs windows hosted in windows (kistudio_embed.h); does nothing elsewhere, and with
 * KISTUDIO_DOCK_DIALOGS=0.
 *
 * @param aLayer    the AUI layer of the column the dock joins, on the right side
 * @param aPosition its place in that column, counted from the top
 */
void AttachDialogDock( EDA_BASE_FRAME* aFrame, wxAuiManager& aAuiManager, int aLayer,
                       int aPosition );

} // namespace KISTUDIO

#endif // KISTUDIO_DIALOG_DOCK_H
