#include <gff/GffText.hpp>
#include "PlaceableEditor.hpp"
#include "CreatureLists.hpp"
#include "ItemListView.hpp"
#include "ItemData.hpp"
#include "ObjectPalette.hpp"
#include "CreatureTooltips.hpp"
#include "PlaceableTooltips.hpp"
#include "wx/ModelCanvas.hpp"
#include <core/ObjectVisualState.hpp>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/clrpicker.h>
#include <wx/choicebk.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/splitter.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/wupdlock.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>

namespace neotoolkit {
namespace {
template<class T> const T* field(const neogff::GffStruct& root,const std::string& name) {
    return dynamic_cast<const T*>(root.GetFieldByLabel(name));
}
template<class T> auto number(const neogff::GffStruct& root,const std::string& name,decltype(T{}.value) initial=0) {
    const auto* value=field<T>(root,name);return value?value->value:initial;
}
}

ObjectEditor::ObjectEditor(wxWindow* parent,std::uint16_t type,Edit edit,Mutate mutate):BlueprintControls(parent,wxID_ANY),edit_(std::move(edit)),mutate_(mutate),type_(type),previewTimer_(this) {
    Bind(wxEVT_TIMER,[this](wxTimerEvent&){tickCreaturePreview();},previewTimer_.GetId());
    auto* box=new wxBoxSizer(wxVERTICAL);auto* split=new wxSplitterWindow(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
    auto* tabs=tabs_=new wxChoicebook(split,wxID_ANY);wxScrolledWindow* pages[6];wxFlexGridSizer* layouts[6];
    const char* placeableNames[]={"General","Locks / traps","Durability","Scripts"};
    const char* creatureNames[]={"General","Appearance","Stats","Behavior","Scripts","Advanced"};
    const int pageCount=type_==2027?6:4;
    for(int i=0;i<pageCount;++i) {
        pages[i]=new wxScrolledWindow(tabs);pages[i]->SetScrollRate(0,FromDIP(12));
        layouts[i]=new wxFlexGridSizer(2,6,6);layouts[i]->AddGrowableCol(1);pages[i]->SetSizer(layouts[i]);
        tabs->AddPage(pages[i],type_==2027?creatureNames[i]:placeableNames[i]);
    }
    const auto add=[&](int page,const char* name,const char* type,const char* label,Kind kind=Kind::Text,double minimum=0,double maximum=255,double initial=0,bool k2=false) {
        const auto index=rows_.size();auto* pane=pages[page];auto* layout=layouts[page];wxWindow* control;
        std::string tooltip;
        tooltip=(type_==2027?creatureFieldTooltip:placeableFieldTooltip)(std::string(name).substr(0,16)+(kind==Kind::LocalizedRef?"(strref)":""));
        if(kind==Kind::Number||kind==Kind::LocalizedRef)tooltip+=(tooltip.empty()?"":"\n")+std::string("Accepted range: ")+wxui::toStd(wxString::Format("%g to %g",minimum,maximum));
        if(kind==Kind::Flag) {
            layout->AddSpacer(1);auto* flag=new wxCheckBox(pane,wxID_ANY,wxui::toWx(label));control=flag;flag->Bind(wxEVT_CHECKBOX,[this,index](wxCommandEvent&){commit(index);});
        } else {
            auto* title=new wxStaticText(pane,wxID_ANY,wxui::toWx(label));title->Wrap(FromDIP(140));title->SetToolTip(wxui::toWx(tooltip));layout->Add(title,0,wxLEFT|wxRIGHT|wxTOP,6);
            if(kind==Kind::Choice) {
                auto* choice=new wxChoice(pane,wxID_ANY);control=choice;choice->Bind(wxEVT_CHOICE,[this,index](wxCommandEvent&){commit(index);});
            } else if(kind==Kind::Number||kind==Kind::LocalizedRef) {
                auto* value=new wxSpinCtrlDouble(pane,wxID_ANY,{},wxDefaultPosition,FromDIP(wxSize(145,-1)),wxSP_ARROW_KEYS|wxTE_PROCESS_ENTER,minimum,maximum,initial,std::string(type)=="FLOAT"?.1:1);value->SetDigits(std::string(type)=="FLOAT"?6:0);value->SetMinSize(FromDIP(wxSize(160,-1)));control=value;
                value->Bind(wxEVT_SPINCTRLDOUBLE,[this,index](wxSpinDoubleEvent&){commit(index);});
                value->Bind(wxEVT_TEXT_ENTER,[this,index](wxCommandEvent&){commit(index);});
                value->Bind(wxEVT_TEXT,[this,index](wxCommandEvent&){rows_[index].edited=true;});
                value->Bind(wxEVT_KILL_FOCUS,[this,index](wxFocusEvent& event){if(rows_[index].edited)commit(index);event.Skip();});
            } else if(kind==Kind::Color) {
                auto* color=new wxColourPickerCtrl(pane,wxID_ANY,*wxWHITE);control=color;color->Bind(wxEVT_COLOURPICKER_CHANGED,[this,index](wxColourPickerEvent&){commit(index);});
            } else {
                const bool multiline=kind==Kind::LocalizedText&&std::string(name)=="Description";
                auto* text=new wxTextCtrl(pane,wxID_ANY,{},wxDefaultPosition,multiline?FromDIP(wxSize(-1,90)):wxDefaultSize,multiline?wxTE_MULTILINE:wxTE_PROCESS_ENTER);control=text;
                if(std::string(type)=="ResRef")text->SetMaxLength(16);
                if(!multiline)text->Bind(wxEVT_TEXT_ENTER,[this,index](wxCommandEvent&){commit(index);});
                text->Bind(wxEVT_KILL_FOCUS,[this,index,text](wxFocusEvent& event){if(text->IsModified())commit(index);event.Skip();});
            }
        }
        control->Bind(wxEVT_MOUSEWHEEL,[pane](wxMouseEvent& event){
            pane->Scroll(-1,pane->GetScrollPos(wxVERTICAL)-event.GetWheelRotation()/event.GetWheelDelta()*event.GetLinesPerAction());
        });
        control->SetToolTip(wxui::toWx(tooltip));
        rows_.push_back({std::string(name).substr(0,16),type,label,kind,control,initial,k2,{},false,std::move(tooltip)});
        if(kind==Kind::LocalizedText) {
            auto* row=new wxBoxSizer(wxHORIZONTAL);row->Add(control,1,wxEXPAND);
            auto* tlk=new wxButton(pane,wxID_ANY,"Use TLK");row->Add(tlk,0,wxLEFT,4);
            tlk->SetToolTip("Remove the embedded English entry so the TLK reference supplies English text. Other translations are preserved.");
            tlk->Bind(wxEVT_BUTTON,[this,name=std::string(name)](wxCommandEvent&){try {if(applyPending()) {mutate_([&](auto& model){useBlueprintTlk(model,name);},"Use TLK for "+name);refresh(*root_);}}catch(const std::exception& e){wxui::showError(this,e);}});
            layout->Add(row,0,wxALL|wxEXPAND,6);
        } else if(std::string(type)=="ResRef"&&(std::string(name)=="Conversation"||std::string(name).rfind("On",0)==0||std::string(name).rfind("Script",0)==0)) {
            auto* row=new wxBoxSizer(wxHORIZONTAL);row->Add(control,1,wxEXPAND);auto* open=new wxButton(pane,wxID_ANY,"Open...");addReferenceButton(open);open->Bind(wxEVT_UPDATE_UI,[control](wxUpdateUIEvent& event){event.Enable(control->IsEnabled());});row->Add(open,0,wxLEFT,4);layout->Add(row,0,wxALL|wxEXPAND,6);
            open->Bind(wxEVT_BUTTON,[this,name=std::string(name),control](wxCommandEvent&){try {if(applyPending())openReference(wxui::toStd(static_cast<wxTextCtrl*>(control)->GetValue()),name=="Conversation"?2029:2009);}catch(const std::exception& e){wxui::showError(this,e);}});
        } else layout->Add(control,0,wxALL|((kind==Kind::Number||kind==Kind::LocalizedRef||kind==Kind::Flag)?int(wxALIGN_LEFT):int(wxEXPAND)),6);
    };
    const auto loc=[&](const char* field,const char* label,int page=0) {
        add(page,field,"CExoLocString",(std::string(label)+" (English)").c_str(),Kind::LocalizedText);
        if(type_!=2027)rows_.back().control->SetToolTip("Embedded English text takes precedence over the TLK reference, even when empty. Use TLK removes only the English override. Other languages remain available in View GFF.");
        add(page,field,"CExoLocString",(std::string(label)+" TLK reference (-1 = none)").c_str(),Kind::LocalizedRef,-1,4294967294.0,-1);
    };
    add(0,"Tag","CExoString","Tag");
    if(type_==2027) {
        loc("FirstName","First name");loc("LastName","Last name");loc("Description","Description",5);
        add(0,"Conversation","ResRef","Conversation");
        add(0,"Gender","BYTE","Gender",Kind::Choice);
        for(const auto* label:{"Male","Female","Both","Other","None"}) {auto& row=rows_.back();static_cast<wxChoice*>(row.control)->Append(label);row.values.push_back(unsigned(row.values.size()));}
        add(0,"Race","BYTE","Race: racialtypes.2da",Kind::Choice,0,255,6);
        add(0,"GoodEvil","BYTE","Alignment (0 dark / 100 light)",Kind::Number,0,100,0);
        add(1,"Appearance_Type","WORD","Appearance: appearance.2da",Kind::Choice);
        add(5,"DuplicatingHead","BYTE","Head override: heads.2da",Kind::Choice,0,255,255);
        add(5,"UseBackupHead","BYTE","Use backup head",Kind::Flag);
        for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"Plot","Plot / invulnerable"},{"Min1HP","Cannot fall below 1 HP"},{"PartyInteract","Party interaction"},{"NotReorienting","Do not turn toward dialogue speaker"},{"StealthMode","Start in stealth"}})
            add(3,item.first,"BYTE",item.second,Kind::Flag);
        for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"IsPC","Use player-character rules"},{"Disarmable","Disarmable"},{"Commandable","Accept commands"}})
            add(5,item.first,"BYTE",item.second,Kind::Flag,0,1,1);
        add(1,"Hologram","BYTE","Hologram (K2)",Kind::Flag,0,1,0,true);
        for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"IgnoreCrePath","Ignore creature paths (K2)"},{"WillNotRender","Do not render (K2)"}})add(5,item.first,"BYTE",item.second,Kind::Flag,0,1,0,true);
        add(5,"BaseCNPCAlignment","CHAR","Base companion alignment (-1 = current; K2)",Kind::Number,-1,100,-1,true);
        for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"Str","Strength"},{"Dex","Dexterity"},{"Con","Constitution"},{"Int","Intelligence"},{"Wis","Wisdom"},{"Cha","Charisma"}})add(2,item.first,"BYTE",item.second,Kind::Number,0,255,0);
        add(2,"NaturalAC","BYTE","Natural armor class",Kind::Number);
        for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"HitPoints","Base hit points"},{"CurrentHitPoints","Starting base hit points"},{"ForcePoints","Base Force points"},{"CurrentForce","Starting base Force points"}}) {
            add(2,item.first,"SHORT",item.second,Kind::Number,-32768,32767,std::string(item.first).find("HitPoints")!=std::string::npos?1:0);
        }
        for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"fortbonus","Fortitude bonus"},{"refbonus","Reflex bonus"},{"willbonus","Will bonus"}})add(2,item.first,"SHORT",item.second,Kind::Number,-32768,32767);
        add(2,"MovementRate","BYTE","Movement rate: creaturespeed.2da",Kind::Choice);
        for(const auto& script:std::vector<std::pair<const char*,const char*>>{
            {"ScriptHeartbeat","On heartbeat"},{"ScriptOnNotice","On perception"},{"ScriptSpellAt","On spell cast at creature"},
            {"ScriptAttacked","On attacked"},{"ScriptDamaged","On damaged"},{"ScriptDisturbed","On inventory disturbed"},
            {"ScriptEndRound","On combat round ended"},{"ScriptDialogue","On dialogue"},{"ScriptSpawn","On spawn"},
            {"ScriptDeath","On death"},{"ScriptUserDefine","On user-defined event"},
            {"ScriptOnBlocked","On movement blocked"},{"ScriptEndDialogue","On dialogue ended"}})add(4,script.first,"ResRef",script.second);
        add(0,"FactionID","WORD","Faction",Kind::Choice,0,65535,65535);
        add(0,"Gold","DWORD","Credits",Kind::Number,0,4294967295.0);
        add(5,"ItemComponent","DWORD","Components (K2)",Kind::Number,0,4294967295.0,0,true);
        add(5,"Chemicals","DWORD","Chemicals (K2)",Kind::Number,0,4294967295.0,0,true);
        add(1,"PortraitId","WORD","Portrait ID",Kind::Number,0,65535,65535);
        add(1,"Portrait","ResRef","Custom portrait");
        add(1,"SoundSetFile","WORD","Soundset ID",Kind::Number,0,65535,65535);
        add(5,"Experience","DWORD","Accumulated experience",Kind::Number,0,4294967295.0);
        add(5,"SkillPoints","WORD","Unspent skill points",Kind::Number,0,65535);
        add(2,"ChallengeRating","FLOAT","Challenge rating",Kind::Number,-3.402823466e38,3.402823466e38);
        add(5,"BonusForcePoints","INT","Bonus Force points (K2)",Kind::Number,-2147483648.0,2147483647.0,0,true);
        add(2,"MultiplierSet","BYTE","Autobalance set (K2)",Kind::Number,0,255,3,true);
        add(5,"CurrentForm","DWORD","Selected form (K2)",Kind::Number,0,4294967295.0,0,true);
        add(5,"BodyBag","BYTE","Loot-remains appearance",Kind::Choice);
        add(3,"PerceptionRange","BYTE","Perception range",Kind::Choice,0,255,11);
        add(5,"BlindSpot","FLOAT","Blind spot angle (K2)",Kind::Number,-3.402823466e38,3.402823466e38,120,true);
        lists_=new CreatureLists(tabs,std::move(mutate));tabs->AddPage(lists_,"Abilities / equipment");
    } else {
    loc("LocName","Name");loc("Description","Description");
    add(0,"Appearance","DWORD","Appearance: placeables.2da",Kind::Choice);
    add(0,"Faction","DWORD","Faction",Kind::Choice);
    add(0,"BodyBag","BYTE","Loot-remains appearance",Kind::Choice);
    add(0,"PortraitId","WORD","Portrait ID",Kind::Number,0,65535,65535);
    add(0,"Portrait","ResRef","Custom portrait");
    add(0,"Conversation","ResRef","Conversation");
    for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"Useable","Usable"},{"Static","Static"},{"Plot","Plot / invulnerable"},{"HasInventory","Has inventory"},{"PartyInteract","Party interaction"},{"DieWhenEmpty","Destroy when empty"},{"LightState","Light on"},{"Open","Open"}})
        add(0,item.first,"BYTE",item.second,Kind::Flag,0,1,std::string(item.first)=="LightState"?1:0);
    add(0,"AnimationState","BYTE","Animation state",Kind::Choice);
    for(const auto* label:{"Default","Open","Closed","Destroyed","Activated","Deactivated"}) {
        auto& row=rows_.back();static_cast<wxChoice*>(row.control)->Append(label);row.values.push_back(unsigned(row.values.size()));
    }
    add(0,"UseTweakColor","BYTE","Use tint (K2)",Kind::Flag,0,1,0,true);
    add(0,"TweakColor","DWORD","Tint (K2)",Kind::Color,0,0,0,true);
    for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"Lockable","Lockable"},{"Locked","Locked"},{"KeyRequired","Requires key"},{"AutoRemoveKey","Consume key"}})add(1,item.first,"BYTE",item.second,Kind::Flag);
    add(1,"KeyName","CExoString","Key tag");add(1,"OpenLockDC","BYTE","Open lock DC",Kind::Number);add(1,"CloseLockDC","BYTE","Close lock DC",Kind::Number);
    add(1,"OpenLockDiff","BYTE","Open lock calculation (K2)",Kind::Choice,0,255,0,true);
    for(const auto& mode:std::vector<std::pair<unsigned,const char*>>{{0,"Difficulty + modifier (0)"},{1,"Difficulty + modifier (1)"},{2,"Difficulty + modifier (2)"},{3,"Difficulty + level + modifier"},{4,"Base DC + difficulty adjustment"}}) {
        auto& row=rows_.back();static_cast<wxChoice*>(row.control)->Append(mode.second);row.values.push_back(mode.first);
    }
    add(1,"OpenLockDiffMod","CHAR","Open lock modifier (K2)",Kind::Number,-128,127,0,true);
    for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"TrapFlag","Trapped"},{"TrapDetectable","Trap detectable"},{"TrapDisarmable","Trap disarmable"},{"TrapOneShot","One-shot trap"}})add(1,item.first,"BYTE",item.second,Kind::Flag);
    add(1,"TrapType","BYTE","Trap type: traps.2da",Kind::Choice,0,255,255);
    add(1,"TrapDetectDC","BYTE","Trap detection DC",Kind::Number);add(1,"DisarmDC","BYTE","Trap disarm DC",Kind::Number);
    add(2,"HP","SHORT","Maximum hit points",Kind::Number,-32768,32767);add(2,"CurrentHP","SHORT","Starting hit points",Kind::Number,-32768,32767);
    add(2,"Min1HP","BYTE","Cannot fall below 1 HP",Kind::Flag);add(2,"NotBlastable","BYTE","Disable mine placement (K2)",Kind::Flag,0,1,0,true);
    for(const auto& item:std::vector<std::pair<const char*,const char*>>{{"Hardness","Hardness"},{"Fort","Fortitude save"},{"Ref","Reflex save"},{"Will","Will save"}})add(2,item.first,"BYTE",item.second,Kind::Number);
    for(const auto* script:{"OnClosed","OnDamaged","OnDeath","OnDisarm","OnHeartbeat","OnInvDisturbed","OnLock","OnMeleeAttacked","OnOpen","OnSpellCastAt","OnUnlock","OnUserDefined","OnDialog","OnTrapTriggered","OnUsed","OnEndDialogue"})add(3,script,"ResRef",script);
    add(3,"OnFailToOpen","ResRef","OnFailToOpen (K2)",Kind::Text,0,0,0,true);
    }
    if(type_==2044) {
        auto* page=new wxPanel(tabs);auto* items=new wxBoxSizer(wxVERTICAL);
        inventory_=new ItemListView(page,false);items->Add(inventory_,1,wxALL|wxEXPAND,4);
        auto* tools=new wxBoxSizer(wxHORIZONTAL);
        addItem_=new wxButton(page,wxID_ANY,"Add item...");duplicateItem_=new wxButton(page,wxID_ANY,"Duplicate");removeItem_=new wxButton(page,wxID_ANY,"Remove");
        int action=0;for(auto* button:{addItem_,duplicateItem_,removeItem_}) {tools->Add(button,0,wxALL,4);button->Bind(wxEVT_BUTTON,[this,action](wxCommandEvent&){try {if(applyPending())changeInventory(action);}catch(const std::exception& e){wxui::showError(this,e);}});++action;}
        editInventoryItem_=new wxButton(page,wxID_ANY,"Edit item...");tools->Add(editInventoryItem_,0,wxALL,4);
        editInventoryItem_->SetToolTip("Open the selected item's properties. Full item records edit this container's copy; referenced items open their UTI template.");
        editInventoryItem_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {if(applyPending())editItem_("ItemList\\"+std::to_string(inventory_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED)));}catch(const std::exception& e){wxui::showError(this,e);}});
        addItem_->SetToolTip("Add a referenced UTI to this container. Starting quantity comes from the UTI's StackSize. Enable Has inventory to make its contents available.");
        duplicateItem_->SetToolTip("Add another copy of the selected inventory entry.");removeItem_->SetToolTip("Remove the selected entry without changing its UTI.");
        items->Add(tools,0);itemDescription_=new wxTextCtrl(page,wxID_ANY,{},wxDefaultPosition,FromDIP(wxSize(-1,180)),wxTE_MULTILINE|wxTE_READONLY);items->Add(itemDescription_,0,wxALL|wxEXPAND,4);
        inventory_->Bind(wxEVT_LIST_ITEM_SELECTED,[this](wxListEvent& e){selectInventory(e.GetIndex());});
        inventory_->Bind(wxEVT_LIST_ITEM_DESELECTED,[this](wxListEvent&){selectInventory(-1);});
        page->SetSizer(items);tabs->AddPage(page,"Inventory");
    }
    tabs->Bind(wxEVT_CHOICEBOOK_PAGE_CHANGING,[this,tabs](wxBookCtrlEvent& event){if(event.GetEventObject()==tabs&&!applyPending())event.Veto();else event.Skip();});
    for(int i=0;i<pageCount;++i)pages[i]->FitInside();
    auto* view=new wxPanel(split);auto* viewBox=new wxBoxSizer(wxVERTICAL);canvas_=new neomdl::ui::ModelCanvas(view);viewBox->Add(canvas_,1,wxEXPAND);
    auto* frame=new wxButton(view,wxID_ANY,"Frame model");viewBox->Add(frame,0,wxALL,5);frame->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){canvas_->frameModel();});view->SetSizer(viewBox);
    frame->SetToolTip("Adjust the preview camera to fit the creature or placeable in view.");
    if(type_==2027) {
        viewBox->Add(new wxStaticText(view,wxID_ANY,"Preview animation"),0,wxLEFT|wxRIGHT,6);animationPicker_=new wxChoice(view,wxID_ANY);viewBox->Add(animationPicker_,0,wxEXPAND|wxALL,6);
        animationPicker_->SetToolTip("Play an animation on the preview model. This selection does not change the UTC.");
        animationPicker_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){const auto index=animationPicker_->GetSelection();canvas_->setAnimation(index>0?std::optional<std::size_t>(std::size_t(index-1)):std::nullopt,0,true,true);});
    }
    tabs->SetMinSize(FromDIP(wxSize(300,200)));split->SetMinimumPaneSize(FromDIP(300));split->SplitVertically(tabs,view,FromDIP(490));split->SetSashGravity(0);box->Add(split,1,wxEXPAND);
    split->CallAfter([split,this]{split->SetSashPosition(FromDIP(490));});
    status_=new wxStaticText(this,wxID_ANY,"Choose Game resources to load the preview.");status_->Wrap(FromDIP(950));box->Add(status_,0,wxEXPAND|wxALL,6);SetSizer(box);
}

