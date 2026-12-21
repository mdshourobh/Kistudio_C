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

#ifndef KISTUDIO_RIBBON_H
#define KISTUDIO_RIBBON_H

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <memory>

#include <bitmaps.h>
#include <wx/ribbon/bar.h>
#include <wx/ribbon/buttonbar.h>
#include <wx/timer.h>

class EDA_BASE_FRAME;
struct PLUGIN_ACTION;
class TOOL_ACTION;
class wxMenu;
class wxMenuBar;
class wxMenuItem;

namespace KISTUDIO
{

/**
 * A named group of KiCad actions shown on the hand-arranged Home page.
 *
 * Actions are referred to by their registry name (for example
 * "pcbnew.InteractiveRouter.SingleTrack").  Names that do not exist in the
 * running KiCad version are skipped, so the list survives upstream renames.
 */
struct RIBBON_HOME_GROUP
{
    wxString                 label;
    std::vector<std::string> actionNames;

    /// Optional: the text of a button where KiCad's own name for the action is too long
    /// for one, or repeats what the page already says ("Export ..." on an export page).
    std::map<std::string, wxString> buttonLabels;
};


/**
 * A page of the ribbon arranged by hand out of KiCad actions, for a job whose commands
 * KiCad keeps in several menus: "Fabrication" gathers the checks, the manufacturing
 * outputs, the plots and the exports of a board.  The buttons run the same actions as
 * the menus; actions that do not exist in the running KiCad are skipped.
 */
struct RIBBON_PAGE
{
    wxString                       title;
    std::vector<RIBBON_HOME_GROUP> groups;

    /// Where the page goes among the pages made from the menu bar: before this many of
    /// the last ones.  2 puts it before Preferences and Help; 0 puts it last.
    int                            beforeLast = 0;
};


/**
 * A Home page button that belongs to the shell and not to a KiCad action.  It is a toggle
 * button when isChecked is given, an ordinary one otherwise.
 */
struct RIBBON_CUSTOM_BUTTON
{
    wxString              group;
    wxString              label;
    wxString              help;
    BITMAPS               icon;
    std::function<bool()> isChecked;
    std::function<void()> onClick;

    /// Optional: the registry name of an action of the Home page that the button follows,
    /// in that action's group ("kicad.Control.openProject").  Empty, or when the page does
    /// not have that action, the button is in a group of its own named \a group, at the
    /// start of the page.
    std::string           afterAction;

    /// Optional: the registry name of an action; the button then goes on the page made
    /// from the menu that holds that action ("common.SuiteControl.about": the Help page),
    /// in a group named \a group at the end of the page, instead of on the Home page.
    std::string           onPageWithAction;
};


/**
 * A small button at the right end of the ribbon's tab row, opposite the page tabs, for a
 * command that should be one click away whatever page is open.
 */
struct RIBBON_QUICK_BUTTON
{
    BITMAPS                   icon = BITMAPS::INVALID_BITMAP;

    /// The text on the button.  It is read again while the ribbon is on screen, so it
    /// can show a state (the current units, the current grid).
    std::function<wxString()> label;

    /// What the button does, for its tooltip; the action's shortcut is appended.
    wxString                  tooltip;

    /// Registry name of the KiCad action that the button runs, if it runs one.
    std::string               actionName;

    /// Called after the action (or instead of it when there is none).
    std::function<void()>     onClick;

    /// Optional: true while the button should look switched on.
    std::function<bool()>     isActive;
};


class QUICK_BAR;
class COMMAND_SEARCH;
class REVEAL_MARK;
struct RIBBON_COMMAND;


/**
 * Ribbon generated from a KiCad editor frame.
 *
 * One page is created for every menu of the frame's menu bar, one panel for
 * every separator-delimited group and one button for every item, so commands
 * added upstream appear without changes here.  Button clicks are replayed
 * through the original menu, and the enabled/checked state is read from the
 * same UI conditions KiCad registers for its menus and toolbars.
 *
 * The buttons KiCad puts on its top toolbar for IPC API plugins have no menu item; they
 * are a "Plugins" group on the page that holds KiCad's Refresh Plugins command, kept in
 * step with the plugins that are ready and set to show a button.
 */
class RIBBON : public wxRibbonBar
{
public:
    explicit RIBBON( EDA_BASE_FRAME* aFrame );
    ~RIBBON() override;

    void SetHomeGroups( std::vector<RIBBON_HOME_GROUP> aGroups );
    void AddPage( RIBBON_PAGE aPage );
    void AddCustomButton( RIBBON_CUSTOM_BUTTON aButton );
    void AddQuickButton( RIBBON_QUICK_BUTTON aButton );

    const std::vector<RIBBON_QUICK_BUTTON>& QuickButtons() const { return m_quickButtons; }

    /// Run a KiCad action of the frame by its registry name, the way a toolbar button does.
    void RunAction( const std::string& aActionName );

    /// Have the shell do something of its own where a button of the ribbon stands for a
    /// KiCad action (the 3D viewer's action shows the board in 3D in place).
    void SetActionOverride( const std::string& aActionName, std::function<void()> aRun );

