#include "TemplateEditor.hpp"
#include "NeoLocalizedText.hpp"
#include "TemplateFields.hpp"
#include "PlaceableEditor.hpp"
#include "wx/ModelCanvas.hpp"
#include "wx/SceneAudioDevice.hpp"
#include <core/CreatureAppearance.hpp>
#include <core/ObjectVisualState.hpp>
#include <core/SceneAudioSource.hpp>
#include <neotlk/TlkLookup.hpp>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choicebk.h>
#include <wx/combobox.h>
#include <wx/clrpicker.h>
#include <wx/dcbuffer.h>
#include <wx/grid.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/splitter.h>
#include <wx/statbmp.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/timer.h>
#include <wx/wrapsizer.h>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <future>
#include <random>
#include <set>

namespace neotoolkit {
namespace {
using K=TemplateFieldKind;
using Root=neogff::GffStruct;
using Clock=std::chrono::steady_clock;
const neogff::GffList* list(const Root& root,const char* name) {return dynamic_cast<const neogff::GffList*>(root.GetFieldByLabel(name));}
std::string value(const Root& root,const std::string& name,const std::string& initial={}) {
    const auto* f=root.GetFieldByLabel(name);return f?f->GetString():initial;
}
double number(const Root& root,const std::string& name,double initial=0) {
    const auto* f=root.GetFieldByLabel(name);return f?std::stod(f->GetString()):initial;
}
std::pair<double,double> limits(const TemplateField& f) {
    if(f.kind==K::LocalizedRef)return {-1,4294967294.0};
    if(f.name=="Volume")return {0,127};
    if(f.name=="Appearance")return {0,255};
    if(f.name=="MaxCreatures"||f.name=="RecCreatures")return {0,2147483647.0};
    if(f.type=="BYTE")return {0,255};
    if(f.type=="CHAR")return {-128,127};
    if(f.type=="WORD")return {0,65535};
    if(f.type=="SHORT")return {-32768,32767};
    if(f.type=="DWORD")return {0,4294967295.0};
    if(f.type=="INT")return {-2147483648.0,2147483647.0};
    return {-3.402823466e38,3.402823466e38};
}
std::string validate(const TemplateField& f,const wxString& input) {
    auto s=wxui::toStd(input);
    if(f.kind==K::Choice)s=s.substr(0,s.find(": "));
    if(f.type=="ResRef") {
        if(s.size()>16||s.find_first_of("/\\.")!=std::string::npos)throw std::invalid_argument(f.label+" must be a resource name of at most 16 bytes, without an extension or path.");
    } else if(f.kind==K::Number||f.kind==K::Choice||f.kind==K::LocalizedRef) {
        double n;const auto range=limits(f);
        if(!wxui::toWx(s).ToDouble(&n)||!std::isfinite(n)||n<range.first||n>range.second||(f.type!="FLOAT"&&std::trunc(n)!=n))
            throw std::invalid_argument(f.label+" must be "+(f.type=="FLOAT"?std::string("a number"):std::string("a whole number"))+" from "+std::to_string(range.first)+" to "+std::to_string(range.second)+".");
        if(f.type!="FLOAT")s=std::to_string(static_cast<std::int64_t>(n));
        else {char buffer[64];const auto result=std::to_chars(buffer,buffer+sizeof(buffer),static_cast<float>(n));s.assign(buffer,result.ptr);}
    }
    return s;
}
std::string localized(const Root& root,const char* name,const neotlk::TlkLookup& tlk) {
    const auto* f=dynamic_cast<const neogff::GffLocalizedStringField*>(root.GetFieldByLabel(name));if(!f)return {};
    const unsigned language=tlk.loaded()?tlk.languageId():0;
    // CExoLocString::GetString checks the requested embedded language first.
    for(const auto& s:f->substrings)if(unsigned(s.stringid)==language*2)return neogff::decodeGffText(s.GetString(),int(language));
    if(f->strref!=0xffffffffu) {
        const auto text=tlk.resolveEntry(f->strref);if(!text.text)throw std::runtime_error(std::string(name)+": "+text.problem());return *text.text;
    }
    return {};
}
neomdl::AreaSoundRecord soundRecord(const Root& root) {
    neomdl::AreaSoundRecord s;
    s.tag=value(root,"Tag");s.position={1,0,0}; // Preview world origin is deliberately nonzero for streaming spatialization.
    s.active=number(root,"Active",1)!=0;s.positional=number(root,"Positional",1)!=0;s.looping=number(root,"Looping")!=0;
    s.volume=std::uint8_t(number(root,"Volume",127));s.volumeVariation=std::uint8_t(number(root,"VolumeVrtn"));
    s.times=std::uint8_t(number(root,"Times",3));s.hours=std::uint32_t(number(root,"Hours"));
    s.interval=std::uint32_t(number(root,"Interval"));s.intervalVariation=std::uint32_t(number(root,"IntervalVrtn"));
    s.pitchVariation=float(number(root,"PitchVariation"));s.fixedVariance=float(number(root,"FixedVariance",1));
    s.minimumDistance=float(number(root,"MinDistance",10));s.maximumDistance=float(number(root,"MaxDistance",20));
    s.continuous=number(root,"Continuous")!=0;s.random=number(root,"Random")!=0;s.randomPosition=number(root,"RandomPosition")!=0;
    s.randomRangeX=float(number(root,"RandomRangeX"));s.randomRangeY=float(number(root,"RandomRangeY"));
    if(const auto* sounds=list(root,"Sounds"))for(const auto& item:sounds->allStructs())s.sounds.push_back(neomdl::engineSceneAudioResRef(value(*item,"Sound")));
    return s;
}
struct Loaded {
    neomdl::detail::AreaLoadTables tables;
    std::shared_ptr<neotlk::TlkLookup> tlk;
    std::map<std::uint16_t,std::set<std::string>> resources;
    std::map<std::string,std::string> names;
    std::shared_ptr<neomdl::ModelDocument> model;
    std::array<neomdl::ObjectAnimationCommand,4> doors;
    neomdl::ObjectAnimationCommand initialDoor;
    neomdl::ui::PreparedSceneAudioPlayback audio;
    neomdl::AreaSoundRecord sound;
    std::vector<std::filesystem::path> paths;
    std::vector<std::uint8_t> portrait;
    unsigned portraitWidth{},portraitHeight{};
    std::string status,errors,catalogErrors;
    bool catalog{};int audioMode{};std::uint64_t audioSerial{};
};
}
struct TemplateEditor::Impl {
    TemplateEditor& owner;std::uint16_t type;Edit edit;Mutate mutate;bool instanceOverrides;
    const Root* root{};neomdl::ResourceResolver resolver;neomdl::model::GameVersion game{};
    std::vector<TemplateField> specs;std::vector<wxWindow*> controls;std::vector<bool> dirty;
    std::map<std::size_t,wxButton*> tlkButtons;std::vector<wxStaticText*> labels;std::array<wxCheckBox*,24> hours{};wxStaticText* trapDCs{};
    wxGrid* entries{};wxButton* remove{};wxButton* up{};wxButton* down{};
    wxStaticText* status{};wxStaticText* heading{};wxStaticBitmap* portrait{};
    wxPanel* diagram{};neomdl::ui::ModelCanvas* canvas{};wxChoice* pose{};
    wxSpinCtrlDouble* distance{};wxSpinCtrl* hour{};wxButton* playOne{};wxButton* playList{};
    wxTimer timer;std::future<Loaded> worker;std::shared_ptr<std::atomic<bool>> cancel;
    Loaded loaded;std::vector<std::string> key;bool needCatalog{},requested{},changing{},invalid{};int selected{-1},audioMode{};
    std::unique_ptr<neomdl::ui::SceneAudioDevice> device;
    neomdl::SceneAudioRuntime audio;neomdl::ui::SceneAudioPreparedBuffers buffers;
    std::map<std::uint64_t,neomdl::SceneAudioPlay> voices;
    Clock::time_point started{};bool playing{};std::uint64_t audioSerial{};std::uint32_t crtState{1};std::mt19937 exo{std::random_device{}()};
    Impl(TemplateEditor& o,std::uint16_t t,Edit e,Mutate m,bool instance):owner(o),type(t),edit(std::move(e)),mutate(std::move(m)),instanceOverrides(instance),specs(templateFields(t,instance)),timer(&o) {build();}
    ~Impl() {timer.Stop();if(worker.valid())worker.wait();}
    std::uint32_t randomCrt() {crtState=crtState*214013u+2531011u;return (crtState>>16u)&0x7fffu;}
    void build();void refresh();bool commit(std::size_t);bool apply();void clear();
    void updateEntries();void changeList(int action);void request();void tick();void launch();void accept(Loaded);
    void draw(wxDC&);void setPose();void startAudio(int);void stopAudio();void updateAudio();
    neomdl::SceneAudioBackend backend();neomdl::SceneAudioClock audioClock() const;
    std::string listPath() const {return type==2040?"CreatureList":"Sounds";}
    const neogff::GffList* entriesList() const {return root?list(*root,listPath().c_str()):nullptr;}
};

void TemplateEditor::Impl::build() {
    auto* box=new wxBoxSizer(wxVERTICAL);auto* split=instanceOverrides?nullptr:new wxSplitterWindow(&owner,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
    auto* book=new wxChoicebook(instanceOverrides?static_cast<wxWindow*>(&owner):split,wxID_ANY);std::map<std::string,std::pair<wxScrolledWindow*,wxFlexGridSizer*>> pages;
    for(std::size_t i=0;i<specs.size();++i) {
        const auto& f=specs[i];
        if(!pages.count(f.group)) {auto* page=new wxScrolledWindow(book);page->SetScrollRate(0,owner.FromDIP(12));auto* grid=new wxFlexGridSizer(2,6,6);grid->AddGrowableCol(1);page->SetSizer(grid);book->AddPage(page,wxui::toWx(f.group));pages.emplace(f.group,std::make_pair(page,grid));}
        auto [page,grid]=pages.at(f.group);wxWindow* control;
        auto* label=new wxStaticText(page,wxID_ANY,wxui::toWx(f.label));labels.push_back(label);label->Wrap(owner.FromDIP(155));label->SetToolTip(wxui::toWx(f.tooltip));grid->Add(label,0,wxALL|wxALIGN_CENTER_VERTICAL,5);
        if(f.kind==K::Flag) {auto* c=new wxCheckBox(page,wxID_ANY,"");control=c;c->Bind(wxEVT_CHECKBOX,[this,i](wxCommandEvent&){commit(i);});}
        else if(f.kind==K::Color) {
            auto* c=new wxColourPickerCtrl(page,wxID_ANY);control=c;
            c->Bind(wxEVT_COLOURPICKER_CHANGED,[this,i](wxColourPickerEvent&){commit(i);});
        } else if(f.kind==K::Hours) {
            auto* c=new wxPanel(page);control=c;auto* grid=new wxGridSizer(6,4,owner.FromDIP(4),owner.FromDIP(6));
            for(unsigned h=0;h<hours.size();++h) {
                hours[h]=new wxCheckBox(c,wxID_ANY,wxString::Format("%02u:00",h));grid->Add(hours[h],0,wxALIGN_LEFT);
                hours[h]->SetToolTip(wxString::Format("Allow playback during game hour %02u:00 to %02u:59. Used with Selected hours.",h,h));
                hours[h]->Bind(wxEVT_CHECKBOX,[this,i](wxCommandEvent&){commit(i);});
            }
            c->SetSizer(grid);
        } else if(f.kind==K::Choice||f.resourceType) {
            auto* c=new wxComboBox(page,wxID_ANY,{},wxDefaultPosition,owner.FromDIP(wxSize(240,-1)),0,nullptr,wxTE_PROCESS_ENTER);control=c;
            for(const auto& [id,name]:f.choices)c->Append(wxui::toWx(std::to_string(id)+": "+name));
            c->Bind(wxEVT_COMBOBOX,[this,i](wxCommandEvent&){commit(i);});c->Bind(wxEVT_TEXT,[this,i](wxCommandEvent&){if(!changing)dirty[i]=true;});
            c->Bind(wxEVT_TEXT_ENTER,[this,i](wxCommandEvent&){commit(i);});c->Bind(wxEVT_KILL_FOCUS,[this,i](wxFocusEvent& e){if(dirty[i])commit(i);e.Skip();});
        } else {
            const bool multiline=f.kind==K::LocalizedText&&(f.name=="Description"||f.name=="MapNote");
            auto* c=new wxTextCtrl(page,wxID_ANY,{},wxDefaultPosition,owner.FromDIP(wxSize(f.kind==K::Number||f.kind==K::LocalizedRef?130:240,multiline?85:-1)),multiline?wxTE_MULTILINE:wxTE_PROCESS_ENTER);control=c;
            c->Bind(wxEVT_TEXT,[this,i](wxCommandEvent&){if(!changing)dirty[i]=true;});
            if(!multiline)c->Bind(wxEVT_TEXT_ENTER,[this,i](wxCommandEvent&){commit(i);});
            c->Bind(wxEVT_KILL_FOCUS,[this,i](wxFocusEvent& e){if(dirty[i])commit(i);e.Skip();});
        }
        control->SetToolTip(wxui::toWx(f.tooltip));controls.push_back(control);dirty.push_back(false);
        if(f.kind==K::LocalizedText) {
            auto* row=new wxBoxSizer(wxHORIZONTAL);row->Add(control,1,wxEXPAND);
            auto* localized=new wxButton(page,wxID_ANY,"Edit text...");tlkButtons.emplace(i,localized);row->Add(localized,0,wxLEFT,4);
            localized->SetToolTip("Edit all translations, the TLK reference and text tokens.");
            localized->Bind(wxEVT_BUTTON,[this,name=f.name](wxCommandEvent&){try {
                if(!apply())return;
                const auto* source=root->GetFieldByLabel(name);
                const auto current=source?dynamic_cast<const neogff::GffLocalizedStringField&>(*source):neogff::GffLocalizedStringField(name,0xffffffffu);
                neoloc::Context context{game==neomdl::model::GameVersion::Kotor1?neoloc::Game::Kotor1:neoloc::Game::Kotor2,loaded.tlk.get(),owner.session_?owner.session_->installation()->tlkPath:std::filesystem::path{},resolver};
                if(auto value=neoloc::edit(&owner,wxui::toWx(name),current,std::move(context))) {
                    mutate([&](auto& model){neoloc::assign(model,name,*value);},"Edit localized "+name);refresh();
                }
            }catch(const std::exception& e){wxui::showError(&owner,e);}});
            grid->Add(row,0,wxALL|wxEXPAND,5);
        } else if(f.resourceType==2029||f.resourceType==2010||f.resourceType==2009) {
            auto* row=new wxBoxSizer(wxHORIZONTAL);row->Add(control,1,wxEXPAND);auto* open=new wxButton(page,wxID_ANY,"Open...");owner.addReferenceButton(open);open->Bind(wxEVT_UPDATE_UI,[control](wxUpdateUIEvent& event){event.Enable(control->IsEnabled());});row->Add(open,0,wxLEFT,4);grid->Add(row,0,wxALL|wxEXPAND,5);
            open->Bind(wxEVT_BUTTON,[this,i](wxCommandEvent&){try {if(apply())owner.openReference(value(*root,specs[i].name),specs[i].resourceType==2029?2029:2009);}catch(const std::exception& e){wxui::showError(&owner,e);}});
        } else grid->Add(control,0,wxALL|((f.kind==K::Number||f.kind==K::LocalizedRef||f.kind==K::Flag||f.kind==K::Color||f.kind==K::Hours)?int(wxALIGN_LEFT):int(wxEXPAND)),5);
    }
    if(type==2032&&!instanceOverrides) {
        auto [page,grid]=pages.at("Traps");auto* label=new wxStaticText(page,wxID_ANY,"Trap DCs (base)");
        trapDCs=new wxStaticText(page,wxID_ANY,"");grid->Add(label,0,wxALL,5);grid->Add(trapDCs,0,wxALL,5);
        const char* tip="Detection and disarm difficulties are read from traps.2da, not from the UTT. K2 also adjusts them for game difficulty.";
        label->SetToolTip(tip);trapDCs->SetToolTip(tip);
    }
    if(type==2040||type==2035) {
        auto* page=new wxPanel(book);auto* rows=new wxBoxSizer(wxVERTICAL);entries=new wxGrid(page,wxID_ANY);entries->CreateGrid(0,type==2040?5:1);entries->SetRowLabelSize(owner.FromDIP(35));
        const char* captions[]={"Creature resref","Name","Challenge rating","Single spawn","Guaranteed (K2)"};
        for(int i=0;i<entries->GetNumberCols();++i) {entries->SetColLabelValue(i,type==2040?captions[i]:"Sound resref");entries->SetColSize(i,owner.FromDIP(i<2?170:120));}
        rows->Add(entries,1,wxEXPAND|wxALL,5);auto* tools=new wxWrapSizer;
        const auto button=[&](const char* title,int action,const char* tip) {auto* b=new wxButton(page,wxID_ANY,title);tools->Add(b,0,wxALL,4);b->SetToolTip(tip);b->Bind(wxEVT_BUTTON,[this,action](wxCommandEvent&){try{if(apply())changeList(action);}catch(const std::exception& e){wxui::showError(&owner,e);}});return b;};
        button(type==2040?"Add creature":"Add sound",0,type==2040?"Add a UTC to the encounter pool and choose its encounter challenge rating and spawn options.":"Add a WAV resource to the end of the first-pass sound list.");
        remove=button("Remove",1,"Remove the selected list entry. The referenced resource file is unchanged.");
        if(type==2035) {up=button("Move up",-1,"Move this sound earlier in first-pass playback order.");down=button("Move down",2,"Move this sound later in first-pass playback order.");}
        rows->Add(tools,0,wxEXPAND);page->SetSizer(rows);book->InsertPage(1,page,type==2040?"Creatures":"Sound list");
        const auto listTip=[this](wxMouseEvent& e) {
            int x,y;entries->CalcUnscrolledPosition(e.GetX(),e.GetY(),&x,&y);const int col=entries->XToCol(x);
            const bool k2=game==neomdl::model::GameVersion::Kotor2;
            const char* tips[]={"UTC resource to spawn, without .utc.","Name resolved from the UTC and dialog.tlk. Edit the UTC to change it.",
                k2?"Orders entries from higher to lower CR before single-spawn and guaranteed-count selection. Does not change the UTC's stats.":"Encounter spawn cost and pool ordering. Zero-CR repeatable entries are skipped during initial selection. Does not change the UTC's stats.",
                k2?"Treat this entry as a single-spawn choice, considered before guaranteed and random repeatable entries.":"Treat this entry as a single-spawn choice rather than a repeatable entry in the challenge-budget pool.",
                "K2 count requested before random repeatable entries fill the remaining slots. Single-spawn entries go first; the chosen total limits the result. Ignored for single-spawn entries."};
            static_cast<wxWindow*>(e.GetEventObject())->SetToolTip(type==2035?"WAV resource without .wav. The first pass follows stored order; repeated passes can shuffle.":col>=0&&col<5?tips[col]:"");e.Skip();
        };
        entries->GetGridWindow()->Bind(wxEVT_MOTION,listTip);entries->GetGridColLabelWindow()->Bind(wxEVT_MOTION,listTip);
        entries->Bind(wxEVT_GRID_SELECT_CELL,[this](wxGridEvent& e){selected=e.GetRow();if(!changing) {remove->Enable(true);if(up)up->Enable(selected>0);if(down)down->Enable(selected+1<entries->GetNumberRows());request();}e.Skip();});
        entries->Bind(wxEVT_GRID_CELL_CHANGING,[this](wxGridEvent& e){try {
            TemplateField f;f.label=type==2040?"Creature field":"Sound";f.type=e.GetCol()==0?"ResRef":e.GetCol()==2?"FLOAT":e.GetCol()==3?"BYTE":"INT";f.kind=e.GetCol()==0?K::Text:K::Number;
            validate(f,e.GetString().empty()&&e.GetCol()==3?wxString("0"):e.GetString());invalid=false;e.Skip();
        }catch(const std::exception& ex){invalid=true;e.Veto();wxui::showError(&owner,ex);}});
        entries->Bind(wxEVT_GRID_CELL_CHANGED,[this](wxGridEvent& e){try {
            const char* names[]={"ResRef","","CR","SingleSpawn","GuaranteedCount"};const char* types[]={"ResRef","","FLOAT","BYTE","INT"};
            auto v=wxui::toStd(entries->GetCellValue(e.GetRow(),e.GetCol()));if(e.GetCol()==3&&v.empty())v="0";
            TemplateField f;f.label="List entry";f.type=type==2040?types[e.GetCol()]:"ResRef";f.kind=e.GetCol()==0?K::Text:K::Number;v=validate(f,wxui::toWx(v));
            stopAudio();changing=true;edit(listPath()+"\\"+std::to_string(e.GetRow())+"\\"+(type==2040?names[e.GetCol()]:"Sound"),type==2040?types[e.GetCol()]:"ResRef",v,"list entry");changing=false;invalid=false;refresh();
        }catch(const std::exception& ex){changing=false;invalid=true;wxui::showError(&owner,ex);}e.Skip();});
    }
    book->Bind(wxEVT_CHOICEBOOK_PAGE_CHANGING,[this,book](wxBookCtrlEvent& e){if(e.GetEventObject()==book&&!apply())e.Veto();else e.Skip();});
    for(const auto& [name,p]:pages)p.first->FitInside();
    if(instanceOverrides) {
        box->Add(book,1,wxEXPAND);status=new wxStaticText(&owner,wxID_ANY,"");box->Add(status,0,wxALL|wxEXPAND,6);owner.SetSizer(box);
        owner.Bind(wxEVT_TIMER,[this](wxTimerEvent&){tick();},timer.GetId());return;
    }
    auto* view=new wxPanel(split);auto* preview=new wxBoxSizer(wxVERTICAL);
    heading=new wxStaticText(view,wxID_ANY,"");preview->Add(heading,0,wxALL|wxEXPAND,6);
    if(type==2042||type==2040) {
        portrait=new wxStaticBitmap(view,wxID_ANY,wxNullBitmap);preview->Add(portrait,0,wxALL,4);portrait->Hide();portrait->SetToolTip("Portrait resolved from the selected creature UTC and game resources.");
        canvas=new neomdl::ui::ModelCanvas(view);preview->Add(canvas,1,wxEXPAND);
        auto* tools=new wxWrapSizer;auto* frame=new wxButton(view,wxID_ANY,"Frame model");tools->Add(frame,0,wxALL,4);frame->SetToolTip("Fit the preview camera around the selected model.");frame->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){canvas->frameModel();});
        pose=new wxChoice(view,wxID_ANY);pose->SetToolTip(type==2042?"Template state follows the loader, including static busted animation. Other choices preview a state without changing the template.":"Preview an animation from the selected creature model. This does not change the encounter or UTC.");tools->Add(pose,0,wxALL,4);
        pose->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){try{setPose();}catch(const std::exception& e){wxui::showError(&owner,e);}});preview->Add(tools,0,wxEXPAND);
    } else {
        diagram=new wxPanel(view);diagram->SetToolTip(type==2058?"Preview the resolved map-note text and initial visibility. The module supplies the actual map and marker position.":type==2032?"Display the stored trigger geometry. Edit the placed footprint in the module view.":"Sound source, distance limits and preview listener position in game units.");diagram->SetBackgroundStyle(wxBG_STYLE_PAINT);diagram->SetMinSize(owner.FromDIP(wxSize(280,200)));
        diagram->Bind(wxEVT_PAINT,[this](wxPaintEvent&){wxAutoBufferedPaintDC dc(diagram);draw(dc);});
        diagram->Bind(wxEVT_SIZE,[this](wxSizeEvent& e){diagram->Refresh();e.Skip();});preview->Add(diagram,1,wxEXPAND);
    }
    if(type==2035) {
        auto* tools=new wxWrapSizer;playOne=new wxButton(view,wxID_ANY,"Play selected");playList=new wxButton(view,wxID_ANY,"Play configuration");auto* stop=new wxButton(view,wxID_ANY,"Stop");
        playOne->SetToolTip("Preview the selected sound once, bypassing the emitter's initial active state, schedule and interval.");
        playList->SetToolTip("Preview the emitter's active state, sequence, looping, schedule and playback settings.");
        stop->SetToolTip("Stop playback and prevent a pending sound preview from starting.");
        for(auto* b:{playOne,playList,stop})tools->Add(b,0,wxALL,4);
        preview->Add(tools,0,wxEXPAND);
        playOne->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){startAudio(1);});playList->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){startAudio(2);});stop->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){stopAudio();});
        auto* knobs=new wxWrapSizer;knobs->Add(new wxStaticText(view,wxID_ANY,"Listener distance"),0,wxALL|wxALIGN_CENTER_VERTICAL,4);
        distance=new wxSpinCtrlDouble(view,wxID_ANY,{},wxDefaultPosition,owner.FromDIP(wxSize(110,-1)),wxSP_ARROW_KEYS,0,100000,0,1);knobs->Add(distance,0,wxALL,4);
        distance->SetToolTip("Preview listener distance in game units. This does not change the UTS.");
        distance->Bind(wxEVT_SPINCTRLDOUBLE,[this](wxSpinDoubleEvent&){diagram->Refresh();});
        knobs->Add(new wxStaticText(view,wxID_ANY,"Preview hour"),0,wxALL|wxALIGN_CENTER_VERTICAL,4);hour=new wxSpinCtrl(view,wxID_ANY,{},wxDefaultPosition,owner.FromDIP(wxSize(80,-1)),wxSP_ARROW_KEYS,0,23,12);hour->SetToolTip("Game hour used for the preview schedule. This does not change the module clock or UTS hour mask.");knobs->Add(hour,0,wxALL,4);preview->Add(knobs,0,wxEXPAND);
    }
    view->SetSizer(preview);split->SetMinimumPaneSize(owner.FromDIP(280));split->SplitVertically(book,view,owner.FromDIP(520));split->SetSashGravity(0);box->Add(split,1,wxEXPAND);
    status=new wxStaticText(&owner,wxID_ANY,"");box->Add(status,0,wxALL|wxEXPAND,6);owner.SetSizer(box);
    owner.Bind(wxEVT_TIMER,[this](wxTimerEvent&){tick();},timer.GetId());
    owner.Bind(wxEVT_SHOW,[this](wxShowEvent& e){if(!e.IsShown())stopAudio();e.Skip();});
}