ObjectEditor::~ObjectEditor() {clear();previewTimer_.Stop();if(loading_.valid())loading_.wait();DestroyChildren();}

void ObjectEditor::loadChoices() {
    wxWindowUpdateLocker lock(this);
    for(auto& row:rows_) {
        std::string file;unsigned maximum=256;
        if(row.field=="Appearance") {file="placeables";maximum=game_==neomdl::model::GameVersion::Kotor1?256u:2147483648u;}
        else if(row.field=="TrapType") {file="traps";maximum=255;}
        else if(row.field=="Appearance_Type") {file="appearance";maximum=65536;}
        else if(row.field=="Race")file="racialtypes";
        else if(row.field=="DuplicatingHead") {file="heads";maximum=255;}
        else if(row.field=="MovementRate")file="creaturespeed";
        else if(row.field=="FactionID"||row.field=="Faction") {file="repute";maximum=65536;}
        else if(row.field=="BodyBag")file="bodybag";
        else if(row.field=="PerceptionRange")file="ranges";
        else continue;
        auto* choice=static_cast<wxChoice*>(row.control);choice->Clear();row.values.clear();
        if(row.field=="TrapType") {choice->Append(wxui::toWx("255: No trap"));row.values.push_back(255);}
        if(row.field=="DuplicatingHead") {choice->Append(wxui::toWx("255: Use appearance head"));row.values.push_back(255);}
        if(row.field=="MovementRate") {choice->Append(wxui::toWx("7: From appearance"));row.values.push_back(7);}
        if(row.field=="PerceptionRange") {choice->Append(wxui::toWx("11: From appearance"));row.values.push_back(11);}
        // UTC tables are read by the preview worker. Failed reads are reported
        // in resourceErrors_; keep the stored ID editable until tables arrive.
        if(type_==2027&&!tables_.files.count(file))continue;
        try {
        const auto& table=tables_.table(file);
        if(row.field=="Race")maximum=static_cast<std::uint8_t>(table.rowCount());
        for(std::size_t i=0;i<table.rowCount()&&i<maximum;++i) {
            if(row.field=="MovementRate"&&i==7)continue;
            if(row.field=="PerceptionRange"&&(i==11||i==12))continue;
            std::string label;neomdl::engine2da::getString(table,int(i),row.field=="MovementRate"?"2daname":"label",label);
            if(row.field=="Appearance") {std::string model;neomdl::engine2da::getString(table,int(i),"modelname",model);label+=": "+model;}
            if(row.field=="DuplicatingHead")neomdl::engine2da::getString(table,int(i),"head",label);
            choice->Append(wxui::toWx(std::to_string(i)+": "+label));row.values.push_back(unsigned(i));
        }
        } catch(const std::exception& e) {resourceErrors_+=file+".2da: "+e.what()+"\n";}
    }
}

