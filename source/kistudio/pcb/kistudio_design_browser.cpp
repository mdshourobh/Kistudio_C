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

#include "pcb/kistudio_design_browser.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <list>
#include <map>
#include <regex>
#include <string>

#include <board.h>
#include <footprint.h>
#include <lset.h>
#include <netclass.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_edit_frame.h>
#include <pcb_field.h>
#include <pcb_generator.h>
#include <pcb_group.h>
#include <pcb_shape.h>
#include <pcb_text.h>
#include <pcb_textbox.h>
#include <pcb_track.h>
#include <project.h>
#include <string_utils.h>
#include <tool/actions.h>
#include <tool/tool_manager.h>
#include <tools/pcb_actions.h>
#include <tools/pcb_selection_tool.h>
#include <pcb_draw_panel_gal.h>
#include <pcb_painter.h>
#include <settings/app_settings.h>
#include <view/view.h>

#include <cmath>
#include <limits>
#include <zone.h>

#include <wx/choice.h>
#include <wx/aui/framemanager.h>
#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/menu.h>
#include <wx/sizer.h>
#include <wx/slider.h>
#include <wx/srchctrl.h>
#include <wx/stattext.h>

using namespace KISTUDIO;

namespace
{
/// The "net" the dimming of the rest of the board highlights: none.  KiCad dims what is
/// not on a highlighted net and not selected, so with this only the selection stands out.
const int FOCUS_NETCODE = std::numeric_limits<int>::min() + 7;

/// The most the slider dims the rest, in percent; some of the board is always seen.
const int MOST_DIMMED = 90;
} // namespace


namespace
{
// How often the panel looks whether the board has changed while it is on screen.
const int POLL_MS = 600;

// The longest text shown for a text item before it is cut.
const size_t TEXT_LABEL_LENGTH = 40;

enum COMPONENT_VIEW
{
    VIEW_SHEET = 0,
    VIEW_BOM,
    VIEW_PREFIX
};


void append( std::vector<KIID>& aTarget, const std::vector<KIID>& aSource )
{
    aTarget.insert( aTarget.end(), aSource.begin(), aSource.end() );
}


void dedupe( std::vector<KIID>& aIds )
{
    std::sort( aIds.begin(), aIds.end() );
    aIds.erase( std::unique( aIds.begin(), aIds.end() ), aIds.end() );
}


void merge( DESIGN_BROWSER::ITEM_SET& aTarget, const DESIGN_BROWSER::ITEM_SET& aSource )
{
    append( aTarget.items, aSource.items );
    append( aTarget.references, aSource.references );
    append( aTarget.values, aSource.values );
    append( aTarget.pads, aSource.pads );
}


/// One entry of the tree while it is being built.  Children are kept in a list, so that
/// references to them stay valid while more are added.
struct NODE
{
    wxString                 label;
    wxString                 key;      ///< stable path: keeps what is expanded and chosen
    wxString                 sortKey;  ///< order among its siblings; the label when empty
    DESIGN_BROWSER::ITEM_SET own;      ///< what the entry stands for; a group gets its children's
    std::list<NODE>          children;
    std::map<wxString, NODE*> index;
    bool                     sortChildren = true;
    bool                     leaf = false;

    NODE& Child( const wxString& aKeyPart, const wxString& aLabel )
    {
        if( auto found = index.find( aKeyPart ); found != index.end() )
            return *found->second;

        children.emplace_back();

        NODE& child = children.back();
        child.label = aLabel;
        child.key = key + wxS( "/" ) + aKeyPart;
        index[aKeyPart] = &child;
        return child;
    }

    NODE& Leaf( const wxString& aKeyPart, const wxString& aLabel )
    {
        NODE& entry = Child( aKeyPart, aLabel );
        entry.leaf = true;
        return entry;
    }
};


class ENTRY_DATA : public wxTreeItemData
{
public:
    ENTRY_DATA( const DESIGN_BROWSER::ITEM_SET& aSet, const wxString& aKey ) :
            m_set( aSet ),
            m_key( aKey )
    {
    }

