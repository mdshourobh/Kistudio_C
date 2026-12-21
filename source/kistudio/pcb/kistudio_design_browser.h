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

#ifndef KISTUDIO_DESIGN_BROWSER_H
#define KISTUDIO_DESIGN_BROWSER_H

#include <set>
#include <vector>

#include <board.h>
#include <kiid.h>

#include <wx/panel.h>
#include <wx/timer.h>
#include <wx/treectrl.h>

class PCB_EDIT_FRAME;
class TOOL_ACTION;
class wxChoice;
class wxSearchCtrl;
class wxSlider;
class wxStaticText;

namespace KISTUDIO
{

/// The name of the Design panel's AUI pane in the PCB editor.
inline const wxChar* const DESIGN_PANE_NAME = wxS( "KiStudioDesign" );

/**
 * The Design panel of the PCB editor: everything on the board that can be edited, sorted
 * into groups a designer thinks in.
 *
 * - Components: by schematic sheet, as a bill of materials (value and footprint, with the
 *   quantity) or by reference prefix;
 * - Footprint text: the references and the values of the footprints, by sheet;
 * - Nets, by net class; Tracks by layer and width; Vias by size;
 * - Zones, Text, Graphics (by layer and kind) and Other items (dimensions, tables, images,
 *   groups ...).
 *
 * Choosing entries (several with Ctrl or Shift, a group stands for everything in it)
 * selects those items on the board, so that KiCad's own Inspector edits them all at once.
 * A double-click zooms to them; the context menu also selects the references, values or
 * pads of components and nets, and opens KiCad's bulk-edit dialogs.
 *
 * The panel follows the board: it is rebuilt shortly after a change, keeping what was
 * expanded, chosen and scrolled to.  Items are kept by their KIID, never by pointer.
 */
class DESIGN_BROWSER : public wxPanel, public BOARD_LISTENER
{
public:
    explicit DESIGN_BROWSER( PCB_EDIT_FRAME* aFrame );
    ~DESIGN_BROWSER() override;

    /// Build the tree again from the board, now.
    void Rebuild();

    // BOARD_LISTENER: any change marks the tree as out of date; it is rebuilt from a timer.
    void OnBoardItemAdded( BOARD&, BOARD_ITEM* ) override { m_dirty = true; }
    void OnBoardItemsAdded( BOARD&, std::vector<BOARD_ITEM*>& ) override { m_dirty = true; }
    void OnBoardItemRemoved( BOARD&, BOARD_ITEM* ) override { m_dirty = true; }
    void OnBoardItemsRemoved( BOARD&, std::vector<BOARD_ITEM*>& ) override { m_dirty = true; }
    void OnBoardNetSettingsChanged( BOARD& ) override { m_dirty = true; }
    void OnBoardItemChanged( BOARD&, BOARD_ITEM* ) override { m_dirty = true; }
    void OnBoardItemsChanged( BOARD&, std::vector<BOARD_ITEM*>& ) override { m_dirty = true; }
    void OnBoardCompositeUpdate( BOARD&, std::vector<BOARD_ITEM*>&, std::vector<BOARD_ITEM*>&,
                                 std::vector<BOARD_ITEM*>& ) override
    {
        m_dirty = true;
    }

    /// What one entry of the tree stands for.  A group holds everything below it.
    struct ITEM_SET
    {
        std::vector<KIID> items;       ///< what choosing the entry selects
        std::vector<KIID> references;  ///< the reference texts of its footprints
        std::vector<KIID> values;      ///< the value texts of its footprints
        std::vector<KIID> pads;        ///< the pads of its footprints or of its nets
    };

private:
    void onPoll( wxTimerEvent& aEvent );
    void onTreeSelection( wxTreeEvent& aEvent );
    void onTreeActivated( wxTreeEvent& aEvent );
    void onTreeMenu( wxTreeEvent& aEvent );
    void onFilter( wxCommandEvent& aEvent );
    void onView( wxCommandEvent& aEvent );

    /// What the chosen entries of the tree stand for, merged.
    ITEM_SET chosen() const;

    /// Make these items the editor's selection (an empty list clears it).
    void selectOnBoard( const std::vector<KIID>& aIds );

    void runAction( const TOOL_ACTION& aAction );

    /// Dim everything on the board that is not selected (true), or stop doing so.
    void setFocus( bool aFocus );

    /// A number for the editor's selection as it is now.
    size_t selectionSignature() const;

    /// How much the rest is dimmed, from the slider: KiCad's highlight factor.
    void onContrast( wxCommandEvent& aEvent );

    /// Watch the board the frame has now; a new board replaces the one watched before.
    void followBoard();

    PCB_EDIT_FRAME* m_frame;
    BOARD*          m_watchedBoard;
    wxChoice*       m_view;
    wxSearchCtrl*   m_filter;
    wxTreeCtrl*     m_tree;
    wxSlider*       m_contrast;       ///< how much the rest is dimmed, in percent
    wxStaticText*   m_contrastValue;
    bool            m_focused;        ///< the rest of the board is dimmed for this panel
    size_t          m_focusSelection; ///< the selection it was dimmed for
    wxTimer         m_pollTimer;
    bool            m_dirty;
    bool            m_updating;
    std::set<wxString> m_expanded;  ///< keys of entries the user has open
};

} // namespace KISTUDIO

#endif // KISTUDIO_DESIGN_BROWSER_H
