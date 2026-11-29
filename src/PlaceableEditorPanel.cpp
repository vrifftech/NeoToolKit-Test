#include "PlaceableEditor.hpp"
#include <neoshared/bif/ModFolder.hpp>
#include "wx/GFFEditorPanel.hpp"
#include "NeoViewState.hpp"
#include <wx/button.h>
#include <wx/dirdlg.h>
#include <wx/notebook.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace neotoolkit {
namespace {
class ObjectBlueprints final : public ObjectEditorPanel {
    struct SourceContext {neoshared::ResourceDocument source;std::shared_ptr<ArchiveContext> archive;std::shared_ptr<neomdl::GameResourceSession> game;};
public:
    ObjectBlueprints(wxWindow* parent,neomodules::Context context,std::uint16_t type,GameResources games):ObjectEditorPanel(parent,std::move(context)),type_(type),games_(std::move(games)) {
        auto* box=new wxBoxSizer(wxVERTICAL);auto* tools=new wxBoxSizer(wxHORIZONTAL);
        auto* save=save_=new wxButton(this,wxID_ANY,type_==2027?"Save UTC":"Save UTP");tools->Add(save,0,wxALL,4);
        auto* resources=resources_=new wxButton(this,wxID_ANY,"Game resources...");tools->Add(resources,0,wxALL,4);
        save->SetToolTip(type_==2027?"Save edits to the current creature document.":"Save edits to the current placeable document.");
        resources->SetToolTip("Choose the K1 or K2 installation used to resolve models, textures, text and rule tables for this document.");
        game_=new wxStaticText(this,wxID_ANY,"");tools->Add(game_,0,wxALIGN_CENTER_VERTICAL|wxALL,4);box->Add(tools,0,wxEXPAND);
        tabs_=new wxNotebook(this,wxID_ANY);
        editor_=new ObjectEditor(tabs_,type_,[this](const auto& path,const auto& type,const auto& value,const auto&) {
            editBlueprintField(*fields_->activeModel(),path,type,value);fields_->refreshActiveDocument();refresh();
        },[this](const auto& change,const auto&) {change(*fields_->activeModel());fields_->refreshActiveDocument();refresh();});
        tabs_->AddPage(editor_,type_==2027?"Creature":"Placeable",true);
        auto child=context_;child.validateOutputs=[this](const auto& paths,const auto*,const auto& inputs){validateHostOutputs(paths,inputs);};
        fields_=neogff::ui::createEditorPanel(tabs_,std::move(child));tabs_->AddPage(fields_,"View GFF");
        fields_->SetToolTip("Inspect and edit the complete GFF structure, including fields and translations outside the specialized editor.");
        box->Insert(0,fields_->moveDocumentTabs(this),0,wxEXPAND|wxLEFT|wxRIGHT,6);box->Add(tabs_,1,wxEXPAND);SetSizer(box);
        auto menus=fields_->takeMenus();
        for(std::size_t i=0;i<menus->GetMenuCount();++i)for(auto* entry:menus->GetMenu(i)->GetMenuItems())if(entry->GetItemLabelText()=="Save")saveId_=entry->GetId();
        setModuleMenus(menus.release());
        Bind(wxEVT_MENU,[this](wxCommandEvent& event){if(editor_->applyPending())fields_->dispatch(event);});
        Bind(wxEVT_UPDATE_UI,[this](wxUpdateUIEvent& event){fields_->dispatch(event);});
        Bind(wxEVT_MENU_OPEN,[this](wxMenuEvent& event){fields_->dispatch(event);});
        fields_->Bind(neogff::ui::EVT_GFF_DOCUMENT_EDITED,[this](wxCommandEvent&){refresh();});
        fields_->Bind(neogff::ui::EVT_GFF_DOCUMENT_CHANGING,[this](wxNotifyEvent& event){if(!editor_->applyPending())event.Veto();});
        fields_->Bind(neogff::ui::EVT_GFF_DOCUMENT_SELECTED,[this](wxCommandEvent&){refresh();});
        tabs_->Bind(wxEVT_NOTEBOOK_PAGE_CHANGING,[this](wxBookCtrlEvent& event){if(event.GetEventObject()==tabs_&&!editor_->applyPending())event.Veto();else event.Skip();});
        save->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){if(editor_->applyPending()) {wxCommandEvent event(wxEVT_MENU,saveId_);fields_->dispatch(event);}});
        resources->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {
            if(!editor_->applyPending())return;
            auto& source=sources_.at(identity_);
            wxDirDialog dialog(this,"Choose the blueprint's K1 or K2 installation",source.game?neosettings::pathToWx(source.game->installation()->installPath):wxString{},wxDD_DIR_MUST_EXIST);
            if(dialog.ShowModal()!=wxID_OK)return;
            const auto path=neosettings::pathFromWx(dialog.GetPath());const auto installation=neoshared::game::inspectGameInstallation(path);
            if(!installation||(installation->id!="kotor"&&installation->id!="kotor2"))throw std::runtime_error("Choose a K1 or K2 installation containing chitin.key and its game data.");
            source.game=games_(source.source.module,path/"chitin.key");refresh(true);
        }catch(const std::exception& e){wxui::showError(this,e);}});
        editor_->clear();resources_->Disable();save_->Disable();
    }
    ~ObjectBlueprints() override {DestroyChildren();}
    bool openFile(const std::filesystem::path& path) override {if(!editor_->applyPending())return false;const auto opened=fields_->openFile(path);if(opened)tabs_->SetSelection(0);return opened;}
    bool openResource(neoshared::ResourceDocument source,std::shared_ptr<ArchiveContext> archive={}) override {
        if(!editor_->applyPending())return false;
        if(fields_->activateResource(source.identity)) {tabs_->SetSelection(0);return true;}
        const auto identity=source.identity;sources_.insert_or_assign(identity,makeContext(source,std::move(archive)));
        const auto opened=fields_->openResource(std::move(source));if(opened)tabs_->SetSelection(0);else sources_.erase(identity);return opened;
    }
    void resourceContextChanged() override {
        if(!editor_->applyPending())return;
        for(auto& [identity,source]:sources_)source.game=games_(source.source.module,source.game?source.game->installation()->installPath/"chitin.key":source.source.sourcePath);
        refresh(true);
    }
    bool canClose() override {return editor_->applyPending()&&fields_->canClose();}
    void setAppearance(bool dark,double scale) override {fields_->setAppearance(dark,scale);wxui::applyTheme(editor_,dark);neoview::applyFontScale(editor_,scale);}
    std::vector<std::filesystem::path> openPaths() const override {auto paths=fields_->openPaths();const auto preview=editor_->openPaths();paths.insert(paths.end(),preview.begin(),preview.end());return paths;}