void ObjectEditor::open(const neogff::GffStruct& root,neomdl::ResourceResolver resolver,neomdl::model::GameVersion game) {
    if(previewCancel_)previewCancel_->store(true);
    loadChoiceTables_=type_==2027;creatureRequested_=false;
    neomdl::ResourceLoadScope loading(neomdl::resourceLoadJob());
    game_=game;tables_={std::move(resolver),{}};modelName_.clear();animation_.reset();canvas_->setDocument(nullptr);document_.reset();creatureKey_.clear();creatureState_.reset();creatureAppearance_.reset();
    if(type_==2027) {animationPicker_->Clear();animationPicker_->Disable();}
    resourceErrors_.clear();loadChoices();if(lists_) {lists_->setEmbedded(embedded_,editItem_);lists_->setResources(tables_.resolver,game_);}
    if(inventory_) {
        inventory_->setResources(tables_.resolver,session_?session_->installation()->tlkPath:std::filesystem::path{},game_);
        inventoryKey_.clear();inventorySnapshot_.clear();inventory_->clearItems();
        editInventoryItem_->Show(embedded_);addItem_->SetToolTip(embedded_?"Copy an item's properties into this placed container. Later edits affect only that embedded item.":"Add a referenced UTI to this container. Starting quantity comes from the UTI's StackSize.");
    }
    refresh(root);
}

