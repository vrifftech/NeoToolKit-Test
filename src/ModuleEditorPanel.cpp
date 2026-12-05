#include "ModuleEditorPanel.hpp"
#include "NeoLocalizedText.hpp"
#include "ObjectPalette.hpp"
#include "BlueprintWizard.hpp"
#include "EditorResults.hpp"
#include "wx/DLGEditorPanel.hpp"
#include <wx/slider.h>
#include "AreaControls.hpp"
#include "ModuleControls.hpp"
#include "ModulePackage.hpp"
#include "ObjectClipboard.hpp"
#include "ObjectGroups.hpp"
#include <wx/simplebook.h>
#include "BlueprintEditor.hpp"
#include "ItemData.hpp"
#include "TemplateEditor.hpp"
#include "CameraControls.hpp"
#include "GitProperties.hpp"
#include "wx/GFFEditorPanel.hpp"
#include "wx/ModelCanvas.hpp"
#include "core/GameResourceSession.hpp"
#include "core/Engine2DA.hpp"
#include "core/RoomEditing.hpp"
#include "core/ModelTransform.hpp"
#include <twoda/TwoDAFile.hpp>
#include "NeoViewState.hpp"
#include "NeoSettings.hpp"
#include <neoshared/bif/LooseArchiveCatalog.hpp>
#include <neoshared/erf/Archive.hpp>
#include <wx/choice.h>
#include <wx/checklst.h>
#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/grid.h>
#include <wx/listbox.h>
#include <wx/listctrl.h>
#include <wx/notebook.h>
#include <wx/progdlg.h>
#include <wx/splitter.h>
#include <wx/scrolwin.h>
#include <wx/timer.h>
#include <wx/wrapsizer.h>
#include <wx/wx.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <fstream>
#include <map>
#include <set>

namespace neotoolkit {
namespace {
using neoshared::ResourceDocument;
using neomdl::model::Vec3;
using Clock=std::chrono::steady_clock;
using Key=std::pair<std::string,std::uint16_t>;
using ByteSnapshot=std::shared_ptr<const std::vector<std::uint8_t>>;
constexpr std::uint16_t kAre=2012,kIfo=2014,kGit=2023,kWok=2016,kVis=3001;
constexpr float kDegrees=57.29577951308232f;
enum {ID_OpenModule=wxID_HIGHEST+24000,ID_ModuleAssets,ID_RefreshArea,
      ID_SaveResources,ID_SaveModule,ID_FrameArea,ID_FrameObject,ID_DuplicateObject,ID_DeleteObject,ID_SceneReport,ID_AddObject,
      ID_ModuleUndo,ID_ModuleRedo,ID_RedrawTrigger,ID_FinishPolygon,ID_CancelPolygon,ID_PackageModule,ID_EditBlueprint,
      ID_PlaceArrival,ID_LinkTransition,ID_UpdateArchive,ID_ParentArchive,ID_InstanceOverrides,ID_SaveArea,
      ID_GitProperties,ID_EncounterSpawns,ID_ReplaceTemplate,ID_ViewGff,ID_FindInstance,ID_DisplayFilters,ID_EditPlacement,ID_CommonProperties,ID_AddPalette,ID_Inventory,ID_Conversation,
      ID_ModuleMenu,ID_ObjectMenu,ID_ViewMenu,ID_PreviewMenu,ID_CopyObjects,ID_CutObjects,ID_PasteObjects,
      ID_PreviewObject,ID_AuditionSound,ID_StopSound,ID_RestorePreviews,ID_SaveGroup,ID_ModuleHistory,
      ID_ViewInspector,ID_ViewPalette,ID_ViewResults,ID_FocusViewport,ID_ResetLayout};

bool editableResource(std::uint16_t type) {return type==kAre||type==kIfo||type==kGit;}
Key resourceKey(const ResourceDocument& source) {
    return {neomdl::resourceKey(neoshared::pathToUtf8(neoshared::pathFromUtf8(source.fileName).stem())),source.type};
}
std::string decimal(float value) {return wxString::Format("%.9g",double(value)).ToStdString();}
using Fields=std::map<std::string,const neogff::GffField*>;
Fields fieldsOf(const neogff::GffStruct& record) {
    Fields fields;for(const auto& field:record.allFields())fields.emplace(field->GetLabel(),field.get());return fields;
}
template<class T> const T* typed(const Fields& fields,const std::string& name) {
    const auto found=fields.find(name);
    return found==fields.end()?nullptr:dynamic_cast<const T*>(found->second);
}
float scalar(const Fields& fields,const std::string& name) {
    const auto* value=typed<neogff::GffFloatField>(fields,name);return value?value->value:0.0f;
}
Vec3 entryDirection(const Fields& fields) {
    const auto* y=typed<neogff::GffFloatField>(fields,"Mod_Entry_Dir_Y");
    return y?Vec3{scalar(fields,"Mod_Entry_Dir_X"),y->value,0}:Vec3{1,0,0};
}
void setField(neogff::GffStruct& record,std::unique_ptr<neogff::GffField> value) {
    auto& fields=record.allFields();
    const auto found=std::find_if(fields.begin(),fields.end(),[&](const auto& field){return field->GetLabel()==value->GetLabel();});
    if(found==fields.end())record.AddField(std::move(value));else *found=std::move(value);
}

std::vector<std::uint8_t> fieldBytes(const neogff::GffField* field) {
    if(!field)return {};
    neogff::GffModel model;model.newFile("UTC");model.gff().root()->AddField(field->Clone());return model.gff().SaveBytes();
}
std::string fieldDescription(const neogff::GffField* field) {
    if(!field)return "(absent)";
    neogff::GffModel model;model.newFile("UTC");model.gff().root()->AddField(field->Clone());
    std::string result;for(const auto& row:model.rows())result+=row.path+" ["+row.type+"]: "+row.value+"\n";return result;
}
bool placementField(const std::string& label) {
    static const std::set<std::string> fields{"ObjectId","TemplateResRef","ResRef","InventoryRes","EquippedRes","Tag",
        "X","Y","Z","XPosition","YPosition","ZPosition","XOrientation","YOrientation","ZOrientation","Bearing","Position","Orientation",
        "Geometry","SpawnPointList","LinkedTo","LinkedToModule","LinkedToFlags","TransitionDestin","UseTweakColor","TweakColor","GeneratedType"};
    return fields.count(label)!=0;
}
bool commonAuthoringField(const std::string& label) {
    static const std::set<std::string> fields{"Tag","Conversation","Plot","Static","Useable","HasInventory","FactionID","Faction",
        "Lockable","Locked","OpenLockDC","CloseLockDC","KeyRequired","KeyName","AutoRemoveKey","Hardness","Min1HP",
        "TrapDetectable","TrapDisarmable","TrapDetectDC","DisarmDC","TrapFlag","TrapOneShot","TrapType","Active","PlayerOnly",
        "MaxCreatures","RecCreatures","Respawns","Reset","ResetTime","DifficultyIndex","SpawnOption","Volume","VolumeVrtn",
        "Positional","Looping","Random","Continuous","RandomPosition","Hours","Times","Interval","IntervalVrtn","MinDistance","MaxDistance",
        "HasMapNote","MapNoteEnabled","StackSize","MarkUp","MarkDown","BuySellFlag","GoodEvil","PerceptionRange","UseTweakColor","TweakColor"};
    return fields.count(label)||label.rfind("On",0)==0||label.rfind("Script",0)==0;
}

std::shared_ptr<const ObjectClipboard> objectClipboard;

struct Resource {
    ResourceDocument source;
    neogff::GffModel* model{};
    ByteSnapshot snapshot=std::make_shared<const std::vector<std::uint8_t>>(source.bytes);
};
struct Placement {
    std::string identity,path,list,label;
    std::size_t index{};
    Vec3 position;
    enum class Coordinates {Short,Long,Vector,Entry} coordinates;
    enum class Rotation {None,Bearing,Direction,Entry} rotation{Rotation::None};
    float heading{};
};
struct EncounterSpatial {
    std::unique_ptr<neogff::GffList> geometry,spawns;
    Vec3 origin{};bool inheritedGeometry{};
    void rebase(Vec3 position) {
        if(inheritedGeometry&&geometry)for(auto& point:geometry->allStructs()) {
            const auto fields=fieldsOf(*point);const char* labels[]={"X","Y","Z"};
            const float source[]={origin.x,origin.y,origin.z},target[]={position.x,position.y,position.z};
            for(std::size_t axis=0;axis<3;++axis)setField(*point,std::make_unique<neogff::GffFloatField>(labels[axis],source[axis]+scalar(fields,labels[axis])-target[axis]));
        }
        origin=position;inheritedGeometry=false;
    }
    void materialize(neogff::GffStruct& record,Vec3 position) {
        rebase(position);
        if(geometry)setField(record,std::move(geometry));
        if(spawns)setField(record,std::move(spawns));
    }
};
struct Preview {
    neomdl::AreaScene scene;
    std::shared_ptr<neomdl::GameResourceSession> session;
};
struct EditState {
    std::map<Key,ByteSnapshot> bytes;
    std::map<Key,ByteSnapshot> walkmeshes;
    std::map<Key,ResourceDocument> templates;
    std::map<std::string,std::string> imports;
    std::map<Key,neomdl::ResourceResolver> origins;
    std::map<std::string,ModulePackageInput> inlineSources;
    std::string area,path,identity,action;
    std::set<std::string> selection;
    bool preview{true};
};

void writeResource(const std::filesystem::path& directory,const ResourceDocument& source) {
    std::ofstream output;output.exceptions(std::ios::failbit|std::ios::badbit);
    output.open(directory/neoshared::pathFromUtf8(source.fileName),std::ios::binary|std::ios::trunc);
    output.write(reinterpret_cast<const char*>(source.bytes.data()),source.bytes.size());
}

std::shared_ptr<neomdl::GameResourceSession> openModuleAssets(const neoshared::game::GameInstall& installation,const std::string& module,const neoshared::bif::JobControl& job={},std::shared_ptr<const neoshared::bif::ModFolder> mod={}) {
    neomdl::GameResourceSession base;std::string error;
    if(!base.open(installation,error,job,std::move(mod)))throw std::runtime_error(error);
    const auto modules=base.modules();const auto found=std::find_if(modules.begin(),modules.end(),[&](const auto& candidate){return neomdl::resourceKey(candidate.name)==module;});
    if(found==modules.end())throw std::runtime_error("The installation has no module scope named "+module+".");
    auto session=std::make_shared<neomdl::GameResourceSession>();
    if(!session->openModule(base,*found,error,job))throw std::runtime_error(error);
    return session;
}

class ModuleEditor final : public ModuleEditorPanel {
public:
    ModuleEditor(wxWindow* parent,neomodules::Context context,bool transitionDestination=false,GameResources games={},std::function<void(const std::filesystem::path&)> open={})
        : ModuleEditorPanel(parent,std::move(context)),transitionDestination_(transitionDestination),games_(std::move(games)),openModule_(std::move(open)),timer_(this) {
        auto* root=new wxBoxSizer(wxVERTICAL);
        auto* tools=new wxWrapSizer(wxHORIZONTAL);
        const std::pair<int,const char*> actions[]={{ID_ModuleMenu,"Module..."},{ID_AddObject,"Palette"},
            {ID_FindInstance,"Find..."},{ID_ModuleUndo,"Undo"},{ID_ModuleRedo,"Redo"},{ID_ViewMenu,"View..."},{ID_PreviewMenu,"Preview..."}};
        for(const auto& action:actions)tools->Add(new wxButton(this,action.first,action.second),0,wxALL,3);
        root->Add(tools,0,wxEXPAND|wxALL,4);
        sourceLabel_=new wxStaticText(this,wxID_ANY,"Open a RIM/MOD archive or loose GIT, ARE or IFO resource.");
        root->Add(sourceLabel_,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,8);
        resultsSplit_=new wxSplitterWindow(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
        outer_=new wxSplitterWindow(resultsSplit_,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
        auto* inspector=new wxPanel(outer_);
        auto* sidebar=new wxBoxSizer(wxVERTICAL);
        sidebar->Add(new wxStaticText(inspector,wxID_ANY,"Preview game"),0,wxALL,6);
        gameChoice_=new wxChoice(inspector,wxID_ANY);
        gameChoice_->Append("Knights of the Old Republic (K1)");gameChoice_->Append("The Sith Lords (K2)");gameChoice_->SetSelection(1);
        sidebar->Add(gameChoice_,0,wxEXPAND|wxLEFT|wxRIGHT,6);
        sidebar->Add(new wxStaticText(inspector,wxID_ANY,"Area"),0,wxALL,6);
        areas_=new wxChoice(inspector,wxID_ANY);
        sidebar->Add(areas_,0,wxEXPAND|wxLEFT|wxRIGHT,6);
        objectTabs_=new wxNotebook(inspector,wxID_ANY);
        auto* objectPage=new wxScrolledWindow(objectTabs_);objectPage->SetScrollRate(0,FromDIP(12));auto* objectBox=new wxBoxSizer(wxVERTICAL);
        objectBox->Add(new wxStaticText(objectPage,wxID_ANY,"GIT objects / module entry"),0,wxALL,6);
        objects_=new wxListBox(objectPage,wxID_ANY,wxDefaultPosition,wxDefaultSize,0,nullptr,wxLB_EXTENDED);
        objects_->SetMinSize(FromDIP(wxSize(-1,110)));
        objects_->SetToolTip("Ctrl-click or Shift-click to select several objects. Shift-click in the viewport toggles an object in the selection.");
        objectBox->Add(objects_,1,wxEXPAND|wxLEFT|wxRIGHT,6);
        auto* fields=new wxFlexGridSizer(2,4,6);fields->AddGrowableCol(1);
        const char* names[]={"X","Y","Z","Heading (degrees)"};
        for(std::size_t i=0;i<4;++i) {
            fields->Add(new wxStaticText(objectPage,wxID_ANY,names[i]),0,wxALIGN_CENTER_VERTICAL);
            transform_[i]=new wxTextCtrl(objectPage,wxID_ANY);
            transform_[i]->SetToolTip(i<3?"Position of this placed object in the module, in game units.":"Facing in degrees. The editor stores the required bearing or direction vector for this object type.");
            fields->Add(transform_[i],1,wxEXPAND);
        }
        objectBox->Add(fields,0,wxEXPAND|wxALL,6);
        apply_=new wxButton(objectPage,wxID_ANY,"Apply transform");
        objectBox->Add(apply_,0,wxLEFT|wxRIGHT|wxBOTTOM,6);
        auto* objectTools=new wxWrapSizer(wxHORIZONTAL);
        for(const auto& action:std::vector<std::pair<int,const char*>>{{ID_FrameObject,"Frame"},
                {ID_EditPlacement,"Properties..."},{ID_DuplicateObject,"Duplicate"},{ID_DeleteObject,"Delete"},{ID_ObjectMenu,"More..."}})
            objectTools->Add(new wxButton(objectPage,action.first,action.second),0,wxALL,3);
        objectBox->Add(objectTools,0,wxEXPAND|wxALL,3);objectPage->SetSizer(objectBox);
        objectSource_=new wxStaticText(objectPage,wxID_ANY,"Select an object to see where its properties load from.");
        objectSource_->Wrap(FromDIP(195));objectBox->Add(objectSource_,0,wxEXPAND|wxALL,6);
        objectTabs_->AddPage(objectPage,"Objects");
        AreaControls::Actions areaActions;
        areaActions.edit=[this](const std::string& label,bool preview,const std::function<void(neogff::GffModel&)>& edit){
            rememberSelection();auto& resource=resources_.at({controlsArea_,kAre});const auto before=resource.snapshot;
            try {edit(*resource.model);stage(resource);}
            catch(...) {
                resource.model->gff().LoadBytes(*before);updateDirty();refreshAreaControls();fields_->refreshActiveDocument();throw;
            }
            selecting_=true;fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();selecting_=false;
            refreshAreaControls();updateDirty();recordEdit("Edit area "+label,preview);
            if(preview&&before!=resource.snapshot)requestPreview();
        };
        areaActions.preview=[this]{try {applyAreaPreviewPhase();}catch(const std::exception& e){wxui::showError(this,e);}};
        areaActions.save=[this]{try {saveArea();}catch(const std::exception& e){wxui::showError(this,e);}};
        areaActions.viewGff=[this]{
            if(!split_->IsSplit())fields_->activateResource(resources_.at({areaName(),kAre}).source.identity);
            showFields(!split_->IsSplit());
        };
        areaActions.viewOverrides=[this]{try {editGitSettings();}catch(const std::exception& e){wxui::showError(this,e);}};
        areaActions.resources=[this]{return moduleResources();};
        areaActions.tlkPath=[this]{return session_?session_->installation()->tlkPath:std::filesystem::path{};};
        areaControls_=new AreaControls(objectTabs_,std::move(areaActions));
        objectTabs_->AddPage(areaControls_,"Area");
        moduleControls_=new ModuleControls(objectTabs_,[this](const std::string& path,const std::string& type,const std::string& value,const std::string& label){
            rememberSelection();auto& resource=resources_.at({"module",kIfo});
            const auto field=path.substr(0,path.find('('));
            if(!resource.model->gff().root()->GetFieldByLabel(field))resource.model->addField({},field,type,type=="CExoLocString"?"-1":value);
            resource.model->setValue(path,value);stage(resource);
            selecting_=true;fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();fields_->selectField(path);selecting_=false;
            rebuildObjects();refreshModuleControls();recordEdit("Edit module "+label);requestPreview();
        },[this](ModuleControls::AreaAction action,std::size_t index,const std::string& name){editModuleAreaList(action,index,name);},
        [this](const std::string& field){
            if(!applyPendingHistoryFields())return;
            auto& resource=resources_.at({"module",kIfo});
            const auto* source=resource.model->gff().root()->GetFieldByLabel(field);
            const auto current=source?dynamic_cast<const neogff::GffLocalizedStringField&>(*source):neogff::GffLocalizedStringField(field,0xffffffffu);
            neoloc::Context context{game_==neomdl::model::GameVersion::Kotor1?neoloc::Game::Kotor1:neoloc::Game::Kotor2,&resource.model->tlk(),session_?session_->installation()->tlkPath:std::filesystem::path{},moduleResources()};
            if(auto value=neoloc::edit(this,wxui::toWx(field),current,std::move(context))) {
                rememberSelection();neoloc::assign(*resource.model,field,*value);stage(resource);
                selecting_=true;fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();selecting_=false;
                refreshModuleControls();recordEdit("Edit module "+field,false);
            }
        });
        objectTabs_->AddPage(moduleControls_,"Module");
        CameraControls::Actions cameraActions;
        cameraActions.direction=[this](float yaw,float pitch){canvas_->setViewerOrientation(yaw,pitch);updateActions();};
        cameraActions.select=[this](std::size_t index){selectObject(findPlacement("CameraList\\"+std::to_string(index)),true);rememberSelection();};
        cameraActions.preview=[this](std::optional<neomdl::AreaCameraRecord> camera){previewCamera(std::move(camera));};
        cameraActions.edit=[this](const neomdl::AreaCameraRecord& camera){editCamera(camera);};
        cameraActions.add=[this]{addCamera();};
        cameraControls_=new CameraControls(objectTabs_,std::move(cameraActions));objectTabs_->AddPage(cameraControls_,"Cameras");
        walkmeshPage_=new wxScrolledWindow(objectTabs_);walkmeshPage_->SetScrollRate(0,FromDIP(10));auto* walkmeshBox=new wxBoxSizer(wxVERTICAL);
        showWalkmesh_=new wxCheckBox(walkmeshPage_,wxID_ANY,"Show walkmesh");showWalkmesh_->SetValue(true);
        xrayWalkmesh_=new wxCheckBox(walkmeshPage_,wxID_ANY,"Show through room geometry");
        walkmeshBox->Add(showWalkmesh_,0,wxALL,5);walkmeshBox->Add(xrayWalkmesh_,0,wxALL,5);
        walkmeshBox->Add(new wxStaticText(walkmeshPage_,wxID_ANY,"Room"),0,wxALL,5);
        walkmeshRooms_=new wxChoice(walkmeshPage_,wxID_ANY);walkmeshRooms_->Append("All rooms");walkmeshRooms_->SetSelection(0);
        walkmeshBox->Add(walkmeshRooms_,0,wxEXPAND|wxALL,5);
        walkmeshTool_=new wxChoice(walkmeshPage_,wxID_ANY);walkmeshTool_->Append("Select faces");walkmeshTool_->Append("Paint faces");walkmeshTool_->Append("Move vertices");walkmeshTool_->SetSelection(0);
        walkmeshBox->Add(walkmeshTool_,0,wxEXPAND|wxALL,5);
        walkmeshBox->Add(new wxStaticText(walkmeshPage_,wxID_ANY,"Paint material"),0,wxALL,5);
        walkmeshMaterial_=new wxChoice(walkmeshPage_,wxID_ANY);walkmeshBox->Add(walkmeshMaterial_,0,wxEXPAND|wxALL,5);
        walkmeshSwatch_=new wxPanel(walkmeshPage_,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(-1,12)));walkmeshBox->Add(walkmeshSwatch_,0,wxEXPAND|wxALL,5);
        walkmeshMaterialInfo_=new wxStaticText(walkmeshPage_,wxID_ANY,"Load game resources for surfacemat.2da.");walkmeshMaterialInfo_->Wrap(FromDIP(195));
        walkmeshBox->Add(walkmeshMaterialInfo_,0,wxEXPAND|wxALL,5);
        auto* selectionTools=new wxWrapSizer(wxHORIZONTAL);
        applyWalkmesh_=new wxButton(walkmeshPage_,wxID_ANY,"Apply to selected");selectionTools->Add(applyWalkmesh_,0,wxALL,3);
        sameWalkmesh_=new wxButton(walkmeshPage_,wxID_ANY,"Select matching");selectionTools->Add(sameWalkmesh_,0,wxALL,3);
        auto* clearFaces=new wxButton(walkmeshPage_,wxID_ANY,"Clear selection");selectionTools->Add(clearFaces,0,wxALL,3);
        faceVertices_=new wxButton(walkmeshPage_,wxID_ANY,"Vertices of selected faces");selectionTools->Add(faceVertices_,0,wxALL,3);
        walkmeshBox->Add(selectionTools,0,wxEXPAND);saveWalkmesh_=new wxButton(walkmeshPage_,wxID_ANY,"Save WOK...");walkmeshBox->Add(saveWalkmesh_,0,wxEXPAND|wxALL,5);
        walkmeshBox->Add(new wxStaticText(walkmeshPage_,wxID_ANY,"Selected vertex center (world XYZ)"),0,wxALL,5);
        auto* vertexFields=new wxFlexGridSizer(2,4,6);vertexFields->AddGrowableCol(1);
        const char* axisNames[]={"X","Y","Z"};
        for(std::size_t i=0;i<3;++i) {vertexFields->Add(new wxStaticText(walkmeshPage_,wxID_ANY,axisNames[i]),0,wxALIGN_CENTER_VERTICAL);vertexPosition_[i]=new wxTextCtrl(walkmeshPage_,wxID_ANY);vertexFields->Add(vertexPosition_[i],1,wxEXPAND);}
        walkmeshBox->Add(vertexFields,0,wxEXPAND|wxALL,5);applyVertices_=new wxButton(walkmeshPage_,wxID_ANY,"Apply vertex position");walkmeshBox->Add(applyVertices_,0,wxEXPAND|wxALL,5);
        walkmeshInfo_=new wxStaticText(walkmeshPage_,wxID_ANY,"Load a 3D area to edit its walkmeshes.");walkmeshInfo_->Wrap(FromDIP(195));walkmeshBox->Add(walkmeshInfo_,0,wxEXPAND|wxALL,5);
        auto* walkmeshHelp=new wxStaticText(walkmeshPage_,wxID_ANY,
            "Click or box-select faces/vertices; Shift adds or toggles. Paint mode paints faces under the cursor. Move vertices uses the XYZ gizmo or center fields. Grid snapping applies. Alt-drag orbits, right-drag pans; Esc cancels.\n\nChoose a room for Save WOK. Save resources and Package MOD include all loaded walkmeshes.");
        walkmeshHelp->Wrap(FromDIP(195));walkmeshBox->Add(walkmeshHelp,0,wxEXPAND|wxALL,5);walkmeshPage_->SetSizer(walkmeshBox);objectTabs_->AddPage(walkmeshPage_,"Walkmesh");
        roomsPage_=new wxScrolledWindow(objectTabs_);roomsPage_->SetScrollRate(0,FromDIP(10));auto* roomsBox=new wxBoxSizer(wxVERTICAL);
        roomsBox->Add(new wxStaticText(roomsPage_,wxID_ANY,"Room (LYT index and name)"),0,wxALL,5);
        roomChoice_=new wxChoice(roomsPage_,wxID_ANY);roomsBox->Add(roomChoice_,0,wxEXPAND|wxALL,5);
        previewVisibility_=new wxCheckBox(roomsPage_,wxID_ANY,"Preview visibility from this room");roomsBox->Add(previewVisibility_,0,wxALL,5);
        frameRoom_=new wxButton(roomsPage_,wxID_ANY,"Frame room");roomsBox->Add(frameRoom_,0,wxEXPAND|wxALL,5);
        moveRoom_=new wxCheckBox(roomsPage_,wxID_ANY,"Move room with gizmo");roomsBox->Add(moveRoom_,0,wxALL,5);
        auto* roomFields=new wxFlexGridSizer(2,4,6);roomFields->AddGrowableCol(1);
        for(std::size_t i=0;i<3;++i) {roomFields->Add(new wxStaticText(roomsPage_,wxID_ANY,wxString("LYT ")+axisNames[i]),0,wxALIGN_CENTER_VERTICAL);roomPosition_[i]=new wxTextCtrl(roomsPage_,wxID_ANY);roomFields->Add(roomPosition_[i],1,wxEXPAND);}
        roomsBox->Add(roomFields,0,wxEXPAND|wxALL,5);
        moveRoomObjects_=new wxCheckBox(roomsPage_,wxID_ANY,"Carry contained positions and facing");moveRoomObjects_->SetValue(true);moveRoomObjects_->SetToolTip("Includes the module entry, camera orientation, trigger/encounter footprints and encounter spawn points. Placed objects keep their model shapes.");roomsBox->Add(moveRoomObjects_,0,wxALL,5);
        applyRoom_=new wxButton(roomsPage_,wxID_ANY,"Apply room position");roomsBox->Add(applyRoom_,0,wxEXPAND|wxALL,5);
        roomsBox->Add(new wxStaticText(roomsPage_,wxID_ANY,"Rotation / flip pivot"),0,wxALL,5);
        roomPivot_=new wxChoice(roomsPage_,wxID_ANY);roomPivot_->Append("Room origin (LYT)");roomPivot_->Append("Room center");roomPivot_->SetSelection(0);roomsBox->Add(roomPivot_,0,wxEXPAND|wxALL,5);
        roomAngle_=new wxTextCtrl(roomsPage_,wxID_ANY,"90");roomAngle_->SetToolTip("Relative counterclockwise rotation in degrees around world Z.");roomsBox->Add(new wxStaticText(roomsPage_,wxID_ANY,"Rotate by (degrees)"),0,wxALL,5);roomsBox->Add(roomAngle_,0,wxEXPAND|wxALL,5);
        auto* roomTransforms=new wxWrapSizer(wxHORIZONTAL);
        const char* roomTransformLabels[]={"Rotate room","Flip X","Flip Y"};
        for(unsigned i=0;i<3;++i) {transformRoom_[i]=new wxButton(roomsPage_,wxID_ANY,roomTransformLabels[i]);roomTransforms->Add(transformRoom_[i],0,wxALL,3);}
        roomsBox->Add(roomTransforms,0,wxEXPAND);
        auto* saveRoom=new wxButton(roomsPage_,wxID_ANY,"Save room edits...");roomsBox->Add(saveRoom,0,wxEXPAND|wxALL,5);
        roomsBox->Add(new wxStaticText(roomsPage_,wxID_ANY,"WOK boundary connections"),0,wxALL,5);
        roomEdges_=new wxListCtrl(roomsPage_,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(-1,170)),wxLC_REPORT|wxLC_SINGLE_SEL);
        roomEdges_->InsertColumn(0,"Face/edge",wxLIST_FORMAT_LEFT,FromDIP(65));roomEdges_->InsertColumn(1,"Target",wxLIST_FORMAT_LEFT,FromDIP(110));roomEdges_->InsertColumn(2,"State",wxLIST_FORMAT_LEFT,FromDIP(100));
        roomsBox->Add(roomEdges_,0,wxEXPAND|wxALL,5);
        roomEdgeInfo_=new wxStaticText(roomsPage_,wxID_ANY,"Select a boundary edge in the list or viewport.");roomEdgeInfo_->Wrap(FromDIP(195));roomsBox->Add(roomEdgeInfo_,0,wxEXPAND|wxALL,5);
        auto* edgeTools=new wxWrapSizer(wxHORIZONTAL);frameEdge_=new wxButton(roomsPage_,wxID_ANY,"Frame edge");inspectNeighbor_=new wxButton(roomsPage_,wxID_ANY,"Inspect neighbor");
        edgeTools->Add(frameEdge_,0,wxALL,3);edgeTools->Add(inspectNeighbor_,0,wxALL,3);roomsBox->Add(edgeTools,0,wxEXPAND);
        xrayConnections_=new wxCheckBox(roomsPage_,wxID_ANY,"Show edges through geometry");xrayConnections_->SetValue(true);roomsBox->Add(xrayConnections_,0,wxALL,5);
        roomsBox->Add(new wxStaticText(roomsPage_,wxID_ANY,"Rooms sharing visibility (VIS)"),0,wxALL,5);
        visibleRooms_=new wxCheckListBox(roomsPage_,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(-1,160)));roomsBox->Add(visibleRooms_,0,wxEXPAND|wxALL,5);
        visibilityInfo_=new wxStaticText(roomsPage_,wxID_ANY,"Load a 3D area to edit room visibility.");visibilityInfo_->Wrap(FromDIP(195));roomsBox->Add(visibilityInfo_,0,wxEXPAND|wxALL,5);
        saveVisibility_=new wxButton(roomsPage_,wxID_ANY,"Save VIS...");roomsBox->Add(saveVisibility_,0,wxEXPAND|wxALL,5);
        auto* roomHelp=new wxStaticText(roomsPage_,wxID_ANY,"Move rooms with XYZ fields or the gizmo. Rotate by a relative angle around world Z, or reflect X/Y around the chosen pivot. Room geometry and WOK are saved together. Contained positions and facing can follow; objects keep their model shapes.\n\nContained objects are identified from the room walkmesh. Save room edits exports the coordinated resources. Room indices, connections and VIS membership are retained; inspect gaps after transforms.\n\nClick an edge to inspect it; drag to orbit. Double-click a connection to inspect its neighbor.\n\nGray: boundary. Green: aligned return link. Amber: gap or missing return link. Red: target unavailable. Yellow: selected edge; cyan: closest target edge.\n\nVIS checks apply to both rooms. Save resources and Package MOD include room and VIS edits.");
        roomHelp->Wrap(FromDIP(195));roomsBox->Add(roomHelp,0,wxEXPAND|wxALL,5);roomsPage_->SetSizer(roomsBox);objectTabs_->AddPage(roomsPage_,"Rooms / VIS");
        sidebar->Add(objectTabs_,1,wxEXPAND|wxTOP,6);
        inspector->SetSizer(sidebar);
        auto* paletteSplit=new wxSplitterWindow(outer_,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
        split_=new wxSplitterWindow(paletteSplit,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
        auto* paletteHost=new wxPanel(paletteSplit);auto* paletteBox=new wxBoxSizer(wxVERTICAL);
        paletteMode_=new wxChoice(paletteHost,wxID_ANY);paletteMode_->Append("Blueprints");paletteMode_->Append("Saved groups");paletteMode_->SetSelection(0);
        paletteBox->Add(paletteMode_,0,wxEXPAND|wxALL,5);palettePages_=new wxSimplebook(paletteHost);
        palette_=new ObjectPalette(palettePages_);palette_->setPaintPalette();palettePages_->AddPage(palette_,"Blueprints");
        groups_=new ObjectGroups(palettePages_,[this]{saveGroup();});palettePages_->AddPage(groups_,"Saved groups");
        paletteBox->Add(palettePages_,1,wxEXPAND);paletteHost->SetSizer(paletteBox);
        auto* viewport=new wxPanel(split_);auto* viewBox=new wxBoxSizer(wxVERTICAL);
        auto* gizmoTools=new wxWrapSizer(wxHORIZONTAL);
        gizmoTools->Add(new wxStaticText(viewport,wxID_ANY,"Tool"),0,wxALIGN_CENTER_VERTICAL|wxALL,6);
        gizmoTool_=new wxChoice(viewport,wxID_ANY);
        for(const auto* tool:{"Select (Q)","Move (W)","Rotate (E)","Polygon vertices (R)"})gizmoTool_->Append(tool);
        gizmoTool_->SetSelection(0);gizmoTools->Add(gizmoTool_,0,wxALL,4);
        gizmoTools->Add(new wxButton(viewport,ID_FinishPolygon,"Finish polygon"),0,wxALL,4);
        gizmoTools->Add(new wxButton(viewport,ID_CancelPolygon,"Cancel polygon"),0,wxALL,4);
        gizmoHint_=new wxStaticText(viewport,wxID_ANY,"Select an object, then choose Move or Rotate.",
            wxDefaultPosition,wxDefaultSize,wxST_ELLIPSIZE_END|wxST_NO_AUTORESIZE);
        gizmoHint_->SetMinSize(FromDIP(wxSize(100,-1)));
        viewBox->Add(gizmoTools,0,wxEXPAND);viewBox->Add(gizmoHint_,0,wxEXPAND|wxALL,6);
        auto* snaps=new wxWrapSizer(wxHORIZONTAL);
        snaps->Add(new wxStaticText(viewport,wxID_ANY,"Grid"),0,wxALIGN_CENTER_VERTICAL|wxALL,5);
        gridSnap_=new wxChoice(viewport,wxID_ANY);
        for(const auto* step:{"Off","0.1","0.25","0.5","1","2"})gridSnap_->Append(step);
        gridSnap_->SetSelection(0);snaps->Add(gridSnap_,0,wxALL,3);
        gridSnap_->SetToolTip("World units for placement, move handles and trigger vertices. Off preserves free movement.");
        snaps->Add(new wxStaticText(viewport,wxID_ANY,"Rotation (degrees)"),0,wxALIGN_CENTER_VERTICAL|wxALL,5);
        rotationSnap_=new wxChoice(viewport,wxID_ANY);
        for(const auto* step:{"Off","5","15","30","45","90"})rotationSnap_->Append(step);
        rotationSnap_->SetSelection(0);snaps->Add(rotationSnap_,0,wxALL,3);
        walkmeshSnap_=new wxCheckBox(viewport,wxID_ANY,"Walkmesh");snaps->Add(walkmeshSnap_,0,wxALIGN_CENTER_VERTICAL|wxALL,5);
        walkmeshSnap_->SetToolTip("Snap placement, XY movement and polygon vertices to walkable WOK faces. Z handles remain independent.");
        viewBox->Add(snaps,0,wxEXPAND);
        canvas_=new neomdl::ui::ModelCanvas(viewport);viewBox->Add(canvas_,1,wxEXPAND);viewport->SetSizer(viewBox);
        palette_->installDropTarget(canvas_,[this](wxPoint point){return dropObject(point);},[this]{return canPlaceObject();});
        createFields();
        split_->SetMinimumPaneSize(FromDIP(260));split_->SetSashGravity(1.0);
        fields_->Hide();split_->Initialize(viewport);
        paletteSplit->SetMinimumPaneSize(FromDIP(300));paletteSplit->SetSashGravity(1.0);
        paletteHost->Hide();paletteSplit->Initialize(split_);
        outer_->SetMinimumPaneSize(FromDIP(190));inspector->Hide();outer_->Initialize(paletteSplit);
        resultsTabs_=new wxNotebook(resultsSplit_,wxID_ANY);
        for(const bool verification:{false,true}) {
            EditorResultsPanel::Actions actions;
            actions.activate=[this,verification](std::size_t row){
                try {navigateResult(verification,row);}catch(const std::exception& e){wxui::showError(this,e);}
            };
            actions.refresh=[this,verification]{
                try {if(verification)verifyModule();else refreshFindInstances();}catch(const std::exception& e){wxui::showError(this,e);}
            };
            actions.close=[this]{showPane(ResultsPane,false);};
            auto*& panel=verification?verificationResults_:findResults_;
            panel=new EditorResultsPanel(resultsTabs_,verification?
                std::array<std::string,4>{"Category","Resource","Field / placement","Problem"}:
                std::array<std::string,4>{"Type","Blueprint","Area / placement","Tag / relationship"},
                verification?"Go to source":"Select and frame",std::move(actions));
            resultsTabs_->AddPage(panel,verification?"Verification":"Find instances");
        }
        historyPanel_=new wxPanel(resultsTabs_);auto* historyBox=new wxBoxSizer(wxVERTICAL);
        auto* historyTools=new wxBoxSizer(wxHORIZONTAL);
        historyRestore_=new wxButton(historyPanel_,wxID_ANY,"Restore selected");historyTools->Add(historyRestore_,0,wxALL,6);
        auto* hideHistory=new wxButton(historyPanel_,wxID_ANY,"Hide");historyTools->Add(hideHistory,0,wxALL,6);
        historyBox->Add(historyTools,0,wxEXPAND);
        historyList_=new wxListCtrl(historyPanel_,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxLC_REPORT|wxLC_SINGLE_SEL);
        historyList_->AppendColumn("Step",wxLIST_FORMAT_LEFT,FromDIP(65));
        historyList_->AppendColumn("Action",wxLIST_FORMAT_LEFT,FromDIP(600));
        historyList_->AppendColumn("State",wxLIST_FORMAT_LEFT,FromDIP(120));
        historyBox->Add(historyList_,1,wxLEFT|wxRIGHT|wxEXPAND,6);
        historyBox->Add(new wxStaticText(historyPanel_,wxID_ANY,
            "Double-click a step to restore it. New edits after undo replace later steps."),0,wxALL,6);
        historyPanel_->SetSizer(historyBox);resultsTabs_->AddPage(historyPanel_,"History");
        historyList_->Bind(wxEVT_LIST_ITEM_SELECTED,[this](wxListEvent&){updateHistoryAction();});
        historyList_->Bind(wxEVT_LIST_ITEM_DESELECTED,[this](wxListEvent&){updateHistoryAction();});
        historyList_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent&){restoreHistorySelection();});
        historyRestore_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){restoreHistorySelection();});
        hideHistory->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){showPane(ResultsPane,false);});
        updateHistoryAction();
        resultsTabs_->Hide();resultsSplit_->Initialize(outer_);
        resultsSplit_->SetMinimumPaneSize(FromDIP(160));resultsSplit_->SetSashGravity(1.0);
        root->Add(resultsSplit_,1,wxEXPAND);
        SetSizer(root);createModuleStatusBar(1);
        panes_={{{resultsSplit_,resultsTabs_,"Results",ID_ViewResults},
                 {outer_,inspector,"Inspector",ID_ViewInspector},
                 {paletteSplit,paletteHost,"Palette",ID_ViewPalette},
                 {split_,fields_,"GFF",ID_ViewGff}}};
        for(std::size_t i=0;i<panes_.size();++i) {
            auto& pane=panes_[i];const auto key=layoutKey(pane);
            pane.extent=transitionDestination_?paneDefaults_[i]:int(layoutSettings_.readDouble(key+"/Size",paneDefaults_[i]));
            const bool visible=i==InspectorPane||i==PalettePane;
            pane.visible=transitionDestination_?visible:layoutSettings_.readBool(key+"/Visible",visible);
            pane.splitter->Bind(wxEVT_SPLITTER_SASH_POS_CHANGED,[this,i](wxSplitterEvent& event){
                if(applyingLayout_||viewportFocus_)return;
                auto& pane=panes_[i];const auto size=pane.splitter->GetClientSize();
                const int position=event.GetSashPosition();
                pane.extent=ToDIP(i==InspectorPane?position:(i==ResultsPane?size.y:size.x)-position);
                if(!transitionDestination_)layoutSettings_.writeDouble(layoutKey(pane)+"/Size",pane.extent);
            });
        }
        staging_=neoshared::erf::make_unique_temp_directory(std::filesystem::temp_directory_path(),"NeoToolKit-module");
        neomdl::ui::RenderOptions options;options.previewTriggers=true;
        canvas_->setOptions(options);
        buildMenus();
        Bind(wxEVT_MENU,[this](wxCommandEvent& event){command(event);});
        Bind(wxEVT_BUTTON,[this](wxCommandEvent& event){command(event);});
        gameChoice_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){
            if(!areaControls_->applyPending()) {gameChoice_->SetSelection(game_==neomdl::model::GameVersion::Kotor1?0:1);return;}
            if(blueprintEditor_)blueprintEditor_->clear();
            cameraControls_->stopPreview();
            game_=gameChoice_->GetSelection()==0?neomdl::model::GameVersion::Kotor1:neomdl::model::GameVersion::Kotor2;
            invalidateResults();
            install_.reset();session_.reset();
            palette_->clear();paletteSession_.reset();groups_->clearContext();
            auto document=neomdl::ModelDocument::emptySceneDocument("module-editor:"+moduleName_,moduleName_,game_);
            canvas_->setDocument(document.get());document_=std::move(document);
            pathOwners_.clear();ownerPaths_.clear();previewCurrent_=false;refreshAreaControls();refreshCameraControls();requestPreview();
        });
        areas_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){
            const auto selectedArea=areaName();areas_->SetStringSelection(wxui::toWx(controlsArea_));
            if(!areaControls_->applyPending())return;
            areas_->SetStringSelection(wxui::toWx(selectedArea));
            cameraControls_->stopPreview();cameraControls_->load(nullptr,game_==neomdl::model::GameVersion::Kotor2);
            selectedPath_.clear();selectedPaths_.clear();pathOwners_.clear();ownerPaths_.clear();previewCurrent_=false;
            canvas_->clearArea();rebuildObjects();activateAreaResource();refreshAreaControls();rememberSelection();requestPreview();
        });
        objects_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent& event){
            selectedPaths_.clear();wxArrayInt indices;objects_->GetSelections(indices);
            for(const auto index:indices)if(objectSelectable(placements_.at(index)))selectedPaths_.insert(placements_.at(index).path);
            const auto active=selectedPaths_.count(placements_.at(event.GetInt()).path)?event.GetInt():selectedPaths_.empty()?wxNOT_FOUND:findPlacement(*selectedPaths_.begin());
            refreshObjectSelection(active,true);rememberSelection();
        });
        gizmoTool_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){
            placingArrival_=false;
            canvas_->cancelAreaPolygon();canvas_->cancelAreaGizmo();stopPainting();updateActions();
        });
        const auto snapping=[this](wxCommandEvent&){updateSnapping();};
        gridSnap_->Bind(wxEVT_CHOICE,snapping);rotationSnap_->Bind(wxEVT_CHOICE,snapping);walkmeshSnap_->Bind(wxEVT_CHECKBOX,snapping);
        objectTabs_->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED,[this](wxBookCtrlEvent& event){
            if(objectTabs_->GetCurrentPage()==walkmeshPage_||objectTabs_->GetCurrentPage()==roomsPage_||objectTabs_->GetCurrentPage()==cameraControls_)stopPainting();
            if(objectTabs_->GetCurrentPage()==walkmeshPage_||objectTabs_->GetCurrentPage()==roomsPage_) {cameraControls_->stopPreview();canvas_->useViewerCamera(false);}
            placingArrival_=false;canvas_->cancelAreaGizmo();canvas_->cancelWalkmeshStroke();configureWalkmesh();updateSnapping();updateActions();
            if(objectTabs_->GetCurrentPage()==roomsPage_)refreshRoomControls();
            event.Skip();
        });
        roomChoice_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){canvas_->cancelAreaGizmo();refreshRoomControls();updateActions();});
        moveRoom_->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent&){canvas_->cancelAreaGizmo();updateSnapping();updateActions();});
        applyRoom_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {
            const Vec3 position{neogff::ParseFloatDecimal(wxui::toStd(roomPosition_[0]->GetValue())),neogff::ParseFloatDecimal(wxui::toStd(roomPosition_[1]->GetValue())),neogff::ParseFloatDecimal(wxui::toStd(roomPosition_[2]->GetValue()))};
            commitRoomMove(position);
        }catch(const std::exception& e){wxui::showError(this,e);}});
        saveRoom->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {saveResources();}catch(const std::exception& e){wxui::showError(this,e);}});
        for(unsigned i=0;i<3;++i)transformRoom_[i]->Bind(wxEVT_BUTTON,[this,i](wxCommandEvent&){try {
            const auto degrees=i==0?neogff::ParseFloatDecimal(wxui::toStd(roomAngle_->GetValue())):0.0f;
            transformRoom(neomdl::planarTransform(degrees,i==1,i==2),i==0?"Rotate room":"Flip room");
        }catch(const std::exception& e){wxui::showError(this,e);}});
        previewVisibility_->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent&){configureRoomView();});
        xrayConnections_->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent&){configureRoomView();});
        roomEdges_->Bind(wxEVT_LIST_ITEM_SELECTED,[this](wxListEvent& event){selectRoomEdge(std::size_t(event.GetIndex()));});
        roomEdges_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent& event){selectRoomEdge(std::size_t(event.GetIndex()));inspectRoomNeighbor();});
        canvas_->Bind(neomdl::ui::EVT_ROOM_EDGE_PICKED,[this](wxCommandEvent& event){
            if(event.GetInt()<0)return;
            const auto index=event.GetInt();roomEdges_->SetItemState(index,wxLIST_STATE_SELECTED|wxLIST_STATE_FOCUSED,wxLIST_STATE_SELECTED|wxLIST_STATE_FOCUSED);
            roomEdges_->EnsureVisible(index);selectRoomEdge(std::size_t(index));
        });
        frameEdge_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){
            const auto& edge=roomConnections_.at(selectedRoomEdge_.value());
            const Vec3 center{(edge.first.x+edge.second.x)/2,(edge.first.y+edge.second.y)/2,(edge.first.z+edge.second.z)/2};
            const auto length=std::hypot(edge.first.x-edge.second.x,edge.first.y-edge.second.y,edge.first.z-edge.second.z);
            canvas_->framePosition(center,std::max(1.0f,length*2));
        });
        frameRoom_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){frameSelectedRoom();});
        inspectNeighbor_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){inspectRoomNeighbor();});
        visibleRooms_->Bind(wxEVT_CHECKLISTBOX,[this](wxCommandEvent& event){
            try {editRoomVisibility(visibilityTargets_.at(std::size_t(event.GetInt())),visibleRooms_->IsChecked(unsigned(event.GetInt())));}
            catch(const std::exception& e){refreshRoomControls();wxui::showError(this,e);}
        });
        saveVisibility_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {saveVisibility();}catch(const std::exception& e){wxui::showError(this,e);}});
        const auto walkmeshOptions=[this](wxCommandEvent&){canvas_->cancelAreaGizmo();configureWalkmesh();updateSnapping();updateActions();};
        showWalkmesh_->Bind(wxEVT_CHECKBOX,walkmeshOptions);xrayWalkmesh_->Bind(wxEVT_CHECKBOX,walkmeshOptions);
        walkmeshRooms_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){canvas_->cancelAreaGizmo();canvas_->setWalkmeshSelection({});canvas_->setWalkmeshVertices({});configureWalkmesh();updateActions();});
        walkmeshTool_->Bind(wxEVT_CHOICE,walkmeshOptions);walkmeshMaterial_->Bind(wxEVT_CHOICE,walkmeshOptions);
        canvas_->Bind(neomdl::ui::EVT_WALKMESH_EDIT,[this](neomdl::ui::WalkmeshEvent& event){
            try {editWalkmesh(event);}catch(const std::exception& e){canvas_->cancelWalkmeshStroke();wxui::showError(this,e);}
        });
        applyWalkmesh_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){
            try {
                paintedWalkmeshes_.clear();rebuildWalkmeshes_.clear();rememberSelection();
                for(const auto& face:canvas_->selectedWalkmeshFaces())paintWalkmeshFace(face);
                commitWalkmeshPaint();
            }catch(const std::exception& e){restoreWalkmeshes();wxui::showError(this,e);}
        });
        sameWalkmesh_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){
            std::set<neomdl::ui::WalkmeshFace> faces;const auto material=walkmeshMaterial_->GetSelection();
            for(const auto& layer:walkmeshLayers()) {
                if(walkmeshRooms_->GetSelection()>0&&layer.room!=wxui::toStd(walkmeshRooms_->GetStringSelection()))continue;
                for(std::size_t i=0;i<layer.mesh->faces.size();++i)
                    if(layer.mesh->faces[i].material==std::uint32_t(material))faces.emplace(layer.room,std::uint32_t(i));
            }
            canvas_->setWalkmeshSelection(std::move(faces));refreshWalkmeshInfo();
        });
        clearFaces->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){canvas_->setWalkmeshSelection({});canvas_->setWalkmeshVertices({});updateActions();});
        faceVertices_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){
            std::set<neomdl::ui::WalkmeshVertex> vertices;
            for(const auto& face:canvas_->selectedWalkmeshFaces())for(const auto index:walkmeshes_.at(face.first)->faces.at(face.second).vertices)vertices.emplace(face.first,index);
            canvas_->setWalkmeshVertices(std::move(vertices));walkmeshTool_->SetSelection(2);configureWalkmesh();updateSnapping();updateActions();
        });
        applyVertices_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {
            const Vec3 position{neogff::ParseFloatDecimal(wxui::toStd(vertexPosition_[0]->GetValue())),neogff::ParseFloatDecimal(wxui::toStd(vertexPosition_[1]->GetValue())),neogff::ParseFloatDecimal(wxui::toStd(vertexPosition_[2]->GetValue()))};
            neomdl::ui::AreaGizmoEvent event;event.phase=neomdl::ui::AreaGizmoPhase::Begin;event.position=vertexPivot();moveVertices(event);
            event.position=position;event.phase=neomdl::ui::AreaGizmoPhase::Preview;moveVertices(event);event.phase=neomdl::ui::AreaGizmoPhase::Commit;moveVertices(event);
        }catch(const std::exception& e){wxui::showError(this,e);}});
        saveWalkmesh_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {saveWalkmesh();}catch(const std::exception& e){wxui::showError(this,e);}});
        apply_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){
            try {applyTransform();} catch(const std::exception& e) {wxui::showError(this,e);}
        });
        canvas_->Bind(neomdl::ui::EVT_AREA_OWNER_PICKED,[this](wxCommandEvent& event){
            const auto found=ownerPaths_.find(wxui::toStd(event.GetString()));
            pickedObject(found==ownerPaths_.end()?wxNOT_FOUND:findPlacement(found->second),event.GetExtraLong()!=0);
        });
        paletteMode_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){
            stopPainting();palettePages_->SetSelection(paletteMode_->GetSelection());
            if(session_)setGroupResources();else groups_->clearContext();
            if(groupMode())canvas_->setAreaPlacementModels(groups_->models(),groups_->outlines());else canvas_->setAreaPlacementModel(palette_->previewModel());
            updateActions();
        });
        groups_->Bind(EVT_GROUP_CHANGED,[this](wxCommandEvent&){
            if(!groupMode())return;
            canvas_->setAreaPlacementModels(groups_->models(),groups_->outlines());
            if(painting()) {placingArrival_=false;canvas_->cancelAreaGizmo();objectTabs_->SetSelection(0);}
            updateActions();
        });
        palette_->Bind(EVT_OBJECT_PLACEMENT_MODE,[this](wxCommandEvent&){
            if(groupMode())return;
            if(painting()) {placingArrival_=false;canvas_->cancelAreaGizmo();objectTabs_->SetSelection(0);}
            else canvas_->setAreaPlacementPreview({});
            updateActions();
        });
        palette_->Bind(EVT_BLUEPRINT_PREVIEW,[this](wxCommandEvent&){if(!groupMode())canvas_->setAreaPlacementModel(palette_->previewModel());});
        palette_->Bind(EVT_BLUEPRINT_COPY,[this](wxCommandEvent&){try {copyBlueprint(false);}catch(const std::exception& e){wxui::showError(this,e);}});
        palette_->Bind(EVT_BLUEPRINT_USES,[this](wxCommandEvent&){try {findInstances(resourceKey(palette_->selectedBlueprint()));}catch(const std::exception& e){wxui::showError(this,e);}});
        palette_->Bind(EVT_BLUEPRINT_UPDATE,[this](wxCommandEvent&){try {updateInstances();}catch(const std::exception& e){wxui::showError(this,e);}});
        palette_->Bind(EVT_BLUEPRINT_NEW,[this](wxCommandEvent&){try {newBlueprint();}catch(const std::exception& e){wxui::showError(this,e);}});
        palette_->Bind(EVT_BLUEPRINT_EDIT,[this](wxCommandEvent&){try {
            if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
            stopPainting();const auto resolver=palette_->selectedResources();
            rememberSelection();const auto type=palette_->selectedType().value();
            const auto name=importTemplate(palette_->selectedBlueprint(),resolver);recordEdit("Import blueprint",false);showBlueprintPalette();palette_->selectBlueprint(name,type);
            auto current=moduleResources();auto& resource=openBlueprintResource(current(name,type).value(),resolver);
            blueprintKey_=resourceKey(resource.source);blueprintType_=resource.source.type;blueprintPath_.clear();showBlueprintEditor();
        }catch(const std::exception& e){wxui::showError(this,e);}});
        canvas_->Bind(neomdl::ui::EVT_AREA_GIZMO,[this](neomdl::ui::AreaGizmoEvent& event){gizmoChanged(event);});
        canvas_->Bind(neomdl::ui::EVT_AREA_MARKER_PICKED,[this](wxCommandEvent& event){
            pickedObject(findPlacement(wxui::toStd(event.GetString())),event.GetExtraLong()!=0);
        });
        canvas_->Bind(neomdl::ui::EVT_AREA_POLYGON,[this](neomdl::ui::AreaPolygonEvent& event){polygonChanged(event);});
        palette_->Bind(EVT_TRIGGER_POLYGON_REQUESTED,[this](wxCommandEvent&){
            try {objectTabs_->SetSelection(0);beginTriggerDrawing(true);}catch(const std::exception& e){wxui::showError(this,e);}
        });
        canvas_->Bind(wxEVT_LEFT_DOWN,[this](wxMouseEvent& event){
            contextClick_.reset();
            if(placingArrival_) {
                try {
                    auto point=canvas_->areaPlacementPoint(event.GetPosition());
                    if(point)point=canvas_->snappedAreaPoint(*point);
                    if(point) {placingArrival_=false;insertArrivalWaypoint(*point);}
                    else setModuleStatusText("No placement intersection for the selected surface and snapping settings.");
                } catch(const std::exception& e) {wxui::showError(this,e);}
            } else if(painting()&&!event.AltDown()) {canvas_->SetFocus();dropObject(event.GetPosition());}
            else event.Skip();
        });
        canvas_->Bind(wxEVT_RIGHT_DOWN,[this](wxMouseEvent& event){
            contextClick_.reset();
            if(placingArrival_) {placingArrival_=false;updateActions();}
            else if(painting())stopPainting();
            else {
                if(!event.LeftIsDown()&&!event.MiddleIsDown()&&!canvas_->areaGizmoDragging()&&
                        !canvas_->walkmeshDragging()&&!canvas_->areaPolygonDrawing()&&!canvas_->areaPolygonDragging())
                    contextClick_=event.GetPosition();
                event.Skip();
            }
        });
        canvas_->Bind(wxEVT_LEAVE_WINDOW,[this](wxMouseEvent& event){canvas_->setAreaPlacementPreview({});event.Skip();});
        canvas_->Bind(wxEVT_MOTION,[this](wxMouseEvent& event){
            if(contextClick_&&(std::abs(event.GetX()-contextClick_->x)>canvas_->FromDIP(4)||
                    std::abs(event.GetY()-contextClick_->y)>canvas_->FromDIP(4)))contextClick_.reset();
            event.Skip();
        });
        canvas_->Bind(wxEVT_RIGHT_UP,[this](wxMouseEvent& event){
            const auto point=contextClick_;contextClick_.reset();
            event.Skip();
            // Let the canvas release its camera-drag capture before opening a menu.
            if(point&&!event.LeftIsDown()&&!event.MiddleIsDown()&&
                    std::abs(event.GetX()-point->x)<=canvas_->FromDIP(4)&&std::abs(event.GetY()-point->y)<=canvas_->FromDIP(4))CallAfter([this,point=*point]{
                try {pendingMenu_=point;canvas_->pickAreaObject(point);}catch(const std::exception& e){wxui::showError(this,e);}
            });
        });
        canvas_->Bind(wxEVT_MOUSE_CAPTURE_LOST,[this](wxMouseCaptureLostEvent& event){
            contextClick_.reset();event.Skip();
        });
        canvas_->Bind(wxEVT_CHAR_HOOK,[this](wxKeyEvent& event){
            if(event.GetKeyCode()==WXK_ESCAPE) {
                if(placingArrival_) {placingArrival_=false;updateActions();}
                else if(painting())stopPainting();
                else if(canvas_->areaPolygonDrawing()||canvas_->areaPolygonDragging())canvas_->cancelAreaPolygon();
                else if(canvas_->areaGizmoDragging())canvas_->cancelAreaGizmo();
                else event.Skip();
            } else if(!event.HasAnyModifiers()&&!placingArrival_&&!painting()&&!canvas_->areaGizmoDragging()&&!canvas_->areaPolygonDrawing()&&
                !canvas_->areaPolygonDragging()&&!canvas_->freeFlyCameraActive()&&objectTabs_->GetCurrentPage()!=walkmeshPage_&&objectTabs_->GetCurrentPage()!=roomsPage_&&
                (event.GetKeyCode()=='Q'||event.GetKeyCode()=='W'||event.GetKeyCode()=='E'||event.GetKeyCode()=='R')) {
                gizmoTool_->SetSelection(event.GetKeyCode()=='Q'?0:event.GetKeyCode()=='W'?1:event.GetKeyCode()=='E'?2:3);updateActions();
            } else event.Skip();
        });
        Bind(wxEVT_UPDATE_UI,[this](wxUpdateUIEvent& e){e.Enable(canCopyObjects());},ID_CopyObjects);
        Bind(wxEVT_UPDATE_UI,[this](wxUpdateUIEvent& e){e.Enable(canCopyObjects());},ID_CutObjects);
        Bind(wxEVT_UPDATE_UI,[this](wxUpdateUIEvent& e){e.Enable(canPasteObjects());},ID_PasteObjects);
        Bind(wxEVT_CHAR_HOOK,[this](wxKeyEvent& e){
            if(e.GetKeyCode()==WXK_F11&&!e.HasAnyModifiers()) {focusViewport(!viewportFocus_);return;}
            if(e.ControlDown()&&!e.AltDown()&&!e.ShiftDown()&&(wxWindow::FindFocus()==canvas_||wxWindow::FindFocus()==objects_)) {
                const int id=e.GetKeyCode()=='C'?ID_CopyObjects:e.GetKeyCode()=='X'?ID_CutObjects:e.GetKeyCode()=='V'?int(ID_PasteObjects):int(wxID_NONE);
                if(id!=wxID_NONE) {if(id==ID_PasteObjects?canPasteObjects():canCopyObjects()) {wxCommandEvent action(wxEVT_MENU,id);command(action);}return;}
            }
            e.Skip();
        });
        Bind(wxEVT_TIMER,[this](wxTimerEvent&){tick();});timer_.Start(33);
        updateActions();
        CallAfter([this]{applyLayout();});
    }
    ~ModuleEditor() override {
        timer_.Stop();cancel_->store(true);soundCancel_->store(true);
        if(soundLoading_.valid())soundLoading_.wait();
        if(loading_.valid())loading_.wait();
        DestroyChildren();
        std::error_code error;std::filesystem::remove_all(staging_,error);
    }
    void setAppearance(bool dark,double scale) override {
        dark_=dark;scale_=scale;wxui::applyTheme(this,dark);neoview::applyFontScale(this,scale);
        fields_->setAppearance(dark,scale);
    }
    std::vector<std::filesystem::path> openPaths() const override {
        auto inputs=inputs_;
        if(parentArchive_)inputs.erase(std::remove_if(inputs.begin(),inputs.end(),[this](const auto& path){return neoshared::sameResourcePath(path,parentArchive_->sourcePath);}),inputs.end());
        return inputs;
    }
    bool activateResource(const std::string& identity) override {
        const auto found=identityKeys_.find(identity);
        if(found==identityKeys_.end())return false;
        const auto& key=found->second;
        if((key.second==kAre||key.second==kGit)&&key.first!=areaName()) {
            areas_->SetStringSelection(wxui::toWx(key.first));
            wxCommandEvent event(wxEVT_CHOICE,areas_->GetId());event.SetEventObject(areas_);
            areas_->GetEventHandler()->ProcessEvent(event);
        }
        if(key.second==kAre) {
            showPane(InspectorPane,true);
            objectTabs_->SetSelection(objectTabs_->FindPage(areaControls_));
        }
        return fields_->activateResource(identity);
    }
    void resourceContextChanged() override {
        if(!areaControls_->applyPending())return;
        if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
        invalidateResults();
        modFolder_=context_.captureModFolder();
        const auto gameSource=session_?session_->installation()->installPath/"chitin.key":sourcePath_;
        session_=games_?games_(moduleName_,gameSource):nullptr;
        hostResources_=session_?session_->resolver():captureHostResources();
        areaControls_->resourcesChanged();
        paletteSession_.reset();palette_->clear();groups_->clearContext();
        if(blueprintEditor_)blueprintEditor_->clear();
        requestPreview();
    }
    bool canClose() override {
        if(!areaControls_->applyPending())return false;
        if(blueprintEditor_&&!blueprintEditor_->applyPending())return false;
        canvas_->cancelWalkmeshStroke();
        canvas_->cancelAreaPolygon();
        canvas_->cancelAreaGizmo();
        requested_=false;cancel_->store(true);stopSoundPreview();
        if(loading_.valid()) {
            loading_.wait();loading_=std::future<Preview>{};canvas_->setLoading(false);
        }
        if(!dirty())return true;
        const auto answer=wxMessageBox(parentArchive_?"Update the parent archive with these edits before closing? The archive must then be saved.":"Save the edited module resources before closing?",
            "Unsaved module edits",wxYES_NO|wxCANCEL|wxICON_QUESTION,this);
        if(answer==wxCANCEL)return false;
        if(answer==wxNO)return true;
        try {return parentArchive_?updateArchive():saveResources();}catch(const std::exception& e) {wxui::showError(this,e);return false;}
    }
    bool openFile(const std::filesystem::path& input,bool installed=false) override {
        try {
            if(!canClose())return false;
            const auto path=std::filesystem::absolute(input);
            modFolder_=context_.captureModFolder();const auto modScope=neoshared::bif::ModFolder::moduleName(path);
            std::map<Key,Resource> resources;
            auto catalog=std::make_shared<neoshared::bif::LooseArchiveCatalog>();
            const auto extension=neomdl::resourceKey(neoshared::pathToUtf8(path.extension()));
            const bool archive=extension==".rim"||extension==".mod"||extension==".mzd";
            workingFiles_.clear();
            if(archive) {
                if(!catalog->openFiles(path.parent_path(),{path}))throw std::runtime_error(catalog->lastError());
                for(const auto& entry:catalog->resources())if(editableResource(entry.type)) {
                    auto source=readArchiveResource(*catalog,entry);
                    if(installed&&modFolder_&&modFolder_->shadows(entry.resref,entry.type,modScope))source=modFolder_->resolve(entry.resref,entry.type,modScope).value();
                    const auto key=resourceKey(source);
                    resources.emplace(key,Resource{std::move(source),{}});
                }
            } else {
                for(const auto& entry:std::filesystem::directory_iterator(path.parent_path())) {
                    const auto type=neoshared::bif::resourceTypeFromExtension(
                        neoshared::pathToUtf8(entry.path().extension()),neoshared::bif::GameProfile::KotOR);
                    if(!type||!editableResource(*type)||!entry.is_regular_file())continue;
                    ResourceDocument source{neomdl::resourceFileIdentity(entry.path()),
                        neoshared::pathToUtf8(entry.path().filename()),neoshared::pathToUtf8(entry.path()),*type,
                        neomdl::readResourceFile(entry.path()),{entry.path()}};
                    source.sourcePath=entry.path();
                    if(!installed)workingFiles_.push_back(entry.path());
                    const auto key=resourceKey(source);
                    if(installed&&modFolder_&&modFolder_->shadows(key.first,key.second,modScope))source=modFolder_->resolve(key.first,key.second,modScope).value();
                    resources.emplace(key,Resource{std::move(source),{}});
                }
            }
            if(resources.empty())throw std::runtime_error("This module contains no GIT, ARE or IFO resources.");
            sourcePath_=path;parentArchive_.reset();archivePath_=archive?path:std::filesystem::path{};
            moduleName_=neomdl::resourceKey(neoshared::pathToUtf8(path.stem()));
            if(archive&&moduleName_.size()>2&&moduleName_.substr(moduleName_.size()-2)=="_s")moduleName_.resize(moduleName_.size()-2);
            if(moduleName_=="module")moduleName_=neomdl::resourceKey(neoshared::pathToUtf8(path.parent_path().filename()));
            catalog_=std::move(catalog);localDirectory_=archive?std::filesystem::path{}:path.parent_path();
            archiveResources_=neomdl::archiveResources(catalog_);
            hostResources_=captureHostResources();
            install_.reset();session_.reset();previewEnabled_=false;
            installResources(std::move(resources),neoshared::pathToUtf8(path),extension==".git"||extension==".are"?neoshared::pathToUtf8(path.stem()):std::string{});
            if(!archive)activateResource(neomdl::resourceFileIdentity(path));
            return true;
        } catch(const std::exception& e) {wxui::showError(this,e);return false;}
    }
    bool openResource(ResourceDocument source,std::shared_ptr<ArchiveContext> parent={}) override {
        try {
            if(!canClose())return false;
            modFolder_=context_.captureModFolder();
            auto scope=source.module.empty()?neoshared::bif::ModFolder::moduleName(source.sourcePath):source.module;
            if(scope.empty())scope=resourceKey(source).first;
            auto gameResources=parent&&parent->game?parent->game->resolver():captureHostResources(scope);
            auto resolver=[parent,gameResources](const std::string& name,std::uint16_t type) {
                if(parent)if(auto resource=parent->resources(name,type))return resource;
                return gameResources(name,type);
            };
            const auto title=parent?parent->label+" > "+source.fileName:source.sourceDescription;
            const auto resourceName=source.fileName;sourcePath_=source.sourcePath;
            std::map<Key,Resource> resources;
            const auto key=resourceKey(source);
            const auto identity=source.identity;
            resources.emplace(key,Resource{std::move(source),{}});
            if(parent)for(const auto& [memberKey,member]:*parent->members)
                if(editableResource(member.type))resources.try_emplace(memberKey,Resource{member,{}});
            if(!resources.count({"module",kIfo}))if(auto ifo=resolver("module",kIfo))
                resources.emplace(Key{"module",kIfo},Resource{std::move(*ifo),{}});
            std::set<std::string> names;
            for(const auto& [resourceKey,resource]:resources)if(resourceKey.second==kAre||resourceKey.second==kGit)names.insert(resourceKey.first);
            for(const auto& [resourceKey,resource]:resources)if(resourceKey.second==kIfo) {
                neogff::GffFile file;file.LoadBytes(resource.source.bytes);
                const auto& areas=static_cast<const neogff::GffList&>(*file.root()->GetFieldByLabel("Mod_Area_list"));
                for(const auto& area:areas.allStructs())names.insert(neomdl::resourceKey(area->GetFieldByLabel("Area_Name")->GetString()));
            }
            for(const auto& name:names)for(const auto type:{kAre,kGit}) {
                if(resources.count({name,type}))continue;
                if(auto companion=resolver(name,type))resources.emplace(Key{name,type},Resource{std::move(*companion),{}});
            }
            workingFiles_.clear();
            archivePath_.clear();localDirectory_.clear();catalog_=std::make_shared<neoshared::bif::LooseArchiveCatalog>();
            archiveResources_=neomdl::archiveResources(catalog_);
            parentArchive_=std::move(parent);
            if(parentArchive_)archiveResources_=parentArchive_->resources;
            hostResources_=std::move(gameResources);moduleName_=scope;
            install_.reset();session_=parentArchive_?parentArchive_->game:(games_?games_(scope,sourcePath_):nullptr);
            if(session_) {
                install_=*session_->installation();game_=install_->id=="kotor"?neomdl::model::GameVersion::Kotor1:neomdl::model::GameVersion::Kotor2;
                gameChoice_->SetSelection(game_==neomdl::model::GameVersion::Kotor1?0:1);
            }
            previewEnabled_=true;
            installResources(std::move(resources),title.empty()?resourceName:title);
            activateResource(identity);
            requestPreview();return true;
        } catch(const std::exception& e) {wxui::showError(this,e);return false;}
    }

private:
    static ResourceDocument readArchiveResource(const neoshared::bif::LooseArchiveCatalog& catalog,
        const neoshared::bif::LooseResourceInfo& entry) {
        const auto& archive=catalog.archives().at(entry.archiveIndex);
        ResourceDocument source{neoshared::pathToUtf8(archive.resolvedPath)+"#"+entry.fileName(),
            entry.fileName(),neoshared::pathToUtf8(archive.resolvedPath),entry.type,{}, {archive.resolvedPath}};
        source.sourcePath=archive.resolvedPath;
        std::string error;
        if(!catalog.readResource(entry.index,source.bytes,error,neomdl::resourceLoadJob()))throw std::runtime_error(error);
        return source;
    }
    neomdl::ResourceResolver captureHostResources(const std::string& module={}) const {
        return [resolve=context_.captureScopedResourceResolver(module.empty()?moduleName_:module)](const std::string& name,std::uint16_t type) {
            return resolve(name,type,neomdl::resourceLoadJob());
        };
    }
    void createFields() {
        neomodules::Context context;context.embedded=true;context.compact=true;
        context.validateOutputs=context_.validateOutputs;
        fields_=neogff::ui::createEditorPanel(split_,std::move(context),true);
        fields_->Bind(neogff::ui::EVT_GFF_DOCUMENT_EDITED,[this](wxCommandEvent& event){
            try {
                auto& resource=resources_.at(identityKeys_.at(wxui::toStd(event.GetString())));
                if(blueprintEditor_&&blueprintEditor_->IsShown()&&!blueprintPath_.empty()&&resourceKey(resource.source)==blueprintKey_&&resource.model->gff().GetFieldByLabel(blueprintPath_)!=blueprintRecord_)
                    blueprintEditor_->clear(); // A raw GFF deletion or replacement can shift the instance's list index.
                if(resource.source.type==kAre||resource.source.type==kGit)refreshAreaControls();
                if(resource.source.type==kIfo)refreshModuleControls();
                stage(resource);rebuildObjects();recordEdit("Edit field");requestPreview();
            } catch(const std::exception& e) {wxui::showError(this,e);}
        });
        fields_->Bind(neogff::ui::EVT_GFF_FIELD_SELECTED,[this](wxCommandEvent& event){
            if(selecting_)return;
            const auto path=wxui::toStd(event.GetString()),identity=fields_->activeResourceIdentity();
            rememberSelection();
            for(std::size_t i=0;i<placements_.size();++i) {
                const auto& p=placements_[i];
                if(p.identity==identity&&((!p.path.empty()&&(path==p.path||path.find(p.path+"\\")==0))||
                    (p.coordinates==Placement::Coordinates::Entry&&path.find("Mod_Entry_")==0))) {
                    selectObject(int(i),false);rememberSelection();return;
                }
            }
        });
    }
    void enableAction(int id,bool enabled) {
        enableModuleCommand(id,enabled);
        if(auto* button=FindWindow(id))button->Enable(enabled);
    }
    bool actionEnabled(int id) const {
        for(auto* menu:moduleMenuRoots_)if(const auto* item=menu->FindItem(id))return item->IsEnabled();
        return false;
    }
    bool clipboardBusy() const {
        return requested_||loading_.valid()||canvas_->areaGizmoDragging()||canvas_->areaPolygonDrawing()||canvas_->areaPolygonDragging()||canvas_->walkmeshDragging();
    }
    bool canCopyObjects() const {
        const auto group=selectedObjects();return !clipboardBusy()&&!group.empty()&&
            std::none_of(group.begin(),group.end(),[](const auto& p){return p.coordinates==Placement::Coordinates::Entry;});
    }
    bool canPasteObjects() const {
        return objectClipboard&&objectClipboard->game==game_&&!clipboardBusy()&&resources_.count({areaName(),kGit});
    }
    bool copyObjects();
    std::shared_ptr<const ObjectClipboard> captureObjects();
    void saveGroup();
    bool insertGroup(std::shared_ptr<const ObjectClipboard>,Vec3,float heading=0,bool named=false);
    void pasteObjects(std::optional<Vec3> position={});
    void previewObject();
    void auditionSound();
    void stopSoundPreview();
    void restorePreviews();
    void buildMenus() {
        auto* menus=new wxMenuBar;
        auto* file=new wxMenu;
        file->Append(ID_OpenModule,"Open Live Module...");
        file->Append(ID_ModuleAssets,"Game Resources...");
        file->Append(ID_SceneReport,"Verify Module...");
        file->AppendSeparator();
        file->Append(ID_UpdateArchive,"Update Parent Archive\tCtrl+S");
        file->Append(ID_ParentArchive,"Back to Parent Archive");
        file->Append(ID_SaveArea,"Save Selected ARE...");
        file->Append(ID_SaveResources,"Save Resources to Folder...");
        file->Append(ID_SaveModule,"Save Archive Copy...\tCtrl+Shift+S");
        file->Append(ID_PackageModule,"Package Combined MOD...");
        menus->Append(file,"Module");
        editMenu_=new wxMenu;
        editMenu_->Append(ID_ModuleUndo,"Undo\tCtrl+Z");editMenu_->Append(ID_ModuleRedo,"Redo\tCtrl+Y");
        editMenu_->AppendSeparator();
        editMenu_->Append(ID_CopyObjects,"Copy Objects (Ctrl+C)");editMenu_->Append(ID_CutObjects,"Cut Objects (Ctrl+X)");
        editMenu_->Append(ID_PasteObjects,"Paste Objects (Ctrl+V)","Paste between areas or modules of the same game. Right-click the viewport to choose Paste objects here.");
        menus->Append(editMenu_,"Edit");
        auto* objects=new wxMenu;
        objects->Append(ID_AddObject,"Object palette");objects->Append(ID_SaveGroup,"Save Selection as Group...");
        objects->Append(ID_FindInstance,"Find Instances...\tCtrl+F");
        objects->Append(ID_EditPlacement,"Edit This Placement...");objects->Append(ID_CommonProperties,"Edit Common Properties...");objects->Append(ID_AddPalette,"Add Selected Object to Palette...");
        objects->Append(ID_FrameObject,"Frame Selected Object");
        objects->Append(ID_DuplicateObject,"Duplicate Selected Object");objects->Append(ID_DeleteObject,"Delete Selected Object");
        objects->Append(ID_RedrawTrigger,"Redraw Selected Polygon Footprint");
        objects->Append(ID_EditBlueprint,"Edit Its Blueprint...");
        objects->Append(ID_InstanceOverrides,"Edit Selected Instance Settings...");
        objects->Append(ID_PlaceArrival,"Place Arrival Waypoint");
        objects->Append(ID_LinkTransition,"Link Selected Transition...");
        objects->Append(ID_EncounterSpawns,"Encounter Spawn Points...");objects->Append(ID_ReplaceTemplate,"Change Template...");
        objects->Append(ID_GitProperties,"GIT Settings...");
        menus->Append(objects,"Objects");
        auto* view=new wxMenu;view->Append(ID_FrameArea,"Frame Area");view->Append(ID_RefreshArea,"Refresh 3D Preview");
        view->Append(ID_DisplayFilters,"Display Filters...");
        view->AppendSeparator();view->AppendCheckItem(ID_ViewInspector,"Inspector");
        view->AppendCheckItem(ID_ViewPalette,"Object Palette");view->AppendCheckItem(ID_ViewGff,"View GFF");
        view->AppendCheckItem(ID_ViewResults,"Results");
        view->Append(ID_ModuleHistory,"History...","Show the module's undo and redo history.");
        view->AppendSeparator();view->AppendCheckItem(ID_FocusViewport,"Focus Viewport\tF11","Temporarily hide the surrounding panes; toggle again to restore them.");
        view->Append(ID_ResetLayout,"Reset Layout","Restore the default pane sizes and visibility.");
        menus->Append(view,"View");
        auto* preview=new wxMenu;preview->Append(ID_PreviewObject,"Selected Object State...");
        preview->Append(ID_AuditionSound,"Play Selected Sound Sample...");preview->Append(ID_StopSound,"Stop Sound");
        preview->AppendSeparator();preview->Append(ID_RestorePreviews,"Restore Authored Object States");menus->Append(preview,"Preview");

        fieldMenus_=fields_->takeMenus();
        for(std::size_t i=0;i<fieldMenus_->GetMenuCount();) {
            const auto title=fieldMenus_->GetMenuLabel(i);
            if(title=="&Edit"||title=="&View")menus->Append(fieldMenus_->Remove(i),title=="&Edit"?"Fields":"Field View");
            else ++i;
        }
        for(std::size_t i=0;i<menus->GetMenuCount();++i)moduleMenuRoots_.push_back(menus->GetMenu(i));
        setModuleMenus(menus);
    }
    void installResources(std::map<Key,Resource> resources,const std::string& title,const std::string& selectedArea={}) {
        previewError_.clear();
        findBlueprint_.reset();findTargets_.clear();verificationTargets_.clear();
        resultsTabs_->SetPageText(0,"Find instances");
        findResults_->setRows({});findResults_->invalidate("Click Refresh to find instances in this module.");
        verificationResults_->setRows({});verificationResults_->invalidate("Click Refresh to verify this module.");
        canvas_->setRoomConnections({});managedRoomResources_.clear();roomChoice_->Clear();roomViewActive_=false;selectedRoomEdge_.reset();
        canvas_->setWalkmeshLayers({});walkmeshes_.clear();walkmeshSnapshots_.clear();surfaceIdentity_.clear();walkmeshMaterial_->Clear();walkmeshTool_->SetSelection(0);
        placingArrival_=false;
        if(blueprintEditor_)blueprintEditor_->clear();
        cameraControls_->stopPreview();cameraControls_->load(nullptr,game_==neomdl::model::GameVersion::Kotor2);
        areaControls_->load(nullptr,game_==neomdl::model::GameVersion::Kotor2);
        moduleControls_->load(nullptr,{});
        palette_->clear();paletteSession_.reset();groups_->clearContext();addedTemplates_.clear();importedTemplates_.clear();templateOrigins_.clear();inlineSources_.clear();templatesDirty_=false;
        selecting_=true;fields_->clearDocuments();
        resources_=std::move(resources);identityKeys_.clear();inputs_.clear();
        areas_->Clear();std::set<std::string> names;
        for(auto& [key,resource]:resources_) {
            identityKeys_[resource.source.identity]=key;
            inputs_.insert(inputs_.end(),resource.source.protectedInputs.begin(),resource.source.protectedInputs.end());
            fields_->openResource(resource.source);resource.model=fields_->activeModel();
            if(key.second==kGit||key.second==kAre)names.insert(key.first);
        }
        for(const auto& name:names)areas_->Append(wxui::toWx(name));
        if(!selectedArea.empty())areas_->SetStringSelection(wxui::toWx(neomdl::resourceKey(selectedArea)));
        else if(!names.empty())areas_->SetSelection(0);
        if(transitionDestination_)if(const auto ifo=resources_.find({"module",kIfo});ifo!=resources_.end()) {
            const auto& list=static_cast<const neogff::GffList&>(*ifo->second.model->gff().root()->GetFieldByLabel("Mod_Area_list"));
            areas_->SetStringSelection(wxui::toWx(list.GetStruct(0)->GetFieldByLabel("Area_Name")->GetString()));
        }
        selectedPath_.clear();selectedPaths_.clear();pendingMenu_.reset();frameAfterPreview_=false;pathOwners_.clear();ownerPaths_.clear();previewCurrent_=false;
        auto document=neomdl::ModelDocument::emptySceneDocument("module-editor:"+title,title,game_);
        canvas_->setDocument(document.get());document_=std::move(document);
        sourceTitle_=title;
        history_.clear();historyIndex_=0;
        savedBytes_.clear();savedTemplateBytes_.clear();
        for(const auto& [key,resource]:resources_)savedBytes_.emplace(key,resource.snapshot);
        parentBytes_=savedBytes_;
        rebuildObjects();activateAreaResource();selecting_=false;
        history_.push_back(captureEdit());refreshHistory();refreshAreaControls();setAppearance(dark_,scale_);updateActions();
        objectTabs_->SetSelection(0);
        setModuleStatusText("Module loaded. Edit a field or choose Game resources to load the 3D view.");
    }
    std::string areaName() const {return wxui::toStd(areas_->GetStringSelection());}
    void activateAreaResource() {
        auto found=resources_.find({areaName(),kGit});
        if(found==resources_.end())found=resources_.find({areaName(),kAre});
        if(found!=resources_.end())fields_->activateResource(found->second.source.identity);
    }
    void stage(Resource& resource) {
        auto bytes=resource.model->gff().SaveBytes();
        if(bytes!=resource.source.bytes) {
            resource.source.bytes=std::move(bytes);
            resource.snapshot=std::make_shared<const std::vector<std::uint8_t>>(resource.source.bytes);
        }
        if(!editableResource(resource.source.type))addedTemplates_[resourceKey(resource.source)]=resource.source;
    }
    bool dirty() const {
        return templatesDirty_||std::any_of(resources_.begin(),resources_.end(),[](const auto& pair){return pair.second.model->dirty();});
    }
    void rebuildObjects();
    int selectedObject() const {return findPlacement(selectedPath_);}
    void selectObject(int index,bool selectField,bool additive=false);
    void refreshObjectSelection(int index,bool selectField);
    void pickedObject(int index,bool additive);
    std::vector<Placement> selectedObjects() const;
    Vec3 selectionCenter() const;
    void transformSelection(Vec3 position,float angle);
    void commonProperties();
    void frameSelection();
    void displayFilters();
    void applyDisplayFilters();
    bool objectVisible(const Placement& p) const {const auto f=display_.find(p.list);return f==display_.end()||f->second.first;}
    bool objectSelectable(const Placement& p) const {const auto f=display_.find(p.list);return objectVisible(p)&&(f==display_.end()||f->second.second);}
    bool templateBacked(const Placement&) const;
    void editPlacement();
    void copyBlueprint(bool instance);
    void updateInstances();
    void findInstances(std::optional<Key> blueprint={});
    void refreshFindInstances();
    void showResults(wxWindow* panel) {
        showPane(ResultsPane,true);
        resultsTabs_->SetSelection(resultsTabs_->FindPage(panel));Layout();
    }
    void invalidateResults() {findResults_->invalidate();verificationResults_->invalidate();}
    void navigateResult(bool verification,std::size_t row);
    void navigate(const Key&,const std::string& path,bool frame=true);
    void verifyModule();
    void openReference(const std::string&,std::uint16_t);
    void openConversation();
    int findPlacement(const std::string& path) const {
        for(std::size_t i=0;i<placements_.size();++i)if(placements_[i].path==path)return int(i);
        return wxNOT_FOUND;
    }
    void applyTransform();
    void refreshCameraControls();
    void previewCamera(std::optional<neomdl::AreaCameraRecord> camera);
    void editCamera(const neomdl::AreaCameraRecord& camera,bool adding=false);
    void addCamera();
    void editGitSettings();
    void editEncounterSpawns();
    void replaceTemplate();
    enum LayoutPane {ResultsPane,InspectorPane,PalettePane,GffPane};
    struct PaneLayout {
        wxSplitterWindow* splitter;
        wxWindow* panel;
        const char* name;
        int command;
        int extent{};
        bool visible{};
    };
    static constexpr std::array<int,4> paneDefaults_={280,290,340,440};
    static std::string layoutKey(const PaneLayout& pane) {return std::string("UI/ModuleLayout/")+pane.name;}
    void applyLayout() {
        applyingLayout_=true;Freeze();Layout();
        // Parent splitters come first so each child receives its available size.
        for(std::size_t i=0;i<panes_.size();++i) {
            auto& pane=panes_[i];auto* splitter=pane.splitter;
            const bool visible=pane.visible&&!viewportFocus_;
            if(visible) {
                const int extent=FromDIP(pane.extent);
                if(!splitter->IsSplit()) {
                    auto* main=splitter->GetWindow1();pane.panel->Show();
                    if(i==InspectorPane)splitter->SplitVertically(pane.panel,main,extent);
                    else if(i==ResultsPane)splitter->SplitHorizontally(main,pane.panel,-extent);
                    else splitter->SplitVertically(main,pane.panel,-extent);
                }
                const auto size=splitter->GetClientSize();
                const int position=i==InspectorPane?extent:(i==ResultsPane?size.y:size.x)-extent;
                splitter->SetSashPosition(std::max(splitter->GetMinimumPaneSize(),position));
            } else if(splitter->IsSplit())splitter->Unsplit(pane.panel);
            splitter->UpdateSize();
            moduleMenuRoots_[3]->Check(pane.command,visible);
        }
        moduleMenuRoots_[3]->Check(ID_FocusViewport,viewportFocus_);
        areaControls_->setGffVisible(split_->IsSplit());
        Thaw();applyingLayout_=false;
        if(auto* focus=wxWindow::FindFocus();focus&&IsDescendant(focus)&&!focus->IsShownOnScreen())canvas_->SetFocus();
    }
    void showPane(LayoutPane which,bool visible) {
        if(visible)viewportFocus_=false;
        auto& pane=panes_[which];pane.visible=visible;applyLayout();
        if(!transitionDestination_)layoutSettings_.writeBool(layoutKey(pane)+"/Visible",visible);
    }
    void showFields(bool visible) {showPane(GffPane,visible);}
    void focusViewport(bool focus) {
        viewportFocus_=focus;applyLayout();canvas_->SetFocus();
    }
    void resetLayout() {
        viewportFocus_=false;
        for(std::size_t i=0;i<panes_.size();++i) {
            panes_[i].extent=paneDefaults_[i];panes_[i].visible=i==InspectorPane||i==PalettePane;
        }
        if(!transitionDestination_)layoutSettings_.deleteGroup("UI/ModuleLayout");
        applyLayout();
    }
    void refreshAreaControls() {
        controlsArea_=areaName();const auto resource=resources_.find({controlsArea_,kAre});
        const auto git=resources_.find({controlsArea_,kGit});
        areaControls_->load(resource==resources_.end()?nullptr:resource->second.model,game_==neomdl::model::GameVersion::Kotor2,
            controlsArea_,git==resources_.end()?nullptr:git->second.model->gff().root());
        refreshModuleControls();
    }
    void refreshModuleControls() {
        std::set<std::string> names;
        for(const auto& [key,resource]:resources_)if(key.second==kAre)names.insert(key.first);
        if(session_)for(const auto& name:session_->areaResrefs())names.insert(name);
        const auto resource=resources_.find({"module",kIfo});
        moduleControls_->load(resource==resources_.end()?nullptr:resource->second.model->gff().root(),{names.begin(),names.end()});
    }
    void editModuleAreaList(ModuleControls::AreaAction action,std::size_t index,const std::string& name);
    void applyAreaPreviewPhase() {
        const auto phase=areaControls_->previewPhase();
        if(phase==0)canvas_->clearAreaEnvironmentReplay();
        else {
            neomdl::AreaEnvironmentReplayState state;state.phase=phase==1?neomdl::AreaTimeOfDay::Day:neomdl::AreaTimeOfDay::Night;
            std::string error;if(!canvas_->applyAreaEnvironmentReplay(std::move(state),error))throw std::runtime_error(error);
        }
    }
    void previewTransform(const Placement& placement,Vec3 position,float heading,bool trigger=true);
    void gizmoChanged(const neomdl::ui::AreaGizmoEvent& event);
    void updateGizmo();
    void beginTriggerDrawing(bool create);
    void polygonChanged(const neomdl::ui::AreaPolygonEvent& event);
    void writeTriggerGeometry(const Placement& placement,const std::vector<Vec3>& points,int vertex);
    EncounterSpatial encounterSpatial(const Placement& placement) const;
    EditState captureEdit(const std::string& action={}) const;
    void rememberSelection();
    void recordEdit(const std::string& action,bool preview=true);
    void restoreEdit(std::size_t index);
    bool applyPendingHistoryFields() {return areaControls_->applyPending()&&(!blueprintEditor_||blueprintEditor_->applyPending());}
    void stepHistory(bool redo);
    void refreshHistory();
    void updateHistoryAction();
    void restoreHistorySelection();
    void loadWalkmeshes();
    void configureWalkmesh();
    std::vector<neomdl::ui::WalkmeshLayer> walkmeshLayers() const;
    void refreshWalkmeshInfo();
    void editWalkmesh(const neomdl::ui::WalkmeshEvent& event);
    void paintWalkmeshFace(const neomdl::ui::WalkmeshFace& face);
    void commitWalkmeshPaint(const std::string& action="Paint walkmesh material");
    void restoreWalkmeshes();
    void saveWalkmesh();
    void loadRoomData();
    void refreshRoomControls();
    void selectRoomEdge(std::size_t index);
    void inspectRoomNeighbor();
    void frameSelectedRoom();
    void configureRoomView();
    std::string roomConnectionStatus(const neomdl::RoomConnection& edge) const;
    void editRoomVisibility(neomdl::LightRoomId target,bool visible);
    void stageVisibility();
    void restoreRoomVisibility();
    void saveVisibility();
    void updateSnapping();
    neomdl::model::Bounds selectedRoomBounds() const;
    Vec3 vertexPivot() const;
    void moveVertices(const neomdl::ui::AreaGizmoEvent& event);
    void moveRoomGizmo(const neomdl::ui::AreaGizmoEvent& event);
    void commitRoomMove(Vec3 position);
    void translatePlacement(const Placement& placement,Vec3 offset,bool moveSpawns=true);
    void transformRoom(const neomdl::PlanarTransform& transform,const std::string& action);
    void transformPlacement(const Placement& placement,const neomdl::PlanarTransform& transform,Vec3 pivot);
    void updateDirty();
    void duplicateObject();
    void deleteObject(bool confirm=true);
    void chooseAssets();
    bool groupMode() const {return paletteMode_->GetSelection()==1;}
    bool painting() const {return groupMode()?groups_->placing():palette_->placing();}
    void stopPainting() {palette_->stopPlacing();groups_->stopPlacing();}
    void showBlueprintPalette() {showPane(PalettePane,true);stopPainting();paletteMode_->SetSelection(0);palettePages_->SetSelection(0);groups_->clearContext();canvas_->setAreaPlacementModel(palette_->previewModel());}
    void setGroupResources() {if(groupMode())groups_->setContext(game_,moduleResources(),neoshared::game::findExistingPathCaseInsensitive(session_->installation()->installPath/"dialog.tlk"));else groups_->clearContext();}
    bool canPlaceObject() const {return session_&&previewCurrent_&&!requested_&&!loading_.valid()&&!cameraControls_->previewing()&&
        !canvas_->areaPolygonDrawing()&&!canvas_->areaPolygonDragging()&&resources_.count({areaName(),kGit})!=0;}
    bool canPlaceArrival() const {return previewCurrent_&&!requested_&&!loading_.valid()&&!cameraControls_->previewing()&&
        !canvas_->areaPolygonDrawing()&&!canvas_->areaPolygonDragging()&&resources_.count({areaName(),kGit})!=0;}
    void updatePlacementCursor() {
        const bool faces=previewCurrent_&&objectTabs_->GetCurrentPage()==walkmeshPage_&&showWalkmesh_->GetValue();
        canvas_->SetCursor(wxCursor((placingArrival_||painting()||faces)?wxCURSOR_CROSS:wxCURSOR_ARROW));
    }
    void insertArrivalWaypoint(Vec3 position);
    void linkTransition();
    void openTransitionModule(const neomdl::GameResourceSession& base,const neomdl::ModuleScope& scope);
    void setTransitionTarget(const Placement& exit,const std::string& module,const std::string& tag,
        const std::optional<std::string>& label);
    bool dropObject(wxPoint point);
    void showPlacementMenu(wxPoint point);
    void addObjectAt(Vec3 position);
    void newBlueprint();
    void updatePaintPreview(wxPoint point);
    void insertObject(const ObjectPalette& palette,Vec3 position,const ObjectPlacementOptions& options,const std::vector<Vec3>& polygon={});
    std::string importTemplate(neoshared::ResourceDocument source,const neomdl::ResourceResolver& resolver);
    std::optional<ResourceDocument> sceneTemplate(const std::string& name,std::uint16_t type) const;
    bool importItemReferences(neogff::GffStruct& record,const neomdl::ResourceResolver& resolver,bool fromTemplate);
    void requestPreview() {
        previewError_.clear();
        stopSoundPreview();previewedObjects_.clear();
        canvas_->cancelWalkmeshStroke();
        placingArrival_=false;
        canvas_->cancelAreaPolygon();
        canvas_->cancelAreaGizmo();
        pendingMenu_.reset();
        ++revision_;cancel_->store(true);
        if(previewEnabled_) {requested_=true;due_=Clock::now()+std::chrono::milliseconds(200);}
        updateActions();
    }
    void startPreview();
    void tick();
    void mapOwners();
    bool updateArchive();
    bool saveResources();
    bool saveArea();
    bool saveArchive();
    bool packageModule(const std::string& outputName);
    neomdl::ResourceResolver moduleResources() const;
    void setPaletteResources(ObjectPalette& palette);
    Resource& openBlueprintResource(ResourceDocument source,const neomdl::ResourceResolver& resolver);
    void editBlueprint(bool templateOnly=false);
    void showBlueprintEditor();
    void editInstanceOverrides();
    void refreshBlueprintEditor(bool itemsChanged);
    neogff::GffStruct& blueprintRoot() const;
    bool blueprintChanged(const EditState& state,bool& itemsChanged) const;
    void saved() {
        for(const auto& [key,resource]:resources_)savedBytes_[key]=resource.snapshot;
        savedTemplateBytes_.clear();for(const auto& [key,source]:addedTemplates_)
            savedTemplateBytes_[key]=key.second==kWok?walkmeshSnapshots_.at(key):std::make_shared<const std::vector<std::uint8_t>>(source.bytes);
        updateDirty();
        fields_->refreshActiveDocument();updateActions();
    }
    void updateActions() {
        const bool loaded=!resources_.empty(),selected=selectedObject()!=wxNOT_FOUND;
        const bool single=selectedPaths_.size()==1;
        enableAction(ID_SaveArea,resources_.count({areaName(),kAre})!=0);
        groups_->setPlacementEnabled(canCopyObjects(),canPlaceObject());
        palette_->setPlacementEnabled(canPlaceObject());updatePlacementCursor();
        if(!canPlaceObject())canvas_->setAreaPlacementPreview({});
        enableAction(ID_AddObject,loaded);
        gameChoice_->Enable(loaded);
        const bool busy=canvas_->areaGizmoDragging()||canvas_->areaPolygonDragging()||canvas_->areaPolygonDrawing()||canvas_->walkmeshDragging();
        const bool editing=!requested_&&!loading_.valid()&&!busy;
        findResults_->Enable(loaded&&!busy);verificationResults_->Enable(loaded&&!busy);
        historyPanel_->Enable(loaded&&!busy);enableAction(ID_ModuleHistory,loaded);updateHistoryAction();
        const bool undo=!busy&&!history_.empty()&&historyIndex_>0;
        const bool redo=!busy&&!history_.empty()&&historyIndex_+1<history_.size();
        enableAction(ID_ModuleUndo,undo);
        enableAction(ID_ModuleRedo,redo);
        editMenu_->SetLabel(ID_ModuleUndo,wxui::toWx(undo?"Undo "+history_[historyIndex_].action+"\tCtrl+Z":"Undo\tCtrl+Z"));
        editMenu_->SetLabel(ID_ModuleRedo,wxui::toWx(redo?"Redo "+history_[historyIndex_+1].action+"\tCtrl+Y":"Redo\tCtrl+Y"));
        if(blueprintEditor_)blueprintEditor_->setHistory(undo,redo);
        const bool spatialPage=objectTabs_->GetCurrentPage()==walkmeshPage_||objectTabs_->GetCurrentPage()==roomsPage_;
        gizmoTool_->Enable(editing&&loaded&&!spatialPage);
        objects_->Enable(!busy);areas_->Enable(!busy&&!transitionDestination_);gameChoice_->Enable(loaded&&!busy&&!transitionDestination_);fields_->Enable(!busy);palette_->Enable(!busy);groups_->Enable(!busy);paletteMode_->Enable(!busy);
        areaControls_->Enable(loaded&&!busy);areaControls_->enablePreview(previewCurrent_&&!requested_&&!loading_.valid()&&!busy);
        moduleControls_->Enable(loaded&&!busy);
        cameraControls_->Enable(loaded&&!busy);cameraControls_->enablePreview(previewCurrent_&&!requested_&&!loading_.valid()&&!busy);
        walkmeshPage_->Enable(previewCurrent_&&!requested_&&!loading_.valid()&&!busy);configureWalkmesh();refreshWalkmeshInfo();
        roomsPage_->Enable(previewCurrent_&&!requested_&&!loading_.valid()&&!busy);configureRoomView();
        gridSnap_->Enable(!busy);rotationSnap_->Enable(!busy&&!spatialPage);walkmeshSnap_->Enable(!busy&&!spatialPage);
        FindWindow(ID_FinishPolygon)->Enable(canvas_->areaPolygonDrawing());FindWindow(ID_CancelPolygon)->Enable(canvas_->areaPolygonDrawing());
        const bool trigger=single&&selected&&(placements_[selectedObject()].list=="TriggerList"||placements_[selectedObject()].list=="Encounter List")&&previewCurrent_&&editing;
        const bool transition=single&&selected&&(placements_[selectedObject()].list=="Door List"||placements_[selectedObject()].list=="TriggerList")&&editing&&!transitionDestination_;
        enableAction(ID_LinkTransition,transition);
        const bool arrival=canPlaceArrival()&&editing;
        enableAction(ID_PlaceArrival,arrival);
        moduleMenuRoots_[2]->FindItem(ID_PlaceArrival)->SetItemLabel(placingArrival_?"Cancel arrival placement":"Place arrival waypoint");
        bool blueprint=false,instanceOverrides=false,replace=false;
        if(selected) {
            const auto& p=placements_[selectedObject()];const auto& root=*resources_.at(identityKeys_.at(p.identity)).model->gff().root();
            const auto* use=dynamic_cast<const neogff::GffByteField*>(root.GetFieldByLabel("UseTemplates"));
            instanceOverrides=use&&use->value&&(p.list=="Door List"||p.list=="TriggerList"||(p.list=="Placeable List"&&game_==neomdl::model::GameVersion::Kotor2));
            blueprint=std::any_of(kObjectKinds.begin(),kObjectKinds.end(),[&](const auto& kind){return p.list==kind.list;});
            replace=blueprint&&use&&use->value&&p.list!="WaypointList";
        }
        enableAction(ID_InstanceOverrides,single&&instanceOverrides&&!busy);
        moduleMenuRoots_[2]->FindItem(ID_InstanceOverrides)->SetHelp("Edit placed transition destinations, K2 door tags, and K2 door/placeable tint. These GIT settings override the blueprint.");
                const auto* selectedRecord=blueprint?static_cast<const neogff::GffStruct*>(resources_.at(identityKeys_.at(placements_[selectedObject()].identity)).model->gff().GetFieldByLabel(selectedPath_)):nullptr;
        const auto* blueprintReference=selectedRecord?selectedRecord->GetFieldByLabel(placements_[selectedObject()].list=="StoreList"?"ResRef":"TemplateResRef"):nullptr;
        const bool named=blueprintReference&&!blueprintReference->GetString().empty();
        for(const auto& [id,enabled]:std::vector<std::pair<int,bool>>{{ID_EditBlueprint,single&&blueprint&&named&&!busy},{ID_EditPlacement,single&&selected&&!busy},{ID_CommonProperties,selectedPaths_.size()>1&&!busy},{ID_AddPalette,single&&blueprint&&bool(session_)&&!busy},{ID_FindInstance,loaded&&!busy},{ID_DisplayFilters,loaded&&!busy}}) {
            enableAction(id,enabled);
        }
        FindWindow(ID_FindInstance)->SetToolTip("Search placements across the module by type, tag, blueprint or area. Selecting a result reveals and unlocks its object type.");
        moduleMenuRoots_[2]->FindItem(ID_EditBlueprint)->SetHelp("Edit the named template. Every placement that references it uses those shared properties.");
        enableAction(ID_ReplaceTemplate,single&&replace&&session_&&!busy);moduleMenuRoots_[2]->FindItem(ID_ReplaceTemplate)->SetHelp(session_?"Choose another blueprint of the same type for this instance. Placement and instance overrides are preserved.":"Choose Game resources to browse replacement templates.");
        enableAction(ID_EncounterSpawns,single&&selected&&placements_[selectedObject()].list=="Encounter List"&&!busy);
        moduleMenuRoots_[2]->FindItem(ID_EncounterSpawns)->SetHelp("Add or remove this encounter's spawn points and edit their world positions. K2 also applies their facing.");
        enableAction(ID_GitProperties,resources_.count({areaName(),kGit})&&!busy);
        moduleMenuRoots_[2]->FindItem(ID_GitProperties)->SetHelp("Edit area music, ambience and GIT overrides of ARE properties.");
        enableAction(ID_RedrawTrigger,trigger);
        for(const auto id:{ID_ModuleAssets,ID_RefreshArea,ID_SaveResources,ID_SceneReport,ID_PackageModule}) {
            enableAction(id,loaded&&!busy);
        }
        for(const auto id:{ID_UpdateArchive,ID_ParentArchive}) {
            enableAction(id,loaded&&bool(parentArchive_)&&!busy);
        }
        for(auto* menu:moduleMenuRoots_) {
            if(auto* item=menu->FindItem(ID_UpdateArchive))item->SetItemLabel(parentArchive_?"Update Parent Archive\tCtrl+S":"Update Parent Archive");
            if(auto* item=menu->FindItem(ID_SaveResources))item->SetItemLabel(parentArchive_?"Save Resources to Folder...":"Save Resources to Folder...\tCtrl+S");
        }
        const bool archive=loaded&&!archivePath_.empty()&&!busy;
        enableAction(ID_SaveModule,archive);
        for(const auto id:{ID_FrameObject,ID_DuplicateObject,ID_DeleteObject}) {
            const auto group=selectedObjects();
            bool enabled=selected&&(id==ID_FrameObject||(editing&&std::none_of(group.begin(),group.end(),[](const auto& p){return p.coordinates==Placement::Coordinates::Entry;})));
            if(enabled&&id==ID_DuplicateObject&&placements_[selectedObject()].list=="CameraList") {
                const auto& p=placements_[selectedObject()];
                const auto& root=*resources_.at(identityKeys_.at(p.identity)).model->gff().root();
                const auto& cameras=static_cast<const neogff::GffList&>(*root.GetFieldByLabel("CameraList"));
                enabled=cameras.count()<(game_==neomdl::model::GameVersion::Kotor1?50u:70u);
            }
            enableAction(id,enabled);
        }
        apply_->Enable(selected&&editing);for(auto* control:transform_)control->Enable(selected&&editing);
        if(selected)transform_[3]->Enable(editing&&(!single||placements_[selectedObject()].rotation!=Placement::Rotation::None));
        if(loaded) {
            const auto title=wxui::toWx(sourceTitle_+(dirty()?" *":""));
            sourceLabel_->SetLabel(title);setModuleTitle(title);
        }
        enableAction(ID_OpenModule,!transitionDestination_);enableAction(ID_ModuleAssets,loaded&&!busy&&!transitionDestination_);
        enableAction(ID_SaveGroup,canCopyObjects());
        enableAction(ID_CopyObjects,canCopyObjects());enableAction(ID_CutObjects,canCopyObjects());enableAction(ID_PasteObjects,canPasteObjects());
        const bool ready=previewCurrent_&&editing&&single&&selected;
        const auto list=selected?placements_[selectedObject()].list:std::string{};
        enableAction(ID_PreviewObject,ready&&(list=="Door List"||list=="Placeable List"));
        enableAction(ID_AuditionSound,ready&&list=="SoundList"&&!soundLoading_.valid());
        enableAction(ID_StopSound,previewCurrent_||soundLoading_.valid());enableAction(ID_RestorePreviews,!previewedObjects_.empty()&&previewCurrent_&&editing);
        updateGizmo();
    }
    void command(wxCommandEvent& event) {
        try {
            switch(event.GetId()) {
            case ID_OpenModule: {
                wxFileDialog dialog(this,"Open live module",{},{},
                    "Module archives and resources|*.rim;*.RIM;*.mod;*.MOD;*.mzd;*.MZD;*.git;*.GIT;*.are;*.ARE;*.ifo;*.IFO",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
                if(dialog.ShowModal()==wxID_OK) {const auto path=neosettings::pathFromWx(dialog.GetPath());if(openModule_)openModule_(path);else openFile(path);}
                return;
            }
            case ID_ModuleMenu:PopupMenu(moduleMenuRoots_[0]);return;
            case ID_ObjectMenu:PopupMenu(moduleMenuRoots_[2]);return;
            case ID_ViewMenu:PopupMenu(moduleMenuRoots_[3]);return;
            case ID_PreviewMenu:PopupMenu(moduleMenuRoots_[4]);return;
            case ID_CopyObjects:copyObjects();return;
            case ID_SaveGroup:saveGroup();return;
            case ID_CutObjects:if(copyObjects())deleteObject(false);return;
            case ID_PasteObjects:pasteObjects();return;
            case ID_PreviewObject:previewObject();return;
            case ID_AuditionSound:auditionSound();return;
            case ID_StopSound:stopSoundPreview();return;
            case ID_RestorePreviews:restorePreviews();return;
            case ID_ModuleAssets:chooseAssets();return;
            case ID_AddObject:showPane(PalettePane,true);objectTabs_->SetSelection(0);if(!groupMode())palette_->focusSearch();else groups_->SetFocus();return;
            case ID_ViewInspector:showPane(InspectorPane,!outer_->IsSplit());return;
            case ID_ViewPalette:showPane(PalettePane,!panes_[PalettePane].splitter->IsSplit());return;
            case ID_ViewResults:showPane(ResultsPane,!resultsSplit_->IsSplit());return;
            case ID_ViewGff:showFields(!split_->IsSplit());return;
            case ID_FocusViewport:focusViewport(!viewportFocus_);return;
            case ID_ResetLayout:resetLayout();return;
            case ID_PlaceArrival:
                placingArrival_=!placingArrival_;stopPainting();canvas_->cancelAreaGizmo();updateActions();return;
            case ID_LinkTransition:linkTransition();return;
            case ID_ModuleHistory:showResults(historyPanel_);historyList_->SetFocus();return;
            case ID_ModuleUndo:stepHistory(false);return;
            case ID_ModuleRedo:stepHistory(true);return;
            case ID_RedrawTrigger:beginTriggerDrawing(false);return;
            case ID_FinishPolygon:canvas_->finishAreaPolygon();return;
            case ID_CancelPolygon:canvas_->cancelAreaPolygon();return;
            case ID_RefreshArea:previewEnabled_=true;requestPreview();return;
            case ID_UpdateArchive:updateArchive();return;
            case ID_ParentArchive:parentArchive_->show();return;
            case ID_SaveArea:saveArea();return;
            case ID_SaveResources:saveResources();return;
            case ID_SaveModule:saveArchive();return;
            case ID_PackageModule:packageModule(moduleName_);return;
            case ID_EditBlueprint:editBlueprint(true);return;
            case ID_EditPlacement:editPlacement();return;
            case ID_CommonProperties:commonProperties();return;
            case ID_AddPalette:copyBlueprint(true);return;
            case ID_FindInstance:findInstances();return;
            case ID_DisplayFilters:displayFilters();return;
            case ID_Inventory:if(blueprintEditor_&&!blueprintEditor_->applyPending())return;editBlueprint();blueprintEditor_->showInventory();return;
            case ID_Conversation:openConversation();return;
            case ID_InstanceOverrides:editInstanceOverrides();return;
            case ID_GitProperties:editGitSettings();return;
            case ID_EncounterSpawns:editEncounterSpawns();return;
            case ID_ReplaceTemplate:replaceTemplate();return;
            case ID_FrameArea:canvas_->frameModel();return;
            case ID_FrameObject:frameSelection();return;
            case ID_DuplicateObject:duplicateObject();return;
            case ID_DeleteObject:deleteObject();return;
            case ID_SceneReport:verifyModule();return;
            default:
                if(fields_->ownsCommand(event.GetId()))fields_->dispatch(event);
                else event.Skip();
            }
        } catch(const std::exception& e) {wxui::showError(this,e);}
    }

    wxSplitterWindow* outer_{};wxSplitterWindow* split_{};
    wxSplitterWindow* resultsSplit_{};wxNotebook* resultsTabs_{};
    std::array<PaneLayout,4> panes_{};
    neosettings::AppSettings layoutSettings_{"NeoToolKit-Test"};
    bool viewportFocus_{},applyingLayout_{};
    EditorResultsPanel* findResults_{};EditorResultsPanel* verificationResults_{};
    wxPanel* historyPanel_{};wxListCtrl* historyList_{};wxButton* historyRestore_{};
    std::optional<Key> findBlueprint_;
    std::vector<std::pair<Key,std::string>> findTargets_,verificationTargets_;
    neogff::ui::GFFEditorPanel* fields_{};
    neomdl::ui::ModelCanvas* canvas_{};
    wxStaticText* sourceLabel_{};wxChoice* areas_{};wxChoice* gameChoice_{};wxListBox* objects_{};
    wxTextCtrl* transform_[4]{};wxButton* apply_{};wxStaticText* objectSource_{};
    wxNotebook* objectTabs_{};ObjectPalette* palette_{};ObjectGroups* groups_{};wxChoice* paletteMode_{};wxSimplebook* palettePages_{};
    AreaControls* areaControls_{};std::string controlsArea_;
    ModuleControls* moduleControls_{};
    CameraControls* cameraControls_{};
    wxScrolledWindow* walkmeshPage_{};wxPanel* walkmeshSwatch_{};
    wxCheckBox* showWalkmesh_{};wxCheckBox* xrayWalkmesh_{};
    wxChoice* walkmeshRooms_{};wxChoice* walkmeshTool_{};wxChoice* walkmeshMaterial_{};
    wxStaticText* walkmeshInfo_{};wxStaticText* walkmeshMaterialInfo_{};wxButton* applyWalkmesh_{};wxButton* sameWalkmesh_{};wxButton* saveWalkmesh_{};
    std::map<std::string,std::shared_ptr<neoshared::bwm::BwmFile>> walkmeshes_;
    std::map<Key,ByteSnapshot> walkmeshSnapshots_;
    std::set<std::string> paintedWalkmeshes_,rebuildWalkmeshes_;
    std::set<std::uint32_t> walkableSurfaces_;
    std::vector<std::string> surfaceDescriptions_;
    std::string surfaceIdentity_;
    wxScrolledWindow* roomsPage_{};wxChoice* roomChoice_{};wxListCtrl* roomEdges_{};wxCheckListBox* visibleRooms_{};
    wxCheckBox* previewVisibility_{};wxCheckBox* xrayConnections_{};
    wxStaticText* roomEdgeInfo_{};wxStaticText* visibilityInfo_{};
    wxButton* frameRoom_{};wxButton* frameEdge_{};wxButton* inspectNeighbor_{};wxButton* saveVisibility_{};
    std::vector<neomdl::RoomConnection> roomConnections_;
    std::vector<neomdl::LightRoomId> visibilityTargets_;
    std::optional<std::size_t> selectedRoomEdge_;
    std::set<Key> managedRoomResources_;
    bool roomViewActive_{};
    wxCheckBox* moveRoom_{};wxCheckBox* moveRoomObjects_{};wxTextCtrl* roomPosition_[3]{};wxButton* applyRoom_{};
    wxChoice* roomPivot_{};wxTextCtrl* roomAngle_{};wxButton* transformRoom_[3]{};
    wxTextCtrl* vertexPosition_[3]{};wxButton* applyVertices_{};wxButton* faceVertices_{};
    enum class GizmoTarget {Object,Room,Vertices};GizmoTarget gizmoTarget_{GizmoTarget::Object};
    Vec3 editPivot_{},roomMoveOrigin_{};
    std::map<neomdl::ui::WalkmeshVertex,Vec3> vertexOrigins_;
    std::map<std::string,std::set<std::uint32_t>> movedVertices_;
    BlueprintEditor* blueprintEditor_{};Key blueprintKey_;std::string blueprintPath_;std::uint16_t blueprintType_{};const neogff::GffStruct* blueprintRecord_{};
    wxChoice* gizmoTool_{};wxStaticText* gizmoHint_{};wxMenu* editMenu_{};
    wxChoice* gridSnap_{};wxChoice* rotationSnap_{};wxCheckBox* walkmeshSnap_{};
    bool drawingNewTrigger_{};
    bool transitionDestination_{},placingArrival_{};
    std::function<void()> transitionChanged_;
    std::unique_ptr<wxMenuBar> fieldMenus_;
    std::map<Key,Resource> resources_;
    std::map<Key,ResourceDocument> addedTemplates_;
    std::map<std::string,std::string> importedTemplates_;
    std::map<Key,neomdl::ResourceResolver> templateOrigins_;
    std::map<std::string,ModulePackageInput> inlineSources_;
    bool templatesDirty_{};
    std::vector<EditState> history_;std::size_t historyIndex_{};
    std::map<Key,ByteSnapshot> savedBytes_;
    std::map<Key,ByteSnapshot> parentBytes_;
    std::map<Key,ByteSnapshot> savedTemplateBytes_;
    std::map<std::string,Key> identityKeys_;
    std::shared_ptr<neoshared::bif::LooseArchiveCatalog> catalog_;
    std::filesystem::path archivePath_,localDirectory_,staging_,sourcePath_;
    std::vector<std::filesystem::path> inputs_,workingFiles_;
    std::vector<Placement> placements_;
    std::vector<Vec3> encounterFootprint_;
    std::map<std::string,std::string> ownerPaths_;
    std::map<std::string,std::set<neomdl::LightOwnerId>> pathOwners_;
    std::string selectedPath_,moduleName_,sourceTitle_,previewError_;
    std::optional<wxPoint> contextClick_,pendingMenu_;
    std::set<std::string> selectedPaths_;
    std::map<std::string,std::pair<bool,bool>> display_;
    float roomCoverage_{1};bool frameAfterPreview_{};
    std::vector<Placement> groupDrag_;Vec3 groupPivot_{};
    std::shared_ptr<ArchiveContext> parentArchive_;
    GameResources games_;
    std::function<void(const std::filesystem::path&)> openModule_;
    std::vector<wxMenu*> moduleMenuRoots_;
    neomdl::ResourceResolver hostResources_,archiveResources_;
    std::unique_ptr<neomdl::ModelDocument> document_;
    neomdl::model::GameVersion game_{neomdl::model::GameVersion::Kotor2};
    std::optional<neoshared::game::GameInstall> install_;
    std::shared_ptr<const neoshared::bif::ModFolder> modFolder_;
    std::shared_ptr<neomdl::GameResourceSession> session_;
    std::shared_ptr<neomdl::GameResourceSession> paletteSession_;
    std::future<Preview> loading_;
    struct SoundPreview {neomdl::AreaSoundRecord sound;std::size_t sample;neomdl::ui::PreparedSceneAudioPlayback assets;};
    std::future<SoundPreview> soundLoading_;
    std::shared_ptr<std::atomic<bool>> soundCancel_{std::make_shared<std::atomic<bool>>(false)};
    std::set<std::size_t> previewedObjects_;

    std::shared_ptr<std::atomic<bool>> cancel_{std::make_shared<std::atomic<bool>>(false)};
    std::size_t revision_{},loadingRevision_{};
    bool previewEnabled_{},previewCurrent_{},requested_{},selecting_{},dark_{};
    double scale_{1.0};wxTimer timer_;
    Clock::time_point due_,lastFrame_{Clock::now()};
};

std::vector<Placement> ModuleEditor::selectedObjects() const {
    std::vector<Placement> result;for(const auto& p:placements_)if(selectedPaths_.count(p.path))result.push_back(p);return result;
}
Vec3 ModuleEditor::selectionCenter() const {
    Vec3 center{};const auto selected=selectedObjects();
    for(const auto& p:selected) {center.x+=p.position.x;center.y+=p.position.y;center.z+=p.position.z;}
    if(!selected.empty()) {const auto n=float(selected.size());center.x/=n;center.y/=n;center.z/=n;}return center;
}
void ModuleEditor::frameSelection() {
    const auto center=selectionCenter();float radius=5;
    for(const auto& p:selectedObjects())radius=std::max(radius,2*std::hypot(p.position.x-center.x,p.position.y-center.y,p.position.z-center.z));
    canvas_->framePosition(center,radius);
}
void ModuleEditor::pickedObject(int index,bool additive) {
    if(pendingMenu_&&index!=wxNOT_FOUND&&selectedPaths_.count(placements_[index].path))refreshObjectSelection(index,true);
    else selectObject(index,true,additive);
    rememberSelection();
    if(pendingMenu_) {const auto point=*pendingMenu_;pendingMenu_.reset();CallAfter([this,point]{try {showPlacementMenu(point);}catch(const std::exception& e){wxui::showError(this,e);}});}
}
bool ModuleEditor::templateBacked(const Placement& p) const {
    if(p.list=="WaypointList"||p.list=="CameraList"||p.coordinates==Placement::Coordinates::Entry)return false;
    const auto& root=*resources_.at(identityKeys_.at(p.identity)).model->gff().root();
    if(p.list=="List"&&storedItemReference(static_cast<const neogff::GffStruct&>(*resources_.at(identityKeys_.at(p.identity)).model->gff().GetFieldByLabel(p.path))))return true;
    const auto* use=dynamic_cast<const neogff::GffByteField*>(root.GetFieldByLabel("UseTemplates"));return use&&use->value;
}
void ModuleEditor::transformSelection(Vec3 position,float angle) {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    const auto selected=selectedObjects();const auto pivot=selectionCenter();
    const Vec3 delta{position.x-pivot.x,position.y-pivot.y,position.z-pivot.z};
    if(delta.x==0&&delta.y==0&&delta.z==0&&angle==0)return;
    rememberSelection();const auto rotation=neomdl::planarTransform(angle,false,false);std::set<Key> changed;
    try {
        for(const auto& p:selected) {
            auto rotated=p;
            if(angle!=0) {transformPlacement(p,rotation,pivot);rotated.position=rotation.point(p.position,pivot);rotated.heading+=angle;}
            translatePlacement(rotated,delta);changed.insert(identityKeys_.at(p.identity));
        }
    } catch(...) {
        // A missing inherited footprint must not leave half of a group moved.
        for(const auto& p:selected) {auto& resource=resources_.at(identityKeys_.at(p.identity));resource.model->gff().LoadBytes(resource.source.bytes);}
        if(blueprintEditor_)blueprintEditor_->clear();
        updateDirty();fields_->refreshActiveDocument();rebuildObjects();requestPreview();throw;
    }
    for(const auto& key:changed)stage(resources_.at(key));
    fields_->refreshActiveDocument();rebuildObjects();recordEdit("Transform selected objects");requestPreview();
}
void ModuleEditor::applyDisplayFilters() {
    std::set<neomdl::LightOwnerId> hidden,locked,rooms;
    for(const auto& p:placements_)if(const auto found=pathOwners_.find(p.path);found!=pathOwners_.end()) {
        if(!objectVisible(p))hidden.insert(found->second.begin(),found->second.end());
        if(!objectSelectable(p))locked.insert(found->second.begin(),found->second.end());
    }
    for(const auto& room:canvas_->areaScene().rooms())if(room.runtime) {
        rooms.insert(room.runtime->ownerId());
        for(std::size_t i=0;i<room.document->references().size();++i)rooms.insert(room.runtime->ownerId(i));
    }
    if(roomCoverage_==0)hidden.insert(rooms.begin(),rooms.end());
    const auto trigger=display_.find("TriggerList");
    canvas_->setAreaEditorVisibility(std::move(hidden),std::move(locked),std::move(rooms),roomCoverage_,trigger==display_.end()||trigger->second.first);
    for(auto it=selectedPaths_.begin();it!=selectedPaths_.end();) {
        const auto index=findPlacement(*it);if(index==wxNOT_FOUND||!objectSelectable(placements_[index]))it=selectedPaths_.erase(it);else ++it;
    }
    refreshObjectSelection(selectedPaths_.count(selectedPath_)?selectedObject():selectedPaths_.empty()?wxNOT_FOUND:findPlacement(*selectedPaths_.begin()),false);
}
void ModuleEditor::displayFilters() {
    wxDialog dialog(this,wxID_ANY,"Viewport display",wxDefaultPosition,FromDIP(wxSize(430,560)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);auto* grid=new wxFlexGridSizer(3,6,12);grid->AddGrowableCol(0);
    for(const auto* heading:{"Object type","Visible","Selectable"})grid->Add(new wxStaticText(&dialog,wxID_ANY,heading));
    std::vector<std::pair<std::string,std::string>> kinds;for(const auto& kind:kObjectKinds)kinds.push_back({kind.list,kind.label});kinds.push_back({"CameraList","Cameras"});kinds.push_back({"","Module entry"});
    for(const auto& [list,label]:kinds) {
        auto& state=display_.try_emplace(list,true,true).first->second;grid->Add(new wxStaticText(&dialog,wxID_ANY,wxui::toWx(label)));
        auto* visible=new wxCheckBox(&dialog,wxID_ANY,{});visible->SetValue(state.first);grid->Add(visible);
        auto* selectable=new wxCheckBox(&dialog,wxID_ANY,{});selectable->SetValue(state.second);grid->Add(selectable);
        const auto changed=[this,list,visible,selectable](wxCommandEvent&){display_[list]={visible->GetValue(),selectable->GetValue()};applyDisplayFilters();};
        visible->Bind(wxEVT_CHECKBOX,changed);selectable->Bind(wxEVT_CHECKBOX,changed);
    }
    box->Add(grid,1,wxEXPAND|wxALL,12);box->Add(new wxStaticText(&dialog,wxID_ANY,"Room geometry: hidden to solid"),0,wxLEFT|wxRIGHT,12);
    auto* coverage=new wxSlider(&dialog,wxID_ANY,int(roomCoverage_*100),0,100,wxDefaultPosition,wxDefaultSize,wxSL_HORIZONTAL|wxSL_LABELS);box->Add(coverage,0,wxEXPAND|wxALL,12);
    coverage->SetToolTip("Fade room surfaces to see objects behind walls. This changes only the editor display.");
    coverage->Bind(wxEVT_SLIDER,[this,coverage](wxCommandEvent&){roomCoverage_=float(coverage->GetValue())/100;applyDisplayFilters();});
    auto* restore=new wxButton(&dialog,wxID_ANY,"Show and unlock all");box->Add(restore,0,wxALL,8);
    restore->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){display_.clear();roomCoverage_=1;applyDisplayFilters();dialog.EndModal(wxID_OK);});
    box->Add(dialog.CreateButtonSizer(wxOK),0,wxALL|wxALIGN_RIGHT,8);dialog.SetSizer(box);wxui::applyTheme(&dialog,dark_);dialog.ShowModal();
}
void ModuleEditor::editPlacement() {
    const auto& p=placements_.at(selectedObject());
    if(!templateBacked(p)&&p.coordinates!=Placement::Coordinates::Entry&&p.list!="CameraList") {editBlueprint();return;}
    showPane(InspectorPane,true);
    if(p.list=="CameraList") {objectTabs_->SetSelection(objectTabs_->FindPage(cameraControls_));return;}
    objectTabs_->SetSelection(0);transform_[0]->SetFocus();
    if(actionEnabled(ID_InstanceOverrides))editInstanceOverrides();
}

void ModuleEditor::commonProperties() {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    const auto selected=selectedObjects();
    struct Row {std::string label,value;std::uint32_t type;bool mixed{};};std::vector<Row> rows;
    const auto record=[&](const Placement& p)->const neogff::GffStruct& {
        return static_cast<const neogff::GffStruct&>(*resources_.at(identityKeys_.at(p.identity)).model->gff().GetFieldByLabel(p.path));
    };
    if(std::any_of(selected.begin(),selected.end(),[](const auto& p){return p.list=="CameraList"||p.coordinates==Placement::Coordinates::Entry;}))
        throw std::runtime_error("Select placed game objects for common properties. Cameras and the module entry use their own controls.");
    for(const auto& field:record(selected.front()).allFields()) {
        const auto label=field->GetLabel();if(!commonAuthoringField(label)||field->fieldtype>neogff::FIELD_TYPE_RESREF)continue;
        Row row{label,field->GetString(),field->fieldtype};bool common=true;
        for(const auto& p:selected) {
            // Template-based records only read these authoring overrides from the GIT.
            if(templateBacked(p)&&!(game_==neomdl::model::GameVersion::Kotor2&&
                ((p.list=="Door List"&&label=="Tag")||((p.list=="Door List"||p.list=="Placeable List")&&(label=="UseTweakColor"||label=="TweakColor"))))) {common=false;break;}
            const auto* value=record(p).GetFieldByLabel(label);
            if(!value||value->fieldtype!=row.type) {common=false;break;}
            row.mixed|=fieldBytes(value)!=fieldBytes(field.get());
        }
        if(common)rows.push_back(std::move(row));
    }
    if(rows.empty()) {wxMessageBox("These placements have no common editable fields. Shared blueprint properties are edited through Edit blueprint.","Common properties",wxOK|wxICON_INFORMATION,this);return;}
    wxDialog dialog(this,wxID_ANY,"Common placement properties",wxDefaultPosition,FromDIP(wxSize(680,520)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);box->Add(new wxStaticText(&dialog,wxID_ANY,"Only checked fields are applied to all selected placements."),0,wxALL,8);
    auto* grid=new wxGrid(&dialog,wxID_ANY);grid->CreateGrid(int(rows.size()),3);grid->SetColLabelValue(0,"Apply");grid->SetColLabelValue(1,"Field");grid->SetColLabelValue(2,"Value");grid->SetColFormatBool(0);
    grid->SetColSize(0,FromDIP(60));grid->SetColSize(1,FromDIP(210));grid->SetColSize(2,FromDIP(320));
    for(std::size_t i=0;i<rows.size();++i) {grid->SetCellValue(i,0,{});grid->SetCellValue(i,1,wxui::toWx(rows[i].label));grid->SetReadOnly(i,1);grid->SetCellValue(i,2,rows[i].mixed?wxString("Multiple values"):wxui::toWx(rows[i].value));}
    grid->Bind(wxEVT_GRID_CELL_CHANGED,[&](wxGridEvent& e){if(e.GetCol()==2)grid->SetCellValue(e.GetRow(),0,"1");e.Skip();});
    box->Add(grid,1,wxEXPAND|wxALL,8);box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,8);dialog.SetSizer(box);wxui::applyTheme(&dialog,dark_);
    std::map<Key,std::unique_ptr<neogff::GffModel>> changed;
    dialog.Bind(wxEVT_BUTTON,[&](wxCommandEvent&){try {
        grid->SaveEditControlValue();changed.clear();
        for(std::size_t i=0;i<rows.size();++i)if(grid->GetCellValue(i,0)=="1") {
            const auto value=wxui::toStd(grid->GetCellValue(i,2));
            if(rows[i].mixed&&value=="Multiple values")throw std::runtime_error("Enter a value for "+rows[i].label+" before applying it.");
            for(const auto& p:selected) {
                const auto key=identityKeys_.at(p.identity);auto& model=changed[key];
                if(!model) {model=std::make_unique<neogff::GffModel>();model->gff().LoadBytes(resources_.at(key).source.bytes);}
                model->setValue(p.path+"\\"+rows[i].label,value);
            }
        }
        dialog.EndModal(wxID_OK);
    }catch(const std::exception& e){wxui::showError(&dialog,e);}},wxID_OK);
    if(dialog.ShowModal()!=wxID_OK||changed.empty())return;
    rememberSelection();if(blueprintEditor_)blueprintEditor_->clear();for(auto& [key,model]:changed) {auto& resource=resources_.at(key);resource.model->gff().LoadBytes(model->gff().SaveBytes());resource.model->gff().dirty(true);stage(resource);}
    fields_->refreshActiveDocument();rebuildObjects();recordEdit("Edit common placement properties");requestPreview();
}

void ModuleEditor::copyBlueprint(bool instance) {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    stopPainting();ResourceDocument source;auto resolver=moduleResources();bool inlineInventory=false;
    if(instance) {
        const auto& p=placements_.at(selectedObject());const auto& kind=*std::find_if(kObjectKinds.begin(),kObjectKinds.end(),[&](const auto& k){return p.list==k.list;});
        const auto& resource=resources_.at(identityKeys_.at(p.identity));const auto& record=static_cast<const neogff::GffStruct&>(*resource.model->gff().GetFieldByLabel(p.path));
        neogff::GffModel model;model.newFile(kind.type==2025?"UTI":kind.type==2051?"UTM":blueprintType(kind.type).signature);
        const auto* ref=record.GetFieldByLabel(kind.reference);
        const auto* item=kind.type==2025?storedItemReference(record):nullptr;
        if(templateBacked(p)||item) {
            const auto name=item?item->GetString():ref->GetString();auto blueprint=resolver(name,kind.type);
            if(!blueprint)throw std::runtime_error("Missing blueprint: "+name+"."+neomdl::resourceExtension(kind.type));
            model.gff().LoadBytes(blueprint->bytes);
            // Preserve the instance authoring overrides in the new independent blueprint.
            if(game_==neomdl::model::GameVersion::Kotor2)for(const auto* label:{"Tag","UseTweakColor","TweakColor"})
                if((p.list=="Door List"||(p.list=="Placeable List"&&std::string(label)!="Tag")))if(const auto* field=record.GetFieldByLabel(label))setField(*model.gff().root(),field->Clone());
        } else {for(const auto& field:record.allFields())model.gff().root()->AddField(field->Clone());inlineInventory=true;}
        clearStoredObjectIds(*model.gff().root());
        auto& fields=model.gff().root()->allFields();fields.erase(std::remove_if(fields.begin(),fields.end(),[](const auto& field){return placementField(field->GetLabel())&&field->GetLabel()!="Tag"&&field->GetLabel()!="UseTweakColor"&&field->GetLabel()!="TweakColor";}),fields.end());
        source=resource.source;source.type=kind.type;source.fileName=(ref?ref->GetString():"object")+"."+neomdl::resourceExtension(kind.type);source.bytes=model.gff().SaveBytes();
    } else {source=palette_->selectedBlueprint();resolver=palette_->selectedResources();}
    auto created=runBlueprintWizard(this,source.type,[this](ObjectPalette& picker){setPaletteResources(picker);},moduleResources(),NewBlueprint{std::move(source),resolver,true});
    if(!created)return;
    if(inlineInventory) {
        neogff::GffFile file;file.LoadBytes(created->source.bytes);std::map<Key,ResourceDocument> items;std::size_t counter=1;
        for(const auto* label:{"ItemList","Equip_ItemList"})if(auto* list=static_cast<neogff::GffList*>(file.root()->GetFieldByLabel(label)))
            for(auto& entry:list->allStructs())if(!storedItemReference(*entry)) {
                neogff::GffModel item;item.newFile("UTI");
                for(const auto& field:entry->allFields())if(field->GetLabel()!="Repos_PosX"&&field->GetLabel()!="Repos_PosY"&&field->GetLabel()!="Infinite")item.gff().root()->AddField(field->Clone());
                clearStoredObjectIds(*item.gff().root());std::string name;
                do {const auto suffix="_i"+std::to_string(counter++);name=resourceKey(created->source).first.substr(0,16-suffix.size())+suffix;}while(created->resources(name,2025)||items.count({name,2025}));
                setField(*item.gff().root(),std::make_unique<neogff::GffResRefField>("TemplateResRef",name));
                auto source=created->source;source.type=2025;source.fileName=name+".uti";source.identity="module-copy-item:"+neoshared::pathToUtf8(staging_)+"/"+source.fileName;source.bytes=item.gff().SaveBytes();
                items.emplace(Key{name,2025},std::move(source));
                auto reference=std::make_unique<neogff::GffStruct>();reference->typeid_=entry->typeid_;
                for(const auto* field:{"Repos_PosX","Repos_PosY","Infinite"})if(const auto* value=entry->GetFieldByLabel(field))reference->AddField(value->Clone());
                reference->AddField(std::make_unique<neogff::GffResRefField>(std::string(label)=="Equip_ItemList"?"EquippedRes":"InventoryRes",name));entry=std::move(reference);
            }
        created->source.bytes=file.SaveBytes();
        created->resources=[items=std::make_shared<const std::map<Key,ResourceDocument>>(std::move(items)),base=created->resources](const std::string& name,std::uint16_t type)->std::optional<ResourceDocument> {
            if(const auto found=items->find({neomdl::resourceKey(name),type});found!=items->end())return found->second;
            return base(name,type);
        };
    }
    rememberSelection();const auto type=created->source.type;
    created->source.identity="module-import:new:"+neoshared::pathToUtf8(staging_)+"/"+created->source.fileName;
    const auto name=importTemplate(std::move(created->source),created->resources);recordEdit(instance?"Add selected object to palette":"Copy blueprint",false);showBlueprintPalette();palette_->selectBlueprint(name,type);
    if(created->editProperties) {auto resolve=moduleResources();auto& resource=openBlueprintResource(resolve(name,type).value(),resolve);blueprintKey_=resourceKey(resource.source);blueprintType_=type;blueprintPath_.clear();showBlueprintEditor();}
}

void ModuleEditor::findInstances(std::optional<Key> blueprint) {
    const bool changed=findBlueprint_!=blueprint;findBlueprint_=std::move(blueprint);
    resultsTabs_->SetPageText(0,findBlueprint_?wxui::toWx("Uses: "+findBlueprint_->first+"."+neomdl::resourceExtension(findBlueprint_->second)):wxString("Find instances"));
    showResults(findResults_);
    if(changed||!findResults_->current())refreshFindInstances();
    findResults_->focusSearch();
}

void ModuleEditor::refreshFindInstances() {
    findResults_->invalidate();
    if(!areaControls_->applyPending())return;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    const auto blueprint=findBlueprint_;
    std::vector<EditorResult> rows;std::vector<std::pair<Key,std::string>> targets;const auto resolver=moduleResources();std::map<Key,std::string> tags;
    for(const auto& [key,resource]:resources_)if(key.second==kGit) {
        const auto& root=*resource.model->gff().root();const auto* use=root.GetFieldByLabel("UseTemplates");const bool templates=use&&use->GetString()!="0";
        for(const auto& kind:kObjectKinds)if(const auto* list=static_cast<const neogff::GffList*>(root.GetFieldByLabel(kind.list)))
            for(std::size_t i=0;i<list->count();++i) {
                const auto& record=*list->GetStruct(i);const auto* item=kind.type==2025?storedItemReference(record):nullptr;
                const auto* ref=item?item:record.GetFieldByLabel(kind.reference);const auto name=ref?neomdl::resourceKey(ref->GetString()):std::string{};
                if(blueprint&&*blueprint!=Key{name,kind.type})continue;
                const auto* tag=record.GetFieldByLabel("Tag");std::string value=tag?tag->GetString():std::string{};
                const bool linked=(templates&&kind.type!=2058)||item;
                if(linked&&!(game_==neomdl::model::GameVersion::Kotor2&&kind.type==2042&&tag)) {
                    const Key templateKey{name,kind.type};auto found=tags.find(templateKey);
                    if(found==tags.end()) {
                        std::string resolved;
                        if(auto source=resolver(name,kind.type)) {neogff::GffFile file;file.LoadBytes(source->bytes);if(const auto* field=file.root()->GetFieldByLabel("Tag"))resolved=field->GetString();}
                        else resolved="Missing blueprint";
                        found=tags.emplace(templateKey,std::move(resolved)).first;
                    }
                    value=found->second;
                }
                const auto path=std::string(kind.list)+"\\"+std::to_string(i);
                rows.push_back({kind.label,name.empty()?"(inline)":name+"."+neomdl::resourceExtension(kind.type),key.first+" / "+path,value+(linked?" [shared blueprint]":" [inline placement]")});targets.push_back({key,path});
            }
        if(!blueprint)if(const auto* cameras=static_cast<const neogff::GffList*>(root.GetFieldByLabel("CameraList")))for(std::size_t i=0;i<cameras->count();++i) {
            const auto path="CameraList\\"+std::to_string(i);const auto* id=cameras->GetStruct(i)->GetFieldByLabel("CameraID");
            rows.push_back({"Cameras","",key.first+" / "+path,id?"Camera "+id->GetString():"Camera"});targets.push_back({key,path});
        }
    }
    findTargets_=std::move(targets);findResults_->setRows(std::move(rows),"Placements in this module. Double-click a result to select and frame it.");
}

void ModuleEditor::navigateResult(bool verification,std::size_t row) {
    if(!areaControls_->applyPending())return;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    // Applying a pending edit can invalidate the list before navigation starts.
    if(!(verification?verificationResults_:findResults_)->current())return;
    const auto target=(verification?verificationTargets_:findTargets_).at(row);
    navigate(target.first,target.second,!verification);
}

void ModuleEditor::navigate(const Key& key,const std::string& path,bool frame) {
    if(!areaControls_->applyPending())return;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    if(key.second==2009||key.second==2010||key.second==2029) {openReference(key.first,key.second==2010?2009:key.second);return;}
    auto found=resources_.find(key);
    if(found==resources_.end()) {auto resolver=moduleResources();auto source=resolver(key.first,key.second);if(!source)throw std::runtime_error("Resource no longer resolves: "+key.first+"."+neomdl::resourceExtension(key.second));openBlueprintResource(std::move(*source),resolver);found=resources_.find(key);}
    if(key.second==kGit||key.second==kAre) {
        const bool changed=areaName()!=key.first;
        if(changed) {
            cameraControls_->stopPreview();cameraControls_->load(nullptr,game_==neomdl::model::GameVersion::Kotor2);
            areas_->SetStringSelection(wxui::toWx(key.first));selectedPath_.clear();selectedPaths_.clear();pathOwners_.clear();ownerPaths_.clear();previewCurrent_=false;canvas_->clearArea();
            rebuildObjects();refreshAreaControls();requestPreview();
        }
        if(key.second==kGit) {
            auto index=findPlacement(path);
            if(index==wxNOT_FOUND)for(std::size_t i=0;i<placements_.size();++i)if(path.rfind(placements_[i].path+"\\",0)==0) {index=int(i);break;}
            if(index!=wxNOT_FOUND) {
                display_[placements_[index].list]={true,true};selectObject(index,true);applyDisplayFilters();
                if(frame) {if(previewCurrent_)frameSelection();else frameAfterPreview_=true;}
            }
        }
    }
    fields_->activateResource(found->second.source.identity);fields_->selectField(path);
    if(!frame)showFields(true);
    rememberSelection();
}

void ModuleEditor::updateInstances() {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    const auto source=palette_->selectedBlueprint();const auto key=resourceKey(source);
    neogff::GffFile blueprint;blueprint.LoadBytes(source.bytes);neogff::GffFile baseline;
    const auto effective=moduleResources()(key.first,key.second);
    if(!effective||effective->bytes!=source.bytes)throw std::runtime_error("This blueprint is shadowed by another resource in the current module. Select its Module / Custom version, or create an independent copy and change the placement's template.");
    ByteSnapshot previous;for(const auto& state:history_)if(const auto found=state.bytes.find(key);found!=state.bytes.end()) {previous=found->second;break;}
    const bool known=bool(previous);if(known)baseline.LoadBytes(*previous);
    struct Change {Placement placement;std::string field,before,after;const neogff::GffField* replacement;bool inherited;};std::vector<Change> changes;
    std::size_t shared=0,matched=0;
    for(const auto& p:selectedObjects()) {
        const auto kind=std::find_if(kObjectKinds.begin(),kObjectKinds.end(),[&](const auto& k){return p.list==k.list;});
        if(kind==kObjectKinds.end()||kind->type!=key.second)continue;
        const auto& record=static_cast<const neogff::GffStruct&>(*resources_.at(identityKeys_.at(p.identity)).model->gff().GetFieldByLabel(p.path));
        const auto* ref=kind->type==2025&&storedItemReference(record)?storedItemReference(record):record.GetFieldByLabel(kind->reference);
        if(!ref||neomdl::resourceKey(ref->GetString())!=key.first)continue;
        ++matched;if(templateBacked(p)) {++shared;continue;}
        std::set<std::string> labels;for(const auto& f:blueprint.root()->allFields())labels.insert(f->GetLabel());
        if(known)for(const auto& f:baseline.root()->allFields())labels.insert(f->GetLabel());
        for(const auto& label:labels) {
            if(placementField(label))continue;
            const auto* next=blueprint.root()->GetFieldByLabel(label),*current=record.GetFieldByLabel(label),*old=known?baseline.root()->GetFieldByLabel(label):nullptr;
            const auto nextBytes=fieldBytes(next),oldBytes=fieldBytes(old),currentBytes=fieldBytes(current);
            if(nextBytes==currentBytes||(known&&nextBytes==oldBytes))continue;
            changes.push_back({p,label,fieldDescription(current),fieldDescription(next),next,known&&currentBytes==oldBytes});
        }
    }
    if(changes.empty()) {
        wxMessageBox(!matched?"Select placements of this blueprint first.":shared==matched?"All selected uses reference the blueprint directly. Its changes are already inherited; placement overrides remain unchanged.":"The selected inline placements have no blueprint changes to apply.","Update selected instances",wxOK|wxICON_INFORMATION,this);return;
    }
    wxDialog dialog(this,wxID_ANY,"Review blueprint updates",wxDefaultPosition,FromDIP(wxSize(950,650)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);
    auto* note=new wxStaticText(&dialog,wxID_ANY,wxui::toWx(std::to_string(shared)+" selected placements inherit this blueprint directly. Checked rows below match the earlier template. Overrides and values without a known baseline are unchecked. Position, facing, tags, transitions and footprints are preserved."));note->Wrap(FromDIP(890));box->Add(note,0,wxALL|wxEXPAND,8);
    auto* grid=new wxGrid(&dialog,wxID_ANY);grid->CreateGrid(int(changes.size()),4);grid->SetColFormatBool(0);
    const char* headings[]={"Apply","Placement","Field","Current relationship"};const int widths[]={60,280,210,300};
    for(int col=0;col<4;++col) {grid->SetColLabelValue(col,headings[col]);grid->SetColSize(col,FromDIP(widths[col]));}
    for(std::size_t i=0;i<changes.size();++i) {const auto& c=changes[i];grid->SetCellValue(i,0,c.inherited?"1":"");grid->SetCellValue(i,1,wxui::toWx(c.placement.path));grid->SetCellValue(i,2,wxui::toWx(c.field));grid->SetCellValue(i,3,c.inherited?"Matches earlier blueprint":known?"Placement override":"No earlier blueprint available");for(int col=1;col<4;++col)grid->SetReadOnly(i,col);}
    box->Add(grid,1,wxEXPAND|wxALL,8);auto* details=new wxTextCtrl(&dialog,wxID_ANY,{},wxDefaultPosition,FromDIP(wxSize(-1,200)),wxTE_MULTILINE|wxTE_READONLY);box->Add(details,0,wxEXPAND|wxLEFT|wxRIGHT,8);
    const auto detail=[&](int row){const auto& c=changes.at(row);details->ChangeValue(wxui::toWx("CURRENT\n"+c.before+"\nPROPOSED\n"+c.after));};detail(0);
    grid->Bind(wxEVT_GRID_SELECT_CELL,[&](wxGridEvent& event){detail(event.GetRow());event.Skip();});
    box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,8);dialog.SetSizer(box);static_cast<wxButton*>(dialog.FindWindow(wxID_OK))->SetLabel("Apply checked changes");wxui::applyTheme(&dialog,dark_);
    if(dialog.ShowModal()!=wxID_OK)return;
    grid->SaveEditControlValue();rememberSelection();std::set<Key> changed;
    for(std::size_t i=0;i<changes.size();++i)if(grid->GetCellValue(i,0)=="1") {
        const auto& c=changes[i];const auto target=identityKeys_.at(c.placement.identity);auto& resource=resources_.at(target);
        auto& record=static_cast<neogff::GffStruct&>(*resource.model->gff().GetFieldByLabel(c.placement.path));
        if(c.replacement)setField(record,c.replacement->Clone());else record.DeleteField(c.field);
        resource.model->gff().dirty(true);changed.insert(target);
    }
    if(changed.empty())return;
    if(blueprintEditor_)blueprintEditor_->clear();
    for(const auto& target:changed)stage(resources_.at(target));
    fields_->refreshActiveDocument();rebuildObjects();recordEdit("Update selected instances");requestPreview();
}

void ModuleEditor::openConversation() {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    const auto& p=placements_.at(selectedObject());const auto& record=static_cast<const neogff::GffStruct&>(*resources_.at(identityKeys_.at(p.identity)).model->gff().GetFieldByLabel(p.path));
    const neogff::GffStruct* root=&record;neogff::GffFile blueprint;
    if(templateBacked(p)) {
        const auto& kind=*std::find_if(kObjectKinds.begin(),kObjectKinds.end(),[&](const auto& k){return p.list==k.list;});const auto* ref=record.GetFieldByLabel(kind.reference);
        auto source=moduleResources()(ref->GetString(),kind.type);if(!source)throw std::runtime_error("Missing blueprint: "+ref->GetString());blueprint.LoadBytes(source->bytes);root=blueprint.root();
    }
    const auto* ref=root->GetFieldByLabel("Conversation");if(!ref||ref->GetString().empty())throw std::runtime_error("This object has no conversation assigned.");
    openReference(ref->GetString(),2029);
}

void ModuleEditor::openReference(const std::string& name,std::uint16_t type) {
    if(name.empty()||name=="****")throw std::runtime_error("Enter a resource name first.");
    const auto resolver=moduleResources();auto source=resolver(name,type);
    if(!source)throw std::runtime_error(type==2009?"Script source is unavailable: "+name+".nss. A compiled .ncs cannot be edited as source.":"Missing conversation: "+name+".dlg");
    const auto key=resourceKey(*source);std::vector<std::uint8_t> bytes;
    wxDialog dialog(this,wxID_ANY,wxui::toWx(source->fileName+" / "+moduleName_),wxDefaultPosition,FromDIP(wxSize(1120,760)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);wxTextCtrl* text=nullptr;neodlg::ui::DLGEditorPanel* editor=nullptr;std::unique_ptr<wxMenuBar> menus;
    if(type==2029) {
        neomodules::Context context;context.embedded=true;context.compact=true;context.resolveResource=resolver;context.captureResourceResolver=[resolver]{return [resolver](const std::string& name,std::uint16_t type,const neoshared::bif::JobControl& job){neomdl::ResourceLoadScope loading(job);return resolver(name,type);};};
        context.closeRequested=[&]{dialog.EndModal(wxID_CANCEL);};
        editor=neodlg::ui::createEditorPanel(&dialog,std::move(context));if(!editor->openResource(*source))throw std::runtime_error("Could not open "+source->fileName);
        if(session_) {editor->activeModel()->loadTlk(neoshared::game::findExistingPathCaseInsensitive(session_->installation()->installPath/"dialog.tlk"));editor->refreshActiveDocument();}
        menus=editor->takeMenus();auto* tools=new wxBoxSizer(wxHORIZONTAL);
        for(std::size_t i=0;i<menus->GetMenuCount();++i) {
            const auto title=menus->GetMenuLabelText(i);
            if(title=="File"||title=="Import"||title=="Export")continue;
            auto* button=new wxButton(&dialog,wxID_ANY,title);auto* menu=menus->GetMenu(i);tools->Add(button,0,wxALL,3);
            button->Bind(wxEVT_BUTTON,[editor,menu](wxCommandEvent&){editor->PopupMenu(menu);});
        }
        box->Add(tools,0,wxEXPAND);box->Add(editor,1,wxEXPAND);editor->setAppearance(dark_,scale_);
    } else {
        box->Add(new wxStaticText(&dialog,wxID_ANY,"Source edits must be compiled into .ncs before the game uses them."),0,wxALL,8);
        text=new wxTextCtrl(&dialog,wxID_ANY,wxString::From8BitData(reinterpret_cast<const char*>(source->bytes.data()),source->bytes.size()),wxDefaultPosition,wxDefaultSize,wxTE_MULTILINE|wxTE_DONTWRAP);
        text->SetFont(wxFontInfo(10).Family(wxFONTFAMILY_TELETYPE));box->Add(text,1,wxEXPAND|wxALL,8);
    }
    box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,8);dialog.SetSizer(box);static_cast<wxButton*>(dialog.FindWindow(wxID_OK))->SetLabel("Apply to module");
    dialog.Bind(wxEVT_BUTTON,[&](wxCommandEvent&){try {
        if(editor) {
            if(!editor->applyPending())return;
            auto* model=editor->activeModel();if(!model)throw std::runtime_error("The conversation has been closed. Cancel to return to the module.");
            bytes=model->gff().SaveBytes();
        } else {
            const auto value=text->GetValue();const auto raw=value.To8BitData();
            if(wxString::From8BitData(raw.data(),raw.length())!=value)throw std::runtime_error("Script source contains characters outside its single-byte encoding.");
            bytes.assign(raw.data(),raw.data()+raw.length());
        }
        dialog.EndModal(wxID_OK);
    }catch(const std::exception& e){wxui::showError(&dialog,e);}},wxID_OK);
    dialog.Bind(wxEVT_CHAR_HOOK,[&](wxKeyEvent& event){if(event.ControlDown()&&event.GetKeyCode()=='S') {wxCommandEvent save(wxEVT_BUTTON,wxID_OK);dialog.GetEventHandler()->ProcessEvent(save);}else event.Skip();});
    wxui::applyTheme(&dialog,dark_);const auto result=dialog.ShowModal();
    // NeoDLG keeps raw pointers to its menus until the panel is destroyed.
    if(editor) {box->Detach(editor);delete editor;}
    if(result!=wxID_OK||bytes==source->bytes)return;
    rememberSelection();
    if(type==2029) {
        auto& resource=openBlueprintResource(*source,resolver);resource.model->gff().LoadBytes(bytes);resource.model->gff().dirty(true);stage(resource);fields_->refreshActiveDocument();
    } else {
        source->bytes=std::move(bytes);source->identity="module-import:script:"+neoshared::pathToUtf8(staging_)+"/"+source->fileName;source->sourcePath.clear();source->priority=neoshared::ResourcePriority::Working;
        addedTemplates_.insert_or_assign(key,std::move(*source));templateOrigins_.insert_or_assign(key,resolver);
    }
    recordEdit(type==2029?"Edit conversation":"Edit script source",false);setModuleStatusText("Updated "+key.first+"."+neomdl::resourceExtension(type)+" in this module. Save the module to write it.");
}

void ModuleEditor::verifyModule() {
    if(!areaControls_->applyPending())return;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    showResults(verificationResults_);verificationResults_->invalidate();
    const auto resolver=moduleResources();std::vector<ModulePackageInput> edits,inlineSources;
    if(parentArchive_)for(const auto& [key,source]:*parentArchive_->members)edits.push_back({source,resolver});
    for(const auto& [key,resource]:resources_)edits.push_back({resource.source,resolver});
    for(const auto& [key,source]:addedTemplates_)edits.push_back({source,templateOrigins_.at(key)});
    for(const auto& [identity,input]:inlineSources_)inlineSources.push_back(input);
    ModulePackage package;
    {
        wxProgressDialog progress("Verify module","Checking resource references...",100,this,wxPD_APP_MODAL|wxPD_ELAPSED_TIME);
        package=collectModulePackage({},localDirectory_,std::move(edits),inlineSources,resolver,game_,[&](const auto& label){progress.Pulse(wxui::toWx(label));});
    }
    auto issues=std::move(package.issues);const Key area{areaName(),kGit};
    const bool sceneCurrent=previewCurrent_&&!requested_&&!loading_.valid();
    if(!requested_&&!loading_.valid()&&!previewError_.empty())issues.push_back({area,{},"Scene error",previewError_});
    if(sceneCurrent) {
        const auto& scene=canvas_->areaScene();
        for(const auto& p:scene.placements()) {
            const std::string list=p.kind==neomdl::AreaObjectKind::Creature?"Creature List":p.kind==neomdl::AreaObjectKind::Door?"Door List":"Placeable List";
            for(const auto& problem:p.diagnostics)issues.push_back({area,list+"\\"+std::to_string(p.sourceIndex),"Object diagnostic",problem});
        }
        for(const auto& problem:scene.diagnostics())issues.push_back({area,{},"Scene diagnostic",problem});
        for(const auto& dependency:scene.dependencies())if(dependency.status==neomdl::DependencyStatus::Failed) {
            Key resource=area;for(const auto& [key,input]:resources_)if(input.source.identity==dependency.requester) {resource=key;break;}
            issues.push_back({resource,{},"Resource error",dependency.resref+"."+neomdl::resourceExtension(dependency.type)+": "+dependency.error});
        }
    }
    std::vector<EditorResult> rows;std::vector<std::pair<Key,std::string>> targets;
    for(const auto& issue:issues) {
        rows.push_back({issue.category,issue.resource.first+"."+neomdl::resourceExtension(issue.resource.second),issue.path,issue.message});
        targets.push_back({issue.resource,issue.path});
    }
    verificationTargets_=std::move(targets);
    verificationResults_->setRows(std::move(rows),sceneCurrent?
        "Module references and scene '"+area.first+"' checked. Runtime-generated references still need in-game verification.":
        "Module references checked. Load the 3D view, then refresh these results to include scene diagnostics.");
}

void ModuleEditor::refreshCameraControls() {
    const auto resource=resources_.find({areaName(),kGit});
    cameraControls_->load(resource==resources_.end()?nullptr:resource->second.model->gff().root(),game_==neomdl::model::GameVersion::Kotor2);
    if(previewCurrent_&&!requested_&&!loading_.valid()) {
        if(cameraControls_->previewing())previewCamera(cameraControls_->pendingCamera());
        else canvas_->previewAreaCameras(cameraControls_->records());
    }
}

void ModuleEditor::previewCamera(std::optional<neomdl::AreaCameraRecord> camera) {
    canvas_->cancelAreaPolygon();canvas_->cancelAreaGizmo();stopPainting();
    if(camera) {
        auto records=cameraControls_->records();records.at(camera->sourceIndex)=*camera;
        canvas_->previewAreaCameras(records,camera->sourceIndex);
    } else canvas_->useViewerCamera(false);
    updateActions();
}

void ModuleEditor::addCamera() {
    rememberSelection();auto& resource=resources_.at({areaName(),kGit});auto& root=*resource.model->gff().root();
    if(!root.GetFieldByLabel("CameraList"))root.AddField(std::make_unique<neogff::GffList>("CameraList"));
    auto& list=static_cast<neogff::GffList&>(*root.GetFieldByLabel("CameraList"));
    neomdl::AreaCameraRecord camera;camera.sourceIndex=list.count();camera.cameraId=0;
    std::set<std::int32_t> ids;for(const auto& entry:cameraControls_->records())ids.insert(entry.cameraId);
    while(ids.count(camera.cameraId))++camera.cameraId;
    if(selectedObject()!=wxNOT_FOUND)camera.position=placements_.at(selectedObject()).position;
    auto record=std::make_unique<neogff::GffStruct>();record->typeid_=14;list.AddStruct(std::move(record));
    selectedPath_="CameraList\\"+std::to_string(camera.sourceIndex);selectedPaths_={selectedPath_};editCamera(camera,true);
    showPane(InspectorPane,true);
    objectTabs_->SetSelection(objectTabs_->FindPage(cameraControls_));
}

void ModuleEditor::editGitSettings() {
    if(!areaControls_->applyPending())return;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    rememberSelection();auto& resource=resources_.at({areaName(),kGit});const auto area=resources_.find({areaName(),kAre});bool preview=false;
    if(!editGitProperties(this,*resource.model,area==resources_.end()?nullptr:area->second.model->gff().root(),moduleResources(),game_==neomdl::model::GameVersion::Kotor2,dark_,preview))return;
    stage(resource);fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();fields_->selectField("AreaProperties");
    refreshAreaControls();recordEdit("Edit GIT area settings",preview);if(preview)requestPreview();
}

void ModuleEditor::replaceTemplate() {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    const auto p=placements_.at(selectedObject());
    const auto& kind=*std::find_if(kObjectKinds.begin(),kObjectKinds.end(),[&](const auto& kind){return p.list==kind.list;});
    wxDialog dialog(this,wxID_ANY,"Change placed object's template",wxDefaultPosition,FromDIP(wxSize(780,620)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);box->Add(new wxStaticText(&dialog,wxID_ANY,"Placement and instance overrides are preserved."),0,wxALL,8);
    auto* picker=new ObjectPalette(&dialog);setPaletteResources(*picker);picker->restrictType(kind.type);
    box->Add(picker,1,wxEXPAND|wxALL,6);box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,6);dialog.SetSizer(box);
    auto* ok=static_cast<wxButton*>(dialog.FindWindow(wxID_OK));ok->SetLabel("Use template");ok->Disable();
    picker->Bind(EVT_BLUEPRINT_SELECTION_CHANGED,[picker,ok,type=kind.type](wxCommandEvent&){ok->Enable(picker->selectedType()==type);});
    wxui::applyTheme(&dialog,dark_);if(dialog.ShowModal()!=wxID_OK)return;
    rememberSelection();const auto name=importTemplate(picker->selectedBlueprint(),picker->selectedResources());
    auto& resource=resources_.at(identityKeys_.at(p.identity));auto& record=static_cast<neogff::GffStruct&>(*resource.model->gff().GetFieldByLabel(p.path));
    setField(record,std::make_unique<neogff::GffResRefField>(kind.reference,name));resource.model->gff().dirty(true);stage(resource);
    if(blueprintEditor_)blueprintEditor_->clear();
    fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();
    rebuildObjects();recordEdit("Change object template");requestPreview();
}

void ModuleEditor::editEncounterSpawns() {
    const auto p=placements_.at(selectedObject());auto spatial=encounterSpatial(p);
    if(!spatial.spawns)spatial.spawns=std::make_unique<neogff::GffList>("SpawnPointList");
    const auto bytes=[](const neogff::GffList& list){neogff::GffModel model;model.newFile("GIT");model.gff().root()->AddField(list.Clone());return model.gff().SaveBytes();};
    const auto before=bytes(*spatial.spawns);const bool k2=game_==neomdl::model::GameVersion::Kotor2;
    wxDialog dialog(this,wxID_ANY,"Encounter spawn points",wxDefaultPosition,FromDIP(wxSize(640,430)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);auto* grid=new wxGrid(&dialog,wxID_ANY);grid->CreateGrid(int(spatial.spawns->count()),4);
    const char* names[]={"X","Y","Z","Orientation"};
    for(unsigned i=0;i<4;++i)grid->SetColLabelValue(i,i<3?names[i]:k2?"Facing (degrees)":"Facing (unused in K1)");
    grid->SetColSize(3,FromDIP(190));
    const auto show=[&](int row){const auto fields=fieldsOf(*spatial.spawns->GetStruct(row));for(unsigned col=0;col<4;++col)grid->SetCellValue(row,col,wxui::toWx(decimal(scalar(fields,names[col])*(col==3?-kDegrees:1))));grid->SetReadOnly(row,3,!k2);};
    for(int row=0;row<grid->GetNumberRows();++row)show(row);
    box->Add(new wxStaticText(&dialog,wxID_ANY,"World positions. These points override the encounter template's spawn list."),0,wxALL,8);box->Add(grid,1,wxEXPAND|wxALL,6);
    auto* buttons=new wxBoxSizer(wxHORIZONTAL);auto* add=new wxButton(&dialog,wxID_ANY,"Add point");auto* remove=new wxButton(&dialog,wxID_ANY,"Remove point");auto* frame=new wxButton(&dialog,wxID_ANY,"Frame point");
    for(auto* button:{add,remove,frame})buttons->Add(button,0,wxALL,4);
    box->Add(buttons,0);
    const auto flush=[&]{if(grid->IsCellEditControlEnabled()){grid->SaveEditControlValue();grid->DisableCellEditControl();}};
    add->SetToolTip("Create a spawn point at this encounter's position. Edit its world coordinates in the list.");
    remove->SetToolTip("Remove the selected spawn point. An empty list leaves the engine to choose a spawn location.");
    frame->SetToolTip("Center the module preview on the selected spawn point.");
    add->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){flush();auto point=std::make_unique<neogff::GffStruct>();point->typeid_=unsigned(spatial.spawns->count());
        const float values[]={p.position.x,p.position.y,p.position.z,0};for(unsigned i=0;i<4;++i)point->AddField(std::make_unique<neogff::GffFloatField>(names[i],values[i]));
        spatial.spawns->AddStruct(std::move(point));grid->AppendRows();const auto row=grid->GetNumberRows()-1;show(row);grid->SetGridCursor(row,0);grid->MakeCellVisible(row,0);remove->Enable();frame->Enable(previewCurrent_);
    });
    remove->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){flush();const auto row=grid->GetGridCursorRow();spatial.spawns->DeleteStruct(unsigned(row));grid->DeleteRows(row);remove->Enable(grid->GetNumberRows()!=0);frame->Enable(grid->GetNumberRows()!=0&&previewCurrent_);if(grid->GetNumberRows())grid->SetGridCursor(std::min(row,grid->GetNumberRows()-1),0);});
    frame->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){try {flush();const auto row=grid->GetGridCursorRow();Vec3 point{neogff::ParseFloatDecimal(wxui::toStd(grid->GetCellValue(row,0))),neogff::ParseFloatDecimal(wxui::toStd(grid->GetCellValue(row,1))),neogff::ParseFloatDecimal(wxui::toStd(grid->GetCellValue(row,2)))};
        canvas_->framePosition(point,5);canvas_->setAreaMarkers({{"encounter-spawn",neomdl::ui::AreaMarkerKind::Encounter,point}},"encounter-spawn");
    }catch(const std::exception& e){wxui::showError(&dialog,e);}});
    remove->Enable(grid->GetNumberRows()!=0);frame->Enable(grid->GetNumberRows()!=0&&previewCurrent_);
    box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,6);dialog.SetSizer(box);
    dialog.Bind(wxEVT_BUTTON,[&](wxCommandEvent&){try {flush();
        for(int row=0;row<grid->GetNumberRows();++row)for(unsigned col=0;col<(k2?4u:3u);++col) {
            auto& point=*spatial.spawns->GetStruct(row);const auto text=wxui::toStd(grid->GetCellValue(row,col));
            const auto old=scalar(fieldsOf(point),names[col]);if(text==decimal(old*(col==3?-kDegrees:1)))continue;
            const auto value=neogff::ParseFloatDecimal(text)/(col==3?-kDegrees:1);setField(point,std::make_unique<neogff::GffFloatField>(names[col],value));
        }
        dialog.EndModal(wxID_OK);
    }catch(const std::exception& e){wxui::showError(&dialog,e);}},wxID_OK);
    wxui::applyTheme(&dialog,dark_);const auto result=dialog.ShowModal();updateGizmo();
    if(result!=wxID_OK||before==bytes(*spatial.spawns))return;
    rememberSelection();auto& resource=resources_.at(identityKeys_.at(p.identity));auto& record=static_cast<neogff::GffStruct&>(*resource.model->gff().GetFieldByLabel(p.path));
    setField(record,std::move(spatial.spawns));resource.model->gff().dirty(true);stage(resource);
    fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();recordEdit("Edit encounter spawn points",false);updateGizmo();
}

void ModuleEditor::editCamera(const neomdl::AreaCameraRecord& camera,bool adding) {
    if(!adding)rememberSelection();
    auto& resource=resources_.at({areaName(),kGit});
    auto& list=static_cast<neogff::GffList&>(*resource.model->gff().root()->GetFieldByLabel("CameraList"));auto copy=list.GetStruct(camera.sourceIndex)->Clone();auto& record=static_cast<neogff::GffStruct&>(*copy);
    setField(record,std::make_unique<neogff::GffIntField>("CameraID",camera.cameraId));
    setField(record,std::make_unique<neogff::GffPositionField>("Position",camera.position.x,camera.position.y,camera.position.z));
    setField(record,std::make_unique<neogff::GffOrientationField>("Orientation",camera.orientation.w,camera.orientation.x,camera.orientation.y,camera.orientation.z));
    for(const auto& [name,value]:std::array<std::pair<const char*,float>,4>{{{"Pitch",camera.pitch},{"Height",camera.height},{"FieldOfView",camera.fieldOfView},{"MicRange",camera.microphoneRange}}})setField(record,std::make_unique<neogff::GffFloatField>(name,value));
    list.allStructs().at(camera.sourceIndex).reset(static_cast<neogff::GffStruct*>(copy.release()));resource.model->gff().dirty(true);stage(resource);
    fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();fields_->selectField("CameraList\\"+std::to_string(camera.sourceIndex));
    rebuildObjects();recordEdit(adding?"Add camera":"Edit camera");
}

void ModuleEditor::setPaletteResources(ObjectPalette& palette) {
    palette.setResources(session_,catalog_,localDirectory_,[this]{return moduleResources();},[this]{
        std::map<Key,neomdl::GameResourceEntry> entries;
        const auto add=[&](const Key& key,const ResourceDocument& source) {
            entries.insert_or_assign(key,neomdl::GameResourceEntry{key.first,key.second,source.sourceDescription});
        };
        if(parentArchive_)for(const auto& [key,source]:*parentArchive_->members)add(key,source);
        for(const auto& [key,resource]:resources_)if(const auto original=parentBytes_.find(key);original==parentBytes_.end()||*original->second!=resource.source.bytes)add(key,resource.source);
        for(const auto& [key,source]:addedTemplates_)add(key,source);
        std::vector<neomdl::GameResourceEntry> templates;
        for(auto& [key,entry]:entries)templates.push_back(std::move(entry));
        return templates;
    });
}

neomdl::ResourceResolver ModuleEditor::moduleResources() const {
    std::map<Key,ResourceDocument> edits;
    for(const auto& [key,resource]:resources_)edits.emplace(key,resource.source);
    for(const auto& [key,source]:addedTemplates_)edits.insert_or_assign(key,source);
    const auto local=localDirectory_.empty()?neomdl::ResourceResolver{}:neomdl::directoryResources(localDirectory_);
    return [edits=std::make_shared<const std::map<Key,ResourceDocument>>(std::move(edits)),archives=archiveResources_,parent=bool(parentArchive_),local,mod=modFolder_,module=moduleName_,game=session_?session_->resolver():hostResources_](const std::string& name,std::uint16_t type)->std::optional<ResourceDocument> {
        const Key key{neomdl::resourceKey(name),type};if(const auto found=edits->find(key);found!=edits->end())return found->second;
        if(parent)if(auto source=archives(name,type))return source;
        if(mod&&mod->shadows(name,type,module))return mod->resolve(name,type,module,neomdl::resourceLoadJob());
        if(!parent)if(auto source=archives(name,type))return source;
        if(local)if(auto source=local(name,type))return source;
        return game(name,type);
    };
}

Resource& ModuleEditor::openBlueprintResource(ResourceDocument source,const neomdl::ResourceResolver& resolver) {
    const auto key=resourceKey(source);auto found=resources_.find(key);
    if(found!=resources_.end()) {fields_->activateResource(found->second.source.identity);return found->second;}
    const auto snapshot=std::make_shared<const std::vector<std::uint8_t>>(source.bytes);
    const bool imported=source.identity.rfind("module-import:",0)==0;
    for(auto& state:history_) {
        const auto staged=state.templates.find(key);
        // Opening an imported template does not make it exist before its import.
        if(imported&&staged==state.templates.end())continue;
        state.bytes.emplace(key,staged==state.templates.end()||staged->second.bytes==*snapshot?
            snapshot:std::make_shared<const std::vector<std::uint8_t>>(staged->second.bytes));
        state.origins.emplace(key,resolver);
    }
    templateOrigins_.emplace(key,resolver);savedBytes_.emplace(key,snapshot);
    if(!imported)parentBytes_.emplace(key,snapshot);
    identityKeys_[source.identity]=key;
    inputs_.insert(inputs_.end(),source.protectedInputs.begin(),source.protectedInputs.end());
    fields_->openResource(source);auto& resource=resources_.emplace(key,Resource{std::move(source),fields_->activeModel(),snapshot}).first->second;
    return resource;
}

void ModuleEditor::editBlueprint(bool templateOnly) {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    const auto& p=placements_.at(selectedObject());
    const auto& kind=*std::find_if(kObjectKinds.begin(),kObjectKinds.end(),[&](const auto& k){return p.list==k.list;});
    const auto& root=*resources_.at(identityKeys_.at(p.identity)).model->gff().root();
    const auto& record=*static_cast<const neogff::GffList&>(*root.GetFieldByLabel(p.list)).GetStruct(p.index);
    auto resolver=moduleResources();const auto* templates=dynamic_cast<const neogff::GffByteField*>(root.GetFieldByLabel("UseTemplates"));
    blueprintType_=kind.type;blueprintPath_.clear();
    if(templateOnly||(kind.type!=2058&&templates&&templates->value)) {
        const auto name=neomdl::resourceKey(record.GetFieldByLabel(kind.reference)->GetString());
        auto source=resolver(name,kind.type);if(!source)throw std::runtime_error("Missing blueprint: "+name);
        auto& resource=openBlueprintResource(std::move(*source),resolver);blueprintKey_=resourceKey(resource.source);
    } else {blueprintKey_=identityKeys_.at(p.identity);blueprintPath_=p.path;}
    if(kind.type==2025&&!blueprintPath_.empty())if(const auto* ref=storedItemReference(record)) {
        auto source=resolver(ref->GetString(),2025);if(!source)throw std::runtime_error("Item template not found: "+ref->GetString()+".uti");
        auto& resource=openBlueprintResource(std::move(*source),resolver);blueprintKey_=resourceKey(resource.source);blueprintPath_.clear();
    }
    showBlueprintEditor();
}

void ModuleEditor::showBlueprintEditor() {
    auto& resource=resources_.at(blueprintKey_);
    if(!blueprintEditor_) {
        BlueprintEditor::Actions actions;
        actions.openReference=[this](const auto& name,std::uint16_t type){openReference(name,type);};
        actions.edit=[this](const std::string& path,const std::string& type,const std::string& value,const std::string& label){
            rememberSelection();auto& resource=resources_.at(blueprintKey_);
            const auto target=blueprintPath_.empty()?path:blueprintPath_+"\\"+path;editBlueprintField(*resource.model,target,type,value);
            stage(resource);fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();fields_->selectField(target);
            recordEdit("Edit blueprint "+label);if(!blueprintPath_.empty())rebuildObjects();requestPreview();
        };
        actions.mutate=[this](const auto& change,const auto& label){
            rememberSelection();auto& resource=resources_.at(blueprintKey_);
            if(blueprintPath_.empty())change(*resource.model);
            else {
                neogff::GffModel copy;copy.newFile(blueprintType_==2025?"UTI":blueprintType_==2051?"UTM":blueprintType(blueprintType_).signature);
                auto& target=blueprintRoot();copy.gff().root()->allFields().clear();
                for(const auto& field:target.allFields())copy.gff().root()->AddField(field->Clone());
                change(copy);target.allFields()=std::move(copy.gff().root()->allFields());resource.model->gff().dirty(true);
            }
            stage(resource);fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();recordEdit(label);requestPreview();
        };
        actions.addItem=[this](ResourceDocument item,const neomdl::ResourceResolver& resolver){
            rememberSelection();auto& resource=resources_.at(blueprintKey_);auto& root=blueprintRoot();
            auto entry=std::make_unique<neogff::GffStruct>();
            if(blueprintPath_.empty())entry->AddField(std::make_unique<neogff::GffResRefField>("InventoryRes",importTemplate(std::move(item),resolver)));
            else {neogff::GffFile file;file.LoadBytes(item.bytes);for(const auto& field:file.root()->allFields())if(field->GetLabel()!="ObjectId"&&field->GetLabel()!="EquippedRes"&&field->GetLabel()!="InventoryRes")entry->AddField(field->Clone());}
            if(!root.GetFieldByLabel("ItemList"))root.AddField(std::make_unique<neogff::GffList>("ItemList"));
            auto& list=static_cast<neogff::GffList&>(*root.GetFieldByLabel("ItemList"));entry->typeid_=0;
            setField(*entry,std::make_unique<neogff::GffByteField>("Infinite",0));
            list.AddStruct(std::move(entry));resource.model->gff().dirty(true);stage(resource);fields_->refreshActiveDocument();recordEdit("Add shop item");blueprintEditor_->selectInventory(list.count()-1);requestPreview();
        };
        actions.stock=[this](BlueprintEditor::StockAction action,std::size_t index,bool enabled){
            rememberSelection();auto& resource=resources_.at(blueprintKey_);auto& list=static_cast<neogff::GffList&>(*blueprintRoot().GetFieldByLabel("ItemList"));
            if(action==BlueprintEditor::StockAction::Remove)list.allStructs().erase(list.allStructs().begin()+index);
            else if(action==BlueprintEditor::StockAction::Duplicate) {auto copy=list.GetStruct(index)->Clone();clearStoredObjectIds(static_cast<neogff::GffStruct&>(*copy));list.AddStruct(static_cast<neogff::GffStruct*>(copy.release()));}
            else {auto& item=*list.GetStruct(index);setField(item,std::make_unique<neogff::GffByteField>("Infinite",enabled?1:0));}
            resource.model->gff().dirty(true);stage(resource);fields_->refreshActiveDocument();recordEdit("Edit shop stock");requestPreview();
        };
        actions.itemFields=[this](const std::string& name,std::uint16_t type){auto resolver=moduleResources();auto& resource=openBlueprintResource(resolver(name,type).value(),resolver);blueprintKey_=resourceKey(resource.source);blueprintPath_.clear();blueprintType_=type;blueprintEditor_->setEmbedded(false);blueprintEditor_->setSourceNote(" - module item template.");blueprintRecord_=resource.model->gff().root();blueprintEditor_->open(type,game_,resource.source.fileName,*blueprintRecord_,resolver,session_,catalog_,localDirectory_);};
        actions.embeddedItem=[this](const std::string& path){
            const auto target=blueprintPath_+"\\"+path;
            const auto& item=static_cast<const neogff::GffStruct&>(*resources_.at(blueprintKey_).model->gff().GetFieldByLabel(target));
            if(const auto* ref=storedItemReference(item)) {
                auto resolver=moduleResources();auto source=resolver(ref->GetString(),2025);if(!source)throw std::runtime_error("Item template not found: "+ref->GetString()+".uti");
                auto& resource=openBlueprintResource(std::move(*source),resolver);blueprintKey_=resourceKey(resource.source);blueprintPath_.clear();
            } else blueprintPath_=target;
            blueprintType_=2025;blueprintRecord_=&blueprintRoot();auto& resource=resources_.at(blueprintKey_);
            blueprintEditor_->setEmbedded(!blueprintPath_.empty());blueprintEditor_->setSourceNote(blueprintPath_.empty()?" - item template; affects instances using this template.":" - "+blueprintPath_+"; edits only this embedded item.");
            blueprintEditor_->open(2025,game_,resource.source.fileName,*blueprintRecord_,moduleResources(),session_,catalog_,localDirectory_);
        };
        actions.fields=[this]{showFields(true);fields_->activateResource(resources_.at(blueprintKey_).source.identity);fields_->refreshActiveDocument();if(!blueprintPath_.empty())fields_->selectField(blueprintPath_);fields_->SetFocus();};
        actions.save=[this]{saveResources();};actions.package=[this]{packageModule(moduleName_);};actions.undo=[this]{stepHistory(false);};actions.redo=[this]{stepHistory(true);};
        blueprintEditor_=new BlueprintEditor(this,std::move(actions));
    }
    blueprintEditor_->setEmbedded(!blueprintPath_.empty());
    blueprintEditor_->setSourceNote(blueprintPath_.empty()?" - module blueprint; affects instances using this template.":" - "+blueprintPath_+"; edits only this placed instance.");
    blueprintRecord_=&blueprintRoot();blueprintEditor_->open(blueprintType_,game_,resource.source.fileName,*blueprintRecord_,moduleResources(),session_,catalog_,localDirectory_);
    wxui::applyTheme(blueprintEditor_,dark_);rememberSelection();updateActions();
}

void ModuleEditor::editInstanceOverrides() {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    const auto p=placements_.at(selectedObject());auto& resource=resources_.at(identityKeys_.at(p.identity));
    const auto type=std::uint16_t(p.list=="Door List"?2042:p.list=="Placeable List"?2044:2032);
    const auto& record=static_cast<const neogff::GffStruct&>(*resource.model->gff().GetFieldByLabel(p.path));
    auto resolver=moduleResources();const auto name=record.GetFieldByLabel("TemplateResRef")->GetString();
    auto source=resolver(name,type);if(!source)throw std::runtime_error("Missing blueprint: "+name);
    neogff::GffFile blueprint;blueprint.LoadBytes(source->bytes);
    neogff::GffModel view;view.newFile(blueprintType(type).signature);
    for(const auto& field:record.allFields())view.gff().root()->AddField(field->Clone());
    // Unlike the link and tint values, absent label/tag fields inherit from the template.
    for(const auto* field:{"TransitionDestin","Tag"})
        if((std::string(field)!="Tag"||type==2042)&&!view.gff().root()->GetFieldByLabel(field))
            if(const auto* inherited=blueprint.root()->GetFieldByLabel(field))view.gff().root()->AddField(inherited->Clone());
    wxDialog dialog(this,wxID_ANY,"Placed instance settings",wxDefaultPosition,FromDIP(wxSize(660,530)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);
    box->Add(new wxStaticText(&dialog,wxID_ANY,wxui::toWx(p.label+" - changes affect only this placed instance.")),0,wxALL,8);
    auto* editor=new TemplateEditor(&dialog,type,[&](const auto& path,const auto& fieldType,const auto& value,const auto& label) {
        rememberSelection();editBlueprintField(view,path,fieldType,value);
        const auto field=path.substr(0,path.find('('));
        auto& target=static_cast<neogff::GffStruct&>(*resource.model->gff().GetFieldByLabel(p.path));
        setField(target,view.gff().root()->GetFieldByLabel(field)->Clone());resource.model->gff().dirty(true);stage(resource);
        fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();fields_->selectField(p.path+"\\"+field);
        recordEdit("Edit instance "+label);rebuildObjects();requestPreview();
    },[&](const auto& change,const auto& label) {
        // Only copy fields actually changed by the operation, leaving inherited
        // display values unmaterialized in the placed record.
        const auto bytes=[](const neogff::GffField& field) {neogff::GffModel one;one.newFile("GFF");one.gff().root()->AddField(field.Clone());return one.gff().SaveBytes();};
        std::map<std::string,std::vector<std::uint8_t>> before;
        for(const auto& field:view.gff().root()->allFields())before.emplace(field->GetLabel(),bytes(*field));
        change(view);rememberSelection();auto& target=static_cast<neogff::GffStruct&>(*resource.model->gff().GetFieldByLabel(p.path));
        for(const auto& field:view.gff().root()->allFields())if(!before.count(field->GetLabel())||before.at(field->GetLabel())!=bytes(*field))setField(target,field->Clone());
        resource.model->gff().dirty(true);stage(resource);fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();recordEdit(label);rebuildObjects();requestPreview();
    },true);
    editor->setResourceContext(session_,catalog_,localDirectory_);editor->open(*view.gff().root(),resolver,game_);
    box->Add(editor,1,wxEXPAND|wxALL,6);box->Add(dialog.CreateButtonSizer(wxCLOSE),0,wxALL|wxALIGN_RIGHT,8);dialog.SetSizer(box);dialog.SetEscapeId(wxID_CLOSE);
    dialog.Bind(wxEVT_BUTTON,[&](wxCommandEvent&){if(editor->applyPending())dialog.EndModal(wxID_CLOSE);},wxID_CLOSE);
    dialog.Bind(wxEVT_CLOSE_WINDOW,[&](wxCloseEvent& e){if(editor->applyPending())dialog.EndModal(wxID_CLOSE);else e.Veto();});
    wxui::applyTheme(&dialog,dark_);dialog.ShowModal();
}

neogff::GffStruct& ModuleEditor::blueprintRoot() const {
    auto& file=resources_.at(blueprintKey_).model->gff();
    return blueprintPath_.empty()?*file.root():static_cast<neogff::GffStruct&>(*file.GetFieldByLabel(blueprintPath_));
}

void ModuleEditor::refreshBlueprintEditor(bool itemsChanged) {
    if(blueprintEditor_&&blueprintEditor_->IsShown()) {
        if(!blueprintPath_.empty()&&!resources_.at(blueprintKey_).model->gff().GetFieldByLabel(blueprintPath_)) {blueprintEditor_->clear();return;}
        blueprintRecord_=&blueprintRoot();blueprintEditor_->refresh(*blueprintRecord_,moduleResources(),itemsChanged);
    }
}

bool ModuleEditor::blueprintChanged(const EditState& state,bool& itemsChanged) const {
    itemsChanged=false;bool changed=false;
    if(blueprintEditor_&&blueprintEditor_->IsShown())for(const auto& entry:resources_)
        if((entry.first==blueprintKey_||entry.first.second==2025)&&
                (!state.bytes.count(entry.first)||entry.second.source.bytes!=*state.bytes.at(entry.first))) {
            changed=true;if(entry.first.second==2025)itemsChanged=true;
        }
    return changed;
}

EditState ModuleEditor::captureEdit(const std::string& action) const {
    EditState state;
    for(const auto& [key,resource]:resources_)state.bytes.emplace(key,resource.snapshot);
    state.walkmeshes=walkmeshSnapshots_;
    for(const auto& [key,source]:addedTemplates_)if(key.second!=kWok)state.templates.emplace(key,source);
    state.imports=importedTemplates_;
    state.origins=templateOrigins_;
    state.inlineSources=inlineSources_;
    state.area=areaName();state.path=selectedPath_;state.selection=selectedPaths_;state.identity=fields_->activeResourceIdentity();state.action=action;
    return state;
}

void ModuleEditor::editModuleAreaList(ModuleControls::AreaAction action,std::size_t index,const std::string& name) {
    rememberSelection();auto& resource=resources_.at({"module",kIfo});auto& root=*resource.model->gff().root();
    if(!root.GetFieldByLabel("Mod_Area_list"))root.AddField(std::make_unique<neogff::GffList>("Mod_Area_list"));
    auto& list=static_cast<neogff::GffList&>(*root.GetFieldByLabel("Mod_Area_list"));auto& records=list.allStructs();
    using Action=ModuleControls::AreaAction;
    switch(action) {
    case Action::Add: {
        auto area=std::make_unique<neogff::GffStruct>();area->typeid_=6;
        area->AddField(std::make_unique<neogff::GffResRefField>("Area_Name",neomdl::resourceKey(name)));list.AddStruct(std::move(area));break;
    }
    case Action::Rename:setField(*records.at(index),std::make_unique<neogff::GffResRefField>("Area_Name",neomdl::resourceKey(name)));break;
    case Action::Remove:records.erase(records.begin()+index);break;
    case Action::Up:std::swap(records.at(index),records.at(index-1));break;
    case Action::Down:std::swap(records.at(index),records.at(index+1));break;
    }
    resource.model->gff().dirty(true);stage(resource);fields_->activateResource(resource.source.identity);fields_->refreshActiveDocument();
    refreshModuleControls();rebuildObjects();recordEdit("Edit module area list");requestPreview();
}

void ModuleEditor::rememberSelection() {
    if(history_.empty())return;
    auto& state=history_[historyIndex_];
    state.area=areaName();state.path=selectedPath_;state.selection=selectedPaths_;state.identity=fields_->activeResourceIdentity();
}

void ModuleEditor::updateDirty() {
    for(auto& [key,resource]:resources_)resource.model->gff().dirty(resource.source.bytes!=*savedBytes_.at(key));
    templatesDirty_=addedTemplates_.size()!=savedTemplateBytes_.size()||
        std::any_of(addedTemplates_.begin(),addedTemplates_.end(),[&](const auto& entry){
            const auto saved=savedTemplateBytes_.find(entry.first);
            if(saved==savedTemplateBytes_.end())return true;
            if(entry.first.second==kWok&&walkmeshSnapshots_.at(entry.first)==saved->second)return false;
            return entry.second.bytes!=*saved->second;
        });
}

void ModuleEditor::recordEdit(const std::string& action,bool preview) {
    auto state=captureEdit(action);state.preview=preview;
    const auto& current=history_[historyIndex_];
    const bool sameTemplates=state.templates.size()==current.templates.size()&&std::equal(state.templates.begin(),state.templates.end(),current.templates.begin(),
        [](const auto& a,const auto& b){return a.first==b.first&&a.second.bytes==b.second.bytes;});
    if(state.bytes==current.bytes&&state.walkmeshes==current.walkmeshes&&state.imports==current.imports&&sameTemplates)return;
    invalidateResults();
    const bool importsChanged=state.imports!=current.imports;
    bool itemsChanged;const bool blueprint=blueprintChanged(current,itemsChanged);
    const bool paletteChanged=std::any_of(resources_.begin(),resources_.end(),[&](const auto& entry){return !editableResource(entry.first.second)&&(!current.bytes.count(entry.first)||entry.second.snapshot!=current.bytes.at(entry.first));});
    history_.erase(history_.begin()+historyIndex_+1,history_.end());
    history_.push_back(std::move(state));++historyIndex_;refreshHistory();
    updateDirty();updateActions();
    if(blueprint)refreshBlueprintEditor(itemsChanged);
    if(importsChanged||blueprint||paletteChanged)palette_->refreshResources();
}

void ModuleEditor::refreshHistory() {
    historyList_->Freeze();historyList_->DeleteAllItems();
    for(std::size_t i=0;i<history_.size();++i) {
        const auto row=historyList_->InsertItem(long(i),wxString::Format("%zu",i));
        historyList_->SetItem(row,1,i==0?wxString("Module opened"):wxui::toWx(history_[i].action));
        historyList_->SetItem(row,2,i==historyIndex_?"Current":i<historyIndex_?"Applied":"Undone");
        if(i==historyIndex_)historyList_->SetItemFont(row,historyList_->GetFont().Bold());
    }
    historyList_->SetItemState(long(historyIndex_),wxLIST_STATE_SELECTED|wxLIST_STATE_FOCUSED,wxLIST_STATE_SELECTED|wxLIST_STATE_FOCUSED);
    historyList_->EnsureVisible(long(historyIndex_));
    historyList_->Thaw();updateHistoryAction();
}

void ModuleEditor::updateHistoryAction() {
    const auto row=historyList_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);
    historyRestore_->Enable(row!=wxNOT_FOUND&&std::size_t(row)!=historyIndex_);
}

void ModuleEditor::stepHistory(bool redo) {
    if(!applyPendingHistoryFields())return;
    if(redo) {if(historyIndex_+1<history_.size())restoreEdit(historyIndex_+1);}
    else if(historyIndex_>0)restoreEdit(historyIndex_-1);
}

void ModuleEditor::restoreHistorySelection() {
    const auto row=historyList_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);
    if(row==wxNOT_FOUND||std::size_t(row)==historyIndex_)return;
    const auto index=std::size_t(row),previous=historyIndex_;
    try {
        if(!applyPendingHistoryFields())return;
        if(historyIndex_!=previous&&index>previous) {
            wxMessageBox("Pending field edits replaced the redo history. Choose a state from the updated list.","History",wxOK|wxICON_INFORMATION,this);
            return;
        }
        restoreEdit(index);
    }catch(const std::exception& e){wxui::showError(this,e);}
}

void ModuleEditor::restoreEdit(std::size_t index) {
    invalidateResults();
    canvas_->cancelWalkmeshStroke();
    canvas_->cancelAreaPolygon();
    canvas_->cancelAreaGizmo();
    const auto& state=history_.at(index);
    const auto current=captureEdit();
    const bool metadataOnly=state.area==areaName()&&
        ((index+1==historyIndex_&&!history_[historyIndex_].preview)||(historyIndex_+1==index&&!state.preview));
    auto before=current.templates.begin(),after=state.templates.begin();bool sameModels=true;
    for(;;) {
        while(before!=current.templates.end()&&before->first.second==kVis)++before;
        while(after!=state.templates.end()&&after->first.second==kVis)++after;
        if(before==current.templates.end()||after==state.templates.end()) {sameModels=before==current.templates.end()&&after==state.templates.end();break;}
        if(before->first!=after->first||before->second.bytes!=after->second.bytes) {sameModels=false;break;}
        ++before;++after;
    }
    const bool spatialOnly=previewCurrent_&&!requested_&&!loading_.valid()&&state.area==areaName()&&state.bytes==current.bytes&&state.imports==current.imports&&sameModels;
    bool itemsChanged;const bool blueprint=blueprintChanged(state,itemsChanged);
    selecting_=true;
    const bool documentsChanged=resources_.size()!=state.bytes.size()||
        std::any_of(resources_.begin(),resources_.end(),[&](const auto& entry){return !state.bytes.count(entry.first);});
    if(documentsChanged) {
        if(blueprintEditor_)blueprintEditor_->clear();
        cameraControls_->stopPreview();cameraControls_->load(nullptr,game_==neomdl::model::GameVersion::Kotor2);
        areaControls_->load(nullptr,game_==neomdl::model::GameVersion::Kotor2);moduleControls_->load(nullptr,{});
        fields_->clearDocuments();identityKeys_.clear();
        for(auto it=resources_.begin();it!=resources_.end();) {
            if(!state.bytes.count(it->first))it=resources_.erase(it);else ++it;
        }
        for(const auto& [key,bytes]:state.bytes)if(!resources_.count(key))
            resources_.emplace(key,Resource{state.templates.at(key),nullptr,bytes});
    }
    for(auto& [key,resource]:resources_) {
        if(documentsChanged) {
            resource.source.bytes=*state.bytes.at(key);
            fields_->openResource(resource.source);resource.model=fields_->activeModel();identityKeys_[resource.source.identity]=key;
        } else if(resource.source.bytes!=*state.bytes.at(key)) {
            resource.source.bytes=*state.bytes.at(key);
            resource.model->gff().LoadBytes(resource.source.bytes);
        }
        resource.snapshot=state.bytes.at(key);
    }
    std::map<Key,ResourceDocument> walkmeshResources;
    for(auto it=addedTemplates_.begin();it!=addedTemplates_.end();) {
        if(it->first.second!=kWok) {++it;continue;}
        it->second.bytes=*state.walkmeshes.at(it->first);walkmeshResources.insert(addedTemplates_.extract(it++));
    }
    addedTemplates_=state.templates;addedTemplates_.merge(walkmeshResources);walkmeshSnapshots_=state.walkmeshes;importedTemplates_=state.imports;
    templateOrigins_=state.origins;
    inlineSources_=state.inlineSources;
    historyIndex_=index;refreshHistory();selectedPath_=state.path;selectedPaths_=state.selection;
    const auto areaChanged=areaName()!=state.area;areas_->SetStringSelection(wxui::toWx(state.area));
    if(areaChanged) {canvas_->clearArea();previewCurrent_=false;ownerPaths_.clear();pathOwners_.clear();}
    updateDirty();fields_->activateResource(state.identity);fields_->refreshActiveDocument();rebuildObjects();refreshAreaControls();
    const auto selected=selectedObject();
    if(selected!=wxNOT_FOUND&&placements_[selected].identity==state.identity)refreshObjectSelection(selected,true);
    selecting_=false;restoreWalkmeshes();
    if(spatialOnly) {restoreRoomVisibility();updateActions();}
    else if(metadataOnly)updateActions();else requestPreview();
    if(blueprint)refreshBlueprintEditor(itemsChanged);
    const bool paletteChanged=std::any_of(resources_.begin(),resources_.end(),[&](const auto& entry){return !editableResource(entry.first.second)&&(!current.bytes.count(entry.first)||entry.second.snapshot!=current.bytes.at(entry.first));});
    if(current.imports!=state.imports||blueprint||paletteChanged)palette_->refreshResources();
    setModuleStatusText(wxui::toWx(index==0?"Restored the original module resources.":"Restored: "+state.action));
}

EncounterSpatial ModuleEditor::encounterSpatial(const Placement& p) const {
    const auto& root=*resources_.at(identityKeys_.at(p.identity)).model->gff().root();
    const auto& record=*static_cast<const neogff::GffList&>(*root.GetFieldByLabel(p.list)).GetStruct(p.index);
    const auto* geometry=dynamic_cast<const neogff::GffList*>(record.GetFieldByLabel("Geometry"));
    const auto* spawns=dynamic_cast<const neogff::GffList*>(record.GetFieldByLabel("SpawnPointList"));
    const bool inheritedGeometry=!geometry;
    const auto* templates=dynamic_cast<const neogff::GffByteField*>(root.GetFieldByLabel("UseTemplates"));
    neogff::GffFile blueprint;Vec3 origin=p.position;
    if(templates&&templates->value&&(!geometry||!spawns)) {
        const auto fields=fieldsOf(record);
        const auto name=neomdl::resourceKey(fields.at("TemplateResRef")->GetString());
        blueprint.LoadBytes(sceneTemplate(name,2040).value().bytes);
        if(!geometry) {
            geometry=dynamic_cast<const neogff::GffList*>(blueprint.root()->GetFieldByLabel("Geometry"));
            const auto fields=fieldsOf(*blueprint.root());origin={scalar(fields,"XPosition"),scalar(fields,"YPosition"),scalar(fields,"ZPosition")};
        }
        if(!spawns)spawns=dynamic_cast<const neogff::GffList*>(blueprint.root()->GetFieldByLabel("SpawnPointList"));
    }
    EncounterSpatial spatial;spatial.origin=origin;spatial.inheritedGeometry=inheritedGeometry;
    if(geometry) {
        auto copy=geometry->Clone();spatial.geometry.reset(static_cast<neogff::GffList*>(copy.release()));
    }
    if(spawns) {auto copy=spawns->Clone();spatial.spawns.reset(static_cast<neogff::GffList*>(copy.release()));}
    return spatial;
}

void ModuleEditor::updateGizmo() {
    if(canvas_->areaGizmoDragging()||canvas_->areaPolygonDragging()||canvas_->areaPolygonDrawing()||canvas_->walkmeshDragging())return;
    const bool sceneReady=previewCurrent_&&!requested_&&!loading_.valid()&&!cameraControls_->previewing();
    if(objectTabs_->GetCurrentPage()==walkmeshPage_||objectTabs_->GetCurrentPage()==roomsPage_) {
        canvas_->setAreaGizmo(neomdl::ui::AreaGizmoMode::None);canvas_->setAreaPolygon({},false);canvas_->setAreaMarkers({},{});
        if(sceneReady&&objectTabs_->GetCurrentPage()==roomsPage_&&moveRoom_->GetValue()&&frameRoom_->IsEnabled()) {
            const auto bounds=selectedRoomBounds();
            canvas_->setAreaGizmo(neomdl::ui::AreaGizmoMode::Move,{(bounds.minimum.x+bounds.maximum.x)/2,(bounds.minimum.y+bounds.maximum.y)/2,(bounds.minimum.z+bounds.maximum.z)/2});
            gizmoHint_->SetLabel("Move room: drag XYZ or the XY center. LYT, WOK and checked placements move together. Esc cancels.");
        } else if(sceneReady&&objectTabs_->GetCurrentPage()==walkmeshPage_&&showWalkmesh_->GetValue()&&walkmeshTool_->GetSelection()==2&&!canvas_->selectedWalkmeshVertices().empty()) {
            canvas_->setAreaGizmo(neomdl::ui::AreaGizmoMode::Move,vertexPivot());
            gizmoHint_->SetLabel("Move selected walkmesh vertices with XYZ or the XY center. Grid snapping applies. Esc cancels.");
        } else gizmoHint_->SetLabel(objectTabs_->GetCurrentPage()==roomsPage_?"Rooms: click a boundary edge to inspect its connection. Drag to orbit; right-drag to pan.":"Walkmesh: click or box-select faces or vertices. Alt-drag orbits; right-drag pans.");
        gizmoHint_->SetToolTip(gizmoHint_->GetLabel());return;
    }
    const auto selected=selectedObject();
    const bool ready=sceneReady&&!painting()&&selected!=wxNOT_FOUND&&objectSelectable(placements_[selected]);
    std::vector<neomdl::ui::AreaEditorMarker> markers;
    if(sceneReady)for(const auto& p:placements_) {
        if(!objectVisible(p))continue;
        using Kind=neomdl::ui::AreaMarkerKind;
        if(p.list=="WaypointList")markers.push_back({p.path,Kind::Waypoint,p.position});
        if(p.list=="SoundList")markers.push_back({p.path,Kind::Sound,p.position});
        if(p.list=="CameraList")markers.push_back({p.path,Kind::Camera,p.position});
        if(p.list=="List")markers.push_back({p.path,Kind::Item,p.position});
        if(p.list=="Encounter List")markers.push_back({p.path,Kind::Encounter,p.position});
        if(p.list=="TriggerList")markers.push_back({p.path,Kind::Trigger,p.position});
        if(p.list=="StoreList")markers.push_back({p.path,Kind::Store,p.position});
        if(p.coordinates==Placement::Coordinates::Entry)markers.push_back({p.path,Kind::Entry,p.position});
    }
    for(auto& marker:markers) {const auto& p=placements_.at(findPlacement(marker.path));marker.selectable=objectSelectable(p);marker.selected=selectedPaths_.count(marker.path)!=0;}
    canvas_->setAreaMarkers(std::move(markers),selectedPath_);
    const auto tool=gizmoTool_->GetSelection();
    auto mode=tool<3?static_cast<neomdl::ui::AreaGizmoMode>(tool):neomdl::ui::AreaGizmoMode::None;
    std::vector<Vec3> footprint;
    if(ready&&placements_[selected].list=="TriggerList") {
        for(const auto& trigger:canvas_->areaScene().triggers())if(trigger.sourceIndex==placements_[selected].index)footprint=trigger.worldFootprint;
    } else if(ready&&placements_[selected].list=="Encounter List") {
        const auto& p=placements_[selected];const auto spatial=encounterSpatial(p);
        if(spatial.geometry)
            for(const auto& point:spatial.geometry->allStructs()) {
                const auto fields=fieldsOf(*point);footprint.push_back({spatial.origin.x+scalar(fields,"X"),spatial.origin.y+scalar(fields,"Y"),spatial.origin.z+scalar(fields,"Z")});
            }
    }
    if(selectedPaths_.size()>1)footprint.clear();
    encounterFootprint_=footprint;
    const bool sound=ready&&placements_[selected].list=="SoundList";
    if(sound)for(const auto& record:canvas_->areaScene().sounds())if(record.sourceIndex==placements_[selected].index&&record.positional&&record.maximumDistance>0) {
        for(unsigned i=0;i<48;++i) {const float angle=float(i)*6.28318530718f/48;footprint.push_back({record.position.x+std::cos(angle)*record.maximumDistance,record.position.y+std::sin(angle)*record.maximumDistance,record.position.z});}
    }
    canvas_->setAreaPolygon(std::move(footprint),tool==3&&ready&&!sound&&selectedPaths_.size()==1);
    if(ready) {
        const auto& p=placements_[selected];
        if(selectedPaths_.size()==1&&mode==neomdl::ui::AreaGizmoMode::Rotate&&p.rotation==Placement::Rotation::None) {
            canvas_->setAreaGizmo(neomdl::ui::AreaGizmoMode::None);
            gizmoHint_->SetLabel("This object has no heading field. Use Move or edit its orientation in Fields.");return;
        }
        canvas_->setAreaGizmo(mode,selectedPaths_.size()>1?selectionCenter():p.position,selectedPaths_.size()>1?0.0f:p.heading);
    } else canvas_->setAreaGizmo(neomdl::ui::AreaGizmoMode::None);
    gizmoHint_->SetLabel(tool==3?"Select a trigger or encounter, then drag its yellow vertices. Redraw footprint replaces the polygon.":mode==neomdl::ui::AreaGizmoMode::Move?
        "Drag X (red), Y (green), Z (blue), or the center for XY. Esc cancels.":
        mode==neomdl::ui::AreaGizmoMode::Rotate?"Drag the blue ring to change heading. Esc cancels.":
        "Select an object, then choose Move or Rotate.");
    gizmoHint_->SetToolTip(gizmoHint_->GetLabel());
}

void ModuleEditor::beginTriggerDrawing(bool create) {
    stopPainting();canvas_->cancelAreaGizmo();canvas_->cancelAreaPolygon();rememberSelection();
    drawingNewTrigger_=create;gizmoTool_->SetSelection(3);canvas_->setAreaGizmo(neomdl::ui::AreaGizmoMode::None);
    const bool encounter=create?palette_->selectedType()==2040:placements_.at(selectedObject()).list=="Encounter List";
    const auto limit=encounter?std::optional<std::size_t>{}:std::optional<std::size_t>{neomdl::ui::kAreaTriggerVertexLimit};
    if(create) {
        const auto options=groupMode()?groups_->placementOptions():palette_->placementOptions();canvas_->beginAreaPolygon(options.planeZ,options.zOffset,limit);
    } else canvas_->beginAreaPolygon(placements_.at(selectedObject()).position.z,0,limit);
}

void ModuleEditor::writeTriggerGeometry(const Placement& p,const std::vector<Vec3>& points,int vertex) {
    auto& resource=resources_.at(identityKeys_.at(p.identity));
    auto& list=dynamic_cast<neogff::GffList&>(*resource.model->gff().root()->GetFieldByLabel(p.list));
    auto& record=*list.GetStruct(p.index);
    const bool encounter=p.list=="Encounter List";
    auto spatial=encounter?encounterSpatial(p):EncounterSpatial{};
    if(encounter)spatial.rebase(p.position);
    const auto* original=encounter?spatial.geometry.get():dynamic_cast<const neogff::GffList*>(record.GetFieldByLabel("Geometry"));
    auto geometry=std::make_unique<neogff::GffList>("Geometry");
    const std::array<const char*,3> labels=encounter?std::array<const char*,3>{"X","Y","Z"}:std::array<const char*,3>{"PointX","PointY","PointZ"};
    const float origin[]={p.position.x,p.position.y,p.position.z};
    for(std::size_t i=0;i<points.size();++i) {
        std::unique_ptr<neogff::GffStruct> point;
        const bool inherited=!original||i>=original->count();
        if(!inherited) {auto copy=original->GetStruct(i)->Clone();point.reset(static_cast<neogff::GffStruct*>(copy.release()));}
        else {point=std::make_unique<neogff::GffStruct>();point->typeid_=encounter?std::uint32_t(i):3;}
        if(vertex<0||i==std::size_t(vertex)||inherited) {
            const float values[]={points[i].x,points[i].y,points[i].z};
            for(std::size_t axis=0;axis<3;++axis) {
                if(!inherited&&scalar(fieldsOf(*point),labels[axis])+origin[axis]==values[axis])continue;
                setField(*point,std::make_unique<neogff::GffFloatField>(labels[axis],values[axis]-origin[axis]));
            }
        }
        geometry->AddStruct(std::move(point));
    }
    setField(record,std::move(geometry));resource.model->gff().dirty(true);stage(resource);
}

void ModuleEditor::polygonChanged(const neomdl::ui::AreaPolygonEvent& event) {
    try {
        if(event.phase==neomdl::ui::AreaGizmoPhase::Begin) {
            rememberSelection();updateActions();
            gizmoHint_->SetLabel(event.drawing?"Click corners; click the first point, double-click, or press Enter to finish. Backspace removes a corner. Esc cancels.":
                "Drag the vertex in XY. Grid and walkmesh settings apply. Esc cancels.");
            gizmoHint_->SetToolTip(gizmoHint_->GetLabel());return;
        }
        if(event.drawing) {
            if(event.phase==neomdl::ui::AreaGizmoPhase::Commit) {
                if(drawingNewTrigger_)insertObject(*palette_,event.points.front(),palette_->placementOptions(),event.points);
                else {
                    const auto p=placements_.at(selectedObject());
                    if(p.list=="TriggerList")canvas_->previewAreaTriggerGeometry(p.index,event.points);
                    writeTriggerGeometry(p,event.points,-1);
                    fields_->refreshActiveDocument();rebuildObjects();recordEdit("Redraw polygon footprint");requestPreview();
                }
            } else if(event.phase==neomdl::ui::AreaGizmoPhase::Preview)
                setModuleStatusText(wxString::Format("Polygon: %zu corners. Enter finishes; Backspace removes the last corner.",event.points.size()));
        } else {
            const auto p=placements_.at(selectedObject());if(p.list=="TriggerList")canvas_->previewAreaTriggerGeometry(p.index,event.points);
            if(event.phase==neomdl::ui::AreaGizmoPhase::Commit) {
                writeTriggerGeometry(p,event.points,event.vertex);fields_->refreshActiveDocument();rebuildObjects();
                recordEdit("Move polygon vertex");requestPreview();
            }
        }
        updateActions();
    } catch(const std::exception& e) {canvas_->cancelAreaPolygon();updateActions();wxui::showError(this,e);}
}

void ModuleEditor::gizmoChanged(const neomdl::ui::AreaGizmoEvent& event) {
    try {
        if(event.phase==neomdl::ui::AreaGizmoPhase::Begin)
            gizmoTarget_=objectTabs_->GetCurrentPage()==roomsPage_?GizmoTarget::Room:objectTabs_->GetCurrentPage()==walkmeshPage_?GizmoTarget::Vertices:GizmoTarget::Object;
        if(gizmoTarget_!=GizmoTarget::Object) {
            if(gizmoTarget_==GizmoTarget::Room)moveRoomGizmo(event);else moveVertices(event);
            if(event.phase==neomdl::ui::AreaGizmoPhase::Commit||event.phase==neomdl::ui::AreaGizmoPhase::Cancel)gizmoTarget_=GizmoTarget::Object;
            return;
        }
        if(event.phase==neomdl::ui::AreaGizmoPhase::Begin) {rememberSelection();groupDrag_=selectedObjects();groupPivot_=selectionCenter();updateActions();return;}
        if(groupDrag_.size()>1) {
            if(event.phase==neomdl::ui::AreaGizmoPhase::Commit)transformSelection(event.position,event.heading);
            else {
                const auto angle=event.phase==neomdl::ui::AreaGizmoPhase::Cancel?0:event.heading;
                const auto position=event.phase==neomdl::ui::AreaGizmoPhase::Cancel?groupPivot_:event.position;
                const auto rotation=neomdl::planarTransform(angle,false,false);std::vector<neomdl::ui::AreaTriggerTransform> triggers;
                for(const auto& p:groupDrag_) {
                    auto point=rotation.point(p.position,groupPivot_);point.x+=position.x-groupPivot_.x;point.y+=position.y-groupPivot_.y;point.z+=position.z-groupPivot_.z;
                    previewTransform(p,point,p.heading+angle,false);if(p.list=="TriggerList")triggers.push_back({p.index,point,angle});
                }
                if(!triggers.empty())canvas_->previewAreaTriggers(triggers);
            }
            if(event.phase!=neomdl::ui::AreaGizmoPhase::Preview) {groupDrag_.clear();refreshObjectSelection(selectedObject(),false);}return;
        }
        const auto& p=placements_.at(selectedObject());
        const float values[]={event.position.x,event.position.y,event.position.z,event.heading};
        for(std::size_t i=0;i<4;++i)transform_[i]->ChangeValue(wxui::toWx(decimal(values[i])));
        if(event.phase==neomdl::ui::AreaGizmoPhase::Commit)applyTransform();
        else previewTransform(p,event.position,event.heading);
        if(event.phase!=neomdl::ui::AreaGizmoPhase::Preview)updateActions();
    } catch(const std::exception& e) {canvas_->cancelAreaGizmo();wxui::showError(this,e);}
}

void ModuleEditor::previewTransform(const Placement& p,Vec3 position,float heading,bool trigger) {
    canvas_->moveAreaMarker(p.path,position);
    if(trigger&&p.list=="TriggerList")canvas_->previewAreaTrigger(p.index,position,heading-p.heading);
    if(p.list=="CameraList")canvas_->previewAreaCamera(p.index,position);
    if(p.list=="Encounter List"&&selectedPaths_.size()==1) {
        auto points=encounterFootprint_;
        for(auto& point:points) {
            point.x+=position.x-p.position.x;point.y+=position.y-p.position.y;point.z+=position.z-p.position.z;
        }
        canvas_->setAreaPolygon(std::move(points),gizmoTool_->GetSelection()==3);
    }
    for(const auto& placement:canvas_->areaScene().placements()) {
        const auto list=placement.kind==neomdl::AreaObjectKind::Creature?"Creature List":
            placement.kind==neomdl::AreaObjectKind::Door?"Door List":"Placeable List";
        if(p.list==list&&p.index==placement.sourceIndex&&placement.runtimeInstance) {
            const auto orientation=heading!=p.heading?neomdl::gitBearingFrame({},heading/kDegrees).orientation:placement.frame.orientation;
            canvas_->setSceneOwnerWorld(*placement.runtimeInstance,neomdl::model::nodeTransform(position,orientation));
        }
    }
}

void ModuleEditor::rebuildObjects() {
    placements_.clear();objects_->Clear();
    const auto git=resources_.find({areaName(),kGit});
    if(git!=resources_.end()) {
        const auto& identity=git->second.source.identity;
        for(const auto& field:git->second.model->gff().root()->allFields()) {
            const auto* list=dynamic_cast<const neogff::GffList*>(field.get());
            if(!list)continue;
            const bool camera=list->GetLabel()=="CameraList";
            const auto kind=std::find_if(kObjectKinds.begin(),kObjectKinds.end(),[&](const auto& value){return list->GetLabel()==value.list;});
            if(!camera&&kind==kObjectKinds.end())continue;
            for(std::size_t i=0;i<list->count();++i) {
                const auto& record=*list->GetStruct(i);
                if(!camera&&record.typeid_!=kind->structure)continue;
                const auto fields=fieldsOf(record);
                Placement p;p.identity=identity;p.list=list->GetLabel();p.index=i;
                p.path=p.list+"\\"+std::to_string(i);
                if(camera) {
                    p.coordinates=Placement::Coordinates::Vector;
                    if(const auto* point=typed<neogff::GffPositionField>(fields,"Position"))p.position={point->value[0],point->value[1],point->value[2]};
                } else {
                    const bool shortNames=kind->shortCoordinates;
                    p.coordinates=shortNames?Placement::Coordinates::Short:Placement::Coordinates::Long;
                    p.position={scalar(fields,shortNames?"X":"XPosition"),
                        scalar(fields,shortNames?"Y":"YPosition"),scalar(fields,shortNames?"Z":"ZPosition")};
                }
                if(!camera&&kind->bearing) {
                    p.rotation=Placement::Rotation::Bearing;p.heading=scalar(fields,"Bearing")*kDegrees;
                } else if(!camera&&kind->type!=2035&&kind->type!=2040) {
                    p.rotation=Placement::Rotation::Direction;
                    p.heading=std::atan2(-scalar(fields,"XOrientation"),scalar(fields,"YOrientation"))*kDegrees;
                }
                p.label=p.list+" ["+std::to_string(i)+"]";
                for(const auto* name:{"Tag","TemplateResRef","ResRef","CameraID"})if(const auto* value=record.GetFieldByLabel(name)) {
                    if(!value->GetString().empty()) {p.label+=" : "+value->GetString();break;}
                }
                placements_.push_back(std::move(p));
            }
        }
    }
    const auto ifo=resources_.find({"module",kIfo});
    if(ifo!=resources_.end()) {
        const auto fields=fieldsOf(*ifo->second.model->gff().root());
        const auto* entry=typed<neogff::GffResRefField>(fields,"Mod_Entry_Area");
        if(entry&&neomdl::resourceKey(entry->GetString())==areaName()) {
            Placement p;p.identity=ifo->second.source.identity;p.path="$entry";p.label="Module entry";
            p.coordinates=Placement::Coordinates::Entry;p.rotation=Placement::Rotation::Entry;
            p.position={scalar(fields,"Mod_Entry_X"),scalar(fields,"Mod_Entry_Y"),scalar(fields,"Mod_Entry_Z")};
            const auto direction=entryDirection(fields);p.heading=std::atan2(-direction.x,direction.y)*kDegrees;
            placements_.push_back(std::move(p));
        }
    }
    for(const auto& placement:placements_)objects_->Append(wxui::toWx(placement.label));
    refreshCameraControls();
    for(auto it=selectedPaths_.begin();it!=selectedPaths_.end();)if(findPlacement(*it)==wxNOT_FOUND)it=selectedPaths_.erase(it);else ++it;
    if(!selectedPath_.empty()&&findPlacement(selectedPath_)!=wxNOT_FOUND)selectedPaths_.insert(selectedPath_);
    refreshObjectSelection(findPlacement(selectedPath_),false);
}

void ModuleEditor::selectObject(int index,bool selectField,bool additive) {
    if(!additive)selectedPaths_.clear();
    else if(index==wxNOT_FOUND) {refreshObjectSelection(selectedObject(),selectField);return;}
    if(index!=wxNOT_FOUND&&!objectSelectable(placements_.at(index)))index=wxNOT_FOUND;
    if(index!=wxNOT_FOUND) {
        const auto& path=placements_.at(index).path;
        if(additive&&selectedPaths_.count(path)) {selectedPaths_.erase(path);index=selectedPaths_.empty()?wxNOT_FOUND:findPlacement(*selectedPaths_.rbegin());}
        else selectedPaths_.insert(path);
    }
    refreshObjectSelection(index,selectField);
}
void ModuleEditor::refreshObjectSelection(int index,bool selectField) {
    objects_->DeselectAll();for(const auto& path:selectedPaths_)objects_->SetSelection(findPlacement(path),true);
    selectedPath_=index==wxNOT_FOUND?std::string{}:placements_.at(index).path;
    std::set<neomdl::LightOwnerId> selectedOwners;
    for(const auto& path:selectedPaths_) {const auto& owners=pathOwners_[path];selectedOwners.insert(owners.begin(),owners.end());}
    canvas_->setSelectedAreaOwners(std::move(selectedOwners));
    if(index!=wxNOT_FOUND) {
        const auto& p=placements_[index];
        if(p.list=="CameraList") {
            cameraControls_->select(p.index);
            if(cameraControls_->previewing()&&previewCurrent_&&!requested_&&!loading_.valid())previewCamera(cameraControls_->pendingCamera());
        }
        std::string source="Inline GIT fields supply this object's properties.";
        const auto& root=*resources_.at(identityKeys_.at(p.identity)).model->gff().root();
        const auto* templates=dynamic_cast<const neogff::GffByteField*>(root.GetFieldByLabel("UseTemplates"));
        if(p.coordinates==Placement::Coordinates::Entry)source="Entry position and direction are saved in module.ifo.";
        else if(p.list=="WaypointList")source="Waypoint properties are embedded in GIT. The engine grounds their height on the walkmesh.";
        else if(p.list=="CameraList")source="GIT supplies camera position and quaternion orientation. K1 allows 50 cameras; K2 allows 70.";
        else if(templates&&templates->value) {
            if(p.list=="Door List")source="UTD supplies door state. GIT supplies placement, links, and K2 tag/tweak color.";
            else if(p.list=="Placeable List")source="UTP supplies appearance, animation and inventory. GIT supplies placement and K2 tweak color.";
            else if(p.list=="Creature List")source="UTC supplies creature properties. GIT supplies placement; the engine may adjust it to a safe location.";
            else if(p.list=="TriggerList")source="UTT supplies type, scripts and facing. GIT supplies position, links and footprint; rotation edits the footprint.";
            else if(p.list=="SoundList")source="UTS supplies sound properties. GIT supplies position and generated type.";
            else if(p.list=="List")source="UTI supplies item properties. GIT supplies placement and facing; the item is shown with a selectable marker.";
            else if(p.list=="StoreList")source="UTM supplies store properties and inventory. GIT uses ResRef for its template, plus position and facing. The store is shown with a selectable marker.";
            else if(p.list=="Encounter List")source="UTE supplies encounter rules and creatures. GIT overrides the template's footprint and world-space spawn points. Spatial edits are saved on this instance.";
        }
        transform_[2]->SetToolTip(p.list=="WaypointList"?"Waypoint Z coordinate. Normal game area loading adjusts the waypoint to the area's surface height.":"Position Z coordinate in the module, in game units.");
        objectSource_->SetLabel(wxui::toWx(source));objectSource_->Wrap(FromDIP(195));objectSource_->GetParent()->Layout();
        const float values[]={p.position.x,p.position.y,p.position.z,p.heading};
        for(std::size_t i=0;i<4;++i)transform_[i]->ChangeValue(wxui::toWx(decimal(values[i])));
        transform_[3]->SetToolTip("Facing in degrees. The editor stores the required bearing or direction vector for this object type.");
        if(selectField) {
            selecting_=true;
            fields_->activateResource(p.identity);
            fields_->selectField(p.coordinates==Placement::Coordinates::Entry?"Mod_Entry_X":p.path);
            selecting_=false;
        }
    } else {
        for(auto* field:transform_)field->Clear();
        objectSource_->SetLabel("Select an object to see where its properties load from.");
        objectSource_->Wrap(FromDIP(195));
    }
    if(selectedPaths_.size()>1) {
        const auto center=selectionCenter();const float values[]={center.x,center.y,center.z,0};
        for(unsigned i=0;i<4;++i)transform_[i]->ChangeValue(wxui::toWx(decimal(values[i])));
        transform_[3]->SetToolTip("Rotate the group by this many degrees around its center. Positions, facing, footprints and encounter spawns rotate together.");
        objectSource_->SetLabel(wxString::Format("%zu objects selected. XYZ is the group center; heading is a rotation offset.",selectedPaths_.size()));objectSource_->Wrap(FromDIP(240));
    }
    updateActions();
    if(transitionChanged_)transitionChanged_();
}

void ModuleEditor::applyTransform() {
    if(selectedPaths_.size()>1) {
        const Vec3 position{neogff::ParseFloatDecimal(wxui::toStd(transform_[0]->GetValue())),neogff::ParseFloatDecimal(wxui::toStd(transform_[1]->GetValue())),neogff::ParseFloatDecimal(wxui::toStd(transform_[2]->GetValue()))};
        transformSelection(position,neogff::ParseFloatDecimal(wxui::toStd(transform_[3]->GetValue())));return;
    }
    const auto p=placements_.at(selectedObject());
    auto& resource=resources_.at(identityKeys_.at(p.identity));
    float values[4];
    for(std::size_t i=0;i<3;++i)values[i]=neogff::ParseFloatDecimal(wxui::toStd(transform_[i]->GetValue()));
    if(p.rotation!=Placement::Rotation::None)values[3]=neogff::ParseFloatDecimal(wxui::toStd(transform_[3]->GetValue()));
    const float previous[]={p.position.x,p.position.y,p.position.z};
    const bool positionChanged=values[0]!=previous[0]||values[1]!=previous[1]||values[2]!=previous[2];
    const bool rotationChanged=p.rotation!=Placement::Rotation::None&&values[3]!=p.heading;
    if(!positionChanged&&!rotationChanged)return;
    rememberSelection();
    if(p.list=="Encounter List"&&positionChanged) {
        auto& record=*static_cast<neogff::GffList&>(*resource.model->gff().root()->GetFieldByLabel(p.list)).GetStruct(p.index);
        encounterSpatial(p).materialize(record,p.position);
        if(auto* spawns=static_cast<neogff::GffList*>(record.GetFieldByLabel("SpawnPointList")))for(auto& spawn:spawns->allStructs()) {
            const auto fields=fieldsOf(*spawn);const char* labels[]={"X","Y","Z"};
            for(std::size_t axis=0;axis<3;++axis)if(values[axis]!=previous[axis])setField(*spawn,std::make_unique<neogff::GffFloatField>(labels[axis],scalar(fields,labels[axis])+values[axis]-previous[axis]));
        }
    }
    if(p.list=="TriggerList") {
        auto& list=dynamic_cast<neogff::GffList&>(*resource.model->gff().root()->GetFieldByLabel(p.list));
        auto& record=*list.GetStruct(p.index);
        const auto* original=dynamic_cast<const neogff::GffList*>(record.GetFieldByLabel("Geometry"));
        std::unique_ptr<neogff::GffList> geometry;
        const auto angle=rotationChanged?(values[3]-p.heading)/kDegrees:0.0f;
        if(original&&rotationChanged) {
            auto copy=original->Clone();geometry.reset(static_cast<neogff::GffList*>(copy.release()));
            for(auto& point:geometry->allStructs()) {
                const auto fields=fieldsOf(*point);const auto x=scalar(fields,"PointX"),y=scalar(fields,"PointY");
                setField(*point,std::make_unique<neogff::GffFloatField>("PointX",x*std::cos(angle)-y*std::sin(angle)));
                setField(*point,std::make_unique<neogff::GffFloatField>("PointY",x*std::sin(angle)+y*std::cos(angle)));
            }
        } else if(!original&&previewCurrent_) {
            const auto& triggers=canvas_->areaScene().triggers();
            const auto& trigger=*std::find_if(triggers.begin(),triggers.end(),[&](const auto& value){return value.sourceIndex==p.index;});
            geometry=std::make_unique<neogff::GffList>("Geometry");
            for(const auto& point:trigger.worldFootprint) {
                const auto x=point.x-p.position.x,y=point.y-p.position.y;
                auto vertex=std::make_unique<neogff::GffStruct>();vertex->typeid_=3;
                vertex->AddField(std::make_unique<neogff::GffFloatField>("PointX",x*std::cos(angle)-y*std::sin(angle)));
                vertex->AddField(std::make_unique<neogff::GffFloatField>("PointY",x*std::sin(angle)+y*std::cos(angle)));
                vertex->AddField(std::make_unique<neogff::GffFloatField>("PointZ",point.z-p.position.z));
                geometry->AddStruct(std::move(vertex));
            }
        }
        if(geometry)setField(record,std::move(geometry));
    }
    auto& root=*resource.model->gff().root();
    auto& record=p.coordinates==Placement::Coordinates::Entry?root:*static_cast<neogff::GffList&>(*root.GetFieldByLabel(p.list)).GetStruct(p.index);
    const auto set=[&](const std::string& name,float value) {setField(record,std::make_unique<neogff::GffFloatField>(name,value));};
    if(p.coordinates==Placement::Coordinates::Vector&&positionChanged)
        setField(record,std::make_unique<neogff::GffPositionField>("Position",values[0],values[1],values[2]));
    else if(p.coordinates!=Placement::Coordinates::Vector) {
        const char* shortNames[]={"X","Y","Z"};
        const char* longNames[]={"XPosition","YPosition","ZPosition"};
        const char* entryNames[]={"Mod_Entry_X","Mod_Entry_Y","Mod_Entry_Z"};
        for(std::size_t i=0;i<3;++i)if(values[i]!=previous[i])set(p.coordinates==Placement::Coordinates::Entry?entryNames[i]:
                p.coordinates==Placement::Coordinates::Short?shortNames[i]:longNames[i],values[i]);
    }
    const float heading=p.rotation==Placement::Rotation::None?0.0f:values[3]/kDegrees;
    if(rotationChanged&&p.rotation==Placement::Rotation::Bearing)set("Bearing",heading);
    if(rotationChanged&&(p.rotation==Placement::Rotation::Direction||p.rotation==Placement::Rotation::Entry)) {
        set(p.rotation==Placement::Rotation::Entry?"Mod_Entry_Dir_X":"XOrientation",-std::sin(heading));
        set(p.rotation==Placement::Rotation::Entry?"Mod_Entry_Dir_Y":"YOrientation",std::cos(heading));
    }
    resource.model->gff().dirty(true);
    previewTransform(p,{values[0],values[1],values[2]},rotationChanged?values[3]:p.heading);
    stage(resource);fields_->refreshActiveDocument();rebuildObjects();
    recordEdit(positionChanged?(rotationChanged?"Transform object":"Move object"):"Rotate object");requestPreview();
}

bool ModuleEditor::copyObjects() {
    auto copied=captureObjects();if(!copied)return false;
    objectClipboard=std::move(copied);updateActions();
    setModuleStatusText("Objects copied. Paste in another area or right-click a destination and choose Paste objects here.");return true;
}
void ModuleEditor::saveGroup() {
    wxFileDialog dialog(this,"Save selected object group",{},"objects.neogroup","NeoToolKit object groups (*.neogroup)|*.neogroup",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
    if(dialog.ShowModal()!=wxID_OK)return;
    const auto path=neosettings::pathFromWx(dialog.GetPath());
    if(neomdl::resourceKey(neoshared::pathToUtf8(path.extension()))!=".neogroup")throw std::runtime_error("Save object groups with the .neogroup extension.");
    const auto copied=captureObjects();if(!copied)return;
    saveObjectGroup(*copied,path);showPane(PalettePane,true);stopPainting();paletteMode_->SetSelection(1);palettePages_->SetSelection(1);if(session_)setGroupResources();groups_->addFile(path);
    setModuleStatusText("Saved object group: "+neosettings::pathToWx(path));
}
std::shared_ptr<const ObjectClipboard> ModuleEditor::captureObjects() {
    if(!canCopyObjects())return {};
    if((blueprintEditor_&&!blueprintEditor_->applyPending())||!areaControls_->applyPending())return {};
    const auto group=selectedObjects();const auto resolver=moduleResources();
    neogff::GffModel fragment;fragment.newFile("GIT");
    const auto& original=resources_.at({areaName(),kGit});
    if(const auto* flag=original.model->gff().root()->GetFieldByLabel("UseTemplates"))fragment.gff().root()->AddField(flag->Clone());
    std::vector<std::pair<neomdl::ResourceDependency,neomdl::ResourceResolver>> visuals;
    std::vector<std::string> sounds;
    for(const auto& p:group) {
        auto copy=original.model->gff().GetFieldByLabel(p.path)->Clone();auto& record=static_cast<neogff::GffStruct&>(*copy);
        if(p.list=="Encounter List")encounterSpatial(p).materialize(record,p.position);
        if(p.list=="TriggerList"&&!record.GetFieldByLabel("Geometry")&&templateBacked(p)) {
            const auto name=record.GetFieldByLabel("TemplateResRef")->GetString();const auto source=resolver(name,2032);
            if(!source)throw std::runtime_error("Missing trigger blueprint: "+name+".utt");
            neogff::GffFile blueprint;blueprint.LoadBytes(source->bytes);const auto* geometry=blueprint.root()->GetFieldByLabel("Geometry");
            if(!geometry)throw std::runtime_error(name+".utt has no Geometry footprint.");
            auto footprint=geometry->Clone();const auto origin=fieldsOf(*blueprint.root());
            for(auto& point:static_cast<neogff::GffList&>(*footprint).allStructs()) {
                const auto fields=fieldsOf(*point);
                const char* labels[]{"PointX","PointY","PointZ"};const char* positions[]{"XPosition","YPosition","ZPosition"};const float placed[]{p.position.x,p.position.y,p.position.z};
                for(unsigned i=0;i<3;++i)setField(*point,std::make_unique<neogff::GffFloatField>(labels[i],scalar(fields,labels[i])+scalar(origin,positions[i])-placed[i]));
            }
            setField(record,std::move(footprint));
        }
        if(!fragment.gff().root()->GetFieldByLabel(p.list))fragment.gff().root()->AddField(std::make_unique<neogff::GffList>(p.list));
        static_cast<neogff::GffList&>(*fragment.gff().root()->GetFieldByLabel(p.list)).AddStruct(static_cast<neogff::GffStruct*>(copy.release()));
        if(previewCurrent_&&!requested_&&!loading_.valid()) {
            const auto kind=p.list=="Creature List"?neomdl::AreaObjectKind::Creature:p.list=="Door List"?neomdl::AreaObjectKind::Door:neomdl::AreaObjectKind::Placeable;
            if(p.list=="Creature List"||p.list=="Door List"||p.list=="Placeable List")
                for(const auto& placed:canvas_->areaScene().placements())if(placed.kind==kind&&placed.sourceIndex==p.index&&placed.runtimeInstance) {
                    const auto& doc=*canvas_->areaScene().object(*placed.runtimeInstance)->document();
                    for(const auto& dep:doc.dependencies())if(dep.status==neomdl::DependencyStatus::Found&&dep.type!=kWok)visuals.emplace_back(dep,doc.resourceResolver());
                }
            if(p.list=="SoundList")for(const auto& sound:canvas_->areaScene().sounds())if(sound.sourceIndex==p.index)
                sounds.insert(sounds.end(),sound.sounds.begin(),sound.sounds.end());
        }
    }
    ObjectClipboard copied;copied.game=game_;copied.source=moduleName_+" / "+areaName();copied.center=selectionCenter();copied.git=fragment.gff().SaveBytes();
    auto input=original.source;input.fileName="clipboard.git";input.bytes=copied.git;
    auto cancel=std::make_shared<std::atomic<bool>>(false);
    wxProgressDialog progress("Copy objects","Collecting copied object resources...",100,this,wxPD_APP_MODAL|wxPD_CAN_ABORT|wxPD_AUTO_HIDE);
    auto job=std::async(std::launch::async,[copied=std::move(copied),input=std::move(input),resolver,visuals=std::move(visuals),sounds=std::move(sounds),cancel]() mutable {
        neoshared::bif::JobControl control;control.cancelled=[cancel]{return cancel->load();};neomdl::ResourceLoadScope scope(control);
        copied.dependencies=collectModulePackage({}, {}, {{input,resolver}}, {},resolver,copied.game,[&](const std::string&){control.check();});
        copied.dependencies.resources.erase({"clipboard",kGit});
        const auto retain=[&](const std::string& name,std::uint16_t type,const neomdl::ResourceResolver& resolve) {
            control.check();const Key key{neomdl::resourceKey(name),type};if(copied.dependencies.resources.count(key))return;
            if(auto source=resolve(name,type))copied.dependencies.resources.emplace(key,std::move(*source));
            else copied.dependencies.issues.push_back({key,{},"Missing reference",name+"."+neomdl::resourceExtension(type)});
        };
        for(const auto& [dep,resolve]:visuals)retain(dep.resref,dep.type,resolve);
        for(const auto& name:sounds)retain(name,4,resolver);
        std::vector<std::string> scripts;for(const auto& [key,source]:copied.dependencies.resources)if(key.second==2010)scripts.push_back(key.first);
        for(const auto& name:scripts)if(auto source=resolver(name,2009))copied.dependencies.resources.emplace(Key{name,2009},std::move(*source));
        control.check();return copied;
    });
    while(job.wait_for(std::chrono::milliseconds(40))!=std::future_status::ready)if(!progress.Pulse())cancel->store(true);
    try {auto result=job.get();if(cancel->load())return {};return std::make_shared<const ObjectClipboard>(std::move(result));}
    catch(const neoshared::bif::JobCancelled&) {return {}; }
}

void ModuleEditor::pasteObjects(std::optional<Vec3> position) {
    if(!canPasteObjects())return;
    if((blueprintEditor_&&!blueprintEditor_->applyPending())||!areaControls_->applyPending())return;
    const auto clipboard=objectClipboard;
    if(!position&&wxWindow::FindFocus()==canvas_&&previewCurrent_) {
        const auto point=canvas_->ScreenToClient(wxGetMousePosition());
        if(canvas_->GetClientRect().Contains(point)) {
            position=canvas_->areaPlacementPoint(point);if(position)position=canvas_->snappedAreaPoint(*position);
            if(!position)throw std::runtime_error("No placement intersection at the cursor. Move it over the destination surface or paste from the object list to retain coordinates.");
        }
    }
    insertGroup(clipboard,position.value_or(clipboard->center));
}

bool ModuleEditor::insertGroup(std::shared_ptr<const ObjectClipboard> clipboard,Vec3 position,float heading,bool named) {
    if(!clipboard||clipboard->game!=game_)throw std::runtime_error("Select a loaded object group for this game.");
    if((blueprintEditor_&&!blueprintEditor_->applyPending())||!areaControls_->applyPending())return false;
    auto& resource=resources_.at({areaName(),kGit});const auto resolver=moduleResources();
    auto paste=prepareObjectPaste(*clipboard,resource.source.bytes,position,resolver,heading);
    struct Import {Key key;std::string source;bool conflict;};std::vector<Import> imports;
    for(const auto& [key,source]:paste.resources) {
        const auto existing=resolver(key.first,key.second);
        if(!existing||existing->bytes!=source.bytes)imports.push_back({key,existing?existing->sourceDescription:std::string{},bool(existing)});
    }
    if(!imports.empty()||!clipboard->dependencies.issues.empty()) {
        wxDialog review(this,wxID_ANY,"Paste objects and resources",wxDefaultPosition,FromDIP(wxSize(860,560)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
        auto* box=new wxBoxSizer(wxVERTICAL);
        auto* note=new wxStaticText(&review,wxID_ANY,wxString::Format("Paste %zu objects from %s. Relative positions, facing and tags are preserved within the group.\nReplacing a resource also affects existing objects that use it. Camera IDs are allocated in this area.",paste.paths.size(),wxui::toWx(clipboard->source)));
        note->Wrap(FromDIP(810));box->Add(note,0,wxEXPAND|wxALL,10);
        auto* grid=new wxGrid(&review,wxID_ANY);grid->CreateGrid(int(imports.size()),3);grid->SetRowLabelSize(0);
        grid->SetColLabelValue(0,"Resource");grid->SetColLabelValue(1,"Action");grid->SetColLabelValue(2,"Existing source");
        grid->SetColSize(0,220);grid->SetColSize(1,200);grid->SetColSize(2,360);
        wxArrayString actions;actions.Add("Keep destination");actions.Add("Replace with copied");
        for(std::size_t i=0;i<imports.size();++i) {
            const auto& item=imports[i];grid->SetCellValue(int(i),0,wxui::toWx(item.key.first+"."+neomdl::resourceExtension(item.key.second)));grid->SetReadOnly(int(i),0);
            grid->SetCellValue(int(i),1,item.conflict?"Keep destination":"Import");
            if(item.conflict)grid->SetCellEditor(int(i),1,new wxGridCellChoiceEditor(actions));else grid->SetReadOnly(int(i),1);
            grid->SetCellValue(int(i),2,wxui::toWx(item.source));grid->SetReadOnly(int(i),2);
        }
        box->Add(grid,1,wxEXPAND|wxLEFT|wxRIGHT,10);
        wxString details="Collected blueprint, inventory, encounter, dialogue and script references, plus assets resolved by the loaded object previews. Runtime-built names and assets absent from those previews need separate import.";
        for(const auto& issue:clipboard->dependencies.issues)details+="\nUnresolved: "+wxui::toWx(issue.message);
        auto* info=new wxTextCtrl(&review,wxID_ANY,details,wxDefaultPosition,FromDIP(wxSize(-1,100)),wxTE_MULTILINE|wxTE_READONLY);box->Add(info,0,wxEXPAND|wxALL,10);
        box->Add(review.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,8);review.SetSizer(box);static_cast<wxButton*>(review.FindWindow(wxID_OK))->SetLabel("Paste objects");wxui::applyTheme(&review,dark_);
        if(review.ShowModal()!=wxID_OK)return false;
        grid->SaveEditControlValue();
        std::vector<Import> selected;
        for(std::size_t i=0;i<imports.size();++i)
            if(!imports[i].conflict||grid->GetCellValue(int(i),1)=="Replace with copied")selected.push_back(std::move(imports[i]));
        imports=std::move(selected);
    }
    std::map<Key,ResourceDocument> approved;
    for(const auto& item:imports)approved.emplace(item.key,paste.resources.at(item.key));
    const auto origin=[sources=std::make_shared<const std::map<Key,ResourceDocument>>(approved),resolver](const std::string& name,std::uint16_t type)->std::optional<ResourceDocument> {
        const auto found=sources->find({neomdl::resourceKey(name),type});if(found!=sources->end())return found->second;return resolver(name,type);
    };
    rememberSelection();if(blueprintEditor_)blueprintEditor_->clear();
    for(auto& [key,source]:approved) {
        source.identity="module-clipboard:"+neoshared::pathToUtf8(staging_)+"/"+source.fileName;
        inputs_.insert(inputs_.end(),source.protectedInputs.begin(),source.protectedInputs.end());
        if(auto found=resources_.find(key);found!=resources_.end()) {found->second.model->gff().LoadBytes(source.bytes);stage(found->second);}
        addedTemplates_.insert_or_assign(key,std::move(source));templateOrigins_[key]=origin;
    }
    resource.model->gff().LoadBytes(paste.git);stage(resource);
    selectedPaths_=std::set<std::string>(paste.paths.begin(),paste.paths.end());selectedPath_=paste.paths.empty()?std::string{}:paste.paths.front();
    fields_->refreshActiveDocument();rebuildObjects();recordEdit(named?"Place object group":"Paste objects");palette_->refreshResources();
    objectTabs_->SetSelection(0);gizmoTool_->SetSelection(1);frameAfterPreview_=!named;requestPreview();refreshObjectSelection(selectedObject(),true);
    setModuleStatusText(wxString::Format(named?"Placed %zu objects. Click to place another group; Esc stops painting.":"Pasted %zu objects. Move or rotate the selection together; Undo removes the whole paste.",paste.paths.size()));
    return true;
}

void ModuleEditor::previewObject() {
    const auto& p=placements_.at(selectedObject());const auto kind=p.list=="Door List"?neomdl::AreaObjectKind::Door:neomdl::AreaObjectKind::Placeable;
    const auto& placements=canvas_->areaScene().placements();const auto found=std::find_if(placements.begin(),placements.end(),[&](const auto& placed){return placed.kind==kind&&placed.sourceIndex==p.index;});
    if(found==placements.end()||!found->runtimeInstance)throw std::runtime_error("This object's model is unavailable. Verify the module to inspect its resource errors.");
    wxArrayString choices;choices.Add("Authored state");
    if(kind==neomdl::AreaObjectKind::Door)for(const auto* label:{"Closed","Open, first direction","Open, second direction","Destroyed"})choices.Add(label);
    else for(const auto* label:{"Default","Activated","Deactivated","Destroyed","Open","Closed"})choices.Add(label);
    const auto choice=wxGetSingleChoiceIndex("Preview only. Stored object properties remain unchanged.","Object state",choices,this);if(choice==wxNOT_FOUND)return;
    std::string error;const auto instance=*found->runtimeInstance;
    if(!canvas_->previewAreaObjectState(instance,choice?std::optional<std::uint8_t>(std::uint8_t(choice-1)):std::nullopt,error))throw std::runtime_error(error);
    if(choice)previewedObjects_.insert(instance);else previewedObjects_.erase(instance);
    updateActions();setModuleStatusText("Object preview: "+choices[choice]+". Restore Authored Object States clears temporary poses.");
}
void ModuleEditor::restorePreviews() {
    for(auto it=previewedObjects_.begin();it!=previewedObjects_.end();) {
        std::string error;if(!canvas_->previewAreaObjectState(*it,std::nullopt,error))throw std::runtime_error(error);
        it=previewedObjects_.erase(it);
    }
    updateActions();setModuleStatusText("Restored authored object states.");
}
void ModuleEditor::stopSoundPreview() {
    soundCancel_->store(true);canvas_->stopSceneAudio();
}
void ModuleEditor::auditionSound() {
    const auto& p=placements_.at(selectedObject());const auto& sounds=canvas_->areaScene().sounds();
    const auto found=std::find_if(sounds.begin(),sounds.end(),[&](const auto& sound){return sound.sourceIndex==p.index;});
    if(found==sounds.end()||found->sounds.empty())throw std::runtime_error("This sound object has no available samples. Inspect its Sounds list and module diagnostics.");
    wxArrayString names;for(const auto& name:found->sounds)names.Add(wxui::toWx(name));
    const int sample=names.size()==1?0:wxGetSingleChoiceIndex("Play a sample now, ignoring activation and scheduling. The viewport camera is the listener.","Sound preview",names,this);
    if(sample==wxNOT_FOUND)return;
    stopSoundPreview();soundCancel_=std::make_shared<std::atomic<bool>>(false);
    soundLoading_=std::async(std::launch::async,[sound=*found,sample=std::size_t(sample),resources=moduleResources(),game=game_,cancel=soundCancel_]{
        neoshared::bif::JobControl job;job.cancelled=[cancel]{return cancel->load();};
        auto assets=neomdl::ui::prepareSceneAudioSample(sound,sample,resources,game,job);job.check();
        return SoundPreview{sound,sample,std::move(assets)};
    });
    setModuleStatusText("Loading sound sample...");updateActions();
}

void ModuleEditor::duplicateObject() {
    const auto selected=selectedObjects();const auto cameras=std::count_if(selected.begin(),selected.end(),[](const auto& p){return p.list=="CameraList";});
    if(cameras+cameraControls_->records().size()>(game_==neomdl::model::GameVersion::Kotor1?50u:70u))throw std::runtime_error("Duplicating this group would exceed the game's camera limit.");
    rememberSelection();selectedPaths_.clear();std::set<Key> changed;
    for(const auto& p:selected) {
        auto& resource=resources_.at(identityKeys_.at(p.identity));auto& list=static_cast<neogff::GffList&>(*resource.model->gff().root()->GetFieldByLabel(p.list));
        auto copy=list.GetStruct(p.index)->Clone();auto& record=static_cast<neogff::GffStruct&>(*copy);
        if(p.list=="CameraList") {
            std::set<int> ids;for(const auto& camera:list.allStructs())if(const auto* id=camera->GetFieldByLabel("CameraID"))ids.insert(std::stoi(id->GetString()));
            int id=0;while(ids.count(id))++id;setField(record,std::make_unique<neogff::GffIntField>("CameraID",id));
        }else clearStoredObjectIds(record);
        selectedPaths_.insert(p.list+"\\"+std::to_string(list.count()));list.AddStruct(static_cast<neogff::GffStruct*>(copy.release()));
        resource.model->gff().dirty(true);changed.insert(identityKeys_.at(p.identity));
    }
    selectedPath_=selectedPaths_.empty()?std::string{}:*selectedPaths_.begin();for(const auto& key:changed)stage(resources_.at(key));
    fields_->refreshActiveDocument();rebuildObjects();recordEdit("Duplicate selected objects");requestPreview();gizmoTool_->SetSelection(1);
    refreshObjectSelection(selectedObject(),true);
}
void ModuleEditor::deleteObject(bool confirm) {
    auto selected=selectedObjects();
    if(confirm&&wxMessageBox(wxString::Format("Delete %zu selected objects?",selected.size()),"Delete GIT objects",wxYES_NO|wxICON_QUESTION,this)!=wxYES)return;
    if(blueprintEditor_&&!blueprintPath_.empty()) {if(!blueprintEditor_->applyPending())return;blueprintEditor_->clear();}
    rememberSelection();std::sort(selected.begin(),selected.end(),[](const auto& a,const auto& b){return std::tie(a.identity,a.list,a.index)>std::tie(b.identity,b.list,b.index);});
    std::set<Key> changed;
    for(const auto& p:selected) {
        auto& resource=resources_.at(identityKeys_.at(p.identity));resource.model->deleteField(p.path);changed.insert(identityKeys_.at(p.identity));
    }
    selectedPath_.clear();selectedPaths_.clear();for(const auto& key:changed)stage(resources_.at(key));
    fields_->refreshActiveDocument();rebuildObjects();recordEdit(confirm?"Delete selected objects":"Cut selected objects");requestPreview();
}

std::optional<ResourceDocument> ModuleEditor::sceneTemplate(const std::string& name,std::uint16_t type) const {
    if(const auto found=addedTemplates_.find({name,type});found!=addedTemplates_.end())return found->second;
    if(parentArchive_)if(auto source=archiveResources_(name,type))return source;
    if(modFolder_&&modFolder_->shadows(name,type,moduleName_))return modFolder_->resolve(name,type,moduleName_,neomdl::resourceLoadJob());
    if(!parentArchive_)if(auto source=archiveResources_(name,type))return source;
    if(!localDirectory_.empty())if(auto source=neomdl::directoryResources(localDirectory_)(name,type))return source;
    return session_?session_->resolve(name,type):hostResources_(name,type);
}

bool ModuleEditor::importItemReferences(neogff::GffStruct& record,const neomdl::ResourceResolver& resolver,bool fromTemplate) {
    bool changed=false;
    for(const auto& [label,templateReference]:std::array<std::pair<const char*,const char*>,2>{{
            {"Equip_ItemList","EquippedRes"},{"ItemList","InventoryRes"}}}) {
        if(auto* list=dynamic_cast<neogff::GffList*>(record.GetFieldByLabel(label)))for(const auto& item:list->allStructs()) {
            const auto* reference=fromTemplate?templateReference:dynamic_cast<const neogff::GffResRefField*>(item->GetFieldByLabel("EquippedRes"))?"EquippedRes":"InventoryRes";
            const auto* field=dynamic_cast<const neogff::GffResRefField*>(item->GetFieldByLabel(reference));
            if(!field) {
                if(!fromTemplate)changed=importItemReferences(*item,resolver,false)||changed;
                continue;
            }
            const auto name=neomdl::resourceKey(field->GetString());
            const auto imported=importTemplate(resolver(name,2025).value(),resolver);
            if(imported!=name) {setField(*item,std::make_unique<neogff::GffResRefField>(reference,imported));changed=true;}
        }
    }
    if(auto* creatures=static_cast<neogff::GffList*>(record.GetFieldByLabel("CreatureList")))for(auto& creature:creatures->allStructs()) {
        const auto name=neomdl::resourceKey(creature->GetFieldByLabel("ResRef")->GetString());
        const auto imported=importTemplate(resolver(name,2027).value(),resolver);
        if(imported!=name) {setField(*creature,std::make_unique<neogff::GffResRefField>("ResRef",imported));changed=true;}
    }
    return changed;
}

std::string ModuleEditor::importTemplate(ResourceDocument source,const neomdl::ResourceResolver& resolver) {
    const auto identity=source.identity;
    if(const auto found=importedTemplates_.find(identity);found!=importedTemplates_.end())return found->second;
    const auto key=resourceKey(source);
    neogff::GffFile file;file.LoadBytes(source.bytes);
    const auto changed=importItemReferences(*file.root(),resolver,source.type!=2025);
    const auto existing=sceneTemplate(key.first,key.second);
    if(!changed&&existing&&existing->bytes==source.bytes) {
        importedTemplates_[identity]=key.first;return key.first;
    }
    std::string name=key.first;
    if(existing) {
        std::size_t counter=1;
        do {
            const auto suffix="_neo"+std::to_string(counter++);
            name=key.first.substr(0,16-suffix.size())+suffix;
        } while(sceneTemplate(name,key.second));
    }
    source.fileName=name+"."+neomdl::resourceExtension(source.type);
    if(changed)source.bytes=file.SaveBytes();
    source.identity="module-import:"+identity+"#"+name;
    inputs_.insert(inputs_.end(),source.protectedInputs.begin(),source.protectedInputs.end());
    addedTemplates_.emplace(Key{name,source.type},std::move(source));
    templateOrigins_[{name,key.second}]=resolver;
    importedTemplates_[identity]=name;templatesDirty_=true;return name;
}

void ModuleEditor::showPlacementMenu(wxPoint point) {
    auto position=canPlaceArrival()?canvas_->areaPlacementPoint(point):std::nullopt;
    if(position)position=canvas_->snappedAreaPoint(*position);
    wxMenu menu;const bool selected=selectedObject()!=wxNOT_FOUND,single=selectedPaths_.size()==1;
    if(selected) {
        const auto& p=placements_.at(selectedObject());
        if(single) {
            menu.Append(ID_EditPlacement,"Edit this placement...");
            if(actionEnabled(ID_EditBlueprint))menu.Append(ID_EditBlueprint,"Edit its blueprint...");
            if(p.list=="Creature List"||p.list=="Placeable List"||p.list=="StoreList")menu.Append(ID_Inventory,templateBacked(p)?"Inventory (shared blueprint)...":"Inventory...");
            if(p.list=="Creature List"||p.list=="Placeable List"||p.list=="Door List")menu.Append(ID_Conversation,"Open conversation...");
            if(actionEnabled(ID_LinkTransition))menu.Append(ID_LinkTransition,"Link transition...");
            if(p.list=="Encounter List")menu.Append(ID_EncounterSpawns,"Spawn points...");
            if(actionEnabled(ID_RedrawTrigger))menu.Append(ID_RedrawTrigger,"Redraw footprint");
            if(actionEnabled(ID_AddPalette))menu.Append(ID_AddPalette,"Add to palette...");
        }else menu.Append(ID_CommonProperties,"Edit common properties...");
        if(single&&actionEnabled(ID_PreviewObject))menu.Append(ID_PreviewObject,"Preview object state...");
        if(single&&actionEnabled(ID_AuditionSound))menu.Append(ID_AuditionSound,"Play sound sample...");
        menu.Append(ID_SaveGroup,"Save selection as group...")->Enable(canCopyObjects());
        menu.Append(ID_CopyObjects,"Copy objects")->Enable(canCopyObjects());menu.Append(ID_CutObjects,"Cut objects")->Enable(canCopyObjects());
        menu.Append(ID_FrameObject,"Frame selection");
        for(const auto id:{ID_DuplicateObject,ID_DeleteObject})menu.Append(id,id==ID_DuplicateObject?"Duplicate selection":"Delete selection")->Enable(actionEnabled(id));
        menu.AppendSeparator();
    }
    menu.Append(ID_PasteObjects,"Paste objects here")->Enable(canPasteObjects()&&position.has_value());
    menu.Append(wxID_ADD,"Add object here...")->Enable(canPlaceObject()&&position.has_value());
    const auto id=canvas_->GetPopupMenuSelectionFromUser(menu,point);
    if(id==wxID_ADD)addObjectAt(*position);else if(id==ID_PasteObjects)pasteObjects(*position);else if(id!=wxID_NONE) {wxCommandEvent event(wxEVT_MENU,id);command(event);}

}

void ModuleEditor::newBlueprint() {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    stopPainting();
    auto created=runBlueprintWizard(this,palette_->paintType(),[this](ObjectPalette& picker){setPaletteResources(picker);},moduleResources());
    if(!created)return;
    rememberSelection();
    const auto type=created->source.type;
    created->source.identity="module-import:new:"+neoshared::pathToUtf8(staging_)+"/"+created->source.fileName;
    const auto name=importTemplate(std::move(created->source),created->resources);
    recordEdit("Create blueprint",false);showBlueprintPalette();palette_->selectBlueprint(name,type);
    if(created->editProperties) {
        auto resolver=moduleResources();auto& resource=openBlueprintResource(resolver(name,type).value(),resolver);
        blueprintKey_=resourceKey(resource.source);blueprintType_=type;blueprintPath_.clear();showBlueprintEditor();
    }
}

void ModuleEditor::updatePaintPreview(wxPoint point) {
    if(!painting()||!canPlaceObject()) {canvas_->setAreaPlacementPreview({});return;}
    try {
        const auto options=groupMode()?groups_->placementOptions():palette_->placementOptions();
        auto position=canvas_->areaPlacementPoint(point,options.planeZ);
        if(position)position=canvas_->snappedAreaPoint(*position);
        if(!position) {canvas_->setAreaPlacementPreview({});setModuleStatusText("No placement intersection for the selected surface and snapping settings.");return;}
        position->z+=options.zOffset;
        canvas_->setAreaPlacementPreview(neomdl::ui::AreaPlacementPreview{*position,canvas_->snappedAreaHeading(options.heading),options.triggerSize});
        setModuleStatusText(wxui::toWx("Paint at X "+decimal(position->x)+", Y "+decimal(position->y)+", Z "+decimal(position->z)+". Click to place; Esc or right-click stops painting."));
    }catch(const std::exception& e){stopPainting();wxui::showError(this,e);}
}

void ModuleEditor::addObjectAt(Vec3 position) {
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return;
    wxDialog dialog(this,wxID_ANY,"Add object here",wxDefaultPosition,FromDIP(wxSize(780,620)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);
    box->Add(new wxStaticText(&dialog,wxID_ANY,wxui::toWx("Place at X "+decimal(position.x)+", Y "+decimal(position.y)+", Z "+decimal(position.z))),0,wxALL,8);
    auto* picker=new ObjectPalette(&dialog);setPaletteResources(*picker);
    picker->setPickerMode("Double-click a template, or select it and choose Add object.");
    box->Add(picker,1,wxEXPAND|wxALL,6);box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,6);dialog.SetSizer(box);
    auto* add=static_cast<wxButton*>(dialog.FindWindow(wxID_OK));add->SetLabel("Add object");add->Disable();
    picker->Bind(EVT_BLUEPRINT_SELECTION_CHANGED,[picker,add](wxCommandEvent&){add->Enable(picker->selectedType().has_value());});
    picker->Bind(wxEVT_LIST_ITEM_ACTIVATED,[&dialog](wxListEvent&){dialog.EndModal(wxID_OK);});
    wxui::applyTheme(&dialog,dark_);dialog.CallAfter([picker]{picker->focusSearch();});
    if(dialog.ShowModal()!=wxID_OK)return;
    insertObject(*picker,position,picker->placementOptions());objectTabs_->SetSelection(0);
}

bool ModuleEditor::dropObject(wxPoint point) {
    if(!canPlaceObject())return false;
    try {
        const auto options=groupMode()?groups_->placementOptions():palette_->placementOptions();
        auto position=canvas_->areaPlacementPoint(point,options.planeZ);
        if(position)position=canvas_->snappedAreaPoint(*position);
        if(!position) {
            setModuleStatusText("No placement intersection for the selected surface and snapping settings.");return false;
        }
        position->z+=options.zOffset;
        if(groupMode())return insertGroup(groups_->group(),*position,canvas_->snappedAreaHeading(options.heading),true);
        insertObject(*palette_,*position,options);return true;
    } catch(const std::exception& e) {wxui::showError(this,e);return false;}
}

void ModuleEditor::insertObject(const ObjectPalette& palette,Vec3 position,const ObjectPlacementOptions& options,const std::vector<Vec3>& polygon) {
    const auto blueprint=palette.selectedBlueprint();
    const auto resolver=palette.selectedResources();
    rememberSelection();
    const auto& kind=*std::find_if(kObjectKinds.begin(),kObjectKinds.end(),[&](const auto& value){return value.type==blueprint.type;});
    auto& resource=resources_.at({areaName(),kGit});
    auto& root=*resource.model->gff().root();
    const auto* flag=dynamic_cast<const neogff::GffByteField*>(root.GetFieldByLabel("UseTemplates"));
    const bool templates=flag&&flag->value!=0;
    neogff::GffFile file;file.LoadBytes(blueprint.bytes);
    auto instance=std::make_unique<neogff::GffStruct>();
    if(!templates||kind.type==2058) {
        auto copy=file.root()->Clone();instance.reset(static_cast<neogff::GffStruct*>(copy.release()));
    } else {
        const auto copy=[&](std::initializer_list<const char*> names) {
            for(const auto* name:names)if(const auto* field=file.root()->GetFieldByLabel(name))instance->AddField(field->Clone());
        };
        if(kind.type==2042||kind.type==2032)copy({"LinkedTo","LinkedToModule","LinkedToFlags","TransitionDestin"});
        if(game_==neomdl::model::GameVersion::Kotor2) {
            if(kind.type==2042)copy({"Tag"});
            if(kind.type==2042||kind.type==2044)copy({"UseTweakColor","TweakColor"});
        }
    }
    instance->typeid_=kind.structure;
    setField(*instance,std::make_unique<neogff::GffUInt32Field>("ObjectId",0x7f000000u));
    const auto reference=templates&&kind.type!=2058?importTemplate(blueprint,resolver):resourceKey(blueprint).first;
    if(!templates) {importItemReferences(*instance,resolver,false);inlineSources_.emplace(blueprint.identity,ModulePackageInput{blueprint,resolver});}
    setField(*instance,std::make_unique<neogff::GffResRefField>(kind.reference,reference));
    const auto number=[&](const char* name,float value){setField(*instance,std::make_unique<neogff::GffFloatField>(name,value));};
    number(kind.shortCoordinates?"X":"XPosition",position.x);
    number(kind.shortCoordinates?"Y":"YPosition",position.y);
    number(kind.shortCoordinates?"Z":"ZPosition",position.z);
    const auto angle=canvas_->snappedAreaHeading(options.heading)/kDegrees;
    if(kind.bearing)number("Bearing",angle);
    else if(kind.type!=2035&&kind.type!=2040) {number("XOrientation",-std::sin(angle));number("YOrientation",std::cos(angle));number("ZOrientation",0.0f);}
    if(kind.type==2035)setField(*instance,std::make_unique<neogff::GffUInt32Field>("GeneratedType",0));
    if(kind.type==2032||kind.type==2040) {
        const bool encounter=kind.type==2040;
        auto geometry=std::make_unique<neogff::GffList>("Geometry");
        auto points=polygon;
        for(auto& point:points) {point.x-=position.x;point.y-=position.y;point.z-=position.z;}
        if(points.empty()) {
            const auto half=options.triggerSize*0.5f;
            for(const auto& p:std::array<std::array<float,2>,4>{{{{-half,-half}},{{half,-half}},{{half,half}},{{-half,half}}}})
                points.push_back({p[0]*std::cos(angle)-p[1]*std::sin(angle),p[0]*std::sin(angle)+p[1]*std::cos(angle),0.0f});
        }
        for(const auto& point:points) {
            auto vertex=std::make_unique<neogff::GffStruct>();vertex->typeid_=encounter?std::uint32_t(geometry->count()):3;
            vertex->AddField(std::make_unique<neogff::GffFloatField>(encounter?"X":"PointX",point.x));
            vertex->AddField(std::make_unique<neogff::GffFloatField>(encounter?"Y":"PointY",point.y));
            vertex->AddField(std::make_unique<neogff::GffFloatField>(encounter?"Z":"PointZ",point.z));
            geometry->AddStruct(std::move(vertex));
        }
        setField(*instance,std::move(geometry));
        if(encounter) {
            auto spawns=std::make_unique<neogff::GffList>("SpawnPointList");auto spawn=std::make_unique<neogff::GffStruct>();spawn->typeid_=0;
            spawn->AddField(std::make_unique<neogff::GffFloatField>("X",position.x));spawn->AddField(std::make_unique<neogff::GffFloatField>("Y",position.y));
            spawn->AddField(std::make_unique<neogff::GffFloatField>("Z",position.z));spawn->AddField(std::make_unique<neogff::GffFloatField>("Orientation",-angle));
            spawns->AddStruct(std::move(spawn));setField(*instance,std::move(spawns));
        }
    }
    if(!root.GetFieldByLabel(kind.list))root.AddField(std::make_unique<neogff::GffList>(kind.list));
    auto& list=dynamic_cast<neogff::GffList&>(*root.GetFieldByLabel(kind.list));
    selectedPath_=std::string(kind.list)+"\\"+std::to_string(list.count());
    list.AddStruct(std::move(instance));resource.model->gff().dirty(true);
    stage(resource);fields_->refreshActiveDocument();rebuildObjects();selectObject(findPlacement(selectedPath_),true);
    recordEdit("Place object");requestPreview();
    setModuleStatusText("Placed "+wxui::toWx(blueprint.fileName)+" at "+wxui::toWx(decimal(position.x)+", "+decimal(position.y)+", "+decimal(position.z)));
}

void ModuleEditor::updateSnapping() {
    const float grids[]={0,0.1f,0.25f,0.5f,1,2},angles[]={0,5,15,30,45,90};
    const bool spatialPage=objectTabs_->GetCurrentPage()==roomsPage_||objectTabs_->GetCurrentPage()==walkmeshPage_;
    canvas_->setAreaSnapping({grids[gridSnap_->GetSelection()],angles[rotationSnap_->GetSelection()],!spatialPage&&walkmeshSnap_->GetValue()});
}

Vec3 ModuleEditor::vertexPivot() const {
    double x=0,y=0,z=0;
    const auto& selection=canvas_->selectedWalkmeshVertices();
    for(const auto& vertex:selection) {const auto& point=walkmeshes_.at(vertex.first)->vertices.at(vertex.second);x+=point[0];y+=point[1];z+=point[2];}
    return {float(x/selection.size()),float(y/selection.size()),float(z/selection.size())};
}

void ModuleEditor::moveVertices(const neomdl::ui::AreaGizmoEvent& event) {
    using Phase=neomdl::ui::AreaGizmoPhase;
    if(event.phase==Phase::Begin) {
        rememberSelection();editPivot_=event.position;vertexOrigins_.clear();movedVertices_.clear();paintedWalkmeshes_.clear();rebuildWalkmeshes_.clear();
        for(const auto& vertex:canvas_->selectedWalkmeshVertices()) {const auto& point=walkmeshes_.at(vertex.first)->vertices.at(vertex.second);vertexOrigins_.emplace(vertex,Vec3{point[0],point[1],point[2]});}
        updateActions();return;
    }
    const Vec3 delta{event.position.x-editPivot_.x,event.position.y-editPivot_.y,event.position.z-editPivot_.z};
    if(event.phase==Phase::Cancel||(delta.x==0&&delta.y==0&&delta.z==0)) {
        for(const auto& [vertex,point]:vertexOrigins_)walkmeshes_.at(vertex.first)->vertices.at(vertex.second)={point.x,point.y,point.z};
        paintedWalkmeshes_.clear();rebuildWalkmeshes_.clear();movedVertices_.clear();
        if(event.phase!=Phase::Preview)vertexOrigins_.clear();
        canvas_->Refresh(false);updateActions();return;
    }
    for(const auto& [vertex,point]:vertexOrigins_) {
        walkmeshes_.at(vertex.first)->vertices.at(vertex.second)={point.x+delta.x,point.y+delta.y,point.z+delta.z};
        paintedWalkmeshes_.insert(vertex.first);rebuildWalkmeshes_.insert(vertex.first);movedVertices_[vertex.first].insert(vertex.second);
    }
    const float position[]={event.position.x,event.position.y,event.position.z};
    for(std::size_t axis=0;axis<3;++axis)vertexPosition_[axis]->ChangeValue(wxui::toWx(decimal(position[axis])));
    canvas_->Refresh(false);
    if(event.phase==Phase::Commit) {commitWalkmeshPaint("Move walkmesh vertices");vertexOrigins_.clear();}
}

void ModuleEditor::moveRoomGizmo(const neomdl::ui::AreaGizmoEvent& event) {
    using Phase=neomdl::ui::AreaGizmoPhase;
    if(event.phase==Phase::Begin) {
        rememberSelection();editPivot_=event.position;
        roomMoveOrigin_=canvas_->areaScene().rooms().at(std::size_t(roomChoice_->GetSelection())).position;
        updateActions();return;
    }
    const Vec3 delta{event.position.x-editPivot_.x,event.position.y-editPivot_.y,event.position.z-editPivot_.z};
    const Vec3 position{roomMoveOrigin_.x+delta.x,roomMoveOrigin_.y+delta.y,roomMoveOrigin_.z+delta.z};
    const float values[]={position.x,position.y,position.z};
    for(std::size_t axis=0;axis<3;++axis)roomPosition_[axis]->ChangeValue(wxui::toWx(decimal(values[axis])));
    if(event.phase==Phase::Preview)canvas_->previewRoomMove(neomdl::RoomMovePreview{canvas_->areaScene().rooms().at(std::size_t(roomChoice_->GetSelection())).id,delta});
    else {
        canvas_->previewRoomMove(std::nullopt);
        if(event.phase==Phase::Commit)commitRoomMove(position);
        updateActions();
    }
}

void ModuleEditor::translatePlacement(const Placement& p,Vec3 offset,bool moveSpawns) {
    auto& resource=resources_.at(identityKeys_.at(p.identity));auto& root=*resource.model->gff().root();
    auto& record=p.coordinates==Placement::Coordinates::Entry?root:*static_cast<neogff::GffList&>(*root.GetFieldByLabel(p.list)).GetStruct(p.index);
    if(p.list=="Encounter List")encounterSpatial(p).materialize(record,p.position);
    const float delta[]={offset.x,offset.y,offset.z};
    if(moveSpawns&&p.list=="Encounter List")if(auto* spawns=static_cast<neogff::GffList*>(record.GetFieldByLabel("SpawnPointList")))
        for(auto& spawn:spawns->allStructs()) {
            const char* labels[]={"X","Y","Z"};const auto fields=fieldsOf(*spawn);
            for(std::size_t axis=0;axis<3;++axis)if(delta[axis]!=0)setField(*spawn,std::make_unique<neogff::GffFloatField>(labels[axis],scalar(fields,labels[axis])+delta[axis]));
        }
    if(p.list=="TriggerList"&&!record.GetFieldByLabel("Geometry")) {
        const auto* use=root.GetFieldByLabel("UseTemplates"),*ref=record.GetFieldByLabel("TemplateResRef");
        if(!use||use->GetString()=="0"||!ref)throw std::runtime_error(p.path+" has no Geometry footprint.");
        auto source=moduleResources()(ref->GetString(),2032);if(!source)throw std::runtime_error("Missing trigger template: "+ref->GetString());
        neogff::GffFile blueprint;blueprint.LoadBytes(source->bytes);const auto* inherited=static_cast<const neogff::GffList*>(blueprint.root()->GetFieldByLabel("Geometry"));
        if(!inherited)throw std::runtime_error(ref->GetString()+".utt has no Geometry footprint.");
        auto copy=inherited->Clone();auto& geometry=static_cast<neogff::GffList&>(*copy);const auto origin=fieldsOf(*blueprint.root());
        for(auto& point:geometry.allStructs()) {
            const auto fields=fieldsOf(*point);
            setField(*point,std::make_unique<neogff::GffFloatField>("PointX",scalar(fields,"PointX")+scalar(origin,"XPosition")-p.position.x));
            setField(*point,std::make_unique<neogff::GffFloatField>("PointY",scalar(fields,"PointY")+scalar(origin,"YPosition")-p.position.y));
            setField(*point,std::make_unique<neogff::GffFloatField>("PointZ",scalar(fields,"PointZ")+scalar(origin,"ZPosition")-p.position.z));
        }
        setField(record,std::move(copy));
    }
    if(p.coordinates==Placement::Coordinates::Vector) {
        setField(record,std::make_unique<neogff::GffPositionField>("Position",p.position.x+offset.x,p.position.y+offset.y,p.position.z+offset.z));
    } else {
        const char* shortNames[]={"X","Y","Z"},*longNames[]={"XPosition","YPosition","ZPosition"},*entryNames[]={"Mod_Entry_X","Mod_Entry_Y","Mod_Entry_Z"};
        const auto labels=p.coordinates==Placement::Coordinates::Entry?entryNames:p.coordinates==Placement::Coordinates::Short?shortNames:longNames;
        const float position[]={p.position.x,p.position.y,p.position.z};
        for(std::size_t axis=0;axis<3;++axis)if(delta[axis]!=0)setField(record,std::make_unique<neogff::GffFloatField>(labels[axis],position[axis]+delta[axis]));
    }
    resource.model->gff().dirty(true);
}

void ModuleEditor::commitRoomMove(Vec3 position) {
    const auto& scene=canvas_->areaScene();const auto& room=scene.rooms().at(std::size_t(roomChoice_->GetSelection()));
    const Vec3 delta{position.x-room.position.x,position.y-room.position.y,position.z-room.position.z};
    if(delta.x==0&&delta.y==0&&delta.z==0)return;
    rememberSelection();std::set<Key> changed;
    if(moveRoomObjects_->GetValue()&&room.walkmesh&&scene.roomPositionQueriesAvailable())for(const auto& placement:placements_)
        if(scene.findRoomAt(placement.position)==room.id) {translatePlacement(placement,delta);changed.insert(identityKeys_.at(placement.identity));}
    auto& layout=addedTemplates_.at(resourceKey(scene.layoutSource()));
    layout.bytes=neomdl::moveLayoutRoom(layout.bytes,std::size_t(roomChoice_->GetSelection()),position);
    if(room.walkmesh) {
        const Key key{neomdl::resourceKey(room.name),kWok};auto& mesh=*walkmeshes_.at(key.first);
        neomdl::translateRoomWalkmesh(mesh,delta);addedTemplates_.at(key).bytes=neoshared::bwm::writeBwm(mesh);
        walkmeshSnapshots_[key]=std::make_shared<const std::vector<std::uint8_t>>(addedTemplates_.at(key).bytes);
    }
    for(const auto& key:changed)stage(resources_.at(key));
    fields_->refreshActiveDocument();rebuildObjects();recordEdit("Move room");requestPreview();
}

void ModuleEditor::transformPlacement(const Placement& p,const neomdl::PlanarTransform& transform,Vec3 pivot) {
    const auto position=transform.point(p.position,pivot);
    translatePlacement(p,{position.x-p.position.x,position.y-p.position.y,position.z-p.position.z},false);
    auto& resource=resources_.at(identityKeys_.at(p.identity));auto& root=*resource.model->gff().root();
    auto& record=p.coordinates==Placement::Coordinates::Entry?root:*static_cast<neogff::GffList&>(*root.GetFieldByLabel(p.list)).GetStruct(p.index);
    if(p.rotation==Placement::Rotation::Bearing) {
        const auto direction=transform.direction({-std::sin(p.heading/kDegrees),std::cos(p.heading/kDegrees),0});
        setField(record,std::make_unique<neogff::GffFloatField>("Bearing",std::atan2(-direction.x,direction.y)));
    } else if(p.rotation==Placement::Rotation::Direction||p.rotation==Placement::Rotation::Entry) {
        const auto x=p.rotation==Placement::Rotation::Entry?"Mod_Entry_Dir_X":"XOrientation",y=p.rotation==Placement::Rotation::Entry?"Mod_Entry_Dir_Y":"YOrientation";
        const auto fields=fieldsOf(record);
        const auto direction=transform.direction(p.rotation==Placement::Rotation::Entry?entryDirection(fields):Vec3{scalar(fields,x),scalar(fields,y),0});
        setField(record,std::make_unique<neogff::GffFloatField>(x,direction.x));setField(record,std::make_unique<neogff::GffFloatField>(y,direction.y));
    }
    if(p.list=="TriggerList"||p.list=="Encounter List")if(auto* geometry=static_cast<neogff::GffList*>(record.GetFieldByLabel("Geometry"))) {
        const char* x=p.list=="TriggerList"?"PointX":"X",*y=p.list=="TriggerList"?"PointY":"Y",*z=p.list=="TriggerList"?"PointZ":"Z";
        for(auto& vertex:geometry->allStructs()) {
            const auto fields=fieldsOf(*vertex);const auto point=transform.direction({scalar(fields,x),scalar(fields,y),scalar(fields,z)});
            setField(*vertex,std::make_unique<neogff::GffFloatField>(x,point.x));setField(*vertex,std::make_unique<neogff::GffFloatField>(y,point.y));
        }
        if(transform.mirrored)std::reverse(geometry->allStructs().begin(),geometry->allStructs().end());
    }
    if(p.list=="Encounter List")if(auto* spawns=static_cast<neogff::GffList*>(record.GetFieldByLabel("SpawnPointList")))for(auto& spawn:spawns->allStructs()) {
        const auto fields=fieldsOf(*spawn);
        const Vec3 original{scalar(fields,"X"),scalar(fields,"Y"),scalar(fields,"Z")};
        const auto point=transform.point(original,pivot);
        setField(*spawn,std::make_unique<neogff::GffFloatField>("X",point.x));setField(*spawn,std::make_unique<neogff::GffFloatField>("Y",point.y));
        const auto angle=scalar(fields,"Orientation");const auto direction=transform.direction({std::sin(angle),std::cos(angle),0});
        setField(*spawn,std::make_unique<neogff::GffFloatField>("Orientation",std::atan2(direction.x,direction.y)));
    }
    if(p.list=="CameraList") {
        const auto q=transform.facing(cameraControls_->records().at(p.index).orientation);
        setField(record,std::make_unique<neogff::GffOrientationField>("Orientation",q.w,q.x,q.y,q.z));
    }
}

void ModuleEditor::transformRoom(const neomdl::PlanarTransform& transform,const std::string& action) {
    const auto& scene=canvas_->areaScene();const auto& room=scene.rooms().at(std::size_t(roomChoice_->GetSelection()));
    auto pivot=room.position;
    if(roomPivot_->GetSelection()==1) {const auto bounds=selectedRoomBounds();pivot={(bounds.minimum.x+bounds.maximum.x)/2,(bounds.minimum.y+bounds.maximum.y)/2,(bounds.minimum.z+bounds.maximum.z)/2};}
    const auto resolver=moduleResources();const auto name=neomdl::resourceKey(room.name);
    std::vector<ResourceDocument> originals;auto models=neomdl::transformModelResources(name,name,resolver,transform,&originals);
    std::map<Key,ResourceDocument> previous;for(auto& source:originals) {const auto key=resourceKey(source);previous.emplace(key,std::move(source));}
    rememberSelection();
    for(const auto& source:models) {
        const auto key=resourceKey(source);
        if(managedRoomResources_.insert(key).second) {
            inputs_.insert(inputs_.end(),source.protectedInputs.begin(),source.protectedInputs.end());
            if(const auto original=previous.find(key);original!=previous.end()) {
                addedTemplates_.emplace(key,original->second);templateOrigins_.emplace(key,hostResources_);savedTemplateBytes_.emplace(key,std::make_shared<const std::vector<std::uint8_t>>(original->second.bytes));
                for(auto& state:history_) {state.templates.emplace(key,original->second);state.origins.emplace(key,hostResources_);}
            }
        }
    }
    for(auto& source:models) {
        const auto key=resourceKey(source);
        addedTemplates_[key]=std::move(source);templateOrigins_[key]=hostResources_;
    }
    std::set<Key> changed;
    if(moveRoomObjects_->GetValue()&&room.walkmesh&&scene.roomPositionQueriesAvailable())for(const auto& placement:placements_)
        if(scene.findRoomAt(placement.position)==room.id) {transformPlacement(placement,transform,pivot);changed.insert(identityKeys_.at(placement.identity));}
    const auto position=transform.point(room.position,pivot);auto& layout=addedTemplates_.at(resourceKey(scene.layoutSource()));
    layout.bytes=neomdl::moveLayoutRoom(layout.bytes,std::size_t(roomChoice_->GetSelection()),position);
    if(room.walkmesh) {
        const Key key{name,kWok};auto& mesh=*walkmeshes_.at(name);neomdl::transformWalkmesh(mesh,transform,pivot);
        addedTemplates_.at(key).bytes=neoshared::bwm::writeBwm(mesh);walkmeshSnapshots_[key]=std::make_shared<const std::vector<std::uint8_t>>(addedTemplates_.at(key).bytes);
    }
    for(const auto& key:changed)stage(resources_.at(key));
    fields_->refreshActiveDocument();rebuildObjects();recordEdit(action);requestPreview();
}

void ModuleEditor::loadRoomData() {
    const auto& scene=canvas_->areaScene();
    const auto registerSource=[&](const ResourceDocument& source) {
        const auto key=resourceKey(source);addedTemplates_.emplace(key,source);templateOrigins_.emplace(key,hostResources_);
        savedTemplateBytes_.emplace(key,std::make_shared<const std::vector<std::uint8_t>>(source.bytes));
        for(auto& state:history_) {state.templates.emplace(key,source);state.origins.emplace(key,hostResources_);}
        inputs_.insert(inputs_.end(),source.protectedInputs.begin(),source.protectedInputs.end());
    };
    if(managedRoomResources_.insert(resourceKey(scene.layoutSource())).second)registerSource(scene.layoutSource());
    if(managedRoomResources_.insert({neomdl::resourceKey(scene.visibilityName()),kVis}).second&&scene.visibilitySource())registerSource(*scene.visibilitySource());
    const auto selected=roomChoice_->GetStringSelection();roomChoice_->Clear();
    for(std::size_t i=0;i<scene.rooms().size();++i)roomChoice_->Append(wxui::toWx(std::to_string(i)+" — "+scene.rooms()[i].name));
    if(!scene.rooms().empty())roomChoice_->SetSelection(0);
    roomChoice_->SetStringSelection(selected);refreshRoomControls();
}

std::string ModuleEditor::roomConnectionStatus(const neomdl::RoomConnection& edge) const {
    const auto& rooms=canvas_->areaScene().rooms();
    if(edge.target==-1)return "Boundary";
    if(edge.target<0||std::size_t(edge.target)>=rooms.size())return "Missing room";
    if(!rooms[std::size_t(edge.target)].walkmesh)return "No target WOK";
    if(!edge.targetEdge)return "No target boundary";
    if(!edge.aligned)return "Gap";
    return edge.reciprocal?"Aligned":"No return link";
}

void ModuleEditor::refreshRoomControls() {
    selectedRoomEdge_.reset();roomConnections_.clear();roomEdges_->DeleteAllItems();visibleRooms_->Clear();visibilityTargets_.clear();
    frameRoom_->Disable();frameEdge_->Disable();inspectNeighbor_->Disable();saveVisibility_->Enable(!canvas_->areaScene().empty());
    const auto& rooms=canvas_->areaScene().rooms();
    applyRoom_->Enable(!rooms.empty());moveRoom_->Disable();moveRoomObjects_->Disable();
    for(auto* button:transformRoom_)button->Enable(!rooms.empty());
    if(rooms.empty()) {
        for(auto* field:roomPosition_)field->Clear();
        roomChoice_->Clear();canvas_->setRoomConnections({});roomEdgeInfo_->SetLabel("Load a 3D area to inspect its room connections.");configureRoomView();return;
    }
    const auto& source=rooms.at(std::size_t(roomChoice_->GetSelection()));roomConnections_=canvas_->areaScene().roomConnections(source.id);
    const float position[]={source.position.x,source.position.y,source.position.z};
    for(std::size_t axis=0;axis<3;++axis)roomPosition_[axis]->ChangeValue(wxui::toWx(decimal(position[axis])));
    moveRoomObjects_->Enable(source.walkmesh.has_value()&&canvas_->areaScene().roomPositionQueriesAvailable());
    for(std::size_t i=0;i<roomConnections_.size();++i) {
        const auto& edge=roomConnections_[i];const auto row=roomEdges_->InsertItem(long(i),wxui::toWx(std::to_string(edge.edge/3)+"/"+std::to_string(edge.edge%3)));
        std::string target="—";
        if(edge.target!=-1)target=edge.target>=0&&std::size_t(edge.target)<rooms.size()?rooms[std::size_t(edge.target)].name:"#"+std::to_string(edge.target);
        roomEdges_->SetItem(row,1,wxui::toWx(target));roomEdges_->SetItem(row,2,wxui::toWx(roomConnectionStatus(edge)));
    }
    const auto linked=std::count_if(roomConnections_.begin(),roomConnections_.end(),[](const auto& edge){return edge.target!=-1;});
    roomEdgeInfo_->SetLabel(wxui::toWx(source.walkmesh?std::to_string(roomConnections_.size())+" boundary edges; "+std::to_string(linked)+" authored room links.":"This room has no loaded WOK."));roomEdgeInfo_->Wrap(FromDIP(195));
    const bool canFrame=std::any_of(source.meshBounds.begin(),source.meshBounds.end(),[](const auto& box){return box.valid;});
    frameRoom_->Enable(canFrame);moveRoom_->Enable(canFrame);
    roomPivot_->Enable(canFrame);if(!canFrame)roomPivot_->SetSelection(0);
    for(const auto& room:rooms)if(room.id!=source.id) {
        visibilityTargets_.push_back(room.id);const auto item=visibleRooms_->Append(wxui::toWx(room.name));
        visibleRooms_->Check(unsigned(item),std::find(source.influencingRooms.begin(),source.influencingRooms.end(),room.id)!=source.influencingRooms.end());
    }
    const auto& name=canvas_->areaScene().visibilityName();
    visibilityInfo_->SetLabel(wxui::toWx(name+".vis — checks apply to both rooms."));visibilityInfo_->Wrap(FromDIP(195));
    canvas_->setRoomConnections(roomConnections_);configureRoomView();updateGizmo();roomsPage_->Layout();
}

void ModuleEditor::configureRoomView() {
    const bool active=previewCurrent_&&!requested_&&!loading_.valid()&&objectTabs_->GetCurrentPage()==roomsPage_;
    previewVisibility_->Enable(!moveRoom_->GetValue());
    canvas_->configureRoomConnections(active&&!moveRoom_->GetValue(),xrayConnections_->GetValue(),selectedRoomEdge_);
    if(active) {
        if(!moveRoom_->GetValue()&&previewVisibility_->GetValue()&&roomChoice_->GetSelection()!=wxNOT_FOUND)
            canvas_->setAreaRoom(canvas_->areaScene().rooms().at(std::size_t(roomChoice_->GetSelection())).id);
        else canvas_->setAreaRoom(std::nullopt);
    } else if(roomViewActive_)canvas_->useReplayedAreaRoom();
    roomViewActive_=active;
}

void ModuleEditor::selectRoomEdge(std::size_t index) {
    selectedRoomEdge_=index;const auto& edge=roomConnections_.at(index);const auto& rooms=canvas_->areaScene().rooms();
    auto detail="Face "+std::to_string(edge.edge/3)+", edge "+std::to_string(edge.edge%3)+": "+roomConnectionStatus(edge);
    if(edge.target!=-1)detail+="\nLYT target index: "+std::to_string(edge.target);
    if(edge.targetEdge)detail+="\nTarget face/edge: "+std::to_string(*edge.targetEdge/3)+"/"+std::to_string(*edge.targetEdge%3)+
        "\nEndpoint gap: "+decimal(edge.gap)+" units\nReturn link: "+(edge.reciprocal?"yes":"no");
    roomEdgeInfo_->SetLabel(wxui::toWx(detail));roomEdgeInfo_->Wrap(FromDIP(195));frameEdge_->Enable();
    inspectNeighbor_->Enable(edge.target>=0&&std::size_t(edge.target)<rooms.size());configureRoomView();roomsPage_->Layout();
}

void ModuleEditor::inspectRoomNeighbor() {
    if(!selectedRoomEdge_)return;
    const auto target=roomConnections_.at(*selectedRoomEdge_).target;
    if(target<0||std::size_t(target)>=canvas_->areaScene().rooms().size())return;
    roomChoice_->SetSelection(int(target));refreshRoomControls();
}

neomdl::model::Bounds ModuleEditor::selectedRoomBounds() const {
    const auto& room=canvas_->areaScene().rooms().at(std::size_t(roomChoice_->GetSelection()));
    auto bounds=*std::find_if(room.meshBounds.begin(),room.meshBounds.end(),[](const auto& box){return box.valid;});
    for(const auto& box:room.meshBounds)if(box.valid) {
        bounds.minimum.x=std::min(bounds.minimum.x,box.minimum.x);bounds.minimum.y=std::min(bounds.minimum.y,box.minimum.y);bounds.minimum.z=std::min(bounds.minimum.z,box.minimum.z);
        bounds.maximum.x=std::max(bounds.maximum.x,box.maximum.x);bounds.maximum.y=std::max(bounds.maximum.y,box.maximum.y);bounds.maximum.z=std::max(bounds.maximum.z,box.maximum.z);
    }
    return bounds;
}

void ModuleEditor::frameSelectedRoom() {
    const auto bounds=selectedRoomBounds();
    const Vec3 center{(bounds.minimum.x+bounds.maximum.x)/2,(bounds.minimum.y+bounds.maximum.y)/2,(bounds.minimum.z+bounds.maximum.z)/2};
    canvas_->framePosition(center,std::max({bounds.maximum.x-bounds.minimum.x,bounds.maximum.y-bounds.minimum.y,bounds.maximum.z-bounds.minimum.z}));
}

void ModuleEditor::stageVisibility() {
    const auto name=neomdl::resourceKey(canvas_->areaScene().visibilityName());const Key key{name,kVis};
    if(!addedTemplates_.count(key)) {
        ResourceDocument source;source.identity="module-vis:"+moduleName_+"#"+name;source.fileName=name+".vis";source.type=kVis;source.sourceDescription="Edited module room visibility";
        addedTemplates_.emplace(key,std::move(source));templateOrigins_.emplace(key,hostResources_);
    }
    addedTemplates_.at(key).bytes=canvas_->areaScene().visibilityBytes();
}

void ModuleEditor::editRoomVisibility(neomdl::LightRoomId target,bool visible) {
    rememberSelection();const auto source=canvas_->areaScene().rooms().at(std::size_t(roomChoice_->GetSelection())).id;
    canvas_->setRoomVisibility(source,target,visible);stageVisibility();recordEdit("Edit room visibility");
}

void ModuleEditor::restoreRoomVisibility() {
    const auto source=addedTemplates_.find({neomdl::resourceKey(canvas_->areaScene().visibilityName()),kVis});
    canvas_->replaceAreaVisibility(source==addedTemplates_.end()?std::vector<std::uint8_t>{}:source->second.bytes);refreshRoomControls();
}

void ModuleEditor::saveVisibility() {
    const auto name=neomdl::resourceKey(canvas_->areaScene().visibilityName());const Key key{name,kVis};
    wxFileDialog dialog(this,"Save room visibility",{},wxui::toWx(name+".vis"),"Room visibility (*.vis)|*.vis",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
    if(dialog.ShowModal()!=wxID_OK)return;
    const auto path=neosettings::pathFromWx(dialog.GetPath());validateHostOutput(path,inputs_);
    if(!addedTemplates_.count(key)) {rememberSelection();stageVisibility();recordEdit("Create room visibility");}
    const auto& source=addedTemplates_.at(key);std::ofstream output;output.exceptions(std::ios::failbit|std::ios::badbit);output.open(path,std::ios::binary|std::ios::trunc);
    output.write(reinterpret_cast<const char*>(source.bytes.data()),source.bytes.size());output.close();
    savedTemplateBytes_[key]=std::make_shared<const std::vector<std::uint8_t>>(source.bytes);updateDirty();updateActions();
    setModuleStatusText("Saved room visibility: "+neosettings::pathToWx(path));
}

std::vector<neomdl::ui::WalkmeshLayer> ModuleEditor::walkmeshLayers() const {
    std::vector<neomdl::ui::WalkmeshLayer> layers;
    for(const auto& room:canvas_->areaScene().rooms()) {
        const auto name=neomdl::resourceKey(room.name);
        if(room.walkmesh)layers.push_back({name,walkmeshes_.at(name)});
    }
    return layers;
}

void ModuleEditor::loadWalkmeshes() {
    const auto& scene=canvas_->areaScene();
    if(!scene.surfaceTable()) {
        surfaceIdentity_.clear();walkmeshMaterial_->Clear();surfaceDescriptions_.clear();walkableSurfaces_.clear();walkmeshTool_->SetSelection(0);
        walkmeshMaterialInfo_->SetLabel("Load game resources for surfacemat.2da.");
    }
    if(scene.surfaceTable()&&scene.surfaceTable()->identity!=surfaceIdentity_) {
        neo2da::TwoDAFile table;table.loadBytes(scene.surfaceTable()->bytes);
        surfaceIdentity_=scene.surfaceTable()->identity;walkmeshMaterial_->Clear();surfaceDescriptions_.clear();walkableSurfaces_.clear();
        for(std::size_t i=0;i<std::min<std::size_t>(32,table.rowCount());++i) {
            std::string label;int walk=0,check=0,los=0;
            neomdl::engine2da::getString(table,int(i),"label",label);
            neomdl::engine2da::getInt(table,int(i),"walk",walk);neomdl::engine2da::getInt(table,int(i),"walkcheck",check);neomdl::engine2da::getInt(table,int(i),"lineofsight",los);
            walkmeshMaterial_->Append(wxui::toWx(std::to_string(i)+" — "+label));
            surfaceDescriptions_.push_back("Walk: "+std::to_string(walk)+"   WalkCheck: "+std::to_string(check)+"   LineOfSight: "+std::to_string(los));
            if(walk==1)walkableSurfaces_.insert(std::uint32_t(i));
        }
        if(table.rowCount())walkmeshMaterial_->SetSelection(0);
    }
    const auto selected=walkmeshRooms_->GetStringSelection();walkmeshRooms_->Clear();walkmeshRooms_->Append("All rooms");walkmeshRooms_->SetSelection(0);
    for(const auto& room:scene.rooms())if(room.walkmesh) {
        const auto name=neomdl::resourceKey(room.name);const Key key{name,kWok};
        walkmeshRooms_->Append(wxui::toWx(name));
        if(!walkmeshes_.count(name)) {
            const auto& source=*room.walkmeshSource;
            addedTemplates_.emplace(key,source);templateOrigins_.emplace(key,hostResources_);
            const auto snapshot=std::make_shared<const std::vector<std::uint8_t>>(source.bytes);
            savedTemplateBytes_.emplace(key,snapshot);walkmeshSnapshots_.emplace(key,snapshot);
            for(auto& state:history_) {state.walkmeshes.emplace(key,snapshot);state.origins.emplace(key,hostResources_);}
            inputs_.insert(inputs_.end(),source.protectedInputs.begin(),source.protectedInputs.end());
            walkmeshes_.emplace(name,std::make_shared<neoshared::bwm::BwmFile>(*room.walkmesh));
        } else *walkmeshes_.at(name)=*room.walkmesh;
    }
    if(walkmeshRooms_->GetCount()==2)walkmeshRooms_->SetSelection(1);
    else walkmeshRooms_->SetStringSelection(selected);
    canvas_->setWalkmeshLayers(walkmeshLayers());configureWalkmesh();refreshWalkmeshInfo();
}

void ModuleEditor::configureWalkmesh() {
    const bool ready=previewCurrent_&&!requested_&&!loading_.valid()&&!cameraControls_->previewing();
    const bool visible=ready&&objectTabs_->GetCurrentPage()==walkmeshPage_&&showWalkmesh_->GetValue();
    const neomdl::ui::WalkmeshTool tools[]={neomdl::ui::WalkmeshTool::Select,neomdl::ui::WalkmeshTool::Paint,neomdl::ui::WalkmeshTool::Vertices};
    const auto tool=visible?tools[walkmeshTool_->GetSelection()]:neomdl::ui::WalkmeshTool::View;
    const auto room=walkmeshRooms_->GetSelection()>0?wxui::toStd(walkmeshRooms_->GetStringSelection()):std::string{};
    canvas_->configureWalkmesh(visible,xrayWalkmesh_->GetValue(),tool,room);
}

void ModuleEditor::refreshWalkmeshInfo() {
    const auto count=canvas_->selectedWalkmeshFaces().size();
    std::map<std::uint32_t,std::size_t> surfaces;
    for(const auto& face:canvas_->selectedWalkmeshFaces())++surfaces[walkmeshes_.at(face.first)->faces.at(face.second).material];
    const auto vertices=canvas_->selectedWalkmeshVertices().size();
    auto info=std::to_string(count)+" faces; "+std::to_string(vertices)+" vertices selected.";
    for(const auto& [surface,faces]:surfaces)info+="\nSurface "+std::to_string(surface)+": "+std::to_string(faces)+" faces";
    walkmeshInfo_->SetLabel(wxui::toWx(info));walkmeshInfo_->Wrap(FromDIP(195));
    const auto material=walkmeshMaterial_->GetSelection();
    if(material!=wxNOT_FOUND) {
        walkmeshMaterialInfo_->SetLabel(wxui::toWx(surfaceDescriptions_.at(material)));walkmeshMaterialInfo_->Wrap(FromDIP(195));
        const auto color=neomdl::ui::walkmeshMaterialColor(std::uint32_t(material));
        walkmeshSwatch_->SetBackgroundColour(wxColour(int(color.x*255),int(color.y*255),int(color.z*255)));walkmeshSwatch_->Refresh();
    }
    applyWalkmesh_->Enable(count!=0&&material!=wxNOT_FOUND);sameWalkmesh_->Enable(material!=wxNOT_FOUND);walkmeshTool_->Enable(material!=wxNOT_FOUND);
    faceVertices_->Enable(count!=0&&material!=wxNOT_FOUND);
    const bool editVertices=walkmeshTool_->GetSelection()==2&&vertices!=0;
    applyVertices_->Enable(editVertices);
    for(auto* field:vertexPosition_)field->Enable(editVertices);
    if(vertices&&!canvas_->areaGizmoDragging()) {
        const auto center=vertexPivot();const float position[]={center.x,center.y,center.z};
        for(std::size_t axis=0;axis<3;++axis)vertexPosition_[axis]->ChangeValue(wxui::toWx(decimal(position[axis])));
    } else if(!vertices)for(auto* field:vertexPosition_)field->Clear();
    saveWalkmesh_->Enable(walkmeshRooms_->GetSelection()>0);
    walkmeshPage_->Layout();
}

void ModuleEditor::paintWalkmeshFace(const neomdl::ui::WalkmeshFace& face) {
    auto& mesh=*walkmeshes_.at(face.first);auto& material=mesh.faces.at(face.second).material;
    const auto next=std::uint32_t(walkmeshMaterial_->GetSelection());
    if(material==next)return;
    if(walkableSurfaces_.count(material)!=walkableSurfaces_.count(next))rebuildWalkmeshes_.insert(face.first);
    material=next;paintedWalkmeshes_.insert(face.first);
}

void ModuleEditor::commitWalkmeshPaint(const std::string& action) {
    auto selection=canvas_->selectedWalkmeshFaces();
    for(const auto& room:paintedWalkmeshes_) {
        auto& mesh=*walkmeshes_.at(room);
        if(rebuildWalkmeshes_.count(room)) {
            const auto count=std::count_if(mesh.faces.begin(),mesh.faces.end(),[&](const auto& face){return walkableSurfaces_.count(face.material)!=0;});
            std::uint32_t walkable=0,blocked=std::uint32_t(count);std::vector<std::uint32_t> remap;remap.reserve(mesh.faces.size());
            auto normals=mesh.faceNormals;auto distances=mesh.faceDistances;
            std::set<std::size_t> changedFaces;
            const auto moved=movedVertices_.find(room);
            if(moved!=movedVertices_.end())for(std::size_t i=0;i<mesh.faces.size();++i)
                if(std::any_of(mesh.faces[i].vertices.begin(),mesh.faces[i].vertices.end(),[&](auto vertex){return moved->second.count(vertex)!=0;}))changedFaces.insert(i);
            std::set<neomdl::ui::WalkmeshFace> remapped;
            for(const auto& face:selection)if(face.first!=room)remapped.insert(face);
            for(std::size_t i=0;i<mesh.faces.size();++i) {
                const auto target=walkableSurfaces_.count(mesh.faces[i].material)?walkable++:blocked++;remap.push_back(target);
                if(selection.count({room,std::uint32_t(i)}))remapped.emplace(room,target);
            }
            neoshared::bwm::buildBwm(mesh,walkableSurfaces_);
            for(std::size_t i=0;i<remap.size();++i)if(!changedFaces.count(i)) {mesh.faceNormals[remap[i]]=normals[i];mesh.faceDistances[remap[i]]=distances[i];}
            selection=std::move(remapped);
        }
        addedTemplates_.at({room,kWok}).bytes=neoshared::bwm::writeBwm(mesh);
        walkmeshSnapshots_[{room,kWok}]=std::make_shared<const std::vector<std::uint8_t>>(addedTemplates_.at({room,kWok}).bytes);
        canvas_->updateRoomWalkmesh(room,mesh);
    }
    canvas_->setWalkmeshSelection(std::move(selection));recordEdit(action);
    paintedWalkmeshes_.clear();rebuildWalkmeshes_.clear();movedVertices_.clear();updateActions();
}

void ModuleEditor::restoreWalkmeshes() {
    for(auto& [room,mesh]:walkmeshes_) {
        const auto& source=addedTemplates_.at({room,kWok});*mesh=neoshared::bwm::readBwm(source.bytes,source.fileName);
    }
    for(const auto& room:canvas_->areaScene().rooms())if(room.walkmesh)
        canvas_->updateRoomWalkmesh(room.name,*walkmeshes_.at(neomdl::resourceKey(room.name)));
    paintedWalkmeshes_.clear();rebuildWalkmeshes_.clear();movedVertices_.clear();vertexOrigins_.clear();canvas_->setWalkmeshSelection({});canvas_->setWalkmeshVertices({});refreshWalkmeshInfo();
}

void ModuleEditor::editWalkmesh(const neomdl::ui::WalkmeshEvent& event) {
    if(event.painting) {
        if(event.phase==neomdl::ui::AreaGizmoPhase::Begin) {rememberSelection();paintedWalkmeshes_.clear();rebuildWalkmeshes_.clear();}
        if(event.phase==neomdl::ui::AreaGizmoPhase::Preview) {if(event.face)paintWalkmeshFace(*event.face);return;}
        if(event.phase==neomdl::ui::AreaGizmoPhase::Commit) {commitWalkmeshPaint();return;}
        if(event.phase==neomdl::ui::AreaGizmoPhase::Cancel) {
            auto selection=canvas_->selectedWalkmeshFaces();restoreWalkmeshes();canvas_->setWalkmeshSelection(std::move(selection));
        }
    }
    updateActions();
}

void ModuleEditor::saveWalkmesh() {
    const Key key{wxui::toStd(walkmeshRooms_->GetStringSelection()),kWok};const auto& source=addedTemplates_.at(key);
    wxFileDialog dialog(this,"Save binary room walkmesh",{},wxui::toWx(source.fileName),"Binary walkmesh (*.wok)|*.wok",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
    if(dialog.ShowModal()!=wxID_OK)return;
    const auto path=neosettings::pathFromWx(dialog.GetPath());validateHostOutput(path,inputs_);
    std::ofstream output;output.exceptions(std::ios::failbit|std::ios::badbit);output.open(path,std::ios::binary|std::ios::trunc);
    output.write(reinterpret_cast<const char*>(source.bytes.data()),source.bytes.size());output.close();
    savedTemplateBytes_[key]=walkmeshSnapshots_.at(key);updateDirty();updateActions();
    setModuleStatusText("Saved binary walkmesh: "+neosettings::pathToWx(path));
}

void ModuleEditor::insertArrivalWaypoint(Vec3 position) {
    rememberSelection();
    auto& resource=resources_.at({areaName(),kGit});auto& root=*resource.model->gff().root();
    if(!root.GetFieldByLabel("WaypointList"))root.AddField(std::make_unique<neogff::GffList>("WaypointList"));
    auto& list=static_cast<neogff::GffList&>(*root.GetFieldByLabel("WaypointList"));
    std::set<std::string> tags;
    for(const auto& [key,value]:resources_)if(key.second==kGit)
        if(const auto* waypoints=static_cast<const neogff::GffList*>(value.model->gff().root()->GetFieldByLabel("WaypointList")))
            for(const auto& waypoint:waypoints->allStructs())tags.insert(waypoint->GetFieldByLabel("Tag")->GetString());
    std::size_t number=1;std::string tag;
    do {tag="neo_arrival_"+std::to_string(number++);}while(tags.count(tag));
    auto waypoint=std::make_unique<neogff::GffStruct>();waypoint->typeid_=5;
    waypoint->AddField(std::make_unique<neogff::GffExoStringField>("Tag",tag));
    waypoint->AddField(std::make_unique<neogff::GffLocalizedStringField>("LocalizedName",0xffffffffu));
    waypoint->AddField(std::make_unique<neogff::GffByteField>("HasMapNote",0));
    for(const auto& [name,value]:std::array<std::pair<const char*,float>,6>{{
        {"XPosition",position.x},{"YPosition",position.y},{"ZPosition",position.z},
        {"XOrientation",0.0f},{"YOrientation",1.0f},{"ZOrientation",0.0f}}})
        waypoint->AddField(std::make_unique<neogff::GffFloatField>(name,value));
    selectedPath_="WaypointList\\"+std::to_string(list.count());list.AddStruct(std::move(waypoint));
    resource.model->gff().dirty(true);stage(resource);fields_->activateResource(resource.source.identity);
    fields_->refreshActiveDocument();rebuildObjects();selectObject(findPlacement(selectedPath_),true);
    recordEdit("Place arrival waypoint");requestPreview();
    setModuleStatusText("Placed "+wxui::toWx(tag)+". Use Move and Rotate to set its arrival position and facing.");
}

void ModuleEditor::openTransitionModule(const neomdl::GameResourceSession& base,const neomdl::ModuleScope& scope) {
    auto session=std::make_shared<neomdl::GameResourceSession>();std::string error;
    if(!session->openModule(base,scope,error))throw std::runtime_error(error);
    auto ifo=session->resolve("module",kIfo).value();
    neogff::GffFile file;file.LoadBytes(ifo.bytes);
    const auto& list=static_cast<const neogff::GffList&>(*file.root()->GetFieldByLabel("Mod_Area_list"));
    const auto area=list.GetStruct(0)->GetFieldByLabel("Area_Name")->GetString();
    std::map<Key,Resource> resources;resources.emplace(Key{"module",kIfo},Resource{std::move(ifo),{}});
    for(const auto type:{kAre,kGit}) {
        auto source=session->resolve(area,type).value();resources.emplace(Key{neomdl::resourceKey(area),type},Resource{std::move(source),{}});
    }
    archivePath_.clear();localDirectory_.clear();catalog_=std::make_shared<neoshared::bif::LooseArchiveCatalog>();
    archiveResources_=neomdl::archiveResources(catalog_);
    moduleName_=scope.name;hostResources_=session->resolver();install_=*session->installation();session_=std::move(session);
    previewEnabled_=true;installResources(std::move(resources),"Destination module: "+moduleName_);requestPreview();
}

void ModuleEditor::setTransitionTarget(const Placement& exit,const std::string& module,const std::string& tag,
    const std::optional<std::string>& label) {
    rememberSelection();
    auto& resource=resources_.at(identityKeys_.at(exit.identity));auto& root=*resource.model->gff().root();
    auto& list=static_cast<neogff::GffList&>(*root.GetFieldByLabel(exit.list));
    auto copy=list.GetStruct(exit.index)->Clone();auto& record=static_cast<neogff::GffStruct&>(*copy);
    if(exit.list=="TriggerList") {
        const auto* templates=static_cast<const neogff::GffByteField*>(root.GetFieldByLabel("UseTemplates"));
        if(templates&&templates->value) {
            const auto original=neomdl::resourceKey(record.GetFieldByLabel("TemplateResRef")->GetString());
            auto resolver=moduleResources();auto source=resolver(original,2032).value();
            neogff::GffFile blueprint;blueprint.LoadBytes(source.bytes);
            const auto* type=blueprint.root()->GetFieldByLabel("Type");
            if(!type||type->GetString()!="1") {
                setField(*blueprint.root(),std::make_unique<neogff::GffIntField>("Type",1));
                std::size_t number=1;std::string name;
                do {
                    const auto suffix="_tr"+std::to_string(number++);name=original.substr(0,16-suffix.size())+suffix;
                }while(resolver(name,2032));
                source.fileName=name+".utt";source.identity+="#transition:"+name;source.bytes=blueprint.SaveBytes();
                addedTemplates_.emplace(Key{name,2032},std::move(source));templateOrigins_[{name,2032}]=std::move(resolver);templatesDirty_=true;
                setField(record,std::make_unique<neogff::GffResRefField>("TemplateResRef",name));
            }
        } else setField(record,std::make_unique<neogff::GffIntField>("Type",1));
    }
    setField(record,std::make_unique<neogff::GffResRefField>("LinkedToModule",module));
    setField(record,std::make_unique<neogff::GffExoStringField>("LinkedTo",tag));
    setField(record,std::make_unique<neogff::GffByteField>("LinkedToFlags",2));
    if(label) {
        auto* text=static_cast<neogff::GffLocalizedStringField*>(record.GetFieldByLabel("TransitionDestin"));
        if(!text) {
            auto value=std::make_unique<neogff::GffLocalizedStringField>("TransitionDestin",0xffffffffu);
            text=value.get();record.AddField(std::move(value));
        }
        text->SetStringByID(0,*label);
    }
    list.allStructs().at(exit.index).reset(static_cast<neogff::GffStruct*>(copy.release()));
    resource.model->gff().dirty(true);stage(resource);fields_->activateResource(resource.source.identity);
    fields_->refreshActiveDocument();selectedPath_=exit.path;rebuildObjects();recordEdit("Link transition");requestPreview();
}

void ModuleEditor::linkTransition() {
    const auto exit=placements_.at(selectedObject());
    const auto& root=*resources_.at(identityKeys_.at(exit.identity)).model->gff().root();
    const auto& record=*static_cast<const neogff::GffList&>(*root.GetFieldByLabel(exit.list)).GetStruct(exit.index);
    const auto* linked=record.GetFieldByLabel("LinkedTo");const auto* text=static_cast<const neogff::GffLocalizedStringField*>(record.GetFieldByLabel("TransitionDestin"));
    wxDialog dialog(this,wxID_ANY,"Link module transition",wxDefaultPosition,FromDIP(wxSize(1220,850)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER|wxMAXIMIZE_BOX);
    auto* box=new wxBoxSizer(wxVERTICAL);
    box->Add(new wxStaticText(&dialog,wxID_ANY,"Source exit: "+wxui::toWx(exit.label)),0,wxEXPAND|wxALL,6);
    auto* names=new wxBoxSizer(wxHORIZONTAL);
    names->Add(new wxStaticText(&dialog,wxID_ANY,"Source module"),0,wxALIGN_CENTER_VERTICAL|wxALL,4);
    auto* sourceName=new wxTextCtrl(&dialog,wxID_ANY,wxui::toWx(moduleName_));sourceName->SetMaxLength(16);names->Add(sourceName,1,wxALL,4);
    sourceName->SetToolTip("Module resource name without an extension. The return connection uses this name.");
    names->Add(new wxStaticText(&dialog,wxID_ANY,"Destination module"),0,wxALIGN_CENTER_VERTICAL|wxALL,4);
    auto* destinationName=new wxTextCtrl(&dialog,wxID_ANY);destinationName->SetMaxLength(16);names->Add(destinationName,1,wxALL,4);
    destinationName->SetToolTip("Module resource name without an extension. Package the destination as this name plus .mod.");
    box->Add(names,0,wxEXPAND);
    auto* picker=new wxBoxSizer(wxHORIZONTAL);
    auto* gameFolder=new wxButton(&dialog,wxID_ANY,"Choose game folder...");picker->Add(gameFolder,0,wxALL,4);
    auto* modules=new wxChoice(&dialog,wxID_ANY);picker->Add(modules,1,wxALL,4);
    auto* browse=new wxButton(&dialog,wxID_ANY,"Open custom module...");picker->Add(browse,0,wxALL,4);box->Add(picker,0,wxEXPAND);
    auto* links=new wxFlexGridSizer(2,6,6);links->AddGrowableCol(1);
    links->Add(new wxStaticText(&dialog,wxID_ANY,"Arrival"),0,wxALIGN_CENTER_VERTICAL);
    auto* arrivals=new wxChoice(&dialog,wxID_ANY);links->Add(arrivals,1,wxEXPAND);
    links->Add(new wxStaticText(&dialog,wxID_ANY,"Destination label (English)"),0,wxALIGN_CENTER_VERTICAL);
    auto* label=new wxTextCtrl(&dialog,wxID_ANY,text?wxui::toWx(text->GetStringById(0)):wxString{});links->Add(label,1,wxEXPAND);
    links->Add(new wxStaticText(&dialog,wxID_ANY,"Return exit"),0,wxALIGN_CENTER_VERTICAL);
    auto* returnExit=new wxChoice(&dialog,wxID_ANY);links->Add(returnExit,1,wxEXPAND);
    links->Add(new wxStaticText(&dialog,wxID_ANY,"Return arrival in source module"),0,wxALIGN_CENTER_VERTICAL);
    auto* returnArrival=new wxChoice(&dialog,wxID_ANY);links->Add(returnArrival,1,wxEXPAND);
    box->Add(links,0,wxEXPAND|wxALL,6);
    auto context=context_;context.titleChanged={};context.closeRequested={};
    auto* destination=new ModuleEditor(&dialog,std::move(context),true);
    destination->game_=game_;destination->gameChoice_->SetSelection(gameChoice_->GetSelection());
    box->Add(destination,1,wxEXPAND|wxALL,4);
    auto* hint=new wxStaticText(&dialog,wxID_ANY,
        "Select an arrival waypoint or return exit in the destination view. Place arrival waypoint creates a marker you can move and rotate. "
        "Module entry uses the existing IFO spawn. Save each module as the name shown above, with a .mod extension. Each module has its own undo history.");
    hint->Wrap(FromDIP(1160));box->Add(hint,0,wxEXPAND|wxALL,6);
    auto* buttons=new wxWrapSizer(wxHORIZONTAL);
    auto* apply=new wxButton(&dialog,wxID_ANY,"Apply links");buttons->Add(apply,0,wxALL,4);
    std::array<wxButton*,4> saves;
    const char* saveLabels[]={"Save source resources...","Save destination resources...","Package source MOD...","Package destination MOD..."};
    for(std::size_t i=0;i<saves.size();++i) {saves[i]=new wxButton(&dialog,wxID_ANY,saveLabels[i]);buttons->Add(saves[i],0,wxALL,4);}
    auto* close=new wxButton(&dialog,wxID_CLOSE,"Close");buttons->Add(close,0,wxALL,4);box->Add(buttons,0,wxEXPAND);
    dialog.SetSizer(box);dialog.SetEscapeId(wxID_CLOSE);destination->setAppearance(dark_,scale_);wxui::applyTheme(&dialog,dark_);

    const auto waypointTag=[](const ModuleEditor& editor,const Placement& waypoint) {
        const auto& root=*editor.resources_.at(editor.identityKeys_.at(waypoint.identity)).model->gff().root();
        return static_cast<const neogff::GffList&>(*root.GetFieldByLabel("WaypointList")).GetStruct(waypoint.index)->GetFieldByLabel("Tag")->GetString();
    };
    std::vector<Placement> sourceArrivals,destinationArrivals,destinationExits;
    returnArrival->Append("Module entry point");returnArrival->SetSelection(0);
    for(const auto& p:placements_)if(p.list=="WaypointList") {sourceArrivals.push_back(p);returnArrival->Append(wxui::toWx(waypointTag(*this,p)));}
    std::string arrivalTag=linked?linked->GetString():std::string{},returnPath;
    const auto refresh=[&] {
        const auto selected=destination->selectedObject();
        if(selected!=wxNOT_FOUND) {
            const auto& p=destination->placements_.at(selected);
            if(p.list=="WaypointList")arrivalTag=waypointTag(*destination,p);
            else if(p.list=="Door List"||p.list=="TriggerList")returnPath=p.path;
        }
        arrivals->Clear();arrivals->Append("Module entry point");arrivals->SetSelection(0);destinationArrivals.clear();
        returnExit->Clear();returnExit->Append("No return connection");returnExit->SetSelection(0);destinationExits.clear();
        for(const auto& p:destination->placements_) {
            if(p.list=="WaypointList") {
                const auto tag=waypointTag(*destination,p);destinationArrivals.push_back(p);arrivals->Append(wxui::toWx(tag));
                if(tag==arrivalTag)arrivals->SetSelection(int(destinationArrivals.size()));
            } else if(p.list=="Door List"||p.list=="TriggerList") {
                destinationExits.push_back(p);returnExit->Append(wxui::toWx(p.label));
                if(p.path==returnPath)returnExit->SetSelection(int(destinationExits.size()));
            }
        }
        const bool loaded=!destination->resources_.empty();apply->Enable(loaded);arrivals->Enable(loaded);returnExit->Enable(loaded);
        saves[1]->Enable(loaded);saves[3]->Enable(loaded);returnArrival->Enable(!returnPath.empty());
    };
    destination->transitionChanged_=refresh;
    arrivals->Bind(wxEVT_CHOICE,[&](wxCommandEvent&){
        const auto index=arrivals->GetSelection();arrivalTag=index==0?std::string{}:waypointTag(*destination,destinationArrivals.at(index-1));
        destination->selectObject(destination->findPlacement(index==0?"$entry":destinationArrivals.at(index-1).path),true);
    });
    returnExit->Bind(wxEVT_CHOICE,[&](wxCommandEvent&){
        const auto index=returnExit->GetSelection();returnPath=index==0?std::string{}:destinationExits.at(index-1).path;
        returnArrival->Enable(index>0);
        destination->selectObject(index==0?wxNOT_FOUND:destination->findPlacement(returnPath),index>0);
    });
    std::shared_ptr<neomdl::GameResourceSession> base=session_;
    std::vector<neomdl::ModuleScope> scopes;
    const auto listModules=[&] {
        modules->Clear();scopes.clear();
        if(base)for(const auto& scope:base->modules())if(scope.name!=moduleName_) {scopes.push_back(scope);modules->Append(wxui::toWx(scope.name));}
        modules->Enable(!scopes.empty());
    };
    listModules();refresh();
    gameFolder->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){
        try {
            wxDirDialog choose(&dialog,"Choose the source game's installation",install_?neosettings::pathToWx(install_->installPath):wxString{},wxDD_DIR_MUST_EXIST);
            if(choose.ShowModal()!=wxID_OK)return;
            const auto id=game_==neomdl::model::GameVersion::Kotor1?neoshared::game::GameId::Kotor1:neoshared::game::GameId::Kotor2;
            const auto installation=neoshared::game::inspectGameInstallation(neosettings::pathFromWx(choose.GetPath()),id).value();
            auto next=std::make_shared<neomdl::GameResourceSession>();std::string error;
            if(!next->open(installation,error))throw std::runtime_error(error);
            base=std::move(next);listModules();
            if(!destination->resources_.empty()&&!destination->session_) {
                destination->hostResources_=base->installationResolver();destination->requestPreview();
            }
        } catch(const std::exception& e) {wxui::showError(&dialog,e);}
    });
    modules->Bind(wxEVT_CHOICE,[&](wxCommandEvent&){
        try {
            if(!destination->canClose())return;
            const auto scope=scopes.at(modules->GetSelection());returnPath.clear();
            destination->openTransitionModule(*base,scope);destinationName->ChangeValue(wxui::toWx(scope.name));refresh();
        } catch(const std::exception& e) {wxui::showError(&dialog,e);}
    });
    browse->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){
        try {
            wxFileDialog choose(&dialog,"Open destination module",{},{},"Module archives and resources|*.mod;*.MOD;*.mzd;*.MZD;*.rim;*.RIM;*.git;*.GIT;*.are;*.ARE;*.ifo;*.IFO",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if(choose.ShowModal()!=wxID_OK)return;
            if(!destination->openFile(neosettings::pathFromWx(choose.GetPath())))return;
            returnPath.clear();modules->SetSelection(wxNOT_FOUND);destinationName->ChangeValue(wxui::toWx(destination->moduleName_));
            if(base)destination->hostResources_=base->installationResolver();
            destination->previewEnabled_=true;destination->requestPreview();refresh();
        } catch(const std::exception& e) {wxui::showError(&dialog,e);}
    });
    apply->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){
        try {
            const auto targetName=neomdl::resourceKey(wxui::toStd(destinationName->GetValue()));
            const auto originName=neomdl::resourceKey(wxui::toStd(sourceName->GetValue()));
            const auto targetTag=arrivals->GetSelection()==0?std::string{}:waypointTag(*destination,destinationArrivals.at(arrivals->GetSelection()-1));
            const auto originTag=returnArrival->GetSelection()==0?std::string{}:waypointTag(*this,sourceArrivals.at(returnArrival->GetSelection()-1));
            std::optional<Placement> back;
            if(returnExit->GetSelection()>0)back=destinationExits.at(returnExit->GetSelection()-1);
            std::optional<std::string> name;if(label->IsModified())name=wxui::toStd(label->GetValue());
            setTransitionTarget(exit,targetName,targetTag,name);
            if(back)destination->setTransitionTarget(*back,originName,originTag,std::nullopt);
            label->DiscardEdits();
            hint->SetLabel("Links applied. Save or package the affected modules separately. Undo is available in each module's own history.");dialog.Layout();
        } catch(const std::exception& e) {wxui::showError(&dialog,e);}
    });
    for(std::size_t i=0;i<saves.size();++i)saves[i]->Bind(wxEVT_BUTTON,[&,i](wxCommandEvent&){
        try {
            auto* editor=i%2==0?this:destination;
            if(i<2)editor->saveResources();
            else editor->packageModule(wxui::toStd((i==2?sourceName:destinationName)->GetValue()));
        } catch(const std::exception& e) {wxui::showError(&dialog,e);}
    });
    close->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){if(destination->canClose())dialog.EndModal(wxID_CLOSE);});
    dialog.Bind(wxEVT_CLOSE_WINDOW,[&](wxCloseEvent& event){if(destination->canClose())dialog.EndModal(wxID_CLOSE);else event.Veto();});
    dialog.ShowModal();destination->transitionChanged_={};
}

void ModuleEditor::chooseAssets() {
    if(!areaControls_->applyPending())return;
    wxDialog dialog(this,wxID_ANY,"Module game resources");
    auto* root=new wxBoxSizer(wxVERTICAL);
    root->Add(new wxStaticText(&dialog,wxID_ANY,"Choose the installation supplying room models, textures and object templates."),0,wxALL,10);
    wxArrayString games;games.Add("Knights of the Old Republic (K1)");games.Add("The Sith Lords (K2)");
    auto* game=new wxChoice(&dialog,wxID_ANY,wxDefaultPosition,wxDefaultSize,games);
    game->SetSelection(game_==neomdl::model::GameVersion::Kotor1?0:1);
    root->Add(game,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,10);
    auto* row=new wxBoxSizer(wxHORIZONTAL);
    auto* directory=new wxTextCtrl(&dialog,wxID_ANY,install_?neosettings::pathToWx(install_->installPath):wxString{});
    directory->SetMinSize(FromDIP(wxSize(420,-1)));row->Add(directory,1,wxEXPAND);
    auto* browse=new wxButton(&dialog,wxID_ANY,"Browse...");row->Add(browse,0,wxLEFT,6);
    root->Add(row,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,10);
    root->Add(new wxStaticText(&dialog,wxID_ANY,"Module scope (matches the module name in the installation)"),0,wxLEFT|wxRIGHT|wxBOTTOM,10);
    auto* scope=new wxTextCtrl(&dialog,wxID_ANY,wxui::toWx(moduleName_));
    root->Add(scope,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,10);
    root->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALL|wxALIGN_RIGHT,10);
    browse->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){
        wxDirDialog picker(&dialog,"Choose game installation",directory->GetValue(),wxDD_DIR_MUST_EXIST);
        if(picker.ShowModal()==wxID_OK)directory->ChangeValue(picker.GetPath());
    });
    dialog.SetSizerAndFit(root);wxui::applyTheme(&dialog,dark_);
    if(dialog.ShowModal()!=wxID_OK)return;
    const auto id=game->GetSelection()==0?neoshared::game::GameId::Kotor1:neoshared::game::GameId::Kotor2;
    auto installation=neoshared::game::inspectGameInstallation(neosettings::pathFromWx(directory->GetValue()),id);
    if(!installation)throw std::runtime_error("Choose a K1 or K2 installation containing chitin.key and its game data.");
    invalidateResults();
    if(blueprintEditor_)blueprintEditor_->clear();
    cameraControls_->stopPreview();
    install_=std::move(installation);session_.reset();moduleName_=neomdl::resourceKey(wxui::toStd(scope->GetValue()));
    palette_->clear();paletteSession_.reset();groups_->clearContext();
    modFolder_=context_.captureModFolder();session_=openModuleAssets(*install_,moduleName_,{},modFolder_);setPaletteResources(*palette_);paletteSession_=session_;
    game_=id==neoshared::game::GameId::Kotor1?neomdl::model::GameVersion::Kotor1:neomdl::model::GameVersion::Kotor2;
    gameChoice_->SetSelection(game->GetSelection());setGroupResources();
    refreshAreaControls();areaControls_->resourcesChanged();
    auto document=neomdl::ModelDocument::emptySceneDocument("module-editor:"+moduleName_,moduleName_,game_);
    canvas_->setDocument(document.get());document_=std::move(document);
    previewCurrent_=false;previewEnabled_=true;refreshCameraControls();requestPreview();
}

void ModuleEditor::startPreview() {
    std::map<Key,ResourceDocument> edits;
    for(const auto& [key,resource]:resources_)edits.emplace(key,resource.source);
    for(const auto& [key,source]:addedTemplates_)edits.emplace(key,source);
    const auto local=localDirectory_.empty()?neomdl::ResourceResolver{}:neomdl::directoryResources(localDirectory_);
    auto pending=canvas_->prepareAreaLoad();
    cancel_=std::make_shared<std::atomic<bool>>(false);loadingRevision_=revision_;requested_=false;
    canvas_->setLoading(true);setModuleStatusText("Loading the edited area...");
    loading_=std::async(std::launch::async,[scene=std::move(pending),edits=std::move(edits),
        archives=archiveResources_,parent=bool(parentArchive_),host=hostResources_,local,session=session_,installation=install_,
        module=moduleName_,mod=modFolder_,area=areaName(),game=game_,cancel=cancel_]() mutable {
        neoshared::bif::JobControl job;job.cancelled=[cancel]{return cancel->load();};
        neomdl::ResourceLoadScope work(job);
        if(!session&&installation) {
            session=openModuleAssets(*installation,module,job,mod);
        }
        auto resolver=[edits=std::make_shared<const std::map<Key,ResourceDocument>>(std::move(edits)),archives,parent,host,local,session,mod,module](const std::string& name,std::uint16_t type)
                ->std::optional<ResourceDocument> {
            const auto key=Key{neomdl::resourceKey(name),type};
            if(const auto found=edits->find(key);found!=edits->end())return found->second;
            if(parent)if(auto resource=archives(name,type))return resource;
            if(mod&&mod->shadows(name,type,module))return mod->resolve(name,type,module,neomdl::resourceLoadJob());
            if(!parent)if(auto resource=archives(name,type))return resource;
            if(local)if(auto resource=local(name,type))return resource;
            if(session)return session->resolve(name,type);
            return host(name,type);
        };
        neomdl::AreaLoadOptions options;options.game=game;
        scene.loadModuleArea(area,"module-editor:"+module,resolver,options,{},job);
        job.check();return Preview{std::move(scene),std::move(session)};
    });
    updateActions();
}

void ModuleEditor::mapOwners() {
    ownerPaths_.clear();pathOwners_.clear();
    for(const auto& p:canvas_->areaScene().placements()) {
        if(!p.runtimeInstance)continue;
        const std::string list=p.kind==neomdl::AreaObjectKind::Creature?"Creature List":
            p.kind==neomdl::AreaObjectKind::Door?"Door List":"Placeable List";
        const auto path=list+"\\"+std::to_string(p.sourceIndex);
        auto& owners=pathOwners_[path];owners.insert(*p.runtimeInstance);
        for(const auto& object:canvas_->areaScene().objects())if(object->instanceIndex()==*p.runtimeInstance)
            for(std::size_t i=0;i<object->document()->references().size();++i)owners.insert(object->ownerId(i));
        for(const auto owner:owners)ownerPaths_[std::to_string(owner)]=path;
    }
    for(const auto& trigger:canvas_->areaScene().triggers())if(trigger.runtimeInstance) {
        const auto path="TriggerList\\"+std::to_string(trigger.sourceIndex);auto& owners=pathOwners_[path];owners.insert(*trigger.runtimeInstance);
        const auto* object=canvas_->areaScene().object(*trigger.runtimeInstance);
        for(std::size_t i=0;i<object->document()->references().size();++i)owners.insert(object->ownerId(i));
        for(const auto owner:owners)ownerPaths_[std::to_string(owner)]=path;
    }
    std::set<neomdl::LightOwnerId> selectedOwners;
    for(const auto& path:selectedPaths_) {const auto& owners=pathOwners_[path];selectedOwners.insert(owners.begin(),owners.end());}
    canvas_->setSelectedAreaOwners(std::move(selectedOwners));
}

void ModuleEditor::tick() {
    const auto messages=canvas_->takeDialogueMessages();
    if(!messages.empty()) {wxString text;for(const auto& message:messages)text+=wxui::toWx(message)+"\n";wxMessageBox(text,"Scene preview",wxOK|wxICON_WARNING,this);}
    if(soundLoading_.valid()&&soundLoading_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto sound=soundLoading_.get();
            if(!soundCancel_->load()) {canvas_->playAreaSoundSample(std::move(sound.sound),sound.sample,std::move(sound.assets));setModuleStatusText(wxui::toWx(canvas_->sceneAudioStatus()));}
        }catch(const neoshared::bif::JobCancelled&) {}catch(const std::exception& e){if(!soundCancel_->load())wxui::showError(this,e);}
        updateActions();
    }

    if(loading_.valid()&&loading_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto result=loading_.get();
            if(loadingRevision_==revision_) {
                const bool resourcesChanged=session_!=result.session;session_=std::move(result.session);
                if(resourcesChanged) {areaControls_->resourcesChanged();invalidateResults();}
                canvas_->installArea(std::move(result.scene),{},previewCurrent_);previewCurrent_=true;
                if(cameraControls_->previewing())previewCamera(cameraControls_->pendingCamera());
                applyAreaPreviewPhase();
                if(session_&&paletteSession_!=session_) {
                    setPaletteResources(*palette_);paletteSession_=session_;setGroupResources();
                }
                previewError_.clear();
                loadWalkmeshes();loadRoomData();mapOwners();applyDisplayFilters();if(frameAfterPreview_) {frameSelection();frameAfterPreview_=false;}setModuleStatusText("Live preview. Right-click to add an object; drag to orbit; right-drag to pan; scroll to zoom.");
            }
        } catch(const neoshared::bif::JobCancelled&) {
            setModuleStatusText("Area load cancelled.");
        } catch(const std::exception& e) {
            if(loadingRevision_==revision_) {
                canvas_->clearArea();previewCurrent_=false;ownerPaths_.clear();pathOwners_.clear();
                previewError_=std::string(e.what())+"\n";
                setModuleStatusText("Preview unavailable: "+wxui::toWx(e.what()));
            }
        }
        canvas_->setLoading(false);
        updateActions();
    }
    if(requested_&&!loading_.valid()&&Clock::now()>=due_) {
        try {startPreview();} catch(const std::exception& e) {requested_=false;wxui::showError(this,e);}
    }
    const auto now=Clock::now();const auto elapsed=std::chrono::duration<float>(now-lastFrame_).count();lastFrame_=now;
    if(previewCurrent_&&!loading_.valid()&&IsShownOnScreen())canvas_->advance(elapsed);
    if(painting()&&IsShownOnScreen()) {
        const auto point=canvas_->ScreenToClient(wxGetMousePosition());
        if(canvas_->GetClientRect().Contains(point))updatePaintPreview(point);else canvas_->setAreaPlacementPreview({});
    }
    if(cameraControls_->previewing()&&!loading_.valid()&&!requested_&&!canvas_->cameraScene().activeAreaCamera()) {cameraControls_->stopPreview();updateActions();}
}

bool ModuleEditor::updateArchive() {
    if(!areaControls_->applyPending())return false;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return false;
    std::vector<ResourceDocument> edits;
    for(const auto& [key,resource]:resources_) {
        const auto saved=parentBytes_.find(key);
        if(saved==parentBytes_.end()||*resource.snapshot!=*saved->second)edits.push_back(resource.source);
    }
    for(const auto& [key,source]:addedTemplates_) {
        const auto saved=parentBytes_.find(key);
        if(saved==parentBytes_.end()||source.bytes!=*saved->second)edits.push_back(source);
    }
    if(!edits.empty())parentArchive_->update(edits);
    for(const auto& resource:edits)parentBytes_[resourceKey(resource)]=std::make_shared<const std::vector<std::uint8_t>>(resource.bytes);
    saved();setModuleStatusText("Updated parent archive. Save the archive to write these changes to disk.");return true;
}

bool ModuleEditor::saveArea() {
    if(!areaControls_->applyPending())return false;
    auto& resource=resources_.at({areaName(),kAre});
    wxFileDialog dialog(this,"Save area",{},wxui::toWx(resource.source.fileName),
        "Area resource (*.are)|*.are",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
    if(dialog.ShowModal()!=wxID_OK)return false;
    const auto path=neosettings::pathFromWx(dialog.GetPath());
    auto protectedInputs=inputs_;
    protectedInputs.erase(std::remove_if(protectedInputs.begin(),protectedInputs.end(),[this](const auto& input){
        return std::any_of(workingFiles_.begin(),workingFiles_.end(),[&](const auto& working){return neoshared::sameResourcePath(input,working);});
    }),protectedInputs.end());
    validateHostOutput(path,protectedInputs);
    auto output=resource.source;output.fileName=neoshared::pathToUtf8(path.filename());writeResource(path.parent_path(),output);
    savedBytes_[resourceKey(resource.source)]=resource.snapshot;
    updateDirty();fields_->refreshActiveDocument();updateActions();
    setModuleStatusText("Saved ARE to "+neosettings::pathToWx(path));return true;
}

bool ModuleEditor::saveResources() {
    if(!areaControls_->applyPending())return false;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return false;
    wxDirDialog dialog(this,"Save module resources and imported templates to a working folder",{},wxDD_DEFAULT_STYLE);
    if(dialog.ShowModal()!=wxID_OK)return false;
    const auto directory=neosettings::pathFromWx(dialog.GetPath());
    std::vector<const ResourceDocument*> exports;
    for(const auto& [key,resource]:resources_)exports.push_back(&resource.source);
    for(const auto& [key,source]:addedTemplates_)exports.push_back(&source);
    std::vector<std::filesystem::path> destinations;
    for(const auto* source:exports)destinations.push_back(directory/neoshared::pathFromUtf8(source->fileName));
    auto protectedInputs=inputs_;
    protectedInputs.erase(std::remove_if(protectedInputs.begin(),protectedInputs.end(),[this](const auto& path){
        return std::any_of(workingFiles_.begin(),workingFiles_.end(),[&](const auto& working){return neoshared::sameResourcePath(path,working);});
    }),protectedInputs.end());
    validateHostOutputs(destinations,protectedInputs);
    const bool overwrite=std::any_of(destinations.begin(),destinations.end(),[](const auto& path){return std::filesystem::exists(path);});
    if(overwrite&&wxMessageBox("Replace the existing module resources in this folder?","Save resources",wxYES_NO|wxICON_QUESTION,this)!=wxYES)return false;
    for(const auto* source:exports)writeResource(directory,*source);
    saved();setModuleStatusText("Saved module resources to "+neosettings::pathToWx(directory));return true;
}

bool ModuleEditor::saveArchive() {
    if(!areaControls_->applyPending())return false;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return false;
    const auto ext=neoshared::pathToUtf8(archivePath_.extension());
    const auto name=neoshared::pathToUtf8(archivePath_.stem())+"_edited"+ext;
    wxFileDialog dialog(this,"Save edited module archive copy",{},wxui::toWx(name),
        "Module archive (*"+wxui::toWx(ext)+")|*"+wxui::toWx(ext),wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
    if(dialog.ShowModal()!=wxID_OK)return false;
    const auto path=neosettings::pathFromWx(dialog.GetPath());
    validateHostOutput(path,inputs_);
    neoshared::erf::ErfArchive archive(archivePath_);
    for(auto& [key,resource]:resources_) {
        writeResource(staging_,resource.source);
        archive.add_resource(staging_/neoshared::pathFromUtf8(resource.source.fileName),true);
    }
    for(const auto& [key,source]:addedTemplates_) {
        writeResource(staging_,source);
        archive.add_resource(staging_/neoshared::pathFromUtf8(source.fileName),true);
    }
    archive.save(path);saved();setModuleStatusText("Saved module archive copy: "+neosettings::pathToWx(path));return true;
}

bool ModuleEditor::packageModule(const std::string& outputName) {
    if(!areaControls_->applyPending())return false;
    if(blueprintEditor_&&!blueprintEditor_->applyPending())return false;
    std::vector<std::filesystem::path> archives;
    const auto addArchive=[&](const std::filesystem::path& path) {
        if(std::find(archives.begin(),archives.end(),path)==archives.end())archives.push_back(path);
    };
    if(!archivePath_.empty()) {
        addArchive(archivePath_);
        std::map<std::string,std::filesystem::path> siblings;
        const std::vector<std::string> candidates{moduleName_+".mzd",moduleName_+".mod",moduleName_+"_s.rim",moduleName_+".rim",moduleName_+"_dlg.erf"};
        for(const auto& file:std::filesystem::directory_iterator(archivePath_.parent_path())) {
            auto name=neoshared::pathToUtf8(file.path().filename());
            for(auto& c:name)if(c>='A'&&c<='Z')c=char(c+('a'-'A'));
            if(std::find(candidates.begin(),candidates.end(),name)!=candidates.end()&&file.is_regular_file())siblings.emplace(name,file.path());
        }
        for(const auto& name:candidates)if(const auto found=siblings.find(name);found!=siblings.end())addArchive(found->second);
    }
    if(session_&&session_->moduleScope())for(const auto& path:session_->moduleScope()->archives)addArchive(path);
    const auto sources=chooseModulePackageSources(this,std::move(archives),localDirectory_,dark_);if(!sources)return false;
    const auto local=localDirectory_.empty()?neomdl::ResourceResolver{}:neomdl::directoryResources(localDirectory_);
    const auto resolve=[archives=archiveResources_,parent=bool(parentArchive_),local,mod=modFolder_,module=moduleName_,game=session_?session_->resolver():hostResources_](const std::string& name,std::uint16_t type)->std::optional<ResourceDocument> {
        if(parent)if(auto source=archives(name,type))return source;
        if(mod&&mod->shadows(name,type,module))return mod->resolve(name,type,module,neomdl::resourceLoadJob());
        if(!parent)if(auto source=archives(name,type))return source;
        if(local)if(auto source=local(name,type))return source;
        return game(name,type);
    };
    std::vector<ModulePackageInput> edits;
    if(parentArchive_)for(const auto& [key,source]:*parentArchive_->members)edits.push_back({source,resolve});
    for(const auto& [key,resource]:resources_)edits.push_back({resource.source,resolve});
    for(const auto& [key,source]:addedTemplates_)edits.push_back({source,templateOrigins_.at(key)});
    std::vector<ModulePackageInput> inlineSources;for(const auto& [identity,source]:inlineSources_)inlineSources.push_back(source);
    ModulePackage package;
    {
        wxProgressDialog progress("Package module","Collecting module resources...",100,this,wxPD_APP_MODAL|wxPD_ELAPSED_TIME);
        package=collectModulePackage(*sources,localDirectory_,std::move(edits),inlineSources,resolve,game_,[&](const std::string& text){progress.Pulse(wxui::toWx(text));});
    }
    wxDialog review(this,wxID_ANY,"Module package contents",wxDefaultPosition,FromDIP(wxSize(760,520)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);box->Add(new wxTextCtrl(&review,wxID_ANY,wxui::toWx(package.report),wxDefaultPosition,wxDefaultSize,wxTE_MULTILINE|wxTE_READONLY),1,wxEXPAND|wxALL,8);
    std::optional<ModuleIssue> selectedIssue;
    auto* diagnostics=new wxButton(&review,wxID_ANY,wxString::Format("Review unresolved references (%zu)...",package.issues.size()));box->Add(diagnostics,0,wxALL,8);diagnostics->Enable(!package.issues.empty());
    diagnostics->Bind(wxEVT_BUTTON,[&](wxCommandEvent&){
        std::vector<EditorResult> rows;for(const auto& issue:package.issues)rows.push_back({issue.category,issue.resource.first+"."+neomdl::resourceExtension(issue.resource.second),issue.path,issue.message});
        if(auto chosen=showEditorResults(&review,"Package verification",rows,{"Category","Resource","Field / placement","Problem"},"Go to source")) {selectedIssue=package.issues[*chosen];review.EndModal(wxID_CANCEL);}
    });
    box->Add(review.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,8);review.SetSizer(box);wxui::applyTheme(&review,dark_);
    static_cast<wxButton*>(review.FindWindow(wxID_OK))->SetLabel("Save MOD...");if(review.ShowModal()!=wxID_OK) {if(selectedIssue)navigate(selectedIssue->resource,selectedIssue->path,false);return false;}
    wxFileDialog dialog(this,"Save combined module",{},wxui::toWx(outputName+".mod"),"Module archive (*.mod)|*.mod",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
    if(dialog.ShowModal()!=wxID_OK)return false;
    const auto path=neosettings::pathFromWx(dialog.GetPath());auto protectedInputs=inputs_;
    protectedInputs.insert(protectedInputs.end(),sources->archives.begin(),sources->archives.end());
    protectedInputs.insert(protectedInputs.end(),sources->extraFiles.begin(),sources->extraFiles.end());
    for(const auto& [key,source]:package.resources)protectedInputs.insert(protectedInputs.end(),source.protectedInputs.begin(),source.protectedInputs.end());
    validateHostOutput(path,protectedInputs);
    const auto directory=staging_/"package";std::filesystem::create_directory(directory);
    neoshared::erf::ErfArchive archive;archive.new_archive(path,neoshared::erf::ArchiveType::MOD);
    {
        wxProgressDialog progress("Export module","Writing module resources...",100,this,wxPD_APP_MODAL|wxPD_ELAPSED_TIME);
        for(auto& [key,source]:package.resources) {
            source.fileName=key.first+"."+neomdl::resourceExtension(key.second);progress.Pulse("Writing "+wxui::toWx(source.fileName));writeResource(directory,source);
            archive.add_resource(directory/neoshared::pathFromUtf8(source.fileName),true);
        }
        progress.Pulse("Saving MOD archive...");archive.save(path);
    }
    saved();setModuleStatusText("Packaged "+wxString::Format("%zu",package.resources.size())+" resources: "+neosettings::pathToWx(path));return true;
}

} // namespace

ModuleEditorPanel* createModuleDocument(wxWindow* parent,neomodules::Context context,GameResources games,std::function<void(const std::filesystem::path&)> open) {
    return new ModuleEditor(parent,std::move(context),false,std::move(games),std::move(open));
}

} // namespace neotoolkit
