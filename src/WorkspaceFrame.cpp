#include "WorkspaceFrame.hpp"
#include "NeoViewState.hpp"
#include "NeoGameDirectoryMenu.hpp"
#include <wx/dirdlg.h>
#include <wx/utils.h>
#include <neoshared/PathUtf8.hpp>
#include <wx/dnd.h>
#include <wx/menu.h>
#include <wx/progdlg.h>
#include <wx/stattext.h>
#include <wx/weakref.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <future>
#include <utility>
namespace neotoolkit {
namespace {
template<class Work> auto loadGameResources(wxWindow* parent,Work work) {
    auto cancel=std::make_shared<std::atomic<bool>>(false);
    auto pending=std::async(std::launch::async,[work=std::move(work),cancel] {
        neoshared::bif::JobControl job;job.cancelled=[cancel]{return cancel->load();};
        neomdl::ResourceLoadScope loading(job);
        auto result=work(job);job.check();return result;
    });
    // Fast module mounts need no dialog. Longer reads keep the UI responsive.
    if(pending.wait_for(std::chrono::milliseconds(100))!=std::future_status::ready) {
        wxProgressDialog dialog("Loading game resources","Reading resource indexes...",100,parent,
            wxPD_APP_MODAL|wxPD_CAN_ABORT|wxPD_AUTO_HIDE);
        while(pending.wait_for(std::chrono::milliseconds(15))!=std::future_status::ready)
            if(!dialog.Pulse(cancel->load()?"Cancelling...":"Reading resource indexes..."))cancel->store(true);
    }
    return pending.get();
}
enum { ID_Exit=wxID_HIGHEST+20000, ID_About, ID_Dark, ID_FontLarger, ID_FontSmaller, ID_FontReset, ID_ShowBrowser, ID_Open, ID_OpenLiveModule, ID_SetModFolder, ID_RefreshModFolder, ID_ClearModFolder, ID_ModFolderPath, ID_CloseEditor };
class DropTarget final: public wxFileDropTarget {
public:
    explicit DropTarget(WorkspaceFrame& frame):frame_(frame){}
    bool OnDropFiles(wxCoord,wxCoord,const wxArrayString& files)override {
        for(const auto& name:files)frame_.openPath(neosettings::pathFromWx(name));
        return !files.empty();
    }
private:WorkspaceFrame& frame_;
};
void stripAccelerators(wxMenu& menu) {
    for(auto* item:menu.GetMenuItems()) {
        if(item->IsSeparator())continue;
        item->SetItemLabel(item->GetItemLabel().BeforeFirst('\t'));
        if(item->GetSubMenu())stripAccelerators(*item->GetSubMenu());
    }
}
constexpr const char* kEditorPageTitles[kEditorCount]={
    "2DA tables","Soundsets","Talk tables","GFF resources",
    "Dialogues","Journals","Models","Textures","Archives","Live Module Editor","GUI layouts","Items","Placeables","Creatures","Merchants","Doors","Encounters","Sounds","Triggers","Waypoints"
};
std::string resourceExtension(const neoshared::ResourceDocument& resource) {
    return editorExtensionForPath(neoshared::pathFromUtf8(resource.fileName));
}
std::vector<EditorChoice> editorsForResource(const neoshared::ResourceDocument& resource) {
    const std::string extension = resourceExtension(resource);
    return extension.empty() ? editorsForType(resource.type)
                             : editorsForExtension(extension);
}
void normalizeResourceTypeForEditor(neoshared::ResourceDocument& resource) {
    const std::string extension = resourceExtension(resource);
    if (const auto canonical = neoshared::bif::resourceTypeFromExtension(
            extension, neoshared::bif::GameProfile::KotOR)) {
        resource.type = *canonical;
    }
}
}
std::array<neomodules::Panel*,kEditorCount> WorkspaceFrame::panels() const {return {tables_,soundsets_,talkTables_,structured_,dialogues_,journals_,models_,textures_,archives_,modules_,guis_,items_,placeables_,creatures_,stores_,doors_,encounters_,sounds_,triggers_,waypoints_};}
WorkspaceFrame::WorkspaceFrame():wxFrame(nullptr,wxID_ANY,"NeoToolKit Test - Game Explorer") {
    static_assert(neomodules::kPanelApiVersion >= 4, "Update NeoShared: owned resource resolver snapshots required");
    editors_=new wxNotebook(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxNB_LEFT|wxNB_MULTILINE);
    editors_->SetName("NeoToolKit panels");
    neomodules::Context browserContext;
    browserContext.embedded=true;browserContext.compact=false;
    browserContext.closeRequested=[this]{Close();};
    browserContext.titleChanged=[this](const wxString& title){resourceSession_.reset();installationSessions_.clear();resourceResolvers_.clear();browserTitle_=title;if(activeEditor_==kEditorCount)SetTitle("NeoToolKit Test - "+title);};
    browser_=neobif::ui::createBrowserPanel(editors_,std::move(browserContext));
    editors_->AddPage(browser_,"NeoBIF",true);
    browser_->setArchiveOpenHandler([this](const auto& path,auto inputs){
        ensureEditor(EditorKind::Archives);
        const auto replacement=modFolder_?modFolder_->archive(path):std::nullopt;
        if(replacement)inputs.push_back(*replacement);
        if(archives_->openGameArchive(replacement?*replacement:path,inputs)){
            for(const auto& input:inputs)if(std::find(protectedInputs_.begin(),protectedInputs_.end(),input)==protectedInputs_.end())protectedInputs_.push_back(input);
            selectEditor(static_cast<std::size_t>(EditorKind::Archives));
        }
    });
    static_assert(neobif::ui::kBrowserApiVersion>=7,"Update NeoBIF: background indexing and installation-scoped resource snapshots required");
    browser_->setOpenHandler({[](std::uint16_t type){return !editorsForType(type).empty();},
        [this](neoshared::ResourceDocument resource){openResource(std::move(resource));},
        [](std::uint16_t type){
            std::vector<neobif::ui::OpenTarget> result;
            for(const auto& choice:editorsForType(type))result.push_back({choice.id,choice.label});
            return result;
        },
        [this](neoshared::ResourceDocument resource,const std::string& editor){openResource(std::move(resource),editor);},
        [](const std::string& extension){return !editorsForExtension(extension).empty();},
        [](const std::string& extension){
            std::vector<neobif::ui::OpenTarget> result;
            for(const auto& choice:editorsForExtension(extension))result.push_back({choice.id,choice.label});
            return result;
        }});
    auto* layout=new wxBoxSizer(wxVERTICAL);layout->Add(editors_,1,wxEXPAND);SetSizer(layout);
    buildMenus();
    editors_->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED,[this](wxBookCtrlEvent& event){
        if(event.GetEventObject()==editors_ && event.GetSelection()>=0) {
            const auto index=editorForPage(event.GetSelection());
            if(index<kEditorCount)switchMenus(index);else showBrowser();
        }
        event.Skip();
    });
    Bind(wxEVT_MENU,[this](wxCommandEvent& event){
        if(browser_->ownsCommand(event.GetId()))showBrowser();
        std::vector<neomodules::Panel*> targets{browser_};
        if(activeEditor_<kEditorCount)targets.push_back(panelFor(static_cast<EditorKind>(activeEditor_)));
        if(!neomodules::routeCommand(targets,event))event.Skip();
    });
    Bind(wxEVT_MENU_OPEN,[this](wxMenuEvent& event){
        std::vector<neomodules::Panel*> targets{browser_};
        if(activeEditor_<kEditorCount)targets.push_back(panelFor(static_cast<EditorKind>(activeEditor_)));
        neomodules::routeMenuOpen(targets,event);event.Skip();
    });
    Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent& event){
        if(!browser_->canClose()) {if(event.CanVeto())event.Veto();return;}
        const auto list=panels();
        for(const auto i:{std::size_t(EditorKind::Modules),std::size_t(EditorKind::Stores)})
            if(list[i]&&!list[i]->canClose()) {selectEditor(i);if(event.CanVeto())event.Veto();return;}
        for(std::size_t i=0;i<list.size();++i) {
            if(i==std::size_t(EditorKind::Modules)||i==std::size_t(EditorKind::Stores))continue;
            if(list[i] && !list[i]->canClose()){
                selectEditor(i);
                if(event.CanVeto())event.Veto();
                return; // The loading panel must finish and join before destruction.
            }
        }
        settings_.saveWindowPlacement(*this);event.Skip();
    });
    SetDropTarget(new DropTarget(*this));
    wxui::configureResponsiveWindow(*this,wxSize(1480,900),wxSize(1000,650));
    settings_.restoreWindowPlacement(*this);
    dark_=wxui::readDarkMode("NeoToolKit-Test");fontScale_=settings_.fontScale();applyAppearance();
    setModFolder(settings_.readPath("Paths/ModFolder").value_or(std::filesystem::path{}));
}
WorkspaceFrame::~WorkspaceFrame() {
    // Destroy panels before either attached or inactive menus: game-menu helpers
    // unbind their handlers during the panel's destruction.
    menusReady_=false;
    DestroyChildren();browser_=nullptr;tables_=nullptr;soundsets_=nullptr;talkTables_=nullptr;structured_=nullptr;dialogues_=nullptr;journals_=nullptr;models_=nullptr;textures_=nullptr;archives_=nullptr;modules_=nullptr;
}
void WorkspaceFrame::setModFolder(const std::filesystem::path& path) {
    wxBusyCursor busy;
    auto next=path.empty()?std::shared_ptr<const neoshared::bif::ModFolder>{}:std::make_shared<const neoshared::bif::ModFolder>(path);
    modFolder_=std::move(next);resourceSession_.reset();installationSessions_.clear();resourceResolvers_.clear();settings_.writePath("Paths/ModFolder",modFolder_?modFolder_->root():std::filesystem::path{});
    auto label=modFolder_?neosettings::pathToWx(modFolder_->root()):wxString("None");label.Replace("&","&&");
    GetMenuBar()->FindItem(ID_ModFolderPath)->SetItemLabel(label);
    GetMenuBar()->Enable(ID_RefreshModFolder,bool(modFolder_));GetMenuBar()->Enable(ID_ClearModFolder,bool(modFolder_));
    for(auto* panel:panels())if(panel)panel->resourceContextChanged();
}
neoshared::ResourceResolver WorkspaceFrame::captureResources(const std::string& module) {
    if(const auto found=resourceResolvers_.find(module);found!=resourceResolvers_.end())return found->second;
    // Game dependencies use the same mounts even while the browser's catalogue
    // is loading; a KEY-only resolver would ignore installed overrides.
    if(!resourceSession_) {
        const auto key=browser_->activeKeyPath();
        auto install=key.empty()?std::optional<neoshared::game::GameInstall>{}:neoshared::game::inspectGameInstallation(key.parent_path());
        if(!install||(install->id!="kotor"&&install->id!="kotor2")) {
            auto resolver=neoshared::bif::ModFolder::layer(modFolder_,browser_->captureResourceResolver(),module);
            resourceResolvers_.emplace(module,resolver);return resolver;
        }
        for(const auto& saved:neogames::resolver().settings().readSaved(*neogames::findGame(install->id)))
            if(saved.installPath.lexically_normal()==install->installPath.lexically_normal()) {install=saved;break;}
        resourceSession_=captureInstallation(*install);
    }
    auto native=resourceSession_->resolver();
    if(!module.empty()) {
        const auto scopes=resourceSession_->modules();const auto found=std::find_if(scopes.begin(),scopes.end(),[&](const auto& scope){return scope.name==module;});
        if(found!=scopes.end()) {
            auto scoped=loadGameResources(this,[base=resourceSession_,scope=*found](const auto& job) {
                auto session=std::make_shared<neomdl::GameResourceSession>();std::string error;
                if(!session->openModule(*base,scope,error,job))throw std::runtime_error(error);
                return session;
            });
            native=scoped->resolver();
        }
    }
    neoshared::ResourceResolver resolver=[native=std::move(native)](const std::string& name,std::uint16_t type,const neoshared::bif::JobControl& job) {
        neomdl::ResourceLoadScope work(job);return native(name,type);
    };
    resourceResolvers_.emplace(module,resolver);return resolver;
}
std::shared_ptr<neomdl::GameResourceSession> WorkspaceFrame::captureInstallation(const neoshared::game::GameInstall& installation) {
    for(const auto& session:installationSessions_)
        if(neoshared::sameResourcePath(session->installation()->installPath,installation.installPath))return session;
    auto session=loadGameResources(this,[installation,mod=modFolder_](const auto& job) {
        auto result=std::make_shared<neomdl::GameResourceSession>();std::string error;
        if(!result->open(installation,error,job,mod))throw std::runtime_error(error);
        return result;
    });
    installationSessions_.push_back(session);return session;
}
std::shared_ptr<neomdl::GameResourceSession> WorkspaceFrame::captureGameResources(const std::string& module,const std::filesystem::path& source) {
    std::optional<neoshared::game::GameInstall> installation;
    for(auto directory=source.parent_path();!directory.empty();) {
        installation=neoshared::game::inspectGameInstallation(directory);
        if(installation)break;
        const auto parent=directory.parent_path();if(parent==directory)break;directory=parent;
    }
    std::shared_ptr<neomdl::GameResourceSession> base;
    if(installation&&(installation->id=="kotor"||installation->id=="kotor2")) {
        if(resourceSession_&&neoshared::sameResourcePath(resourceSession_->installation()->installPath,installation->installPath))base=resourceSession_;
        else {
            for(const auto& saved:neogames::resolver().settings().readSaved(*neogames::findGame(installation->id)))
                if(neoshared::sameResourcePath(saved.installPath,installation->installPath)) {installation=saved;break;}
            base=captureInstallation(*installation);
        }
    } else {captureResources();base=resourceSession_;}
    if(!base||module.empty())return base;
    const auto scopes=base->modules();const auto found=std::find_if(scopes.begin(),scopes.end(),[&](const auto& scope){return scope.name==module;});
    if(found==scopes.end())return base; // A working archive may define a new module.
    return loadGameResources(this,[base,scope=*found](const auto& job) {
        auto scoped=std::make_shared<neomdl::GameResourceSession>();std::string error;
        if(!scoped->openModule(*base,scope,error,job))throw std::runtime_error(error);
        return scoped;
    });
}
neoshared::ResourceResolverFactory WorkspaceFrame::captureSourceResources(const neoshared::ResourceDocument& source,const std::shared_ptr<ArchiveContext>& archive) {
    const auto module=source.module.empty()?neoshared::bif::ModFolder::moduleName(source.sourcePath):source.module;
    const auto game=archive?archive->game:captureGameResources(module,source.sourcePath);
    const auto origin=game?game->installation()->installPath/"chitin.key":std::filesystem::path{};
    const auto siblings=archive?archive->resources:neomdl::ResourceResolver{};
    return [this,module,origin,siblings] {
        const auto session=origin.empty()?std::shared_ptr<neomdl::GameResourceSession>{}:captureGameResources(module,origin);
        const auto installed=session?session->resolver():neomdl::ResourceResolver{};
        const auto browser=session?neoshared::ResourceResolver{}:captureResources(module);
        neoshared::ResourceResolver resolver=[siblings,installed,browser](const std::string& name,std::uint16_t type,const neoshared::bif::JobControl& job)->std::optional<neoshared::ResourceDocument> {
            neomdl::ResourceLoadScope loading(job);
            if(siblings)if(auto resource=siblings(name,type))return resource;
            if(installed)return installed(name,type);
            return browser?browser(name,type,job):std::nullopt;
        };
        return neoshared::bif::ModFolder::layer(modFolder_,std::move(resolver),module);
    };
}
std::shared_ptr<ArchiveContext> WorkspaceFrame::captureArchiveContext(const neoshared::ResourceDocument& resource) {
    auto context=std::make_shared<ArchiveContext>();
    const auto* archive=archives_->activeDocumentModel();
    context->identity=archive->identity();context->label=archive->displayName();context->sourcePath=resource.sourcePath;
    auto module=resource.module.empty()?neoshared::bif::ModFolder::moduleName(resource.sourcePath):resource.module;
    if(module.empty()&&(resource.type==2012||resource.type==2023))module=neoshared::pathToUtf8(neoshared::pathFromUtf8(resource.fileName).stem());
    context->game=captureGameResources(module,resource.sourcePath);
    using Key=std::pair<std::string,std::uint16_t>;
    auto members=std::make_shared<std::map<Key,neoshared::ResourceDocument>>();
    for(auto& member:archives_->snapshotMembers()) {
        member.module=module;
        const auto name=neomdl::resourceKey(neoshared::pathToUtf8(neoshared::pathFromUtf8(member.fileName).stem()));
        members->emplace(Key{name,member.type},std::move(member));
    }
    context->members=std::move(members);
    context->resources=[members=context->members](const std::string& name,std::uint16_t type)->std::optional<neoshared::ResourceDocument> {
        const auto found=members->find({neomdl::resourceKey(name),type});
        return found==members->end()?std::nullopt:std::optional<neoshared::ResourceDocument>(found->second);
    };
    wxWeakRef<neoerf::ui::ERFEditorPanel> parent(archives_);const auto identity=context->identity;
    context->update=[parent,identity](const auto& resources) {
        if(!parent)throw std::runtime_error("The parent archive editor is closed. Save your edits to a separate file or folder, then reopen the resource from its archive.");
        parent->updateMembers(identity,resources);
    };
    context->show=[this,parent,identity] {
        if(!parent||!parent->activateResource(identity))throw std::runtime_error("The parent archive is closed. Reopen it to return to its resource list.");
        selectEditor(std::size_t(EditorKind::Archives));
    };
    return context;
}
bool WorkspaceFrame::gamePath(const std::filesystem::path& path) const {
    const auto inside=[&](const std::filesystem::path& root) {
        auto file=neoshared::genericPathToUtf8(std::filesystem::absolute(path).lexically_normal());
        auto folder=neoshared::genericPathToUtf8(std::filesystem::absolute(root).lexically_normal());
        for(auto& c:file)if(c>='A'&&c<='Z')c=char(c+32);
        for(auto& c:folder)if(c>='A'&&c<='Z')c=char(c+32);
        return file.size()>folder.size()&&file.compare(0,folder.size(),folder)==0&&file[folder.size()]=='/';
    };
    if(modFolder_&&inside(modFolder_->root()))return false;
    for(const auto& source:browser_->sourcePaths()) {
        auto extension=neoshared::pathToUtf8(source.extension());for(auto& c:extension)if(c>='A'&&c<='Z')c=char(c+32);
        if(extension==".key"&&inside(source.parent_path()))return true;
    }
    for(const auto id:{neogames::GameId::Kotor1,neogames::GameId::Kotor2})
        for(const auto& install:neogames::resolver().settings().readSaved(*neogames::findGame(id)))if(inside(install.installPath))return true;
    return false;
}
void WorkspaceFrame::buildMenus() {
    auto* bar=new wxMenuBar;
    auto* file=new wxMenu;
    auto* create=new wxMenu;
    const auto addNew=[this,create](const wxString& label,EditorKind kind,const wxString& command) {
        const auto id=wxWindow::NewControlId();create->Append(id,label);
        Bind(wxEVT_MENU,[this,kind,command](wxCommandEvent&){
            try {
                auto* panel=ensureEditor(kind);showEditor(kind);
                auto* bar=GetMenuBar();
                for(std::size_t i=0;i<attachedMenuCount_;++i) {
                    const int id=bar->GetMenu(2+i)->FindItem(command);
                    if(id!=wxNOT_FOUND) {wxCommandEvent event(wxEVT_MENU,id);panel->dispatch(event);return;}
                }
                throw std::runtime_error("The editor's New command is unavailable.");
            } catch(const std::exception& e) {wxui::showError(this,e);}
        },id);
    };
    addNew("2DA table",EditorKind::Tables,"New 2DA");
    addNew("Soundset",EditorKind::Soundsets,"New SSF");
    addNew("Talk table...",EditorKind::TalkTables,"New...");
    addNew("GFF resource...",EditorKind::Gff,"New GFF...");
    addNew("KotOR dialogue",EditorKind::Dialogues,"KotOR DLG");
    addNew("KotOR II dialogue",EditorKind::Dialogues,"KotOR II DLG");
    addNew("Jade Empire dialogue",EditorKind::Dialogues,"Jade Empire DLG");
    addNew("Journal...",EditorKind::Journals,"New Journal...");
    addNew("Archive...",EditorKind::Archives,"New");
    addNew("GUI layout",EditorKind::Gui,"New GUI");
    addNew("Door",EditorKind::Doors,"New UTD");
    addNew("Encounter",EditorKind::Encounters,"New UTE");
    addNew("Sound emitter",EditorKind::Sounds,"New UTS");
    addNew("Trigger",EditorKind::Triggers,"New UTT");
    addNew("Waypoint",EditorKind::Waypoints,"New UTW");
    file->AppendSubMenu(create,"New");
    file->Append(ID_Open,"Open resource...\tCtrl+O");
    file->Append(ID_OpenLiveModule,"Open Live Module...");
    auto* mods=new wxMenu;mods->Append(ID_ModFolderPath,"None")->Enable(false);mods->AppendSeparator();
    mods->Append(ID_SetModFolder,"Set Mod Folder...");mods->Append(ID_RefreshModFolder,"Refresh Mod Folder");mods->Append(ID_ClearModFolder,"Clear Mod Folder");
    file->AppendSubMenu(mods,"Mod folder");
    auto source=browser_->takeMenus();
    auto* explorer=new wxMenu;
    while(source && source->GetMenuCount()) {
        auto label=source->GetMenuLabel(0);auto* menu=source->Remove(0);
        stripAccelerators(*menu); // active editor owns Ctrl+F/Save/etc.
        explorer->AppendSubMenu(menu,label);
    }
    file->AppendSeparator();file->Append(ID_Exit,"Exit\tCtrl+Q");
    bar->Append(file,"&File");bar->Append(explorer,"Game &Explorer");
    auto* workspace=new wxMenu;
    workspace->Append(ID_ShowBrowser,"Show NeoBIF browser");
    workspace->Append(ID_CloseEditor,"Close editor and all its documents...")->Enable(false);
    workspace->AppendSeparator();workspace->AppendCheckItem(ID_Dark,"Dark mode");
    workspace->Append(ID_FontLarger,"Increase font size\tCtrl++");
    workspace->Append(ID_FontSmaller,"Decrease font size\tCtrl+-");
    workspace->Append(ID_FontReset,"Reset font size\tCtrl+0");
    workspace->AppendSeparator();workspace->Append(ID_About,"About NeoToolKit Test");
    bar->Append(workspace,"&Workspace");SetMenuBar(bar);menusReady_=true;
    bar->Enable(ID_ShowBrowser,false);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){Close();},ID_Exit);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){closeEditorPage(editors_->GetSelection());},ID_CloseEditor);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){
        wxDirDialog dialog(this,"Mod resources take priority over installed game resources",modFolder_?neosettings::pathToWx(modFolder_->root()):wxString{},wxDD_DEFAULT_STYLE|wxDD_DIR_MUST_EXIST);
        if(dialog.ShowModal()==wxID_OK)try {setModFolder(neosettings::pathFromWx(dialog.GetPath()));}catch(const std::exception& e){wxui::showError(this,e);}
    },ID_SetModFolder);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){try {setModFolder(modFolder_->root());}catch(const std::exception& e){wxui::showError(this,e);}},ID_RefreshModFolder);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){setModFolder({});},ID_ClearModFolder);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){
        auto path=wxui::chooseOpenFile(this,"Open resource",
            "Resources (archives, KEY, models, tables, textures, soundsets, GFF)|*.erf;*.ERF;*.mod;*.MOD;*.mzd;*.MZD;*.rim;*.RIM;*.sav;*.SAV;*.hak;*.HAK;*.nwm;*.NWM;*.crf;*.CRF;*.rimp;*.RIMP;*.key;*.KEY;*.2da;*.2DA;*.gda;*.GDA;*.mdl;*.MDL;*.mdx;*.MDX;*.mdl.ascii;*.MDL.ASCII;*.tpc;*.TPC;*.txb;*.TXB;*.tga;*.TGA;*.dds;*.DDS;*.png;*.PNG;*.jpg;*.JPG;*.jpeg;*.JPEG;*.jpe;*.JPE;*.bmp;*.BMP;*.txi;*.TXI;*.ssf;*.SSF;*.tlk;*.TLK;*.dlg;*.DLG;*.jrl;*.JRL;*.gui;*.GUI;*.gff;*.GFF;*.utc;*.UTC;*.uti;*.UTI;*.utm;*.UTM;*.utp;*.UTP;*.utd;*.UTD;*.ute;*.UTE;*.uts;*.UTS;*.utt;*.UTT;*.utw;*.UTW;*.are;*.ARE;*.git;*.GIT;*.ifo;*.IFO|All files (*.*)|*.*");
        if(path)openPath(*path);
    },ID_Open);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){
        wxFileDialog dialog(this,"Open live module",{},{},
            "Module archives and resources|*.rim;*.RIM;*.mod;*.MOD;*.mzd;*.MZD;*.git;*.GIT;*.are;*.ARE;*.ifo;*.IFO",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
        if(dialog.ShowModal()==wxID_OK)openPath(neosettings::pathFromWx(dialog.GetPath()),"module");
    },ID_OpenLiveModule);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){wxMessageBox(
        "NeoToolKit Test " NEOTOOLKIT_VERSION "\n\nNeoBIF browser with Neo2DA, NeoSSF, NeoTLK, NeoGFF, NeoDLG, NeoJRL, NeoMDL, NeoTPC, NeoERF and NeoGUI panels.",
        "About NeoToolKit Test",wxOK|wxICON_INFORMATION,this);},ID_About);
    Bind(wxEVT_MENU,[this](wxCommandEvent& event){dark_=event.IsChecked();wxui::writeDarkMode("NeoToolKit-Test",dark_);applyAppearance();},ID_Dark);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){fontScale_=neoview::steppedFontScale(fontScale_,1);settings_.setFontScale(fontScale_);applyAppearance();},ID_FontLarger);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){fontScale_=neoview::steppedFontScale(fontScale_,-1);settings_.setFontScale(fontScale_);applyAppearance();},ID_FontSmaller);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){fontScale_=neoview::kDefaultFontScale;settings_.setFontScale(fontScale_);applyAppearance();},ID_FontReset);
    Bind(wxEVT_MENU,[this](wxCommandEvent&){showBrowser();},ID_ShowBrowser);
}
void WorkspaceFrame::captureEditorMenus(std::size_t index) {
    if(index>=kEditorCount)return;
    menus_[index].clear();hiddenMenus_[index].clear();
    const auto list=panels();
    if(!list[index])return;
    auto module=list[index]->takeMenus();
    while(module && module->GetMenuCount()) {
        auto label=module->GetMenuLabel(0);label.Replace("&","");
        auto* menu=module->Remove(0);
        // The host owns About/help presentation; editor-specific Help menus are
        // intentionally omitted while an editor workspace is active.
        if(label.CmpNoCase("Help")==0) {hiddenMenus_[index].emplace_back(menu);continue;}
        if(label=="File") {
            static const char* titles[]={"Table","Soundset","Talk table","Structured resource","Conversation","Journal","Model","Texture","Archive","Module","GUI layout","Item","Placeable","Creature","Merchant","Door","Encounter","Sound","Trigger","Waypoint"};
            label=titles[index];
        }
        // All editors' own open remains available; host's Ctrl+O handles all types.
        for(auto* item:menu->GetMenuItems()) {
            auto text=item->GetItemLabel();
            if(text.EndsWith("\tCtrl+O") || text.EndsWith("\tCtrl-O"))item->SetItemLabel(text.BeforeFirst('\t')+"\tCtrl+Shift+O");
        }
        menus_[index].push_back({label,std::unique_ptr<wxMenu>(menu)});
    }
}
void WorkspaceFrame::detachActiveMenus() {
    if(activeEditor_>=kEditorCount) {attachedMenuCount_=0;return;}
    auto* bar=GetMenuBar();
    if(bar) {
        for(std::size_t i=0;i<attachedMenuCount_;++i) {
            auto* menu=bar->Remove(2);
            if(i<menus_[activeEditor_].size())menus_[activeEditor_][i].menu.reset(menu);
            else delete menu;
        }
        bar->Refresh();
    }
    activeEditor_=kEditorCount;attachedMenuCount_=0;
}
void WorkspaceFrame::switchMenus(std::size_t index) {
    if(!menusReady_ || index>=menus_.size() || index==activeEditor_)return;
    detachActiveMenus();
    auto* bar=GetMenuBar();
    activeEditor_=index;
    for(std::size_t i=0;i<menus_[index].size();++i)bar->Insert(2+i,menus_[index][i].menu.release(),menus_[index][i].title);
    attachedMenuCount_=menus_[index].size();bar->Refresh();
    bar->Enable(ID_CloseEditor,true);
    bar->Enable(ID_ShowBrowser,true);
    bar->SetLabel(ID_CloseEditor,"Close "+wxString::FromUTF8(kEditorPageTitles[index])+" and all its documents...");
    SetTitle("NeoToolKit Test - "+(editorTitles_[index].empty()?wxString::FromUTF8(kEditorPageTitles[index]):editorTitles_[index]));
}
neomodules::Panel* WorkspaceFrame::ensureEditor(EditorKind kind) {
    if(auto* panel=panelFor(kind))return panel;
    neomodules::Context context;context.embedded=true;context.closeRequested=[this]{Close();};
    context.compact=kind==EditorKind::Models||kind==EditorKind::Modules;
    context.titleChanged=[this,kind](const wxString& title){const auto index=std::size_t(kind);editorTitles_[index]=title;if(activeEditor_==index)SetTitle("NeoToolKit Test - "+title);};
    GameResources games=[this](const std::string& module,const std::filesystem::path& source){return captureGameResources(module,source);};
    context.validateOutputs=[this](const auto& paths,const auto* owner,const auto& inputs){checkOutputs(paths,owner,inputs);};
    context.resolveResource=[this](const std::string& resref,std::uint16_t type){
        return captureResources()(resref,type,{});
    };
    context.captureResourceResolver=[this]{return captureResources();};
    context.captureScopedResourceResolver=[this](const std::string& module){return captureResources(module);};
    context.captureSourceResources=[this](const neoshared::ResourceDocument& source){return captureSourceResources(source);};
    context.captureModFolder=[this]{return modFolder_;};
    neomodules::Panel* panel=nullptr;
    switch(kind) {
    case EditorKind::Tables:tables_=neo2da::ui::createEditorPanel(editors_,context);panel=tables_;break;
    case EditorKind::Soundsets:soundsets_=neossf::ui::createEditorPanel(editors_,context);panel=soundsets_;break;
    case EditorKind::TalkTables:talkTables_=neotlk::ui::createEditorPanel(editors_,context);panel=talkTables_;break;
    case EditorKind::Gff:structured_=neogff::ui::createEditorPanel(editors_,context);panel=structured_;break;
    case EditorKind::Dialogues:dialogues_=neodlg::ui::createEditorPanel(editors_,context);panel=dialogues_;break;
    case EditorKind::Journals:journals_=neojrl::ui::createEditorPanel(editors_,context);panel=journals_;break;
    case EditorKind::Models:models_=neomdl::ui::createModelEditorPanel(editors_,context);panel=models_;break;
    case EditorKind::Modules:modules_=createModuleEditorPanel(editors_,context,games);panel=modules_;break;
    case EditorKind::Gui:guis_=neogui::ui::createEditorPanel(editors_,context);panel=guis_;break;
    case EditorKind::Items:items_=createItemEditorPanel(editors_,context,games);panel=items_;break;
    case EditorKind::Placeables:placeables_=createObjectEditorPanel(editors_,context,2044,games);panel=placeables_;break;
    case EditorKind::Creatures:creatures_=createObjectEditorPanel(editors_,context,2027,games);panel=creatures_;break;
    case EditorKind::Doors:doors_=createObjectEditorPanel(editors_,context,2042,games);panel=doors_;break;
    case EditorKind::Encounters:encounters_=createObjectEditorPanel(editors_,context,2040,games);panel=encounters_;break;
    case EditorKind::Sounds:sounds_=createObjectEditorPanel(editors_,context,2035,games);panel=sounds_;break;
    case EditorKind::Triggers:triggers_=createObjectEditorPanel(editors_,context,2032,games);panel=triggers_;break;
    case EditorKind::Waypoints:waypoints_=createObjectEditorPanel(editors_,context,2058,games);panel=waypoints_;break;
    case EditorKind::Stores:stores_=createStoreEditorPanel(editors_,context,games,[this](auto resource,auto archive){openSnapshot(std::move(resource),{},false,std::move(archive));});panel=stores_;break;
    case EditorKind::Textures:textures_=neotpc::ui::createEditorPanel(editors_,context);panel=textures_;break;
    case EditorKind::Archives:
        archives_=neoerf::ui::createEditorPanel(editors_,context);panel=archives_;
        archives_->setMemberOpenHandler({[](std::uint16_t type){
            std::vector<neoerf::ui::MemberOpenTarget> result;
            for(const auto& choice:editorsForType(type))result.push_back({choice.id,choice.label});
            return result;
        },[this](neoshared::ResourceDocument resource,const std::string& editor){
            std::shared_ptr<ArchiveContext> archive;
            if(editor=="module"||editor=="store"||editor=="item"||editor=="creature"||editor=="placeable"||editor=="door"||editor=="encounter"||editor=="sound"||editor=="trigger"||editor=="waypoint"||editor=="neomdl"||editor=="neogui")archive=captureArchiveContext(resource);
            if(resource.module.empty())resource.module=neoshared::bif::ModFolder::moduleName(resource.sourcePath);
            openSnapshot(std::move(resource),editor,false,std::move(archive));
        }});
        break;
    }
    panel->Hide();panel->setAppearance(dark_,fontScale_);
    if(menusReady_)captureEditorMenus(static_cast<std::size_t>(kind));
    return panel;
}
void WorkspaceFrame::destroyEditor(EditorKind kind) {
    const auto index=static_cast<std::size_t>(kind);
    auto* panel=panelFor(kind);if(!panel)return;
    if(activeEditor_==index)detachActiveMenus();
    // Menu helpers retain references to their menu roots. Keep both visible and
    // suppressed menus alive until the panel's derived destructor has run.
    auto retiredMenus=std::make_shared<std::vector<Menu>>(std::move(menus_[index]));
    auto retiredHiddenMenus=std::make_shared<std::vector<std::unique_ptr<wxMenu>>>(std::move(hiddenMenus_[index]));
    panel->Bind(wxEVT_DESTROY,[panel,retiredMenus,retiredHiddenMenus](wxWindowDestroyEvent& event){
        if(event.GetEventObject()==panel) {retiredMenus->clear();retiredHiddenMenus->clear();}
        event.Skip();
    });
    switch(kind) {
    case EditorKind::Tables:tables_=nullptr;break;
    case EditorKind::Soundsets:soundsets_=nullptr;break;
    case EditorKind::TalkTables:talkTables_=nullptr;break;
    case EditorKind::Gff:structured_=nullptr;break;
    case EditorKind::Dialogues:dialogues_=nullptr;break;
    case EditorKind::Journals:journals_=nullptr;break;
    case EditorKind::Models:models_=nullptr;break;
    case EditorKind::Textures:textures_=nullptr;break;
    case EditorKind::Archives:archives_=nullptr;break;
    case EditorKind::Modules:modules_=nullptr;break;
    case EditorKind::Gui:guis_=nullptr;break;
    case EditorKind::Items:items_=nullptr;break;
    case EditorKind::Placeables:placeables_=nullptr;break;
    case EditorKind::Creatures:creatures_=nullptr;break;
    case EditorKind::Stores:stores_=nullptr;break;
    case EditorKind::Doors:doors_=nullptr;break;
    case EditorKind::Encounters:encounters_=nullptr;break;
    case EditorKind::Sounds:sounds_=nullptr;break;
    case EditorKind::Triggers:triggers_=nullptr;break;
    case EditorKind::Waypoints:waypoints_=nullptr;break;

    }
    panel->Hide();panel->Destroy();
}
neomodules::Panel* WorkspaceFrame::panelFor(EditorKind kind) const {
    return panels().at(static_cast<std::size_t>(kind));
}
int WorkspaceFrame::editorPage(EditorKind kind) const {
    const auto* panel=panelFor(kind);if(!panel)return wxNOT_FOUND;
    for(std::size_t i=0;i<editors_->GetPageCount();++i)
        if(editors_->GetPage(i)==panel)return static_cast<int>(i);
    return wxNOT_FOUND;
}
std::size_t WorkspaceFrame::editorForPage(int page) const {
    if(page<0 || static_cast<std::size_t>(page)>=editors_->GetPageCount())return kEditorCount;
    const auto* selected=editors_->GetPage(static_cast<std::size_t>(page));
    const auto list=panels();
    for(std::size_t i=0;i<list.size();++i)if(list[i]==selected)return i;
    return kEditorCount;
}
void WorkspaceFrame::showEditor(EditorKind kind) {
    const auto index=static_cast<std::size_t>(kind);
    auto* panel=ensureEditor(kind);
    auto page=editorPage(kind);
    if(page==wxNOT_FOUND) {
        panel->Show();
        if(!editors_->AddPage(panel,wxString::FromUTF8(kEditorPageTitles[index]),false)) {panel->Hide();return;}
        page=editorPage(kind);
    }
    if(page!=wxNOT_FOUND)editors_->ChangeSelection(page);
    switchMenus(index);
    Layout();
}
bool WorkspaceFrame::closeEditorPage(int page) {
    const auto index=editorForPage(page);
    if(index>=kEditorCount)return false;
    const auto kind=static_cast<EditorKind>(index);
    auto* panel=panelFor(kind);
    if(!panel || !panel->canClose())return false;
    const bool wasActive=activeEditor_==index;
    if(wasActive)detachActiveMenus();
    if(!editors_->RemovePage(static_cast<std::size_t>(page))) {
        if(wasActive)switchMenus(index);
        return false;
    }
    destroyEditor(kind);
    const auto next=editorForPage(editors_->GetSelection());
    if(next<kEditorCount)switchMenus(next);else showBrowser();
    Layout();return true;
}
void WorkspaceFrame::showBrowser() {
    detachActiveMenus();
    GetMenuBar()->Enable(ID_CloseEditor,false);SetTitle("NeoToolKit Test - "+browserTitle_);
    GetMenuBar()->Enable(ID_ShowBrowser,false);
    editors_->ChangeSelection(0);
    Layout();
}
void WorkspaceFrame::selectEditor(std::size_t index) {
    if(index>=kEditorCount)return;
    showEditor(static_cast<EditorKind>(index));
}
void WorkspaceFrame::applyAppearance() {
    wxui::applyTheme(this,dark_);browser_->setAppearance(dark_,fontScale_);
    for(auto* panel:panels())if(panel)panel->setAppearance(dark_,fontScale_);
    if(auto* bar=GetMenuBar())bar->Check(ID_Dark,dark_);
}
void WorkspaceFrame::checkOutputs(const std::vector<std::filesystem::path>& paths,const neomodules::Panel* owner,
    const std::vector<std::filesystem::path>& localInputs) const {
    auto inputs=localInputs;inputs.insert(inputs.end(),protectedInputs_.begin(),protectedInputs_.end());
    const auto browserInputs=browser_->sourcePaths();
    inputs.insert(inputs.end(),browserInputs.begin(),browserInputs.end());
    for(auto* panel:panels())if(panel && panel!=owner) {
        const auto open=panel->openPaths();
        const auto archivePath=owner==archives_?archives_->activeDocumentModel()->path():std::filesystem::path{};
        for(const auto& input:open)if(!neoshared::sameResourcePath(input,archivePath))inputs.push_back(input);
    }
    neoshared::checkResourceOutputs(paths,inputs,false);
}
bool WorkspaceFrame::openResource(neoshared::ResourceDocument resource,const std::string& editor) {
    const auto module=resource.module.empty()?neoshared::bif::ModFolder::moduleName(resource.sourcePath):resource.module;
    const auto resolver=captureResources(module);
    const auto name=neoshared::pathToUtf8(neoshared::pathFromUtf8(resource.fileName).stem());
    std::optional<neoshared::ResourceDocument> replacement;
    if(resourceSession_)replacement=neoshared::isTextureType(resource.type)?neoshared::resolveTexture(name,
        [&](const std::string& name,std::uint16_t type){return resolver(name,type,{});}):resolver(name,resource.type,{});
    else if(modFolder_)replacement=modFolder_->openResource(name,resource.type,module);
    if(replacement) {replacement->module=module;resource=std::move(*replacement);}
    return openSnapshot(std::move(resource),editor,true);
}
bool WorkspaceFrame::openSnapshot(neoshared::ResourceDocument resource,const std::string& editor,bool protectSession,std::shared_ptr<ArchiveContext> archive) {
    const auto inputs=resource.protectedInputs;
    const auto selected=selectResourceEditor(editorsForResource(resource),editor);
    normalizeResourceTypeForEditor(resource);
    ensureEditor(selected);
    neoshared::ResourceResolverFactory resources;
    if(selected==EditorKind::Gui||selected==EditorKind::Models)
        resources=captureSourceResources(resource,archive);
    bool ok=false;
    switch(selected) {
    case EditorKind::Tables:ok=tables_->openResource(std::move(resource));break;
    case EditorKind::Soundsets:ok=soundsets_->openResource(std::move(resource));break;
    case EditorKind::TalkTables:ok=talkTables_->openResource(std::move(resource));break;
    case EditorKind::Gff:ok=structured_->openResource(std::move(resource));break;
    case EditorKind::Gui:ok=guis_->openResource(std::move(resource),std::move(resources));break;
    case EditorKind::Items:showEditor(selected);ok=items_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Placeables:showEditor(selected);ok=placeables_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Creatures:showEditor(selected);ok=creatures_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Dialogues:ok=dialogues_->openResource(std::move(resource));break;
    case EditorKind::Journals:ok=journals_->openResource(std::move(resource));break;
    case EditorKind::Models:
        showEditor(selected);
        ok=models_->openResource(std::move(resource),std::move(resources));break;
    case EditorKind::Textures:ok=textures_->openResource(std::move(resource));break;
    case EditorKind::Archives:ok=archives_->openResource(std::move(resource));break;
    case EditorKind::Modules:
        showEditor(selected);ok=modules_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Doors:showEditor(selected);ok=doors_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Encounters:showEditor(selected);ok=encounters_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Sounds:showEditor(selected);ok=sounds_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Triggers:showEditor(selected);ok=triggers_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Waypoints:showEditor(selected);ok=waypoints_->openResource(std::move(resource),std::move(archive));break;
    case EditorKind::Stores:showEditor(selected);ok=stores_->openResource(std::move(resource),std::move(archive));break;
    }
    if(ok) {
        if(protectSession) for(const auto& input:inputs) if(std::find(protectedInputs_.begin(),protectedInputs_.end(),input)==protectedInputs_.end())protectedInputs_.push_back(input);
        selectEditor(static_cast<std::size_t>(selected));
    }
    return ok;
}
void WorkspaceFrame::openPath(const std::filesystem::path& input,const std::string& editor) {
    auto path=input;const bool installed=gamePath(path);
    if(installed&&modFolder_)if(auto replacement=modFolder_->archive(path))path=*replacement;
    try {
        auto ext=editorExtensionForPath(path);std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
        std::error_code ec;
        if(ext==".key"||std::filesystem::is_directory(path,ec)) {
            if(!editor.empty())throw std::runtime_error("Choose a resource inside the game browser, not an editor for a KEY/directory.");
            showBrowser();browser_->openPath(path);return;
        }
        if(installed&&modFolder_&&!neoerf::isArchiveExtension(ext))
            if(const auto type=neoshared::bif::resourceTypeFromExtension(ext,neoshared::bif::GameProfile::KotOR))
                if(auto resource=modFolder_->openResource(neoshared::pathToUtf8(path.stem()),*type,std::string{})) {openSnapshot(std::move(*resource),editor,false);return;}
        const auto choices=editorsForExtension(ext);
        if(choices.empty())throw std::runtime_error("Open a game directory, chitin.key, ERF/RIM-family archive, model, table, texture, soundset, talk table, or GFF-backed resource.");
        const auto selected=selectResourceEditor(choices,editor);
        ensureEditor(selected);
        bool ok=false;
        switch(selected) {
        case EditorKind::Tables:ok=tables_->openFile(path);break;
        case EditorKind::Soundsets:ok=soundsets_->openFile(path);break;
        case EditorKind::TalkTables:ok=talkTables_->openFile(path);break;
        case EditorKind::Gff:ok=structured_->openFile(path);break;
        case EditorKind::Gui:ok=guis_->openFile(path);break;
        case EditorKind::Items:showEditor(selected);ok=items_->openFile(path);break;
        case EditorKind::Placeables:showEditor(selected);ok=placeables_->openFile(path);break;
        case EditorKind::Creatures:showEditor(selected);ok=creatures_->openFile(path);break;
        case EditorKind::Doors:showEditor(selected);ok=doors_->openFile(path);break;
        case EditorKind::Encounters:showEditor(selected);ok=encounters_->openFile(path);break;
        case EditorKind::Sounds:showEditor(selected);ok=sounds_->openFile(path);break;
        case EditorKind::Triggers:showEditor(selected);ok=triggers_->openFile(path);break;
        case EditorKind::Waypoints:showEditor(selected);ok=waypoints_->openFile(path);break;
        case EditorKind::Stores:showEditor(selected);ok=stores_->openFile(path);break;
        case EditorKind::Dialogues:ok=dialogues_->openFile(path);break;
        case EditorKind::Journals:ok=journals_->openFile(path);break;
        case EditorKind::Models:
            showEditor(selected);
            ok=models_->openFile(path);break;
        case EditorKind::Textures:ok=textures_->openFile(path);break;
        case EditorKind::Modules:
            showEditor(selected);ok=modules_->openFile(path,installed);break;
        case EditorKind::Archives: {
            auto sources=browser_->sourcePaths();sources.insert(sources.end(),protectedInputs_.begin(),protectedInputs_.end());
            const bool gameSource=std::any_of(sources.begin(),sources.end(),[&](const auto& input){return neoshared::sameResourcePath(path,input);});
            ok=gameSource?archives_->openGameArchive(path,std::move(sources)):archives_->openFile(path);break;
        }
        }
        if(ok)selectEditor(static_cast<std::size_t>(selected));
    }catch(const std::exception& ex){wxui::showError(this,ex);}
}
}