void ObjectEditor::refresh(const neogff::GffStruct& root) {
    neomdl::ResourceLoadScope loading(neomdl::resourceLoadJob());
    root_=&root;const bool k2=game_==neomdl::model::GameVersion::Kotor2;
    for(auto& row:rows_) {
        const auto* text=dynamic_cast<wxTextCtrl*>(row.control);
        if(row.edited||(text&&text->IsModified()))continue;
        if(row.label=="Plot / invulnerable")row.field=field<neogff::GffByteField>(root,"Invulnerable")?"Invulnerable":"Plot";
        const auto* value=root.GetFieldByLabel(row.field);row.control->Enable(!row.k2||k2);
        if(row.field=="Portrait")row.control->Enable(number<neogff::GffWordField>(root,"PortraitId",65535)>=65534);
        if(row.field=="TweakColor")row.control->Enable(k2&&number<neogff::GffByteField>(root,"UseTweakColor")!=0);
        if(row.kind==Kind::Flag) {
            bool checked=value?std::stoul(value->GetString())!=0:row.initial!=0;
            if(row.field=="Static"&&!value)checked=number<neogff::GffByteField>(root,"Useable")!=1;
            if(row.label=="Plot / invulnerable"&&type_==2044) {
                const bool staticObject=number<neogff::GffByteField>(root,"Static",number<neogff::GffByteField>(root,"Useable")!=1)==1;
                checked=checked||staticObject;row.control->Enable(!staticObject);row.control->SetToolTip("Invulnerable takes precedence over Plot. Static placeables are always plot protected.");
            }
            static_cast<wxCheckBox*>(row.control)->SetValue(checked);
        } else if(row.kind==Kind::Number) {
            auto* input=static_cast<wxSpinCtrlDouble*>(row.control);
            if(row.field=="CurrentHP") {
                const bool minimum=number<neogff::GffByteField>(root,"Min1HP")!=0;input->SetRange(minimum?1:-32768,32767);
                input->SetToolTip(wxui::toWx(row.tooltip+(minimum?"\nAccepted range: 1 to 32767 while Min1HP is enabled":"\nAccepted range: -32768 to 32767")));
            }
            if(row.field=="OpenLockDC")row.control->Enable(!k2||number<neogff::GffByteField>(root,"OpenLockDiff")==4);
            if(row.field=="OpenLockDiffMod")row.control->Enable(k2&&number<neogff::GffByteField>(root,"OpenLockDiff")!=4);
            if(row.type=="CHAR")input->SetValue(value?double(static_cast<std::int8_t>(static_cast<const neogff::GffCharField*>(value)->value)):row.initial);
            else if(row.field=="CurrentHitPoints"&&!value)input->SetValue(number<neogff::GffShortField>(root,"HitPoints",1));
            else if(row.field=="CurrentForce"&&!value)input->SetValue(number<neogff::GffShortField>(root,"ForcePoints"));
            else input->SetValue(value?std::stod(value->GetString()):row.initial);
        }
        else if(row.kind==Kind::Choice) {
            unsigned current=value?unsigned(std::stoul(value->GetString())):unsigned(row.initial);
            if(row.field=="Gender")current=std::min(current,4u);
            if(row.field=="MovementRate"&&!value)current=number<neogff::GffIntField>(root,"WalkRate",0);
            const auto found=std::find(row.values.begin(),row.values.end(),current);
            static_cast<wxChoice*>(row.control)->SetSelection(found==row.values.end()?wxNOT_FOUND:int(found-row.values.begin()));
            row.control->SetToolTip(wxui::toWx(row.tooltip+(row.tooltip.empty()?"":"\n")+"Stored value: "+std::to_string(current)));
            if(found==row.values.end()) {auto* choice=static_cast<wxChoice*>(row.control);choice->Append(wxui::toWx(std::to_string(current)+": stored ID"));row.values.push_back(current);choice->SetSelection(int(row.values.size()-1));}
            if(row.field=="AnimationState")row.control->Enable(!number<neogff::GffByteField>(root,"Open")&&!field<neogff::GffIntField>(root,"Animation"));
            if(row.field=="PerceptionRange") {
                row.control->Enable(!number<neogff::GffByteField>(root,"IsPC",1));
            }
        } else if(row.kind==Kind::LocalizedRef) {
            const auto* loc=field<neogff::GffLocalizedStringField>(root,row.field);
            static_cast<wxSpinCtrlDouble*>(row.control)->SetValue(loc&&loc->strref!=0xffffffffu?double(loc->strref):-1);
        } else if(row.kind==Kind::Color) {
            const auto color=number<neogff::GffUInt32Field>(root,row.field);
            static_cast<wxColourPickerCtrl*>(row.control)->SetColour(wxColour(color&255u,(color>>8u)&255u,(color>>16u)&255u));
        } else {
            std::string text;
            if(row.kind==Kind::LocalizedText) {const auto* loc=field<neogff::GffLocalizedStringField>(root,row.field);if(loc)text=neogff::decodeGffText(loc->GetStringById(0),0);}
            else if(value)text=neogff::decodeGffText(value->GetString());
            auto* input=static_cast<wxTextCtrl*>(row.control);input->ChangeValue(wxui::toWx(text));input->DiscardEdits();
        }
        row.edited=false;
    }
    if(lists_)lists_->refresh(root);
    if(inventory_)refreshInventory();
    try {if(type_==2027)updateCreaturePreview();else updatePreview();}catch(const std::exception& e){canvas_->setDocument(nullptr);document_.reset();creatureState_.reset();creatureAppearance_.reset();modelName_.clear();animation_.reset();if(type_==2027) {animationPicker_->Clear();animationPicker_->Disable();}previewStatus_="Preview: "+std::string(e.what());}
    const bool hidden=type_==2027&&document_&&game_==neomdl::model::GameVersion::Kotor2&&number<neogff::GffByteField>(root,"WillNotRender")&&!creatureRequested_&&!loading_.valid();
    status_->SetLabel(wxui::toWx(resourceErrors_+(hidden?"Preview hidden by WillNotRender.":previewStatus_)));status_->Wrap(std::max(FromDIP(300),GetClientSize().x-FromDIP(12)));
    Layout();
}

