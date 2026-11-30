#include "PlaceableEditor.hpp"
#include "TemplateFields.hpp"
#include <wx/choicdlg.h>
#include <neoshared/bif/ModFolder.hpp>
#include "wx/GFFEditorPanel.hpp"
#include "NeoViewState.hpp"
#include "TemplateGame.hpp"
#include <wx/button.h>
#include <wx/dirdlg.h>
#include <wx/notebook.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace neotoolkit {
namespace {
class ObjectBlueprints final : public ObjectEditorPanel {
    struct SourceContext {neoshared::ResourceDocument source;std::shared_ptr<ArchiveContext> archive;std::shared_ptr<neomdl::GameResourceSession> game;std::optional<neomdl::model::GameVersion> gameHint;std::vector<std::vector<std::uint8_t>> history;std::vector<std::uint8_t> saved;std::size_t historyIndex{};bool unsavedNew{};const neogff::GffModel* historyModel{};};
public:
    ObjectBlueprints(wxWindow* parent,neomodules::Context context,std::uint16_t type,GameResources games):ObjectEditorPanel(parent,std::move(context)),type_(type),games_(std::move(games)) {
        auto* box=new wxBoxSizer(wxVERTICAL);auto* tools=new wxBoxSizer(wxHORIZONTAL);
        targetGame_=templateGameChoice(this,tools);
        targetGame_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){try {
            auto& source=sources_.at(identity_);const auto target=templateGame(targetGame_);
            if(!editor_->applyPending()) {showTemplateGame(targetGame_,source.gameHint);return;}
            source.gameHint=target;if(source.game&&templateGame(source.game)!=target)source.game.reset();refresh(true);
        }catch(const std::exception& e){wxui::showError(this,e);}});
        auto* save=save_=new wxButton(this,wxID_ANY,wxString("Save ")+blueprintType(type_).signature);tools->Add(save,0,wxALL,4);
        auto* undo=undo_=new wxButton(this,wxID_ANY,"Undo");tools->Add(undo,0,wxALL,4);
        auto* redo=redo_=new wxButton(this,wxID_ANY,"Redo");tools->Add(redo,0,wxALL,4);
        undo->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){restore(-1);});redo->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){restore(1);});undo->Disable();redo->Disable();
        auto* resources=resources_=new wxButton(this,wxID_ANY,"Game resources...");tools->Add(resources,0,wxALL,4);
        save->SetToolTip("Save this document using its existing Save or Save As workflow.");
        undo->SetToolTip("Undo the most recent edit in this document.");redo->SetToolTip("Reapply the most recently undone edit in this document.");
        resources->SetToolTip("Choose the K1 or K2 installation used to resolve models, textures, text and rule tables for this document.");
        game_=new wxStaticText(this,wxID_ANY,"");tools->Add(game_,0,wxALIGN_CENTER_VERTICAL|wxALL,4);box->Add(tools,0,wxEXPAND);
        tabs_=new wxNotebook(this,wxID_ANY);
        editor_=createBlueprintControls(tabs_,type_,[this](const auto& path,const auto& type,const auto& value,const auto&) {
            editBlueprintField(*fields_->activeModel(),path,type,value);fields_->refreshActiveDocument();refresh();
        },[this](const auto& change,const auto&) {change(*fields_->activeModel());fields_->refreshActiveDocument();refresh();});
        tabs_->AddPage(editor_,blueprintType(type_).title,true);
        auto child=context_;child.validateOutputs=[this](const auto& paths,const auto*,const auto& inputs){validateHostOutputs(paths,inputs);};
        fields_=neogff::ui::createEditorPanel(tabs_,std::move(child));tabs_->AddPage(fields_,"View GFF");
        fields_->SetToolTip("View and edit the complete GFF structure, including other translations, saved runtime state and fields outside this specialized page.");
        box->Insert(0,fields_->moveDocumentTabs(this),0,wxEXPAND|wxLEFT|wxRIGHT,6);box->Add(tabs_,1,wxEXPAND);SetSizer(box);
        auto menus=fields_->takeMenus();
        for(std::size_t i=0;i<menus->GetMenuCount();++i)for(auto* entry:menus->GetMenu(i)->GetMenuItems()){
            if(entry->GetItemLabelText()=="Save")saveId_=entry->GetId();
            if(entry->GetItemLabelText()=="New GFF..."&&type_!=2027&&type_!=2044) {newId_=entry->GetId();entry->SetItemLabel(wxString("New ")+blueprintType(type_).signature);}
        }
        setModuleMenus(menus.release());
        Bind(wxEVT_MENU,[this](wxCommandEvent& event){if(editor_->applyPending()) {if(event.GetId()==newId_)newDocument();else fields_->dispatch(event);}});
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
            source.game=games_(source.source.module,path/"chitin.key");source.gameHint=templateGame(source.game);refresh(true);
        }catch(const std::exception& e){wxui::showError(this,e);}});
        editor_->clear();resources_->Disable();save_->Disable();targetGame_->Disable();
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
        for(auto& [identity,source]:sources_) {source.game=games_(source.source.module,source.game?source.game->installation()->installPath/"chitin.key":source.source.sourcePath);retainTemplateGame(source.gameHint,source.game);}
        refresh(true);
    }
    bool canClose() override {return editor_->applyPending()&&fields_->canClose();}
    void setAppearance(bool dark,double scale) override {fields_->setAppearance(dark,scale);wxui::applyTheme(editor_,dark);neoview::applyFontScale(editor_,scale);}
    std::vector<std::filesystem::path> openPaths() const override {auto paths=fields_->openPaths();const auto preview=editor_->openPaths();paths.insert(paths.end(),preview.begin(),preview.end());return paths;}