    const DESIGN_BROWSER::ITEM_SET& Set() const { return m_set; }
    const wxString&                 Key() const { return m_key; }

private:
    DESIGN_BROWSER::ITEM_SET m_set;
    wxString                 m_key;
};


/// The letters a reference starts with ("R" of "R12", "SW" of "SW3").
wxString referencePrefix( const wxString& aReference )
{
    wxString prefix;

    for( wxUniChar c : aReference )
    {
        if( c >= '0' && c <= '9' )
            break;

        prefix += c;
    }

    return prefix.IsEmpty() ? aReference : prefix;
}


/// A schematic sheet, as the schematic files name it.
struct SHEET_NAME
{
    wxString name;
    wxString file;
};

/// Schematic sheets by the text of their UUID.
using SHEET_NAMES = std::map<wxString, SHEET_NAME>;


/// The sheet a "(sheet ...)" block of a schematic file describes: its own uuid (the one
/// directly in the block, not those of its pins), its Sheetname and its Sheetfile.
void readSheetBlock( const std::string& aBlock, SHEET_NAMES& aSheets )
{
    std::string uuid;
    int         depth = 0;

    for( size_t i = 0; i < aBlock.size() && uuid.empty(); ++i )
    {
        const char c = aBlock[i];

        if( c == '"' )
        {
            for( ++i; i < aBlock.size() && aBlock[i] != '"'; ++i )
            {
                if( aBlock[i] == '\\' )
                    ++i;
            }
        }
        else if( c == '(' )
        {
            ++depth;

            if( depth == 2 && aBlock.compare( i, 5, "(uuid" ) == 0 )
            {
                size_t at = i + 5;

                while( at < aBlock.size() && ( std::isspace( (unsigned char) aBlock[at] ) || aBlock[at] == '"' ) )
                    ++at;

                while( at < aBlock.size() && aBlock[at] != '"' && aBlock[at] != ')'
                       && !std::isspace( (unsigned char) aBlock[at] ) )
                {
                    uuid += aBlock[at++];
                }
            }
        }
        else if( c == ')' )
        {
            --depth;
        }
    }

    if( uuid.empty() )
        return;

    static const std::regex namePattern( R"re(\(property\s+"Sheetname"\s+"((?:[^"\\]|\\.)*)")re" );
    static const std::regex filePattern( R"re(\(property\s+"Sheetfile"\s+"((?:[^"\\]|\\.)*)")re" );

    std::smatch found;
    SHEET_NAME  sheet;

    if( std::regex_search( aBlock, found, namePattern ) )
        sheet.name = wxString::FromUTF8( found[1].str() );

    if( std::regex_search( aBlock, found, filePattern ) )
        sheet.file = wxString::FromUTF8( found[1].str() );

    aSheets.emplace( wxString::FromUTF8( uuid ), sheet );
}


/// The sheets placed in a schematic file: the "(sheet ...)" blocks directly in it.  A plain
/// scan of the S-expression is all this needs.
void readSheets( const wxString& aPath, SHEET_NAMES& aSheets )
{
    wxFFile  file( aPath, wxS( "rb" ) );
    wxString text;

    if( !file.IsOpened() || !file.ReadAll( &text, wxConvUTF8 ) )
        return;

    const std::string source = text.utf8_string();
    int               depth = 0;
    size_t            blockStart = std::string::npos;

    for( size_t i = 0; i < source.size(); ++i )
    {
        const char c = source[i];

        if( c == '"' )
        {
            for( ++i; i < source.size() && source[i] != '"'; ++i )
            {
                if( source[i] == '\\' )
                    ++i;
            }
        }
        else if( c == '(' )
        {
            ++depth;

            if( depth == 2 && source.compare( i, 6, "(sheet" ) == 0 && i + 6 < source.size()
                && std::isspace( (unsigned char) source[i + 6] ) )
            {
                blockStart = i;
            }
        }
        else if( c == ')' )
        {
            if( depth == 2 && blockStart != std::string::npos )
            {
                readSheetBlock( source.substr( blockStart, i - blockStart + 1 ), aSheets );
                blockStart = std::string::npos;
            }

            --depth;
        }
    }
}


/// The sheets of the project's schematic, from its files: those in the project's folder
/// first, then those in folders below it.
SHEET_NAMES projectSheets( const wxString& aProjectPath )
{
    SHEET_NAMES sheets;

    if( aProjectPath.IsEmpty() || !wxDirExists( aProjectPath ) )
        return sheets;

    wxArrayString files;

    wxDir::GetAllFiles( aProjectPath, &files, wxS( "*.kicad_sch" ), wxDIR_FILES );

    for( const wxString& path : files )
        readSheets( path, sheets );

    files.Clear();
    wxDir::GetAllFiles( aProjectPath, &files, wxS( "*.kicad_sch" ), wxDIR_FILES | wxDIR_DIRS );

    for( const wxString& path : files )
        readSheets( path, sheets );

    return sheets;
}


/// The schematic sheet of a footprint, and a key for it.  The board keeps the sheet's name
/// once it has been updated from the schematic; otherwise the sheets on the footprint's
/// schematic path are named from the schematic files.
wxString sheetLabel( const FOOTPRINT* aFootprint, const SHEET_NAMES& aSheets, wxString& aKey )
{
    const wxString name = aFootprint->GetSheetname();
    const wxString file = aFootprint->GetSheetfile();

    if( !name.IsEmpty() || !file.IsEmpty() )
    {
        aKey = file + wxS( "|" ) + name;
        return name.IsEmpty() ? file : name;
    }

    const KIID_PATH& path = aFootprint->GetPath();

    if( path.empty() )
    {
        aKey = wxS( "#board" );
        return _( "Board only (not in the schematic)" );
    }

    if( path.size() == 1 )
    {
        aKey = wxS( "#root" );
        return _( "Root sheet" );
    }

    // Every step of the path but the last (the symbol) is a sheet.
    wxString label;

    aKey.Clear();

    for( size_t i = 0; i + 1 < path.size(); ++i )
    {
        const wxString uuid = path[i].AsString();
        auto           found = aSheets.find( uuid );

        if( !label.IsEmpty() )
            label += wxS( "/" );

        label += found != aSheets.end() && !found->second.name.IsEmpty() ? found->second.name
                                                                         : uuid.Left( 8 );
        aKey += wxS( "/" ) + uuid;
    }

    return label;
}


wxString footprintName( const FOOTPRINT* aFootprint )
{
    const wxString id = aFootprint->GetFPIDAsString();

    return id.Contains( wxS( ":" ) ) ? id.AfterFirst( ':' ) : id;
}


/// The first line of a text, cut to a length that fits a panel.
wxString shortText( const wxString& aText )
{
    wxString line = aText.BeforeFirst( '\n' );

    if( line.length() > TEXT_LABEL_LENGTH )
        line = line.Left( TEXT_LABEL_LENGTH - 1 ) + wxS( "\u2026" );

    return line.IsEmpty() ? wxString( _( "(empty)" ) ) : line;
}


/// The order of the board's layers as KiCad's own panels list them.
std::map<PCB_LAYER_ID, int> layerOrder( const BOARD* aBoard )
{
    std::map<PCB_LAYER_ID, int> order;
    int                         position = 0;

    for( PCB_LAYER_ID layer : aBoard->GetEnabledLayers().UIOrder() )
        order[layer] = position++;

    return order;
}


wxString layerSortKey( const std::map<PCB_LAYER_ID, int>& aOrder, PCB_LAYER_ID aLayer )
{
    auto found = aOrder.find( aLayer );

    return wxString::Format( wxS( "%04d" ), found != aOrder.end() ? found->second : 9999 );
}


/// Everything on the board, sorted into groups.
NODE buildModel( PCB_EDIT_FRAME* aFrame, int aView, const SHEET_NAMES& aSheets )
{
    NODE root;
    root.sortChildren = false;

    BOARD* board = aFrame->GetBoard();

    if( !board )
        return root;

    const std::map<PCB_LAYER_ID, int> layers = layerOrder( board );

    auto layerGroup =
            [&]( NODE& aParent, PCB_LAYER_ID aLayer ) -> NODE&
            {
                const wxString name = board->GetLayerName( aLayer );
                NODE&          group = aParent.Child( name, name );

                group.sortKey = layerSortKey( layers, aLayer );
                return group;
            };

    auto lengthText =
            [&]( int aValue ) -> wxString
            {
                return aFrame->MessageTextFromValue( (double) aValue );
            };

    // Fixed order of the categories.
    NODE& components = root.Child( wxS( "components" ), _( "Components" ) );
    NODE& footprintText = root.Child( wxS( "fptext" ), _( "Footprint Text" ) );
    NODE& nets = root.Child( wxS( "nets" ), _( "Nets" ) );
    NODE& tracks = root.Child( wxS( "tracks" ), _( "Tracks" ) );
    NODE& vias = root.Child( wxS( "vias" ), _( "Vias" ) );
    NODE& zones = root.Child( wxS( "zones" ), _( "Zones" ) );
    NODE& texts = root.Child( wxS( "text" ), _( "Text" ) );
    NODE& graphics = root.Child( wxS( "graphics" ), _( "Graphics" ) );
    NODE& other = root.Child( wxS( "other" ), _( "Other" ) );

    footprintText.sortChildren = false;
    NODE& references = footprintText.Child( wxS( "references" ), _( "References" ) );
    NODE& values = footprintText.Child( wxS( "values" ), _( "Values" ) );

    // --- components and their texts --------------------------------------------------------
    // The view is part of the keys, so that what is open in one view is not taken for an
    // entry of another.
    components.key += wxString::Format( wxS( "#%d" ), aView );

    std::map<int, std::vector<KIID>> padsByNet;

    for( FOOTPRINT* footprint : board->Footprints() )
    {
        const wxString reference = footprint->GetReference();
        const wxString value = footprint->GetValue();
        wxString       sheetKey;
        const wxString sheet = sheetLabel( footprint, aSheets, sheetKey );
        const wxString name = footprintName( footprint );

        wxString notes;

        if( footprint->IsDNP() )
            notes += wxS( "  [DNP]" );

        if( footprint->IsExcludedFromBOM() )
            notes += _( "  [not in BOM]" );

        NODE*    group = nullptr;
        wxString leafLabel;

        switch( aView )
        {
        case VIEW_BOM:
            group = &components.Child( value + wxS( "|" ) + name,
                                       value + wxS( "  \u00b7  " ) + name );
            leafLabel = reference + wxS( "   " ) + sheet + notes;
            break;

        case VIEW_PREFIX:
            group = &components.Child( referencePrefix( reference ), referencePrefix( reference ) );
            leafLabel = reference + wxS( "   " ) + value + notes;
            break;

        default:
            group = &components.Child( sheetKey, sheet );
            leafLabel = reference + wxS( "   " ) + value + notes;
            break;
        }

        NODE& entry = group->Leaf( footprint->m_Uuid.AsString(), leafLabel );
        entry.sortKey = reference;
        entry.own.items.push_back( footprint->m_Uuid );
        entry.own.references.push_back( footprint->Reference().m_Uuid );
        entry.own.values.push_back( footprint->Value().m_Uuid );

        for( PAD* pad : footprint->Pads() )
        {
            entry.own.pads.push_back( pad->m_Uuid );
            padsByNet[pad->GetNetCode()].push_back( pad->m_Uuid );
        }

        references.Child( sheetKey, sheet ).own.items.push_back( footprint->Reference().m_Uuid );
        values.Child( sheetKey, sheet ).own.items.push_back( footprint->Value().m_Uuid );
    }

    // --- nets, tracks and vias ---------------------------------------------------------------
    std::map<int, std::vector<KIID>> copperByNet;

    for( PCB_TRACK* track : board->Tracks() )
    {
        copperByNet[track->GetNetCode()].push_back( track->m_Uuid );

        if( track->Type() == PCB_VIA_T )
        {
            const PCB_VIA* via = static_cast<const PCB_VIA*>( track );
            const wxString size = lengthText( via->GetWidth() ) + wxS( " / " )
                                  + lengthText( via->GetDrillValue() );
            NODE&          group = vias.Child( size, size );

            group.sortKey = wxString::Format( wxS( "%012d%012d" ), via->GetWidth(),
                                              via->GetDrillValue() );
            group.own.items.push_back( via->m_Uuid );
        }
        else
        {
            NODE&          layer = layerGroup( tracks, track->GetLayer() );
            const wxString width = lengthText( track->GetWidth() );
            NODE&          group = layer.Child( width, width );

            group.sortKey = wxString::Format( wxS( "%012d" ), track->GetWidth() );
            group.own.items.push_back( track->m_Uuid );
        }
    }

    for( NETINFO_ITEM* net : board->GetNetInfo() )
    {
        if( !net || net->GetNetCode() <= 0 )
            continue;

        NETCLASS*      netclass = net->GetNetClass();
        const wxString className = netclass ? netclass->GetHumanReadableName()
                                            : wxString( wxS( "Default" ) );
        NODE&          group = nets.Child( className, className );

        const std::vector<KIID>& copper = copperByNet[net->GetNetCode()];
        const std::vector<KIID>& pads = padsByNet[net->GetNetCode()];

        const wxString label = UnescapeString( net->GetNetname() )
                               + wxString::Format( _( "   %d pads, %d tracks" ), (int) pads.size(),
                                                   (int) copper.size() );

        NODE& entry = group.Leaf( net->GetNetname(), label );
        entry.sortKey = UnescapeString( net->GetNetname() );

        // A net stands for its copper; a net that is not routed yet, for its pads.
        entry.own.items = copper.empty() ? pads : copper;
        entry.own.pads = pads;
    }

    // --- zones -------------------------------------------------------------------------------
    for( ZONE* zone : board->Zones() )
    {
        const LSET     zoneLayers = zone->GetLayerSet();
        const wxString netName = UnescapeString( zone->GetNetname() );

        wxString label = !zone->GetZoneName().IsEmpty()  ? zone->GetZoneName()
                         : !netName.IsEmpty()            ? netName
                                                         : wxString( _( "(no net)" ) );

        label += wxS( "   " ) + board->GetLayerName( zone->GetFirstLayer() );

        if( zoneLayers.count() > 1 )
            label += wxString::Format( wxS( " +%d" ), (int) zoneLayers.count() - 1 );

        NODE& group = zone->GetIsRuleArea()
                              ? zones.Child( wxS( "rule" ), _( "Rule Areas" ) )
                              : zones.Child( wxS( "copper" ), _( "Copper Zones" ) );

        group.Leaf( zone->m_Uuid.AsString(), label ).own.items.push_back( zone->m_Uuid );
    }

    // --- text, graphics and the rest ---------------------------------------------------------
    for( BOARD_ITEM* item : board->Drawings() )
    {
        switch( item->Type() )
        {
        case PCB_TEXT_T:
        case PCB_TEXTBOX_T:
        {
            const EDA_TEXT* text = dynamic_cast<const EDA_TEXT*>( item );
            NODE&           layer = layerGroup( texts, item->GetLayer() );

            layer.Leaf( item->m_Uuid.AsString(), shortText( text ? text->GetText() : wxString() ) )
                    .own.items.push_back( item->m_Uuid );
            break;
        }

        case PCB_SHAPE_T:
        {
            NODE&          layer = layerGroup( graphics, item->GetLayer() );
            const wxString kind = item->GetFriendlyName();

            layer.Child( kind, kind ).own.items.push_back( item->m_Uuid );
            break;
        }

        default:
        {
            const wxString kind = item->GetFriendlyName();

            other.Child( kind, kind ).own.items.push_back( item->m_Uuid );
            break;
        }
        }
    }

    for( PCB_GROUP* group : board->Groups() )
    {
        const wxString name = group->GetName().IsEmpty() ? wxString( _( "(unnamed)" ) )
                                                          : group->GetName();

        other.Child( wxS( "groups" ), _( "Groups" ) )
                .Leaf( group->m_Uuid.AsString(), name )
                .own.items.push_back( group->m_Uuid );
    }

    for( PCB_GENERATOR* generator : board->Generators() )
    {
        const wxString kind = generator->GetFriendlyName();

        other.Child( kind, kind ).own.items.push_back( generator->m_Uuid );
    }

    return root;
}


/// Keep the entries whose label, or a label above them, contains the filter.
bool prune( NODE& aNode, const wxString& aFilter, bool aAboveMatches )
{
    const bool matches = aAboveMatches || aNode.label.Lower().Contains( aFilter );

    for( auto it = aNode.children.begin(); it != aNode.children.end(); )
    {
        if( prune( *it, aFilter, matches ) )
            ++it;
        else
            it = aNode.children.erase( it );
    }

    return matches || !aNode.children.empty();
}


/// A group stands for everything below it.  Returns the number of leaves below the node.
int gather( NODE& aNode )
{
    int leaves = 0;

    for( NODE& child : aNode.children )
    {
        leaves += child.leaf ? 1 : gather( child );
        merge( aNode.own, child.own );
    }

    dedupe( aNode.own.items );
    dedupe( aNode.own.references );
    dedupe( aNode.own.values );
    dedupe( aNode.own.pads );

    if( aNode.leaf )
        return 1;

    const int count = leaves > 0 ? leaves : (int) aNode.own.items.size();

    if( !aNode.label.IsEmpty() )
        aNode.label += wxString::Format( wxS( "  (%d)" ), count );

    return leaves;
}


void sortTree( NODE& aNode )
{
    if( aNode.sortChildren )
    {
        aNode.children.sort(
                []( const NODE& aFirst, const NODE& aSecond )
                {
                    const wxString& first = aFirst.sortKey.IsEmpty() ? aFirst.label : aFirst.sortKey;
                    const wxString& second = aSecond.sortKey.IsEmpty() ? aSecond.label
                                                                       : aSecond.sortKey;

                    return StrNumCmp( first, second, true ) < 0;
                } );
    }

    for( NODE& child : aNode.children )
        sortTree( child );
}


/// Drop categories with nothing in them.
void dropEmpty( NODE& aRoot )
{
    aRoot.children.remove_if(
            []( const NODE& aNode )
            {
                return aNode.children.empty() && aNode.own.items.empty();
            } );
}
} // namespace


DESIGN_BROWSER::DESIGN_BROWSER( PCB_EDIT_FRAME* aFrame ) :
        wxPanel( aFrame, wxID_ANY ),
        m_frame( aFrame ),
        m_watchedBoard( nullptr ),
        m_view( nullptr ),
        m_filter( nullptr ),
        m_tree( nullptr ),
        m_contrast( nullptr ),
        m_contrastValue( nullptr ),
        m_focused( false ),
        m_focusSelection( 0 ),
        m_pollTimer( this ),
        m_dirty( true ),
        m_updating( false )
{
    m_filter = new wxSearchCtrl( this, wxID_ANY );
    m_filter->ShowCancelButton( true );
    m_filter->SetDescriptiveText( _( "Filter" ) );

    m_view = new wxChoice( this, wxID_ANY );
    m_view->Append( _( "By Sheet" ) );
    m_view->Append( _( "Bill of Materials" ) );
    m_view->Append( _( "By Reference" ) );
    m_view->SetSelection( VIEW_SHEET );
    m_view->SetToolTip( _( "How the components are grouped" ) );

    m_tree = new wxTreeCtrl( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                             wxTR_HAS_BUTTONS | wxTR_HIDE_ROOT | wxTR_LINES_AT_ROOT
                                     | wxTR_MULTIPLE | wxTR_FULL_ROW_HIGHLIGHT | wxBORDER_NONE );
    m_tree->SetToolTip( _( "Choose items to select them on the board and edit them together in "
                           "the Inspector (Ctrl or Shift for several, a group for all in it). "
                           "Double-click zooms to them; right-click for more." ) );

    wxBoxSizer* top = new wxBoxSizer( wxHORIZONTAL );
    top->Add( m_filter, 1, wxEXPAND | wxRIGHT, FromDIP( 4 ) );
    top->Add( m_view, 0, wxEXPAND, 0 );

    // How much the rest of the board is dimmed while something chosen here is selected.  It
    // is KiCad's own highlight factor, which the highlighted nets (Net Inspector, `) use too.
    int dimmed = 50;

    if( APP_SETTINGS_BASE* cfg = m_frame->config() )
        dimmed = (int) std::lround( ( 1.0 - cfg->m_Graphics.highlight_factor ) * 100.0 );

    dimmed = std::clamp( dimmed, 0, MOST_DIMMED );

    wxStaticText* contrastLabel = new wxStaticText( this, wxID_ANY, _( "Dim the rest" ) );
    m_contrast = new wxSlider( this, wxID_ANY, dimmed, 0, MOST_DIMMED );
    m_contrastValue = new wxStaticText( this, wxID_ANY, wxString::Format( wxS( "%d%%" ), dimmed ),
                                        wxDefaultPosition, wxDefaultSize, wxALIGN_RIGHT );
    m_contrastValue->SetMinSize( wxSize( GetTextExtent( wxS( "100%" ) ).x + FromDIP( 2 ), -1 ) );

    const wxString contrastTip = _( "How much the rest of the board is dimmed while items chosen "
                                    "here are selected, and while nets are highlighted (Net "
                                    "Inspector, Highlight Net).  0 % turns the dimming off." );
    contrastLabel->SetToolTip( contrastTip );
    m_contrast->SetToolTip( contrastTip );

    wxBoxSizer* contrastRow = new wxBoxSizer( wxHORIZONTAL );
    contrastRow->Add( contrastLabel, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP( 4 ) );
    contrastRow->Add( m_contrast, 1, wxALIGN_CENTER_VERTICAL, 0 );
    contrastRow->Add( m_contrastValue, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP( 4 ) );

    wxBoxSizer* sizer = new wxBoxSizer( wxVERTICAL );
    sizer->Add( top, 0, wxEXPAND | wxALL, FromDIP( 4 ) );
    sizer->Add( contrastRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP( 4 ) );
    sizer->Add( m_tree, 1, wxEXPAND, 0 );
    SetSizer( sizer );

    m_contrast->Bind( wxEVT_SLIDER, &DESIGN_BROWSER::onContrast, this );

    m_tree->Bind( wxEVT_TREE_SEL_CHANGED, &DESIGN_BROWSER::onTreeSelection, this );
    m_tree->Bind( wxEVT_TREE_ITEM_ACTIVATED, &DESIGN_BROWSER::onTreeActivated, this );
    m_tree->Bind( wxEVT_TREE_ITEM_MENU, &DESIGN_BROWSER::onTreeMenu, this );

    m_tree->Bind( wxEVT_TREE_ITEM_EXPANDED,
                  [this]( wxTreeEvent& aEvent )
                  {
                      if( !m_updating )
                      {
                          if( auto* data = dynamic_cast<ENTRY_DATA*>( m_tree->GetItemData( aEvent.GetItem() ) ) )
                              m_expanded.insert( data->Key() );
                      }

                      aEvent.Skip();
                  } );

    m_tree->Bind( wxEVT_TREE_ITEM_COLLAPSED,
                  [this]( wxTreeEvent& aEvent )
                  {
                      if( !m_updating )
                      {
                          if( auto* data = dynamic_cast<ENTRY_DATA*>( m_tree->GetItemData( aEvent.GetItem() ) ) )
                              m_expanded.erase( data->Key() );
                      }

                      aEvent.Skip();
                  } );

    m_filter->Bind( wxEVT_TEXT, &DESIGN_BROWSER::onFilter, this );
    m_view->Bind( wxEVT_CHOICE, &DESIGN_BROWSER::onView, this );

    Bind( wxEVT_TIMER, &DESIGN_BROWSER::onPoll, this, m_pollTimer.GetId() );
    m_pollTimer.Start( POLL_MS );

    // The components start open.
    m_expanded.insert( wxString::Format( wxS( "/components#%d" ), (int) VIEW_SHEET ) );
}


DESIGN_BROWSER::~DESIGN_BROWSER()
{
    m_pollTimer.Stop();

    // The frame's board may already be gone when the frame is being closed; the board does
    // not keep a listener alive, so there is nothing to undo then.
}


void DESIGN_BROWSER::followBoard()
{
    BOARD* board = m_frame->GetBoard();

    if( board == m_watchedBoard )
        return;

    // The board watched before has been replaced (and deleted) by KiCad: it is not touched.
    m_watchedBoard = board;
    m_dirty = true;

    if( board )
        board->AddListener( this );
}


void DESIGN_BROWSER::onPoll( wxTimerEvent& aEvent )
{
    followBoard();

    // The rest stays dimmed while the selection made here is the editor's selection.
    if( m_focused && selectionSignature() != m_focusSelection )
        setFocus( false );

    // Rebuilt only while it can be seen; a hidden panel catches up when it is shown again.
    if( m_dirty && IsShownOnScreen() )
        Rebuild();
}


void DESIGN_BROWSER::Rebuild()
{
    m_dirty = false;

    // Sheet names come from the schematic files only for footprints the board has none for.
    SHEET_NAMES sheets;

    if( BOARD* board = m_frame->GetBoard() )
    {
        const bool needSheets = std::any_of( board->Footprints().begin(), board->Footprints().end(),
                                             []( const FOOTPRINT* aFootprint )
                                             {
                                                 return aFootprint->GetSheetname().IsEmpty()
                                                        && aFootprint->GetPath().size() > 1;
                                             } );

        if( needSheets )
            sheets = projectSheets( m_frame->Prj().GetProjectPath() );
    }

    NODE model = buildModel( m_frame, m_view->GetSelection(), sheets );

    const wxString filter = m_filter->GetValue().Lower().Trim().Trim( false );

    if( !filter.IsEmpty() )
    {
        for( auto it = model.children.begin(); it != model.children.end(); )
        {
            if( prune( *it, filter, false ) )
                ++it;
            else
                it = model.children.erase( it );
        }
    }

    sortTree( model );

    for( NODE& category : model.children )
        gather( category );

    dropEmpty( model );

    // What was chosen and where the list was scrolled to, by key.
    std::set<wxString> chosenKeys;
    wxString           firstVisibleKey;

    wxArrayTreeItemIds chosenItems;
    m_tree->GetSelections( chosenItems );

    for( const wxTreeItemId& id : chosenItems )
    {
        if( auto* data = dynamic_cast<ENTRY_DATA*>( m_tree->GetItemData( id ) ) )
            chosenKeys.insert( data->Key() );
    }

    if( wxTreeItemId first = m_tree->GetFirstVisibleItem(); first.IsOk() )
    {
        if( auto* data = dynamic_cast<ENTRY_DATA*>( m_tree->GetItemData( first ) ) )
            firstVisibleKey = data->Key();
    }

    m_updating = true;
    m_tree->Freeze();
    m_tree->DeleteAllItems();

    const wxTreeItemId root = m_tree->AddRoot( wxEmptyString );
    wxTreeItemId       scrollTo;

    std::function<void( const wxTreeItemId&, const NODE& )> insert =
            [&]( const wxTreeItemId& aParent, const NODE& aNode )
            {
                const wxTreeItemId id = m_tree->AppendItem( aParent, aNode.label, -1, -1,
                                                            new ENTRY_DATA( aNode.own, aNode.key ) );

                for( const NODE& child : aNode.children )
                    insert( id, child );

                // Open where the user had it open, and everything while filtering.
                if( !aNode.children.empty()
                    && ( !filter.IsEmpty() || m_expanded.count( aNode.key ) ) )
                {
                    m_tree->Expand( id );
                }

                if( chosenKeys.count( aNode.key ) )
                    m_tree->SelectItem( id, true );

                if( aNode.key == firstVisibleKey )
                    scrollTo = id;
            };

    for( const NODE& category : model.children )
        insert( root, category );

    if( scrollTo.IsOk() )
        m_tree->ScrollTo( scrollTo );

    m_tree->Thaw();
    m_updating = false;
}


DESIGN_BROWSER::ITEM_SET DESIGN_BROWSER::chosen() const
{
    ITEM_SET           all;
    wxArrayTreeItemIds items;

    m_tree->GetSelections( items );

    for( const wxTreeItemId& id : items )
    {
        if( auto* data = dynamic_cast<ENTRY_DATA*>( m_tree->GetItemData( id ) ) )
            merge( all, data->Set() );
    }

    dedupe( all.items );
    dedupe( all.references );
    dedupe( all.values );
    dedupe( all.pads );
    return all;
}


void DESIGN_BROWSER::selectOnBoard( const std::vector<KIID>& aIds )
{
    BOARD*        board = m_frame->GetBoard();
    TOOL_MANAGER* toolManager = m_frame->GetToolManager();

    if( !board || !toolManager )
        return;

    EDA_ITEMS items;

    for( const KIID& id : aIds )
    {
        if( BOARD_ITEM* item = board->ResolveItem( id, true ) )
            items.push_back( item );
    }

    toolManager->RunAction( ACTIONS::selectionClear );

    if( items.empty() )
        setFocus( false );

    if( !items.empty() )
    {
        toolManager->RunAction( ACTIONS::selectItems, &items );

        // What was chosen stands out: the rest of the board is dimmed.
        setFocus( true );

        // The items are chosen to be edited: the Inspector (KiCad's Properties panel) is
        // where that happens, so it is opened when it is hidden.  KiCad's own command does
        // it, so that KiCad's setting for the panel stays right.
        wxAuiManager* manager = wxAuiManager::GetManager( m_frame );

        if( manager )
        {
            const wxAuiPaneInfo& inspector = manager->GetPane( EDA_DRAW_FRAME::PropertiesPaneName() );

            if( inspector.IsOk() && !inspector.IsShown() )
                toolManager->RunAction( ACTIONS::showProperties );
        }
    }
}


void DESIGN_BROWSER::runAction( const TOOL_ACTION& aAction )
{
    if( TOOL_MANAGER* toolManager = m_frame->GetToolManager() )
        toolManager->RunAction( aAction );
}


void DESIGN_BROWSER::onTreeSelection( wxTreeEvent& aEvent )
{
    aEvent.Skip();

    if( m_updating )
        return;

    selectOnBoard( chosen().items );
}


void DESIGN_BROWSER::onTreeActivated( wxTreeEvent& aEvent )
{
    // Choosing it has selected it already; a double-click also shows it.
    selectOnBoard( chosen().items );
    runAction( ACTIONS::zoomFitSelection );
}


void DESIGN_BROWSER::onTreeMenu( wxTreeEvent& aEvent )
{
    const wxTreeItemId clicked = aEvent.GetItem();

    // A right-click on an entry that is not chosen chooses that entry alone.
    if( clicked.IsOk() && !m_tree->IsSelected( clicked ) )
    {
        m_tree->UnselectAll();
        m_tree->SelectItem( clicked );
    }

    const ITEM_SET set = chosen();

    enum
    {
        MENU_SELECT = 1,
        MENU_REFERENCES,
        MENU_VALUES,
        MENU_PADS,
        MENU_ZOOM,
        MENU_PROPERTIES,
        MENU_TEXT_GRAPHICS,
        MENU_TRACKS_VIAS,
        MENU_CHANGE_FOOTPRINTS,
        MENU_UPDATE_FOOTPRINTS,
        MENU_EXPAND,
        MENU_COLLAPSE
    };

    wxMenu menu;

    menu.Append( MENU_SELECT, _( "Select" ) )->Enable( !set.items.empty() );
    menu.Append( MENU_REFERENCES, _( "Select Their References" ) )->Enable( !set.references.empty() );
    menu.Append( MENU_VALUES, _( "Select Their Values" ) )->Enable( !set.values.empty() );
    menu.Append( MENU_PADS, _( "Select Their Pads" ) )->Enable( !set.pads.empty() );
    menu.AppendSeparator();
    menu.Append( MENU_ZOOM, _( "Zoom to Selection" ) )->Enable( !set.items.empty() );
    menu.AppendSeparator();
    menu.Append( MENU_PROPERTIES, _( "Properties..." ) )->Enable( !set.items.empty() );
    menu.Append( MENU_TEXT_GRAPHICS, _( "Edit Text && Graphic Properties..." ) );
    menu.Append( MENU_TRACKS_VIAS, _( "Edit Track && Via Properties..." ) );
    menu.Append( MENU_CHANGE_FOOTPRINTS, _( "Change Footprints..." ) )->Enable( !set.references.empty() );
    menu.Append( MENU_UPDATE_FOOTPRINTS, _( "Update Footprints from Library..." ) )
            ->Enable( !set.references.empty() );
    menu.AppendSeparator();
    menu.Append( MENU_EXPAND, _( "Expand All" ) );
    menu.Append( MENU_COLLAPSE, _( "Collapse All" ) );

    switch( m_tree->GetPopupMenuSelectionFromUser( menu ) )
    {
    case MENU_SELECT:
        selectOnBoard( set.items );
        break;

    case MENU_REFERENCES:
        selectOnBoard( set.references );
        break;

    case MENU_VALUES:
        selectOnBoard( set.values );
        break;

    case MENU_PADS:
        selectOnBoard( set.pads );
        break;

    case MENU_ZOOM:
        selectOnBoard( set.items );
        runAction( ACTIONS::zoomFitSelection );
        break;

    // The bulk-edit dialogs work on the board's selection ("Only selected items").
    case MENU_PROPERTIES:
        selectOnBoard( set.items );
        runAction( PCB_ACTIONS::properties );
        break;

    case MENU_TEXT_GRAPHICS:
        selectOnBoard( set.items );
        runAction( PCB_ACTIONS::editTextAndGraphics );
        break;

    case MENU_TRACKS_VIAS:
        selectOnBoard( set.items );
        runAction( PCB_ACTIONS::editTracksAndVias );
        break;

    case MENU_CHANGE_FOOTPRINTS:
        selectOnBoard( set.items );
        runAction( PCB_ACTIONS::changeFootprints );
        break;

    case MENU_UPDATE_FOOTPRINTS:
        selectOnBoard( set.items );
        runAction( PCB_ACTIONS::updateFootprints );
        break;

    case MENU_EXPAND:
        m_tree->ExpandAll();
        break;

    case MENU_COLLAPSE:
        m_tree->CollapseAll();
        m_expanded.clear();
        break;

    default:
        break;
    }
}


void DESIGN_BROWSER::onFilter( wxCommandEvent& aEvent )
{
    Rebuild();
}


void DESIGN_BROWSER::onView( wxCommandEvent& aEvent )
{
    // The components of the new view start open.
    m_expanded.insert( wxString::Format( wxS( "/components#%d" ), m_view->GetSelection() ) );
    Rebuild();
}



size_t DESIGN_BROWSER::selectionSignature() const
{
    TOOL_MANAGER*       toolManager = m_frame->GetToolManager();
    PCB_SELECTION_TOOL* selectionTool =
            toolManager ? toolManager->GetTool<PCB_SELECTION_TOOL>() : nullptr;

    if( !selectionTool )
        return 0;

    size_t signature = selectionTool->GetSelection().GetSize();

    for( EDA_ITEM* item : selectionTool->GetSelection() )
        signature = signature * 1000003u ^ std::hash<const void*>()( item );

    return signature;
}


void DESIGN_BROWSER::setFocus( bool aFocus )
{
    PCB_DRAW_PANEL_GAL* canvas = m_frame->GetCanvas();

    if( !canvas || !canvas->GetView() || !canvas->GetView()->GetPainter() )
        return;

    KIGFX::RENDER_SETTINGS* settings = canvas->GetView()->GetPainter()->GetSettings();
    const std::set<int>     focus = { FOCUS_NETCODE };
    const bool              ours = settings->IsHighlightEnabled()
                                   && settings->GetHighlightNetCodes() == focus;

    if( aFocus )
    {
        m_focusSelection = selectionSignature();

        // Not over nets that KiCad highlights: they already stand out, the rest dimmed.
        BOARD* board = m_frame->GetBoard();

        if( m_contrast->GetValue() == 0 || ( board && board->IsHighLightNetON() )
            || ( settings->IsHighlightEnabled() && !ours ) )
        {
            m_focused = false;
            return;
        }

        m_focused = true;

        if( ours )
            return;

        std::set<int> nets = focus;
        settings->SetHighlight( nets, true );
    }
    else
    {
        m_focused = false;

        // Only the dimming this panel asked for is taken away.
        if( !ours )
            return;

        settings->SetHighlight( false );
    }

    canvas->GetView()->UpdateAllLayersColor();
    canvas->Refresh();
}


void DESIGN_BROWSER::onContrast( wxCommandEvent& aEvent )
{
    const int dimmed = m_contrast->GetValue();

    m_contrastValue->SetLabel( wxString::Format( wxS( "%d%%" ), dimmed ) );

    // KiCad's highlight factor: what is not highlighted keeps this much of its colour.
    const float factor = 1.0f - dimmed / 100.0f;

    if( APP_SETTINGS_BASE* cfg = m_frame->config() )
        cfg->m_Graphics.highlight_factor = factor;

    PCB_DRAW_PANEL_GAL* canvas = m_frame->GetCanvas();

    if( !canvas || !canvas->GetView() || !canvas->GetView()->GetPainter() )
        return;

    KIGFX::RENDER_SETTINGS* settings = canvas->GetView()->GetPainter()->GetSettings();

    settings->SetHighlightFactor( factor );

    // The dimmed and brightened colours are worked out from the factor with the others.
    settings->LoadColors( m_frame->GetColorSettings() );

    if( dimmed == 0 && m_focused )
        setFocus( false );
    else if( dimmed > 0 && !m_focused && m_focusSelection != 0 && selectionSignature() == m_focusSelection )
        setFocus( true );

    canvas->GetView()->UpdateAllLayersColor();
    canvas->Refresh();
}