void ObjectEditor::refreshItems(const neomdl::ResourceResolver& resolver) {
    inventory_->setResources(resolver,session_?session_->installation()->tlkPath:std::filesystem::path{},game_);
    inventoryKey_.clear();inventorySnapshot_.clear();
}
void ObjectEditor::refreshInventory() {
    const auto* items=field<neogff::GffList>(*root_,"ItemList");std::vector<std::string> names;
    if(items)for(std::size_t i=0;i<items->count();++i) {
        const auto* reference=field<neogff::GffResRefField>(*items->GetStruct(i),"InventoryRes");names.push_back(embedded_?"embedded_item_"+std::to_string(i):reference?reference->GetString():"");
    }
    addItem_->Enable(bool(session_));
    std::vector<std::uint8_t> snapshot;
    if(embedded_&&items) {neogff::GffModel model;model.newFile("UTP");model.gff().root()->AddField(items->Clone());snapshot=model.gff().SaveBytes();}
    if(snapshot!=inventorySnapshot_||names!=inventoryKey_||inventory_->GetItemCount()!=long(names.size())) {
        const auto selected=inventory_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);
        inventory_->clearItems();inventoryKey_=names;inventorySnapshot_=std::move(snapshot);
        for(std::size_t i=0;i<names.size();++i) {if(embedded_)inventory_->appendItem(names[i],*items->GetStruct(i));else inventory_->appendItem(names[i]);}
        if(selected>=0&&selected<long(names.size()))inventory_->SetItemState(selected,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
    }
    selectInventory(inventory_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED));
}
void ObjectEditor::selectInventory(long index) {
    duplicateItem_->Enable(index>=0);removeItem_->Enable(index>=0);
    editInventoryItem_->Enable(index>=0);
    itemDescription_->ChangeValue(index<0?wxString{}:wxui::toWx(inventory_->itemDetails(inventoryKey_.at(std::size_t(index)))));
}
void ObjectEditor::changeInventory(int action) {
    auto selected=inventory_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);std::string name;
    if(action==0) {
        std::set<std::string> names;
        for(const auto& item:session_->resources({2025}))names.insert(neomdl::resourceKey(item.resref));
        if(auto mod=session_->modFolder())for(const auto* item:mod->resources(session_->moduleScope()?session_->moduleScope()->name:std::string{}))
            if(item->type==2025)names.insert(neomdl::resourceKey(item->resref));
        if(catalog_)for(const auto& item:catalog_->resources())if(item.type==2025)names.insert(neomdl::resourceKey(item.resref));
        if(archive_)for(const auto& [key,item]:*archive_->members)if(key.second==2025)names.insert(key.first);
        if(!directory_.empty())for(const auto& file:std::filesystem::directory_iterator(directory_))
            if(file.is_regular_file()&&neomdl::resourceKey(neoshared::pathToUtf8(file.path().extension()))==".uti")names.insert(neomdl::resourceKey(neoshared::pathToUtf8(file.path().stem())));
        wxDialog dialog(this,wxID_ANY,"Add container item",wxDefaultPosition,FromDIP(wxSize(960,640)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
        auto* box=new wxBoxSizer(wxVERTICAL);auto* picker=new ObjectPalette(&dialog,true);
        picker->setInventoryResources(session_,tables_.resolver,{names.begin(),names.end()});
        box->Add(picker,1,wxALL|wxEXPAND,6);box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALL|wxALIGN_RIGHT,6);dialog.SetSizer(box);
        auto* ok=static_cast<wxButton*>(dialog.FindWindow(wxID_OK));ok->SetLabel("Add item");ok->Disable();
        picker->Bind(EVT_BLUEPRINT_SELECTION_CHANGED,[picker,ok](wxCommandEvent&){ok->Enable(picker->selectedType()==2025);});
        if(dialog.ShowModal()!=wxID_OK)return;
        const auto filename=picker->selectedBlueprint().fileName;name=neomdl::resourceKey(filename.substr(0,filename.rfind('.')));
    }
    mutate_([&](neogff::GffModel& model) {
        if(!model.gff().GetFieldByLabel("ItemList"))model.addField("","ItemList","List");
        auto& items=static_cast<neogff::GffList&>(*model.gff().GetFieldByLabel("ItemList"));
        if(action==2)items.DeleteStruct(unsigned(selected));
        else {
            auto item=action==1?items.GetStruct(std::size_t(selected))->Clone():std::make_unique<neogff::GffStruct>();
            if(action==0) {
                if(embedded_) {
                    neogff::GffFile file;file.LoadBytes(tables_.resolver(name,2025).value().bytes);item=file.root()->Clone();auto& record=static_cast<neogff::GffStruct&>(*item);record.typeid_=0;
                    for(const auto* ref:{"EquippedRes","InventoryRes"})if(record.GetFieldByLabel(ref))record.DeleteField(ref);
                }
                else static_cast<neogff::GffStruct&>(*item).AddField(std::make_unique<neogff::GffResRefField>("InventoryRes",name));
            }
            if(embedded_)clearStoredObjectIds(static_cast<neogff::GffStruct&>(*item));
            items.AddStruct(std::unique_ptr<neogff::GffStruct>(static_cast<neogff::GffStruct*>(item.release())));selected=long(items.count())-1;
        }
        model.gff().dirty(true);
    },action==0?"Add container item":action==1?"Duplicate container item":"Remove container item");
    refreshInventory();
    if(selected>=0&&selected<inventory_->GetItemCount()) {inventory_->SetItemState(selected,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);inventory_->EnsureVisible(selected);}
}