private:
    void newDocument() try {
        auto source=makeContext({});wxArrayString games;games.Add("Knights of the Old Republic");games.Add("The Sith Lords");
        wxSingleChoiceDialog dialog(this,"Choose the game for this template.",wxString("New ")+blueprintType(type_).signature,games);
        dialog.SetSelection(source.game&&source.game->installation()->id=="kotor2"?1:0);if(dialog.ShowModal()!=wxID_OK)return;
        const bool k2=dialog.GetSelection()==1;source.gameHint=k2?neomdl::model::GameVersion::Kotor2:neomdl::model::GameVersion::Kotor1;
        if(source.game&&((source.game->installation()->id=="kotor2")!=k2))source.game.reset();
        neogff::GffModel model;model.newFile(blueprintType(type_).signature);
        for(const auto& f:templateFields(type_)) {
            if(f.k2&&!k2)continue;
            if(f.kind==TemplateFieldKind::LocalizedRef||model.gff().root()->GetFieldByLabel(f.name))continue;
            auto field=neogff::createField(f.name,f.type,f.name=="DifficultyIndex"?"0":f.initial);
            if(f.type=="CHAR")static_cast<neogff::GffCharField*>(field.get())->value=static_cast<char>(std::stoi(f.initial));
            model.gff().root()->AddField(std::move(field));
        }
        source.source.identity="neotoolkit:new:"+std::to_string(wxWindow::NewControlId());source.source.fileName=std::string("untitled.")+neomdl::resourceKey(blueprintType(type_).signature);
        source.source.sourceDescription=std::string("New ")+blueprintType(type_).title+" template";source.source.type=type_;source.source.bytes=model.gff().SaveBytes();source.unsavedNew=true;
        const auto identity=source.source.identity;auto document=source.source;sources_.emplace(identity,std::move(source));
        if(fields_->openResource(std::move(document))) {fields_->activeModel()->gff().dirty(true);fields_->refreshActiveDocument();refresh();tabs_->SetSelection(0);}else sources_.erase(identity);
    }catch(const std::exception& e){wxui::showError(this,e);}
    void captureHistory() {
        auto& source=sources_.at(identity_);auto* model=fields_->activeModel();const auto bytes=model->gff().SaveBytes();
        if(source.historyModel!=model) {source.history.clear();source.historyIndex=0;source.historyModel=model;}
        if(!model->dirty()&&!source.unsavedNew)source.saved=bytes;
        if(!fields_->activeFilename().empty()&&!model->dirty()) {source.unsavedNew=false;source.saved=bytes;}
        if(!restoring_&&(source.history.empty()||source.history.at(source.historyIndex)!=bytes)) {
            if(!source.history.empty())source.history.erase(source.history.begin()+source.historyIndex+1,source.history.end());
            source.history.push_back(bytes);source.historyIndex=source.history.size()-1;
        }
        undo_->Enable(source.historyIndex>0);redo_->Enable(source.historyIndex+1<source.history.size());
    }
    void restore(int direction) try {
        if(!editor_->applyPending())return;
        auto& source=sources_.at(identity_);const auto target=std::size_t(std::ptrdiff_t(source.historyIndex)+direction);
        neogff::GffFile saved;saved.LoadBytes(source.history.at(target));auto& file=fields_->activeModel()->gff();
        // Preserve the document's filename and source identity while restoring its fields.
        file.root()->allFields()=std::move(saved.root()->allFields());file.root()->typeid_=saved.root()->typeid_;
        file.dirty(source.unsavedNew||source.history[target]!=source.saved);source.historyIndex=target;
        restoring_=true;fields_->refreshActiveDocument();refresh();restoring_=false;
    }catch(const std::exception& e){restoring_=false;wxui::showError(this,e);}
    SourceContext makeContext(neoshared::ResourceDocument source,std::shared_ptr<ArchiveContext> archive={}) {
        if(source.module.empty())source.module=neoshared::bif::ModFolder::moduleName(source.sourcePath);
        auto game=archive?archive->game:games_(source.module,source.sourcePath);SourceContext result;result.source=std::move(source);result.archive=std::move(archive);result.game=std::move(game);result.gameHint=templateGame(result.game);return result;
    }
    void refresh(bool resources=false) try {
        const auto* model=fields_->activeModel();const bool supported=model&&model->loaded()&&model->fileType().compare(0,3,blueprintType(type_).signature)==0;
        editor_->Enable(supported);resources_->Enable(supported);save_->Enable(supported);targetGame_->Enable(supported);
        if(!supported) {editor_->clear();undo_->Disable();redo_->Disable();selectedModel_=model;tabs_->ChangeSelection(1);return;}
        auto identity=fields_->activeResourceIdentity();if(identity.empty())identity=neomdl::resourceFileIdentity(fields_->activeFilename());
        if(resources||identity_!=identity||selectedModel_!=model) {
            if(selectedModel_==model&&identity_!=identity)sources_.insert_or_assign(identity,sources_.at(identity_));
            if(!sources_.count(identity)) {neoshared::ResourceDocument source;source.sourcePath=fields_->activeFilename();sources_.emplace(identity,makeContext(std::move(source)));}
            const auto& source=sources_.at(identity);identity_=identity;selectedModel_=model;showTemplateGame(targetGame_,source.gameHint);
            if(!source.gameHint) {editor_->clear();game_->SetLabel("Choose the target game to edit this template.");captureHistory();return;}
            const auto extension=neomdl::resourceKey(neoshared::pathToUtf8(source.source.sourcePath.extension()));
            const auto directory=extension==neomdl::resourceKey(std::string(".")+blueprintType(type_).signature)?source.source.sourcePath.parent_path():std::filesystem::path{};
            auto local=directory.empty()?neomdl::ResourceResolver{}:neomdl::directoryResources(directory);
            auto game=source.game?source.game->resolver():neomdl::ResourceResolver{};
            identity_=identity;selectedModel_=model;
            game_->SetLabel(source.game?(source.game->installation()->id=="kotor"?"Knights of the Old Republic":"The Sith Lords"):"Choose Game resources for a K1 or K2 preview");
            editor_->setResourceContext(source.game,nullptr,directory,source.archive);
            editor_->open(*model->gff().root(),[game=std::move(game),local=std::move(local),archive=source.archive,mod=context_.captureModFolder(),scope=source.source.module](const std::string& name,std::uint16_t type) {
                if(mod&&mod->shadows(name,type,scope))return mod->resolve(name,type,scope,neomdl::resourceLoadJob());
                if(archive)if(auto resource=archive->resources(name,type))return resource;
                if(local)if(auto resource=local(name,type))return resource;
                return game?game(name,type):std::optional<neoshared::ResourceDocument>{};
            },*source.gameHint);
        }else if(sources_.at(identity).gameHint)editor_->refresh(*model->gff().root());else editor_->Disable();
        captureHistory();
    }catch(const std::exception& e){editor_->clear();selectedModel_=nullptr;wxui::showError(this,e);}
    std::uint16_t type_;GameResources games_;
    std::map<std::string,SourceContext> sources_;
    neogff::ui::GFFEditorPanel* fields_{};BlueprintControls* editor_{};
    wxChoice* targetGame_{};
    wxNotebook* tabs_{};wxStaticText* game_{};wxButton* resources_{};wxButton* save_{};int saveId_{};int newId_{wxID_NONE};wxButton* undo_{};wxButton* redo_{};bool restoring_{};
    std::string identity_;const neogff::GffModel* selectedModel_{};
};
}
ObjectEditorPanel* createObjectEditorPanel(wxWindow* parent,neomodules::Context context,std::uint16_t type,GameResources games) {return new ObjectBlueprints(parent,std::move(context),type,std::move(games));}
}