void TemplateEditor::Impl::refresh() {
    if(changing||!root)return;
    changing=true;const bool k2=game==neomdl::model::GameVersion::Kotor2;
    for(std::size_t i=0;i<specs.size();++i) {
        auto& f=specs[i];auto* c=controls[i];if(dirty[i])continue;
        if(type==2042&&f.label=="Plot / invulnerable")f.name=root->GetFieldByLabel("Invulnerable")?"Invulnerable":"Plot";
        bool enabled=!f.k2||k2;
        const auto& tip=k2&&!f.k2Tooltip.empty()?f.k2Tooltip:f.tooltip;c->SetToolTip(wxui::toWx(tip));labels[i]->SetToolTip(wxui::toWx(tip));
        if(type==2040&&f.name=="DifficultyIndex")labels[i]->SetLabel(k2?"Script difficulty":"Difficulty");
        if(type==2042&&f.name=="GenericType")enabled=(unsigned(number(*root,"Appearance"))&255u)==0||number(*root,"Static")!=0;
        if(type==2042&&f.name=="OpenLockDC")enabled=!k2||number(*root,"OpenLockDiff",1)==4;
        if(type==2042&&f.name=="OpenLockDiffMod")enabled=k2&&number(*root,"OpenLockDiff",1)!=4;
        if((type==2042||type==2044)&&f.name=="TweakColor")enabled=k2&&number(*root,"UseTweakColor")!=0;
        if(type==2042&&f.name=="Portrait")enabled=number(*root,"PortraitId",65535)>=65534;
        if(type==2042&&f.group=="Traps"&&f.name!="TrapFlag")enabled=number(*root,"TrapFlag")!=0;
        if(type==2032&&!instanceOverrides) {
            const int trigger=int(number(*root,"Type"));
            if(f.group=="Traps"||f.name=="Faction"||f.name=="OnDisarm"||f.name=="OnTrapTriggered")enabled=trigger==2;
            if(f.group=="Transition"&&f.name!="LinkedTo"&&f.name!="LinkedToFlags")enabled=trigger==1;
            if(f.name=="Cursor")enabled=trigger==0;
        }
        if(type==2035) {
            const bool looping=number(*root,"Looping")!=0;
            if(f.name=="Continuous"||f.name=="Random"||f.name=="VolumeVrtn"||f.name=="PitchVariation"||f.name=="FixedVariance"||f.name=="Interval"||f.name=="IntervalVrtn"||f.name=="RandomPosition")enabled=!looping;
            if(f.name=="MinDistance"||f.name=="MaxDistance")enabled=number(*root,"Positional",1)!=0;
            if(f.name=="IntervalVrtn")enabled=!looping&&number(*root,"Interval")!=0;
        }
        if(type==2058&&(f.name=="MapNote"||f.name=="MapNoteEnabled"))enabled=number(*root,"HasMapNote")!=0;
        if(type==2035&&f.name=="Hours")enabled=number(*root,"Times",3)==0;
        c->Enable(enabled);if(const auto button=tlkButtons.find(i);button!=tlkButtons.end())button->second->Enable(enabled);std::string v=value(*root,f.name,f.initial);
        if(f.type=="CHAR")if(const auto* stored=dynamic_cast<const neogff::GffCharField*>(root->GetFieldByLabel(f.name)))v=std::to_string(static_cast<std::int8_t>(stored->value));
        if(f.kind==K::Flag) {
            const bool forced=type==2042&&f.label=="Plot / invulnerable"&&number(*root,"Static")!=0;
            static_cast<wxCheckBox*>(c)->SetValue(forced||std::stoll(v)!=0);if(forced)c->Disable();
        }
        else if(f.kind==K::Color) {
            const auto color=std::stoull(v);static_cast<wxColourPickerCtrl*>(c)->SetColour(wxColour(color&255u,(color>>8u)&255u,(color>>16u)&255u));
        } else if(f.kind==K::Hours) {
            const auto mask=std::stoull(v);for(unsigned h=0;h<hours.size();++h)hours[h]->SetValue((mask&(1u<<h))!=0);
        } else {
            if(f.kind==K::LocalizedText||f.kind==K::LocalizedRef) {
                const auto* text=dynamic_cast<const neogff::GffLocalizedStringField*>(root->GetFieldByLabel(f.name));
                if(f.kind==K::LocalizedRef)v=text&&text->strref!=0xffffffffu?std::to_string(text->strref):"-1";
                else {v.clear();if(text)for(const auto& s:text->substrings)if(s.stringid==0) {v=neogff::decodeGffText(s.GetString(),0);break;}}
            }
            if(auto* combo=dynamic_cast<wxComboBox*>(c)) {
                if(f.kind==K::Choice)for(const auto& item:combo->GetStrings())if(wxui::toStd(item).substr(0,wxui::toStd(item).find(": "))==v) {v=wxui::toStd(item);break;}
                combo->ChangeValue(wxui::toWx(v));
            } else static_cast<wxTextCtrl*>(c)->ChangeValue(wxui::toWx(v));
        }
    }
    if(trapDCs) {
        const auto table=loaded.tables.files.find("traps");int detect,disarm;const int row=int(number(*root,"TrapType",255));
        if(number(*root,"Type")!=2)trapDCs->SetLabel("Not a mine trigger");
        else if(table!=loaded.tables.files.end()&&neomdl::engine2da::getInt(table->second,row,"DetectDCMod",detect)&&neomdl::engine2da::getInt(table->second,row,"DisarmDCMod",disarm))
            trapDCs->SetLabel(wxString::Format("Detection: %d   Disarm: %d",detect,disarm));
        else trapDCs->SetLabel("Unavailable: select a valid traps.2da row");
    }
    updateEntries();changing=false;
    if(type==2042&&canvas&&loaded.model) {
        neomdl::OwnerVisualEffects effects;effects.perObjectIlluminationEnabled=k2&&number(*root,"UseTweakColor")!=0;
        const auto color=std::uint32_t(number(*root,"TweakColor"));effects.perObjectIllumination={{float(color&255u)/255,float((color>>8u)&255u)/255,float((color>>16u)&255u)/255}};
        std::string error;if(!canvas->setOwnerVisualEffects(0,effects,error))status->SetLabel(wxui::toWx(error));
    }
    if(type==2058&&loaded.tlk)try {
        heading->SetLabel(wxui::toWx(localized(*root,"LocalizedName",*loaded.tlk)));status->SetLabel(wxui::toWx(loaded.catalogErrors+loaded.errors));
    }catch(const std::exception& e){status->SetLabel(wxui::toWx(e.what()));}
    if(diagram)diagram->Refresh();
    request();owner.Layout();
}