bool ObjectEditor::commit(std::size_t index) {
    try {
        auto& row=rows_[index];row.edited=true;std::string value,path=row.field;
        if(row.kind==Kind::Flag)value=static_cast<wxCheckBox*>(row.control)->GetValue()?"1":"0";
        else if(row.kind==Kind::Choice)value=std::to_string(row.values.at(std::size_t(static_cast<wxChoice*>(row.control)->GetSelection())));
        else if(row.kind==Kind::Number&&row.type=="FLOAT")value=wxui::toStd(wxString::Format("%.9g",static_cast<wxSpinCtrlDouble*>(row.control)->GetValue()));
        else if(row.kind==Kind::Number||row.kind==Kind::LocalizedRef)value=std::to_string(static_cast<long long>(std::llround(static_cast<wxSpinCtrlDouble*>(row.control)->GetValue())));
        else if(row.kind==Kind::Color) {
            const auto color=static_cast<wxColourPickerCtrl*>(row.control)->GetColour();
            const auto original=number<neogff::GffUInt32Field>(*root_,row.field);
            value=std::to_string((original&0xff000000u)|unsigned(color.Red())|(unsigned(color.Green())<<8u)|(unsigned(color.Blue())<<16u));
        } else {auto* input=static_cast<wxTextCtrl*>(row.control);value=wxui::toStd(input->GetValue());}
        if(row.kind==Kind::LocalizedText)path+="(lang0)";
        if(row.kind==Kind::LocalizedRef)path+="(strref)";
        edit_(path,row.type,value,row.label);
        row.edited=false;
        if(auto* text=dynamic_cast<wxTextCtrl*>(row.control))text->DiscardEdits();
        return true;
    }catch(const std::exception& e){wxui::showError(this,e);return false;}
}

