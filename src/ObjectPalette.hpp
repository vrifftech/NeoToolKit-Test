#pragma once

#include "core/GameResourceSession.hpp"
#include <neoshared/bif/LooseArchiveCatalog.hpp>
#include <wx/scrolwin.h>
#include <wx/dnd.h>
#include <array>
#include <set>
#include "NeoItpPalette.hpp"

class wxChoice;
class wxListCtrl;
class wxSearchCtrl;
class wxStaticText;
class wxTextCtrl;
class wxToggleButton;
class wxButton;

namespace neomdl {class AreaObject;}

namespace neotoolkit {

class ItemListView;
class PalettePreview;

struct ObjectKind {
    std::uint16_t type;
    const char* label;
    const char* list;
    std::uint32_t structure;
    bool shortCoordinates;
    bool bearing;
    const char* reference{"TemplateResRef"};
};
inline constexpr std::array<ObjectKind,9> kObjectKinds{{
    {2044,"Placeables","Placeable List",9,true,true},
    {2027,"Creatures","Creature List",4,false,false},
    {2042,"Doors","Door List",8,true,true},
    {2058,"Waypoints","WaypointList",5,false,false},
    {2035,"Sounds","SoundList",6,false,false},
    {2032,"Triggers","TriggerList",1,false,false},
    {2025,"Items","List",0,false,false},
    {2040,"Encounters","Encounter List",7,false,false},
    {2051,"Stores","StoreList",11,false,false,"ResRef"}
}};

struct ObjectPlacementOptions {
    float heading{};
    std::optional<float> planeZ;
    float zOffset{};
    float triggerSize{};
};

wxDECLARE_EVENT(EVT_OBJECT_PLACEMENT_MODE,wxCommandEvent);
wxDECLARE_EVENT(EVT_TRIGGER_POLYGON_REQUESTED,wxCommandEvent);
wxDECLARE_EVENT(EVT_BLUEPRINT_SELECTION_CHANGED,wxCommandEvent);
wxDECLARE_EVENT(EVT_BLUEPRINT_NEW,wxCommandEvent);
wxDECLARE_EVENT(EVT_BLUEPRINT_EDIT,wxCommandEvent);
wxDECLARE_EVENT(EVT_BLUEPRINT_COPY,wxCommandEvent);
wxDECLARE_EVENT(EVT_BLUEPRINT_USES,wxCommandEvent);
wxDECLARE_EVENT(EVT_BLUEPRINT_UPDATE,wxCommandEvent);
wxDECLARE_EVENT(EVT_BLUEPRINT_PREVIEW,wxCommandEvent);

class ObjectPalette final : public wxScrolledWindow {
public:
    explicit ObjectPalette(wxWindow* parent,bool inventory=false);
    void setResources(std::shared_ptr<neomdl::GameResourceSession> session,
        std::shared_ptr<neoshared::bif::LooseArchiveCatalog> catalog,std::filesystem::path directory,
        std::function<neomdl::ResourceResolver()> workingResources={},
        std::function<std::vector<neomdl::GameResourceEntry>()> workingTemplates={});
    void refreshResources();
    void setInventoryResources(std::shared_ptr<neomdl::GameResourceSession> session,
        neomdl::ResourceResolver resolver,const std::vector<std::string>& names);
    void clear();
    void setPlacementEnabled(bool enabled);
    void setPaintPalette();
    void selectBlueprint(const std::string& resref,std::uint16_t type);
    std::uint16_t paintType() const;
    void setPickerMode(const std::string& hint);
    void focusSearch();
    std::shared_ptr<neomdl::AreaObject> previewModel() const;
    void restrictType(std::uint16_t type);
    bool placing() const;
    void stopPlacing();
    neoshared::ResourceDocument selectedBlueprint() const;
    neomdl::ResourceResolver selectedResources() const;
    ObjectPlacementOptions placementOptions() const;
    std::optional<std::uint16_t> selectedType() const;
    void installDropTarget(wxWindow* viewport,std::function<bool(wxPoint)> drop,std::function<bool()> ready);
private:
    void selectScope();
    void rebuild();
    void filter();
    void rebuildCategories();
    void placementModeChanged();
    void selectionChanged();
    wxChoice* scope_{};wxChoice* kind_{};wxChoice* surface_{};
    wxChoice* view_{};wxChoice* category_{};
    std::optional<neoitp::Catalog> palettes_;
    std::vector<neoitp::Path> categories_;
    wxListCtrl* entries_{};wxSearchCtrl* search_{};wxToggleButton* place_{};
    ItemListView* itemList_{};wxTextCtrl* itemDetails_{};
    wxTextCtrl* heading_{};wxTextCtrl* height_{};wxTextCtrl* triggerSize_{};
    wxStaticText* heightLabel_{};wxStaticText* summary_{};wxStaticText* hint_{};
    wxButton* draw_{};
    wxButton* new_{};wxButton* edit_{};
    wxChoice* origin_{};PalettePreview* preview_{};
    std::set<std::pair<std::string,std::uint16_t>> custom_;
    std::vector<wxToggleButton*> types_;
    std::shared_ptr<neomdl::GameResourceSession> active_,selected_;
    std::shared_ptr<neoshared::bif::LooseArchiveCatalog> catalog_;
    neomdl::ResourceResolver archiveResources_;
    neomdl::ResourceResolver inventoryResources_;
    std::function<neomdl::ResourceResolver()> workingResources_;
    std::function<std::vector<neomdl::GameResourceEntry>()> workingTemplates_;
    std::filesystem::path directory_;
    std::vector<neomdl::ModuleScope> scopes_;
    std::vector<neomdl::GameResourceEntry> blueprints_;
    bool placementEnabled_{};
    bool inventory_{};
    std::optional<std::uint16_t> requiredType_;
};

}