private:
    SourceContext makeContext(neoshared::ResourceDocument source,std::shared_ptr<ArchiveContext> archive={}) {
        if(source.module.empty())source.module=neoshared::bif::ModFolder::moduleName(source.sourcePath);
        auto game=archive?archive->game:games_(source.module,source.sourcePath);return {std::move(source),std::move(archive),std::move(game)};
    }
    void refresh(bool resources=false) try {
        const auto* model=fields_->activeModel();const bool supported=model&&model->loaded()&&model->fileType().compare(0,3,type_==2027?"UTC":"UTP")==0;
        editor_->Enable(supported);resources_->Enable(supported);save_->Enable(supported);
        if(!supported) {editor_->clear();selectedModel_=model;tabs_->ChangeSelection(1);return;}
        auto identity=fields_->activeResourceIdentity();if(identity.empty())identity=neomdl::resourceFileIdentity(fields_->activeFilename());
        if(resources||identity_!=identity||selectedModel_!=model) {
            if(selectedModel_==model&&identity_!=identity)sources_.insert_or_assign(identity,sources_.at(identity_));
            if(!sources_.count(identity)) {neoshared::ResourceDocument source;source.sourcePath=fields_->activeFilename();sources_.emplace(identity,makeContext(std::move(source)));}
            const auto& source=sources_.at(identity);
            const auto extension=neomdl::resourceKey(neoshared::pathToUtf8(source.source.sourcePath.extension()));
            const auto directory=extension==(type_==2027?".utc":".utp")?source.source.sourcePath.parent_path():std::filesystem::path{};
            auto local=directory.empty()?neomdl::ResourceResolver{}:neomdl::directoryResources(directory);
            auto game=source.game?source.game->resolver():neomdl::ResourceResolver([captured=context_.captureScopedResourceResolver(source.source.module)](const std::string& name,std::uint16_t type){return captured(name,type,neomdl::resourceLoadJob());});
            identity_=identity;selectedModel_=model;
            game_->SetLabel(source.game?(source.game->installation()->id=="kotor"?"Knights of the Old Republic":"The Sith Lords"):"Choose Game resources for a K1 or K2 preview");
            editor_->open(*model->gff().root(),[game=std::move(game),local=std::move(local),archive=source.archive,mod=context_.captureModFolder(),scope=source.source.module](const std::string& name,std::uint16_t type) {
                if(mod&&mod->shadows(name,type,scope))return mod->resolve(name,type,scope,neomdl::resourceLoadJob());
                if(archive)if(auto resource=archive->resources(name,type))return resource;
                if(local)if(auto resource=local(name,type))return resource;
                return game(name,type);
            },source.game&&source.game->installation()->id=="kotor"?neomdl::model::GameVersion::Kotor1:neomdl::model::GameVersion::Kotor2);
        }else editor_->refresh(*model->gff().root());
    }catch(const std::exception& e){editor_->clear();selectedModel_=nullptr;wxui::showError(this,e);}
    std::uint16_t type_;GameResources games_;
    std::map<std::string,SourceContext> sources_;
    neogff::ui::GFFEditorPanel* fields_{};ObjectEditor* editor_{};
    wxNotebook* tabs_{};wxStaticText* game_{};wxButton* resources_{};wxButton* save_{};int saveId_{};
    std::string identity_;const neogff::GffModel* selectedModel_{};
};
}
ObjectEditorPanel* createObjectEditorPanel(wxWindow* parent,neomodules::Context context,std::uint16_t type,GameResources games) {return new ObjectBlueprints(parent,std::move(context),type,std::move(games));}
}