bool TemplateEditor::Impl::commit(std::size_t i) {
    if(changing||!root)return true;
    try {
        auto& f=specs[i];std::string v,path=f.name;
        if(f.kind==K::Flag)v=static_cast<wxCheckBox*>(controls[i])->GetValue()?"1":"0";
        else if(f.kind==K::Color) {
            const auto color=static_cast<wxColourPickerCtrl*>(controls[i])->GetColour();
            const auto packed=std::uint32_t(color.Red())|(std::uint32_t(color.Green())<<8u)|(std::uint32_t(color.Blue())<<16u);
            v=std::to_string((std::uint32_t(number(*root,f.name))&0xff000000u)|packed);
        } else if(f.kind==K::Hours) {
            auto mask=std::uint32_t(number(*root,f.name))&0xff000000u;
            for(unsigned h=0;h<hours.size();++h)if(hours[h]->GetValue())mask|=1u<<h;
            v=std::to_string(mask);
        } else v=validate(f,dynamic_cast<wxComboBox*>(controls[i])?static_cast<wxComboBox*>(controls[i])->GetValue():static_cast<wxTextCtrl*>(controls[i])->GetValue());
        if(f.kind==K::LocalizedText)path+="(lang0)";
        else if(f.kind==K::LocalizedRef)path+="(strref)";
        if(type==2040&&(f.name=="MaxCreatures"||f.name=="RecCreatures")) {
            const auto maximum=f.name=="MaxCreatures"?std::stod(v):number(*root,"MaxCreatures",8);
            const auto recommended=f.name=="RecCreatures"?std::stod(v):number(*root,"RecCreatures",2);
            if(maximum<recommended)throw std::invalid_argument("Maximum creatures must be at least Recommended creatures.");
        }
        stopAudio();changing=true;
        if(type==2058&&f.name=="HasMapNote"&&v=="1"&&!root->GetFieldByLabel("MapNote")) {
            mutate([&](neogff::GffModel& model){model.addField({},"MapNote","CExoLocString","-1");editBlueprintField(model,path,f.type,v);},"Enable waypoint map note");
        } else edit(path,f.type,v,f.label);
        changing=false;dirty[i]=false;refresh();return true;
    }catch(const std::exception& e){changing=false;dirty[i]=true;wxui::showError(&owner,e);return false;}
}
bool TemplateEditor::Impl::apply() {
    invalid=false;
    if(entries&&entries->IsCellEditControlEnabled()) {entries->SaveEditControlValue();if(!invalid)entries->DisableCellEditControl();}
    if(invalid)return false;
    for(std::size_t i=0;i<dirty.size();++i)if(dirty[i]&&!commit(i))return false;
    return true;
}
void TemplateEditor::Impl::updateEntries() {
    if(!entries)return;
    wxGridUpdateLocker lock(entries);const auto* items=entriesList();const int count=items?int(items->count()):0;
    if(entries->GetNumberRows()>count)entries->DeleteRows(count,entries->GetNumberRows()-count);
    if(entries->GetNumberRows()<count)entries->AppendRows(count-entries->GetNumberRows());
    for(int i=0;i<count;++i) {
        const auto& item=*items->GetStruct(std::size_t(i));const auto ref=value(item,type==2040?"ResRef":"Sound");
        entries->SetCellValue(i,0,wxui::toWx(ref));wxArrayString choices;
        const auto resources=loaded.resources.find(type==2040?2027:4);
        if(resources!=loaded.resources.end())for(const auto& name:resources->second)choices.Add(wxui::toWx(name));
        entries->SetCellEditor(i,0,new wxGridCellChoiceEditor(choices,true));
        if(type==2040) {
            const auto title=loaded.names.find(neomdl::resourceKey(ref));entries->SetCellValue(i,1,wxui::toWx(title==loaded.names.end()?"Loading...":title->second));entries->SetReadOnly(i,1);
            entries->SetCellValue(i,2,wxui::toWx(value(item,"CR","0")));entries->SetCellValue(i,3,number(item,"SingleSpawn")?"1":"");
            entries->SetCellRenderer(i,3,new wxGridCellBoolRenderer);entries->SetCellEditor(i,3,new wxGridCellBoolEditor);
            entries->SetCellValue(i,4,wxui::toWx(value(item,"GuaranteedCount","0")));entries->SetReadOnly(i,4,game!=neomdl::model::GameVersion::Kotor2||number(item,"SingleSpawn")!=0);
        }
    }
    selected=count?std::clamp(selected,0,count-1):-1;
    if(selected>=0&&entries->GetGridCursorRow()!=selected)entries->SetGridCursor(selected,0);
    remove->Enable(selected>=0);if(up)up->Enable(selected>0);if(down)down->Enable(selected>=0&&selected+1<count);
    if(playOne) {playOne->Enable(selected>=0);playList->Enable(count>0);}
}
void TemplateEditor::Impl::changeList(int action) {
    const auto path=listPath();std::string ref;float challengeRating=0;
    if(action==0) {
        wxDialog dialog(&owner,wxID_ANY,type==2040?"Add creature":"Add sound");auto* box=new wxBoxSizer(wxVERTICAL);
        auto* choice=new wxComboBox(&dialog,wxID_ANY,{},wxDefaultPosition,owner.FromDIP(wxSize(360,-1)));
        if(const auto it=loaded.resources.find(type==2040?2027:4);it!=loaded.resources.end())for(const auto& name:it->second)choice->Append(wxui::toWx(name));
        box->Add(new wxStaticText(&dialog,wxID_ANY,"Choose or enter a resource name without its extension:"),0,wxALL,8);box->Add(choice,0,wxALL|wxEXPAND,8);
        wxTextCtrl* cr=nullptr;
        if(type==2040) {
            box->Add(new wxStaticText(&dialog,wxID_ANY,"Encounter challenge rating"),0,wxLEFT|wxRIGHT,8);
            cr=new wxTextCtrl(&dialog,wxID_ANY);cr->SetToolTip(game==neomdl::model::GameVersion::Kotor2?
                "Choose the encounter CR explicitly. It orders single-spawn and guaranteed entries from higher to lower CR without changing the UTC.":
                "Choose the encounter CR explicitly. It controls spawn cost without changing the UTC. Zero-CR repeatable entries are skipped during initial selection.");box->Add(cr,0,wxALL,8);
        }
        box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALL|wxALIGN_RIGHT,8);dialog.SetSizerAndFit(box);
        dialog.Bind(wxEVT_BUTTON,[&](wxCommandEvent&) {try {
            TemplateField f;f.type="ResRef";f.label="Resource";ref=validate(f,choice->GetValue());if(ref.empty())throw std::invalid_argument("Choose a resource to add.");
            if(cr) {f.type="FLOAT";f.kind=K::Number;f.label="Encounter challenge rating";challengeRating=std::stof(validate(f,cr->GetValue()));}
            dialog.EndModal(wxID_OK);
        }catch(const std::exception& e){wxui::showError(&dialog,e);}},wxID_OK);
        if(dialog.ShowModal()!=wxID_OK)return;
    }
    stopAudio();changing=true;
    try {mutate([&](neogff::GffModel& model) {
        if(!model.gff().root()->GetFieldByLabel(path))model.addField({},path,"List");
        auto& items=static_cast<neogff::GffList&>(*model.gff().root()->GetFieldByLabel(path));
        if(action==0) {
            auto item=std::make_unique<Root>();item->typeid_=0;
            item->AddField(std::make_unique<neogff::GffResRefField>(type==2040?"ResRef":"Sound",ref));
            if(type==2040) {item->AddField(std::make_unique<neogff::GffFloatField>("CR",challengeRating));item->AddField(std::make_unique<neogff::GffByteField>("SingleSpawn",0));if(game==neomdl::model::GameVersion::Kotor2)item->AddField(std::make_unique<neogff::GffIntField>("GuaranteedCount",0));}
            items.AddStruct(std::move(item));selected=int(items.count())-1;
        } else if(action==1)items.DeleteStruct(unsigned(selected));
        else {const int target=selected+(action==-1?-1:1);std::swap(items.allStructs().at(std::size_t(selected)),items.allStructs().at(std::size_t(target)));selected=target;}
        model.gff().dirty(true);
    },action==0?"Add template list entry":action==1?"Remove template list entry":"Reorder sounds");}
    catch(...) {changing=false;throw;}
    changing=false;refresh();
}
void TemplateEditor::Impl::request() {
    if(!root||changing)return;
    std::vector<std::string> next;
    if(type==2042)for(const auto* name:{"Appearance","GenericType","Static","OpenState"})next.push_back(value(*root,name,"0"));
    if(type==2040) {next.push_back(std::to_string(selected));if(const auto* items=entriesList())for(const auto& item:items->allStructs())next.push_back(value(*item,"ResRef"));}
    if(type==2058) {next.push_back("waypoint");}
    if(key!=next||needCatalog) {
        if(requested&&key==next)return;
        key=std::move(next);requested=true;if(cancel)cancel->store(true);if(canvas)canvas->setLoading(true);
        status->SetLabel("Loading game resources...");timer.Start(50);
    }
}
void TemplateEditor::Impl::clear() {
    if(cancel)cancel->store(true);
    changing=false;requested=false;needCatalog=false;stopAudio();root=nullptr;key.clear();
    if(canvas) {canvas->setDocument(nullptr);canvas->setLoading(false);}loaded={};std::fill(dirty.begin(),dirty.end(),false);invalid=false;selected=-1;
    if(entries) {entries->DisableCellEditControl();if(entries->GetNumberRows())entries->DeleteRows(0,entries->GetNumberRows());}
    if(portrait) {portrait->SetBitmap(wxNullBitmap);portrait->Hide();}if(pose)pose->Clear();owner.Disable();
}