    /// The current shortcut of an action ("Ctrl+U"), empty when it has none.
    wxString ActionHotkey( const std::string& aActionName ) const;

    /// Put the search box and the quick buttons at the right end of the tab row and keep
    /// the tabs clear of them.
    void PlaceQuickBar();

    /// Every command the ribbon has: its buttons and what is in their drop-down lists.
    /// A command that is in several places is listed once, where it is quickest to reach.
    std::vector<RIBBON_COMMAND> Commands();

    /// Show where a command is: open its page and mark its button.  Nothing is run.
    void Reveal( const RIBBON_COMMAND& aCommand );

    /// Give the keyboard back to the drawing.
    void ReturnFocus() { returnFocusToCanvas(); }

    /// Hide the native menu bar; it stays alive because the ribbon replays commands through it.
    void SetMenuBarHidden( bool aHidden );

    /// Regenerate every page from the frame's current menu bar and action registry.
    void Rebuild();

    int GetPreferredHeight() const;

private:
    enum class SOURCE
    {
        MENU_ITEM,
        ACTION,
        CUSTOM,
        PLUGIN      ///< an IPC API plugin action, run through KiCad's plugin manager
    };

    struct ENTRY
    {
        SOURCE             source = SOURCE::MENU_ITEM;
        int                buttonId = 0;
        wxRibbonPage*      page = nullptr;
        wxRibbonButtonBar* bar = nullptr;
        wxMenu*            ownerMenu = nullptr;
        int                menuItemId = 0;
        bool               isSubmenu = false;
        bool               checkable = false;
        const TOOL_ACTION* action = nullptr;
        wxString           label;       ///< of an action's button, as the page words it
        size_t             customIndex = 0;
        wxString           pluginAction; ///< identifier of a PLUGIN entry's action
        int                lastEnabled = -1;
        int                lastChecked = -1;
    };

    void applyTheme();
    void indexActions();
    void buildHomePage();
    void buildActionGroups( wxRibbonPage* aPage, const std::vector<RIBBON_HOME_GROUP>& aGroups );
    void addCustomButton( wxRibbonPage* aPage, wxRibbonButtonBar* aBar, size_t aIndex );
    bool homeHasAction( const std::string& aActionName ) const;
    void buildMenuPage( const wxString& aTitle, wxMenu* aMenu );
    bool menuHasAction( wxMenu* aMenu, const std::string& aActionName ) const;
    void addPluginGroup( wxRibbonPage* aPage );
    wxString pluginSignature() const;
    void invokePlugin( const wxString& aIdentifier );

    wxRibbonButtonBar* newGroup( wxRibbonPage* aPage, const wxString& aLabel );
    ENTRY&             addEntry( wxRibbonPage* aPage, wxRibbonButtonBar* aBar );

    wxBitmap iconFor( const TOOL_ACTION* aAction, const wxMenuItem* aItem ) const;
    wxBitmap iconFor( BITMAPS aIcon ) const;
    wxBitmap normalizeIcon( const wxBitmap& aBitmap ) const;
    wxBitmap placeholderIcon() const;
    wxBitmap pluginIcon( const PLUGIN_ACTION& aAction ) const;

    ENTRY* findEntry( int aButtonId );
    bool   menuBarIsCurrent() const;
    void   queryUiState( int aUiId, bool& aEnabled, bool& aChecked ) const;
    void   returnFocusToCanvas();

    wxMenu* clonePopup( wxMenu* aSource );

    void showMark( int aButtonId, const wxString& aHint );
    void clearMark();

    void onPageChanged( wxRibbonBarEvent& aEvent );
    void onButtonClicked( wxRibbonButtonBarEvent& aEvent );
    void onDropdownClicked( wxRibbonButtonBarEvent& aEvent );
    void onStateTimer( wxTimerEvent& aEvent );
    void onSize( wxSizeEvent& aEvent );

    EDA_BASE_FRAME*                    m_frame;
    wxMenuBar*                         m_sourceMenuBar;
    std::vector<RIBBON_HOME_GROUP>     m_homeGroups;
    std::vector<RIBBON_PAGE>           m_pages;
    std::vector<RIBBON_CUSTOM_BUTTON>  m_customButtons;
    std::vector<RIBBON_QUICK_BUTTON>   m_quickButtons;
    QUICK_BAR*                         m_quickBar;
    COMMAND_SEARCH*                    m_search;
    std::unique_ptr<REVEAL_MARK>       m_mark;
    std::vector<ENTRY>                 m_entries;
    std::map<int, const TOOL_ACTION*>  m_actionByUiId;
    std::map<std::string, std::function<void()>> m_overrides;
    std::map<int, wxMenu*>             m_popupOwners;
    wxTimer                            m_stateTimer;
    int                                m_nextButtonId;
    int                                m_iconSize;
    bool                               m_menuBarHidden;
    wxString                           m_pluginSignature; ///< plugin buttons the pages have
    int                                m_pluginPollTicks;
};

} // namespace KISTUDIO

#endif // KISTUDIO_RIBBON_H
