/*
 * KiStudio shell for KiCad: updates from the project's releases on GitHub.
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

#ifndef KISTUDIO_UPDATE_H
#define KISTUDIO_UPDATE_H

#include <wx/string.h>

class wxWindow;

namespace KISTUDIO
{

/// The GitHub project whose releases are KiStudio's.
inline const char* const RELEASES_PROJECT = "mdshourobh/Kistudio_C";

/**
 * Look in the background, once the program is up, whether the latest release on GitHub is
 * newer than this KiStudio: at most once a day, unless switched off in the update dialog.
 * A newer release is announced in KiCad's notifications (the bell in the status bar), by
 * the Update button of the ribbon, and once per release by the update dialog.  Called for
 * the project manager, which lives as long as the program.
 */
void CheckForUpdatesLater( wxWindow* aParent );

/**
 * The update dialog: looks now, shows what the latest release is and its notes, and
 * downloads, checks and installs it (Windows; elsewhere its page is opened).
 */
void ShowUpdates( wxWindow* aParent );

/// The version of a newer release that has been found, or empty.  Shared by every editor of
/// the program (the editors are separate libraries).
wxString AvailableUpdate();

} // namespace KISTUDIO

#endif // KISTUDIO_UPDATE_H