void TemplateEditor::Impl::launch() {
    requested=false;cancel=std::make_shared<std::atomic<bool>>(false);const auto mode=audioMode;audioMode=0;
    auto snapshot=root->Clone();const auto talk=owner.session_?owner.session_->installation()->tlkPath:std::filesystem::path{};
    worker=std::async(std::launch::async,[snapshot=std::move(snapshot),type=type,selected=selected,resolver=resolver,game=game,
        specs=specs,instance=instanceOverrides,init=needCatalog,tables=loaded.tables,tlk=loaded.tlk,session=owner.session_,catalog=owner.catalog_,archive=owner.archive_,directory=owner.directory_,talk,mode,serial=audioSerial,cancel=cancel]() mutable {
        neoshared::bif::JobControl job;job.cancelled=[cancel]{return cancel->load();};neomdl::ResourceLoadScope scope(job);
        const auto& root=static_cast<const Root&>(*snapshot);Loaded out;out.catalog=init;out.audioMode=mode;out.audioSerial=serial;out.tables=std::move(tables);out.tables.resolver=resolver;out.tlk=std::move(tlk);
        const auto report=[&](const std::exception& e){out.errors+=std::string(e.what())+"\n";};
        if(init) {
            out.tlk=std::make_shared<neotlk::TlkLookup>();
            if(!talk.empty())try {out.tlk->load(talk);out.paths.push_back(talk);}catch(const std::exception& e){report(e);}
            std::set<std::string> wantedTables;
            std::set<std::uint16_t> wantedTypes;
            for(const auto& f:specs) {if(!f.table.empty())wantedTables.insert(f.table);if(f.resourceType)wantedTypes.insert(f.resourceType);}
            if(type==2040)wantedTypes.insert(2027);
            if(type==2035)wantedTypes.insert(4);
            for(const auto& name:wantedTables)try {out.tables.table(name);}catch(const neoshared::bif::JobCancelled&){throw;}catch(const std::exception& e){report(e);}
            const auto add=[&](std::string name,std::uint16_t kind){if(wantedTypes.count(kind))out.resources[kind].insert(neomdl::resourceKey(name));};
            if(session)for(const auto& entry:session->resources(std::vector<std::uint16_t>(wantedTypes.begin(),wantedTypes.end())))add(entry.resref,entry.type);
            if(catalog)for(const auto& entry:catalog->resources())add(entry.resref,entry.type);
            if(archive)for(const auto& [id,entry]:*archive->members)add(id.first,id.second);
            if(!directory.empty())for(const auto& entry:std::filesystem::directory_iterator(directory)) {
                job.check();const auto kind=neoshared::bif::resourceTypeFromExtension(neoshared::pathToUtf8(entry.path().extension()),neoshared::bif::GameProfile::KotOR);
                if(kind)add(neoshared::pathToUtf8(entry.path().stem()),*kind);
            }
        }
        if(init) {out.catalogErrors=out.errors;out.errors.clear();}
        if(type==2042&&!instance)try {
            const auto appearance=unsigned(number(root,"Appearance"))&255u;
            const auto name=neomdl::resourceKey(out.tables.cell(appearance?"doortypes":"genericdoors",appearance?appearance&255u:unsigned(number(root,"GenericType")),appearance?"model":"modelname",true));
            if(appearance) {int visible=1;neomdl::engine2da::getInt(out.tables.table("doortypes"),int(appearance&255u),"visiblemodel",visible);if(!visible) {out.status="This door appearance has no visible model.";return out;}}
            auto resource=resolver(name,2002);if(!resource)throw std::runtime_error("Missing door model: "+name+".mdl");
            out.model=std::make_shared<neomdl::ModelDocument>();out.model->openResource(std::move(*resource),resolver,job,game);
            out.status=name;
            const bool isStatic=number(root,"Static")!=0;
            const auto staticAnimation=isStatic?out.tables.stringValue("genericdoors",unsigned(number(root,"GenericType")),"StaticAnim"):std::string{};
            out.initialDoor=neomdl::doorTemplateAnimation(std::uint8_t(number(root,"OpenState")),true,isStatic,staticAnimation);
            std::string initialError;if(!neomdl::resolveObjectAnimation(out.initialDoor,resolver,*out.model,initialError))out.errors+="Template state: "+initialError+"\n";
            for(unsigned i=0;i<4;++i) {out.doors[i]=neomdl::doorOpenStateAnimation(std::uint8_t(i),1);std::string error;if(!neomdl::resolveObjectAnimation(out.doors[i],resolver,*out.model,error))out.errors+="Door state "+std::to_string(i)+": "+error+"\n";}
        }catch(const neoshared::bif::JobCancelled&){throw;}catch(const std::exception& e){report(e);}
        if(type==2040) {
            const auto* items=list(root,"CreatureList");
            if(items)for(std::size_t i=0;i<items->count();++i) {
                const auto ref=neomdl::resourceKey(value(*items->GetStruct(i),"ResRef"));
                try {
                    job.check();auto resource=resolver(ref,2027);if(!resource)throw std::runtime_error("Missing creature: "+ref+".utc");
                    neogff::GffFile file;file.LoadBytes(resource->bytes);const auto& creature=*file.root();
                    try {out.names[ref]=localized(creature,"FirstName",*out.tlk);const auto last=localized(creature,"LastName",*out.tlk);if(!last.empty())out.names[ref]+=" "+last;}
                    catch(const std::exception& e){out.names[ref]="Name unavailable";report(e);}
                    if(int(i)==selected) {
                        std::vector<std::string> messages;const auto state=neomdl::readCreatureAppearance(creature,false,resolver,messages,job,game);
                        const auto appearance=neomdl::resolveCreatureAppearance(state,resolver,nullptr,job);
                        out.model=neomdl::assembleCreatureAppearance(appearance,resolver,":encounter-preview",job);out.status=ref+": "+out.names[ref];
                        for(const auto& s:messages)out.errors+=s+"\n";
                        for(const auto& s:appearance.diagnostics)out.errors+=s+"\n";
                        try {
                            const auto id=unsigned(number(creature,"PortraitId",65535));std::string portrait=id>=65534?value(creature,"Portrait"):"po_"+out.tables.cell("portraits",id,"baseresref",true);
                            if(!portrait.empty()) {
                                auto assets=neomdl::ModelDocument::emptySceneDocument("portrait","Portrait",game);std::string error;
                                if(!assets->loadRuntimeTexture(portrait,resolver,error))throw std::runtime_error(error);
                                const auto& pixels=assets->texture(portrait)->layers.front();out.portrait=pixels.rgba;out.portraitWidth=pixels.width;out.portraitHeight=pixels.height;
                                const auto paths=assets->openPaths();out.paths.insert(out.paths.end(),paths.begin(),paths.end());
                            }
                        }catch(const neoshared::bif::JobCancelled&){throw;}catch(const std::exception& e){report(e);}
                    }
                }catch(const neoshared::bif::JobCancelled&){throw;}catch(const std::exception& e){out.names[ref]="Unavailable";report(e);}
            }
            if(!items||!items->count())out.status="Add creatures to preview this encounter.";
        }
        if(type==2035&&mode) {
            out.sound=soundRecord(root);
            if(mode==1) {out.sound.sounds={out.sound.sounds.at(std::size_t(selected))};out.sound.active=true;out.sound.continuous=false;out.sound.interval=0;out.sound.intervalVariation=0;out.sound.times=3;}
            if(out.sound.sounds.empty())throw std::runtime_error("The sound list is empty.");
            out.audio.priorities=neomdl::loadSceneAudioPriorities(resolver);
            for(const auto& name:out.sound.sounds) {
                job.check();const auto key=neomdl::ui::SceneAudioResourceKey{name,4,out.sound.looping};if(out.audio.sounds.count(key))continue;
                auto resource=resolver(name,4);if(!resource)throw std::runtime_error("Missing sound: "+name+".wav");
                const auto span=neomdl::engineSceneAudioSourceSpan(resource->bytes,out.sound.looping,game);
                if(!span)throw std::runtime_error("Unsupported game sound encoding: "+resource->sourceDescription);
                out.audio.sounds.emplace(key,neoshared::audio::decodeBytes(std::vector<std::uint8_t>(resource->bytes.begin()+span->offset,resource->bytes.begin()+span->offset+span->size),[&]{job.check();}));
                out.paths.insert(out.paths.end(),resource->protectedInputs.begin(),resource->protectedInputs.end());
            }
        }
        job.check();return out;
    });
}