void ObjectEditor::showInventory() {
    if(!applyPending())return;
    if(lists_) {tabs_->SetSelection(tabs_->FindPage(lists_));lists_->showInventory();}
    else for(std::size_t i=0;i<tabs_->GetPageCount();++i)if(tabs_->GetPageText(i)=="Inventory") {tabs_->SetSelection(i);break;}
}
bool ObjectEditor::applyPending() {
    if(lists_&&!lists_->applyPending())return false;
    for(std::size_t i=0;i<rows_.size();++i) {
        const auto* text=dynamic_cast<wxTextCtrl*>(rows_[i].control);
        if((rows_[i].edited||(text&&text->IsModified()))&&!commit(i))return false;
    }
    return true;
}

void ObjectEditor::updateCreaturePreview() {
    std::vector<std::string> key;
    for(const auto* name:{"Tag","Appearance_Type","Gender","Race","GoodEvil","Phenotype","Appearance_Head","DuplicatingHead","UseBackupHead","PM_IsDisguised","PM_Appearance"}) {
        const auto* value=root_->GetFieldByLabel(name);key.push_back(value?std::to_string(value->fieldtype)+":"+value->GetString():std::string{});
    }
    // Saved creatures can contain embedded UTI data, including appearance properties.
    const std::function<void(const neogff::GffField&)> remember=[&](const auto& value) {
        key.push_back(value.GetLabel()+":"+std::to_string(value.fieldtype)+":"+value.GetString());
        if(const auto* structure=dynamic_cast<const neogff::GffStruct*>(&value)) {
            key.push_back(std::to_string(structure->typeid_));for(const auto& child:structure->allFields())remember(*child);
        }else if(const auto* list=dynamic_cast<const neogff::GffList*>(&value))for(const auto& child:list->allStructs())remember(*child);
    };
    if(const auto* equipment=root_->GetFieldByLabel("Equip_ItemList"))remember(*equipment);
    if(key!=creatureKey_) {
        creatureKey_=std::move(key);creatureRequested_=true;
        if(previewCancel_)previewCancel_->store(true);
        previewStatus_="Loading creature preview...";canvas_->setLoading(true);animationPicker_->Disable();
        previewTimer_.Start(50);
    }
    if(!document_)return;
    neomdl::OwnerVisualEffects effects;
    effects.hologram=game_==neomdl::model::GameVersion::Kotor2&&number<neogff::GffByteField>(*root_,"Hologram");
    effects.instanceOpacity=game_==neomdl::model::GameVersion::Kotor2&&number<neogff::GffByteField>(*root_,"WillNotRender")?0.0f:1.0f;
    std::string error;for(std::size_t owner=0;owner<=document_->references().size();++owner)if(!canvas_->setOwnerVisualEffects(owner,effects,error))throw std::runtime_error(error);
}

void ObjectEditor::tickCreaturePreview() {
    if(loading_.valid()&&loading_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto result=loading_.get();
            if(!previewCancel_->load()) {
                if(result.choices) {
                    tables_.files=std::move(result.tables.files);resourceErrors_=std::move(result.resourceErrors);
                    loadChoiceTables_=false;loadChoices();
                }
                const auto selected=result.replace?0:animationPicker_->GetSelection();
                const bool preserveCamera=bool(document_);
                // Keep the previous document alive until the canvas releases it.
                auto previous=std::move(document_);document_=std::move(result.document);
                canvas_->setDocument(document_.get(),preserveCamera);
                animationPicker_->Clear();
                if(document_) {
                    animationPicker_->Append("Bind pose");
                    for(std::size_t i=0;i<document_->animations().size();++i)animationPicker_->Append(wxui::toWx(document_->animation(i).name));
                    animationPicker_->SetSelection(selected);animationPicker_->Enable();
                    if(selected>0)canvas_->setAnimation(std::size_t(selected-1),0,true,true);
                    creatureState_=std::move(result.state);creatureAppearance_=std::move(result.appearance);
                }else {creatureState_.reset();creatureAppearance_.reset();animationPicker_->Disable();}
                previewStatus_=std::move(result.status);canvas_->setLoading(false);refresh(*root_);
            }
        } catch(const neoshared::bif::JobCancelled&) {
            // A newer edit or document replaced this request.
        } catch(const std::exception& e) {
            if(!previewCancel_->load()) {
                canvas_->setDocument(nullptr);document_.reset();creatureState_.reset();creatureAppearance_.reset();
                animationPicker_->Clear();animationPicker_->Disable();previewStatus_="Preview: "+std::string(e.what());
                canvas_->setLoading(false);refresh(*root_);
            }
        }
    }
    if(creatureRequested_&&!loading_.valid()) {
        creatureRequested_=false;previewCancel_=std::make_shared<std::atomic<bool>>(false);
        loading_=std::async(std::launch::async,[root=root_->Clone(),resolver=tables_.resolver,game=game_,
            choices=loadChoiceTables_,priorState=creatureState_,priorAppearance=creatureAppearance_,
            previous=document_,cancel=previewCancel_]() mutable {
            neoshared::bif::JobControl job;job.cancelled=[cancel]{return cancel->load();};
            // Share directory discovery across tables, equipment and every model.
            neomdl::ResourceLoadScope work(job);CreaturePreview result;result.choices=choices;
            result.tables.resolver=resolver;
            if(choices)for(const auto* file:{"appearance","racialtypes","heads","creaturespeed","repute","bodybag","ranges"}) {
                try {result.tables.table(file);}
                catch(const neoshared::bif::JobCancelled&) {throw;}
                catch(const std::exception& e) {result.resourceErrors+=std::string(file)+".2da: "+e.what()+"\n";}
            }
            try {
                std::vector<std::string> diagnostics;
                result.state=neomdl::readCreatureAppearance(static_cast<const neogff::GffStruct&>(*root),false,resolver,diagnostics,job,game);
                const bool geometry=!priorState||neomdl::creatureAppearanceChangesGeometry(*priorState,result.state);
                result.appearance=neomdl::resolveCreatureAppearance(result.state,resolver,geometry?nullptr:&*priorAppearance,job);
                result.replace=geometry||result.appearance.appearance!=priorAppearance->appearance;
                if(result.replace)result.document=neomdl::assembleCreatureAppearance(result.appearance,resolver,":creature-editor",job);
                else {
                    // Texture-only edits reuse the decoded geometry without
                    // modifying the document currently displayed by the UI.
                    result.document=std::make_shared<neomdl::ModelDocument>(*previous);
                    std::string headTexture;for(const auto& item:result.appearance.attachments)if(item.kind==neomdl::VisualAttachmentKind::CreatureHead)headTexture=item.texture;
                    result.document->applyVisualTextures(result.appearance.bodyTexture,headTexture);
                }
                result.status=result.appearance.bodyModel;
                for(const auto& item:result.appearance.attachments)result.status+=" + "+item.model;
                for(const auto& diagnostic:diagnostics)result.status+="\n"+diagnostic;
                for(const auto& diagnostic:result.appearance.diagnostics)result.status+="\n"+diagnostic;
            } catch(const neoshared::bif::JobCancelled&) {throw;}
            catch(const std::exception& e) {result.document.reset();result.status="Preview: "+std::string(e.what());}
            job.check();return result;
        });
    }
    if(!loading_.valid()&&!creatureRequested_)previewTimer_.Stop();
}