void TemplateEditor::Impl::accept(Loaded next) {
    if(!next.catalog) {next.resources=std::move(loaded.resources);next.catalogErrors=std::move(loaded.catalogErrors);}
    next.paths.insert(next.paths.end(),loaded.paths.begin(),loaded.paths.end());
    if(canvas)canvas->setDocument(nullptr);
    loaded=std::move(next);needCatalog=false;
    changing=true;
    for(std::size_t i=0;loaded.catalog&&i<specs.size();++i) {
        const auto& f=specs[i];auto* combo=dynamic_cast<wxComboBox*>(controls[i]);if(!combo)continue;
        const auto current=combo->GetValue();combo->Clear();
        for(const auto& [id,name]:f.choices)combo->Append(wxui::toWx(std::to_string(id)+": "+name));
        if(!f.table.empty())if(const auto it=loaded.tables.files.find(f.table);it!=loaded.tables.files.end()) {
            const auto range=limits(f);
            for(std::size_t row=0;row<it->second.rowCount()&&double(row)<=range.second;++row) {
                std::string label;neomdl::engine2da::getString(it->second,int(row),"label",label);
                if(f.table=="genericdoors"||f.table=="doortypes") {std::string model;neomdl::engine2da::getString(it->second,int(row),f.table=="doortypes"?"model":"modelname",model);label+=" "+model;}
                combo->Append(wxui::toWx(std::to_string(row)+": "+label));
            }
        }
        if(f.resourceType)if(const auto it=loaded.resources.find(f.resourceType);it!=loaded.resources.end())for(const auto& ref:it->second)combo->Append(wxui::toWx(ref));
        combo->ChangeValue(current);
    }
    changing=false;
    if(canvas) {
        canvas->setDocument(loaded.model.get());canvas->setLoading(false);pose->Clear();
        if(loaded.model) {
            if(type==2042) {for(const auto* label:{"Template state","Closed","Open, side 1","Open, side 2","Destroyed"})pose->Append(label);pose->SetSelection(0);}
            else {pose->Append("Bind pose");for(std::size_t i=0;i<loaded.model->animations().size();++i)pose->Append(wxui::toWx(loaded.model->animation(i).name));pose->SetSelection(0);}
            try {setPose();}catch(const std::exception& e){loaded.errors+=std::string(e.what())+"\n";}
        }
        portrait->SetBitmap(wxNullBitmap);portrait->Show(!loaded.portrait.empty());
        if(!loaded.portrait.empty()) {
            wxImage image(int(loaded.portraitWidth),int(loaded.portraitHeight));image.InitAlpha();
            for(std::size_t i=0;i<loaded.portrait.size()/4;++i) {for(unsigned c=0;c<3;++c)image.GetData()[3*i+c]=loaded.portrait[4*i+c];image.GetAlpha()[i]=loaded.portrait[4*i+3];}
            portrait->SetBitmap(wxBitmap(image.Scale(owner.FromDIP(64),owner.FromDIP(64),wxIMAGE_QUALITY_HIGH)));
        }
    }
    if(heading)heading->SetLabel(wxui::toWx(loaded.status));
    status->SetLabel(wxui::toWx(loaded.catalogErrors+loaded.errors));status->Wrap(owner.FromDIP(900));
    if(loaded.audioMode&&loaded.audioSerial==audioSerial) {
        buffers=neomdl::ui::prepareSceneAudioBuffers(loaded.audio,{},{});
        if(!device)device=std::make_unique<neomdl::ui::SceneAudioDevice>();
        started=Clock::now();audio.load({loaded.sound},audioClock(),{[this]{return randomCrt();},[this]{return exo();}},game);playing=true;
        heading->SetLabel(loaded.audioMode==1?"Selected sound":"Configured sound playback");
    }
    refresh();
}
void TemplateEditor::Impl::tick() {
    if(worker.valid()&&worker.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {auto next=worker.get();if(!cancel->load()&&root)accept(std::move(next));}
        catch(const neoshared::bif::JobCancelled&) {}
        catch(const std::exception& e) {if(!cancel->load()) {if(canvas) {canvas->setLoading(false);canvas->setDocument(nullptr);}stopAudio();status->SetLabel(wxui::toWx(e.what()));status->Wrap(owner.FromDIP(900));owner.Layout();}}
    }
    if(requested&&!worker.valid()&&root)launch();
    if(playing)try {if(owner.IsShownOnScreen())updateAudio();else stopAudio();}catch(const std::exception& e){stopAudio();status->SetLabel(wxui::toWx(e.what()));}
    if(!requested&&!worker.valid()&&!playing)timer.Stop();
}
void TemplateEditor::Impl::setPose() {
    if(!loaded.model||pose->GetSelection()==wxNOT_FOUND)return;
    if(type==2042) {
        const auto& command=pose->GetSelection()==0?loaded.initialDoor:loaded.doors.at(std::size_t(pose->GetSelection()-1));canvas->clearAnimationRuns();
        if(command.playEmpty)return;
        const auto clip=loaded.model->findAnimation(command.animationName);
        if(!clip)throw std::runtime_error("Door animation is unavailable for "+wxui::toStd(pose->GetStringSelection())+".");
        const auto& animations=loaded.model->animations();const auto found=std::find_if(animations.begin(),animations.end(),[&](const auto& a){return a.modelIndex==clip->modelIndex&&a.animationIndex==clip->animationIndex;});
        canvas->playAnimationRun(std::size_t(found-animations.begin()),command.playbackRate,command.runFlags);
    } else canvas->setAnimation(pose->GetSelection()?std::optional<std::size_t>(std::size_t(pose->GetSelection()-1)):std::nullopt,0,true,true);
}
void TemplateEditor::Impl::draw(wxDC& dc) {
    dc.SetBackground(wxBrush(diagram->GetBackgroundColour()));dc.Clear();dc.SetTextForeground(diagram->GetForegroundColour());
    if(!root)return;
    const auto size=diagram->GetClientSize();const wxPoint center(size.x/2,size.y/2);
    if(type==2058) {
        const bool has=number(*root,"HasMapNote")!=0,visible=number(*root,"MapNoteEnabled")!=0;
        dc.SetPen(wxPen(wxColour(30,150,220),2));dc.SetBrush(wxBrush(wxColour(30,150,220)));dc.DrawCircle(center.x,40,7);
        const double x=number(*root,"XOrientation"),y=number(*root,"YOrientation",1),length=std::hypot(x,y);
        if(length>0)dc.DrawLine(center.x,40,center.x+int(x/length*25),40-int(y/length*25));
        std::string note=has?(visible?"Visible map note":"Map note starts hidden"):"No map note";
        if(has&&loaded.tlk)try {note+="\n\n"+localized(*root,"MapNote",*loaded.tlk);}catch(const std::exception& e){note+="\n"+std::string(e.what());}
        dc.DrawLabel(wxui::toWx(note),wxRect(12,80,std::max(1,size.x-24),std::max(1,size.y-90)),wxALIGN_CENTER_HORIZONTAL);
    } else if(type==2035) {
        const double maximum=number(*root,"MaxDistance",20),minimum=number(*root,"MinDistance",10);
        const int radius=std::max(1,std::min(size.x,size.y)/2-45);dc.SetBrush(*wxTRANSPARENT_BRUSH);dc.SetPen(wxPen(wxColour(30,150,220),2));dc.DrawCircle(center,radius);
        if(maximum>0&&minimum>=0)dc.DrawCircle(center,std::max(1,int(std::min(minimum/maximum,1.0)*radius)));
        dc.SetBrush(wxBrush(wxColour(30,150,220)));dc.DrawCircle(center,5);
        if(maximum>0) {dc.SetBrush(wxBrush(wxColour(220,130,35)));dc.DrawCircle(center.x+int(std::min(distance->GetValue()/maximum,1.1)*radius),center.y,6);}
        dc.DrawText("Blue: source and distance limits",8,8);dc.DrawText("Orange: preview listener",8,28);
    } else {
        const auto* geometry=list(*root,"Geometry");std::vector<wxPoint> points;
        if(geometry&&geometry->count()) {
            double minX=0,maxX=0,minY=0,maxY=0;
            for(const auto& point:geometry->allStructs()) {const auto x=number(*point,"PointX"),y=number(*point,"PointY");minX=std::min(minX,x);maxX=std::max(maxX,x);minY=std::min(minY,y);maxY=std::max(maxY,y);}
            const double scale=std::min((size.x-40)/std::max(1.0,maxX-minX),(size.y-80)/std::max(1.0,maxY-minY));
            for(const auto& point:geometry->allStructs())points.push_back({20+int((number(*point,"PointX")-minX)*scale),size.y-30-int((number(*point,"PointY")-minY)*scale)});
        }
        dc.SetPen(wxPen(wxColour(30,150,220),2));dc.SetBrush(wxBrush(wxColour(25,65,95)));
        if(points.size()>=3)dc.DrawPolygon(int(points.size()),points.data());
        dc.DrawLabel(points.empty()?"Footprint is supplied by the placed instance.\nDraw or edit it in the module view.":"Template footprint\nPlaced instances can override this geometry.",wxRect(10,8,std::max(1,size.x-20),70),wxALIGN_CENTER_HORIZONTAL);
    }
}
neomdl::SceneAudioClock TemplateEditor::Impl::audioClock() const {
    const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count();const auto h=std::uint32_t(hour->GetValue());
    return {std::uint32_t(elapsed/7200000),std::uint32_t(elapsed%7200000),7200000,h,std::uint8_t(h>=6&&h<18?1:2)};
}
neomdl::SceneAudioBackend TemplateEditor::Impl::backend() {
    return {[this](const neomdl::SceneAudioPlay& p) {
        const auto& pcm=buffers.at(neomdl::ui::sceneAudioBufferKey(p));
        if(p.priorityGroup>=loaded.audio.priorities.size())throw std::runtime_error("PriorityGroups.2da is missing sound group "+std::to_string(p.priorityGroup)+".");
        const auto& priority=loaded.audio.priorities[p.priorityGroup];neomdl::ui::SceneAudioSourceParameters options;
        options.gain=neomdl::engineSceneAudioGain(p,priority);options.pitch=neomdl::engineSceneAudioPitch(p,priority,pcm.sampleRate,[this]{return randomCrt();});options.looping=loaded.audioMode==1?false:p.looping;
        options.positional=p.positional&&!p.streaming;options.minimumDistance=p.minimumDistance;options.maximumDistance=p.maximumDistance;
        const auto position=neomdl::engineAudioProviderPosition(p.position);options.position={position.x,position.y,position.z};device->play(p.source,pcm,options);voices[p.source]=p;
        return pcm.durationMilliseconds;
    },[this](std::uint64_t id){if(device)device->erase(id);voices.erase(id);},[this](std::uint64_t id){return device&&device->playing(id);}};
}
void TemplateEditor::Impl::startAudio(int mode) {
    if(!apply())return;
    stopAudio();audioMode=mode;requested=true;if(cancel)cancel->store(true);status->SetLabel("Preparing sound preview...");timer.Start(50);
}
void TemplateEditor::Impl::stopAudio() {
    ++audioSerial;audioMode=0;if(playing)audio.clear(backend());playing=false;voices.clear();buffers.clear();
}
void TemplateEditor::Impl::updateAudio() {
    neomdl::SceneAudioListener listener;listener.position={1+float(distance->GetValue()),0,0};listener.forward={-1,0,0};listener.up={0,0,1};
    const auto p=neomdl::engineAudioProviderListener(listener);device->setListener({p.position.x,p.position.y,p.position.z},{p.forward.x,p.forward.y,p.forward.z},{p.up.x,p.up.y,p.up.z});
    audio.update(audioClock(),backend());
    if(loaded.audioMode==1&&!voices.empty()&&!device->playing(1)) {stopAudio();heading->SetLabel("Sound finished");return;}
    for(const auto& [id,request]:voices)if(request.streaming) {
        const auto gain=neomdl::engineSceneAudioGain(request,loaded.audio.priorities.at(request.priorityGroup));
        if(const auto mix=neomdl::engineStreamingAudioMix(request,listener,gain,0,game)) {device->setGain(id,mix->gain);if(mix->writePan)device->setPan(id,(mix->pan-.5f)*2);}
    }
}