void ObjectEditor::updatePreview() {
    const auto appearance=number<neogff::GffUInt32Field>(*root_,"Appearance");
    const auto row=game_==neomdl::model::GameVersion::Kotor1?appearance&255u:appearance;
    const auto model=neomdl::resourceKey(tables_.stringValue("placeables",row,"modelname"));
    if(modelName_!=model||!document_) {
        auto document=std::make_shared<neomdl::ModelDocument>();
        document->openResource(tables_.resolver(model,neomdl::kMdlResourceType).value(),tables_.resolver,neomdl::resourceLoadJob(),game_);
        canvas_->setDocument(nullptr);document_=std::move(document);modelName_=model;animation_.reset();canvas_->setDocument(document_.get());
    }
    const auto* saved=field<neogff::GffIntField>(*root_,"Animation");
    const auto state=number<neogff::GffByteField>(*root_,"AnimationState");
    const std::uint16_t server=number<neogff::GffByteField>(*root_,"Open")?10075u:saved?std::uint16_t(saved->value):neomdl::placeableAnimationState(std::uint8_t(state)).serverAnimation;
    if(animation_!=server) {
        animation_=server;canvas_->clearAnimationRuns();auto command=neomdl::placeableServerAnimation(server);std::string diagnostic;
        if(neomdl::resolveObjectAnimation(command,tables_.resolver,*document_,diagnostic)) {
            if(!command.playEmpty) {
                const auto clip=document_->findAnimation(command.animationName).value();const auto& clips=document_->animations();
                const auto found=std::find_if(clips.begin(),clips.end(),[&](const auto& ref){return ref.modelIndex==clip.modelIndex&&ref.animationIndex==clip.animationIndex;});
                canvas_->playAnimationRun(std::size_t(found-clips.begin()),command.playbackRate,command.runFlags);
            }
        }
        previewStatus_=model+": "+(diagnostic.empty()?command.animationName:diagnostic);
    }
    neomdl::OwnerVisualEffects effects;effects.perObjectIlluminationEnabled=game_==neomdl::model::GameVersion::Kotor2&&number<neogff::GffByteField>(*root_,"UseTweakColor");
    const auto color=number<neogff::GffUInt32Field>(*root_,"TweakColor");effects.perObjectIllumination={{float(color&255u)/255,float((color>>8u)&255u)/255,float((color>>16u)&255u)/255}};
    std::string error;if(!canvas_->setOwnerVisualEffects(0,effects,error))throw std::runtime_error(error);
}

void ObjectEditor::clear() {
    if(previewCancel_)previewCancel_->store(true);
    creatureRequested_=false;canvas_->setLoading(false);
    if(lists_)lists_->clear();
    if(inventory_) {inventory_->clearItems();inventoryKey_.clear();itemDescription_->Clear();}
    for(auto& row:rows_) {row.edited=false;if(auto* text=dynamic_cast<wxTextCtrl*>(row.control))text->DiscardEdits();}
    Enable(false);root_=nullptr;canvas_->setDocument(nullptr);document_.reset();modelName_.clear();animation_.reset();creatureKey_.clear();creatureState_.reset();creatureAppearance_.reset();
    if(type_==2027) {animationPicker_->Clear();animationPicker_->Disable();}
}
std::vector<std::filesystem::path> ObjectEditor::openPaths() const {return document_?document_->openPaths():std::vector<std::filesystem::path>{};}

void useBlueprintTlk(neogff::GffModel& model,const std::string& name) {
    auto* field=model.gff().GetFieldByLabel(name);const bool inherited=!field&&name=="DescIdentified";
    if(inherited)field=model.gff().GetFieldByLabel("Description");
    if(!field)return;
    const auto& current=dynamic_cast<const neogff::GffLocalizedStringField&>(*field);
    if(std::none_of(current.substrings.begin(),current.substrings.end(),[](const auto& text){return text.stringid==0;}))return;
    if(inherited) {
        auto copy=field->Clone();copy->SetLabel(name);model.gff().root()->AddField(std::move(copy));
    }
    auto& value=dynamic_cast<neogff::GffLocalizedStringField&>(*model.gff().GetFieldByLabel(name));
    for(int i=int(value.substrings.size())-1;i>=0;--i)if(value.substrings[std::size_t(i)].stringid==0)value.DeleteString(i);
    model.gff().dirty(true);
}

void editBlueprintField(neogff::GffModel& model,const std::string& path,const std::string& type,const std::string& value) {
    const auto name=path.substr(0,path.find('('));
    const auto slash=name.find_last_of('\\');const auto leaf=name.substr(slash==std::string::npos?0:slash+1);
    const auto parent=slash==std::string::npos?std::string{}:name.substr(0,slash);
    if(!model.gff().GetFieldByLabel(name)&&leaf=="DescIdentified") {
        if(const auto* inherited=model.gff().GetFieldByLabel(parent.empty()?"Description":parent+"\\Description")) {
            auto copy=inherited->Clone();copy->SetLabel(leaf);model.gff().AddField(std::move(copy),parent);
        }
    }
    if(!model.gff().GetFieldByLabel(name)) {
        const auto slash=name.find_last_of('\\');model.addField(slash==std::string::npos?std::string{}:name.substr(0,slash),slash==std::string::npos?name:name.substr(slash+1),type);
    }
    if(type=="CHAR") {
        static_cast<neogff::GffCharField*>(model.gff().GetFieldByLabel(name))->value=static_cast<char>(std::stoi(value));model.gff().dirty(true);
    } else model.setValue(path,value);
}

}