TemplateEditor::TemplateEditor(wxWindow* parent,std::uint16_t type,Edit edit,Mutate mutate,bool instanceOverrides):BlueprintControls(parent,wxID_ANY),impl_(std::make_unique<Impl>(*this,type,std::move(edit),std::move(mutate),instanceOverrides)) {}
TemplateEditor::~TemplateEditor() {impl_->clear();impl_->timer.Stop();DestroyChildren();impl_.reset();}
std::uint16_t TemplateEditor::type() const noexcept {return impl_->type;}
void TemplateEditor::open(const Root& root,neomdl::ResourceResolver resolver,neomdl::model::GameVersion game) {
    impl_->clear();Enable();impl_->root=&root;impl_->resolver=std::move(resolver);impl_->game=game;impl_->needCatalog=true;impl_->refresh();
}
void TemplateEditor::refresh(const Root& root) {impl_->root=&root;impl_->refresh();}
void TemplateEditor::refresh(const Root& root,const neomdl::ResourceResolver& resolver) {impl_->resolver=resolver;refresh(root);}
bool TemplateEditor::applyPending() {return impl_->apply();}
void TemplateEditor::clear() {impl_->clear();}
std::vector<std::filesystem::path> TemplateEditor::openPaths() const {
    auto paths=impl_->loaded.paths;if(impl_->loaded.model) {const auto model=impl_->loaded.model->openPaths();paths.insert(paths.end(),model.begin(),model.end());}return paths;
}
BlueprintControls* createBlueprintControls(wxWindow* parent,std::uint16_t type,BlueprintControls::Edit edit,BlueprintControls::Mutate mutate) {
    if(type==2027||type==2044)return new ObjectEditor(parent,type,std::move(edit),std::move(mutate));
    return new TemplateEditor(parent,type,std::move(edit),std::move(mutate));
}
}
