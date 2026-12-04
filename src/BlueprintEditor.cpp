#include <gff/GffText.hpp>
#include "NeoLocalizedText.hpp"
#include "BlueprintEditor.hpp"
#include "ItemListView.hpp"
#include "ItemProperties.hpp"
#include "NeoWxUi.hpp"
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/listctrl.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/wrapsizer.h>
#include <algorithm>
#include <limits>

namespace neotoolkit {
namespace {
const neogff::GffList* inventory(const neogff::GffStruct& root) {return static_cast<const neogff::GffList*>(root.GetFieldByLabel("ItemList"));}
bool usesCharges(const neogff::GffStruct& root) {
    const auto* properties=dynamic_cast<const neogff::GffList*>(root.GetFieldByLabel("PropertiesList"));
    if(!properties)return false;
    for(const auto& property:properties->allStructs()) {
        const auto* type=dynamic_cast<const neogff::GffWordField*>(property->GetFieldByLabel("PropertyName"));
        const auto* cost=dynamic_cast<const neogff::GffWordField*>(property->GetFieldByLabel("CostValue"));
        // Activate Item, consuming one through five charges per use.
        if(type&&cost&&type->value==10&&cost->value>=2&&cost->value<=6)return true;
    }
    return false;
}
}

BlueprintPanel::BlueprintPanel(wxWindow* parent,Actions actions)
    :wxPanel(parent),actions_(std::move(actions)) {
    auto* box=new wxBoxSizer(wxVERTICAL);source_=new wxStaticText(this,wxID_ANY,{});box->Add(source_,0,wxEXPAND|wxALL,8);
    auto* tools=new wxWrapSizer(wxHORIZONTAL,wxREMOVE_LEADING_SPACES);
    const auto command=[&](const char* label,std::function<void()> action) {
        auto* button=new wxButton(this,wxID_ANY,label);tools->Add(button,0,wxALL,3);
        button->Bind(wxEVT_BUTTON,[this,action=std::move(action)](wxCommandEvent&){try {if(applyPending())action();}catch(const std::exception& e){wxui::showError(this,e);}});
        return button;
    };
    command("View GFF",actions_.fields)->SetToolTip("View and edit the complete GFF structure, including other translations, saved runtime state and fields outside this specialized page.");
    undo_=command("Undo",actions_.undo);redo_=command("Redo",actions_.redo);
    undo_->Show(bool(actions_.undo));redo_->Show(bool(actions_.redo));
    undo_->SetToolTip("Undo the most recent edit in this document.");redo_->SetToolTip("Reapply the most recently undone edit in this document.");
    save_=command(actions_.saveLabel.c_str(),actions_.save);save_->SetToolTip("Save edits through this document's existing save workflow.");
    if(actions_.package)command("Package MOD...",actions_.package);
    box->Add(tools,0,wxEXPAND|wxLEFT|wxRIGHT,5);
    auto* split=split_=new wxSplitterWindow(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
    details_=new wxScrolledWindow(split);details_->SetScrollRate(0,FromDIP(12));auto* detailsBox=new wxBoxSizer(wxVERTICAL);details_->SetSizer(detailsBox);
    details_->Bind(wxEVT_SIZE,[this](wxSizeEvent& event){details_->SetVirtualSize(details_->GetClientSize());details_->Layout();details_->FitInside();event.Skip();});
    properties_=new wxPanel(details_);detailsBox->Add(properties_,0,wxEXPAND);
    itemProperties_=new ItemProperties(details_,actions_.mutate,[this]{return applyPending();});detailsBox->Add(itemProperties_,0,wxEXPAND);
    stockPage_=new wxPanel(details_);auto* stocks=new wxBoxSizer(wxVERTICAL);
    auto* stockTitle=new wxStaticText(stockPage_,wxID_ANY,"Shop inventory");stockTitle->SetFont(stockTitle->GetFont().Bold());stocks->Add(stockTitle,0,wxALL,6);
    stockTitle->SetToolTip("Stock entries reference a UTI or contain item data in a GIT store. Duplicate stock adds another copy. Infinite belongs to this store entry.");
    stock_=new ItemListView(stockPage_,true);stock_->SetMinSize(FromDIP(wxSize(-1,180)));stocks->Add(stock_,1,wxEXPAND|wxALL,5);
    auto* row=new wxWrapSizer(wxHORIZONTAL,wxREMOVE_LEADING_SPACES);add_=new wxButton(stockPage_,wxID_ANY,"Add item...");duplicate_=new wxButton(stockPage_,wxID_ANY,"Duplicate stock");remove_=new wxButton(stockPage_,wxID_ANY,"Remove");itemFields_=new wxButton(stockPage_,wxID_ANY,"Edit UTI fields");
    for(auto* b:{add_,duplicate_,remove_,itemFields_})row->Add(b,0,wxALL,3);
    stocks->Add(row,0,wxEXPAND|wxALL,2);
    infinite_=new wxCheckBox(stockPage_,wxID_ANY,"Infinite stock for selected entry");stocks->Add(infinite_,0,wxALL,6);stockPage_->SetSizer(stocks);detailsBox->Add(stockPage_,1,wxEXPAND|wxTOP,6);
    add_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {addItem();}catch(const std::exception& e){wxui::showError(this,e);}});
    const auto action=[this](StockAction command,bool value){try {const auto i=stock_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);actions_.stock(command,std::size_t(i),value);}catch(const std::exception& e){wxui::showError(this,e);}};
    duplicate_->Bind(wxEVT_BUTTON,[action](wxCommandEvent&){action(StockAction::Duplicate,false);});remove_->Bind(wxEVT_BUTTON,[action](wxCommandEvent&){action(StockAction::Remove,false);});
    infinite_->Bind(wxEVT_CHECKBOX,[this,action](wxCommandEvent&){action(StockAction::Infinite,infinite_->GetValue());});
    stock_->Bind(wxEVT_LIST_ITEM_SELECTED,[this](wxListEvent& e){selectStock(int(e.GetIndex()));});
    stock_->Bind(wxEVT_LIST_ITEM_DESELECTED,[this](wxListEvent&){selectStock(-1);});
    itemFields_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {if(!applyPending())return;const auto i=stock_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);if(embedded_)actions_.embeddedItem("ItemList\\"+std::to_string(i));else actions_.itemFields(inventory(*root_)->GetStruct(std::size_t(i))->GetFieldByLabel("InventoryRes")->GetString(),2025);}catch(const std::exception& e){wxui::showError(this,e);}});
    previews_=new wxPanel(split);auto* previewsBox=new wxBoxSizer(wxVERTICAL);previews_->SetSizer(previewsBox);
    previewPage_=new wxPanel(previews_);auto* previewBox=new wxBoxSizer(wxVERTICAL);
    auto* buyTitle=new wxStaticText(previewPage_,wxID_ANY,"Player buy-page preview");previewBox->Add(buyTitle,0,wxALL,4);
    buyTitle->SetToolTip("Preview the player buying from this merchant. Sell markdown applies to items sold by the player, which this preview does not simulate.");
    preview_=new ShopPreview(previewPage_,[this](std::size_t i){stock_->SetItemState(long(i),wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);stock_->EnsureVisible(long(i));});previewBox->Add(preview_,1,wxEXPAND|wxALL,4);
    auto* state=new wxWrapSizer(wxHORIZONTAL,wxREMOVE_LEADING_SPACES);
    const auto stateValue=[&](const char* label,int minimum){auto* group=new wxBoxSizer(wxHORIZONTAL);group->Add(new wxStaticText(previewPage_,wxID_ANY,label),0,wxALIGN_CENTER_VERTICAL|wxRIGHT,4);auto* value=new wxSpinCtrl(previewPage_,wxID_ANY,"0",wxDefaultPosition,FromDIP(wxSize(105,-1)),wxSP_ARROW_KEYS,minimum,std::numeric_limits<int>::max(),0);group->Add(value);state->Add(group,0,wxALL,4);return value;};
    auto* credits=stateValue("Preview credits",0);auto* bonus=stateValue("Bonus markup %",std::numeric_limits<int>::min());auto* onHand=stateValue("Selected item on hand",0);
    const auto updateState=[this,credits,bonus,onHand](wxCommandEvent&){preview_->setPlayerState(unsigned(credits->GetValue()),bonus->GetValue(),unsigned(onHand->GetValue()));};
    for(auto* value:{credits,bonus,onHand})value->Bind(wxEVT_TEXT,updateState);
    previewBox->Add(state,0,wxEXPAND);
    previewStatus_=new wxStaticText(previewPage_,wxID_ANY,"Choose Game resources to load the shop's GUI, textures and font atlas.");previewStatus_->Wrap(FromDIP(600));previewBox->Add(previewStatus_,0,wxEXPAND|wxALL,6);
    previewPage_->SetSizer(previewBox);previewsBox->Add(previewPage_,1,wxEXPAND);
    itemPreview_=new ItemPreview(previews_,[this]()->const auto&{return *root_;},[this]{return resolver_;});previewsBox->Add(itemPreview_,1,wxEXPAND);
    split->SetMinimumPaneSize(FromDIP(300));split->SplitVertically(details_,previews_,FromDIP(400));split->SetSashGravity(0.0);box->Add(split,1,wxEXPAND|wxALL,4);SetSizer(box);
}

void BlueprintPanel::buildProperties(std::uint16_t type) {
    for(auto& r:rows_)if(auto* text=dynamic_cast<wxTextCtrl*>(r.control))text->DiscardEdits();
    rows_.clear();properties_->DestroyChildren();
    auto* box=new wxBoxSizer(wxVERTICAL);properties_->SetSizer(box);
    wxFlexGridSizer* grid=nullptr;wxWrapSizer* prices=nullptr;
    if(type==2051||type==2025) {
        auto* title=new wxStaticText(properties_,wxID_ANY,type==2051?"Properties / scripts":"Item properties");title->SetFont(title->GetFont().Bold());box->Add(title,0,wxALL,6);
        grid=new wxFlexGridSizer(2,FromDIP(6),FromDIP(8));grid->AddGrowableCol(1);box->Add(grid,0,wxEXPAND|wxALL,6);
    }
    const auto add=[&](std::string field,std::string label,Kind kind=Kind::Value,std::string fieldType={},std::string defaultValue={}) {
        const auto index=rows_.size();field=field.substr(0,16);wxWindow* control;wxStaticText* caption=nullptr;
        if(kind==Kind::Flag) {auto* check=new wxCheckBox(properties_,wxID_ANY,wxui::toWx(label));control=check;box->Add(check,0,wxEXPAND|wxALL,5);check->Bind(wxEVT_CHECKBOX,[this,index](wxCommandEvent&){commit(index);});}
        else {caption=new wxStaticText(properties_,wxID_ANY,wxui::toWx(label));
            auto* pair=prices?new wxBoxSizer(wxHORIZONTAL):nullptr;
            if(pair) {pair->Add(caption,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,FromDIP(4));prices->Add(pair,0,wxRIGHT,FromDIP(10));}
            else if(grid)grid->Add(caption,0,wxALIGN_CENTER_VERTICAL);else box->Add(caption,0,wxLEFT|wxRIGHT|wxTOP,5);
            if(kind==Kind::StoreMode) {auto* choice=new wxChoice(properties_,wxID_ANY);for(const auto* mode:{"Player buys only","Player sells only","Buy and sell"})choice->Append(mode);control=choice;choice->Bind(wxEVT_CHOICE,[this,index](wxCommandEvent&){commit(index);});}
            else {auto* text=new wxTextCtrl(properties_,wxID_ANY,{},wxDefaultPosition,type==2025&&kind==Kind::LocalizedText&&field!="LocalizedName"?FromDIP(wxSize(-1,80)):wxDefaultSize,type==2025&&kind==Kind::LocalizedText&&field!="LocalizedName"?wxTE_MULTILINE:wxTE_PROCESS_ENTER);control=text;if(!text->IsMultiLine())text->Bind(wxEVT_TEXT_ENTER,[this,index](wxCommandEvent&){commit(index);});text->Bind(wxEVT_KILL_FOCUS,[this,index,text](wxFocusEvent& e){if(text->IsModified())commit(index);e.Skip();});}
            if(pair) {control->SetMinSize(FromDIP(wxSize(60,-1)));pair->Add(control);}
            else if(grid) {
                const bool number=kind==Kind::LocalizedRef||fieldType=="INT"||fieldType=="BYTE"||fieldType=="WORD"||fieldType=="DWORD";
                if(kind!=Kind::StoreMode)control->SetMinSize(FromDIP(wxSize(number?100:180,-1)));
                if(kind==Kind::LocalizedText) {
                    auto* row=new wxBoxSizer(wxHORIZONTAL);row->Add(control,1,wxEXPAND);
                    auto* localized=new wxButton(properties_,wxID_ANY,"Edit text...");row->Add(localized,0,wxLEFT,4);
                    localized->SetToolTip("Edit all translations, the TLK reference and text tokens.");
                    localized->Bind(wxEVT_UPDATE_UI,[control](wxUpdateUIEvent& e){e.Enable(control->IsEnabled());});
                    localized->Bind(wxEVT_BUTTON,[this,field](wxCommandEvent&){try {
                        if(!applyPending())return;
                        const auto* source=root_->GetFieldByLabel(field);
                        if(!source&&type_==2025&&field=="DescIdentified")source=root_->GetFieldByLabel("Description");
                        const auto current=source?dynamic_cast<const neogff::GffLocalizedStringField&>(*source):neogff::GffLocalizedStringField(field,0xffffffffu);
                        neoloc::Context context{game_==neomdl::model::GameVersion::Kotor1?neoloc::Game::Kotor1:neoloc::Game::Kotor2,nullptr,session_?session_->installation()->tlkPath:std::filesystem::path{},resolver_};
                        if(auto value=neoloc::edit(this,wxui::toWx(field),current,std::move(context))) {
                            actions_.mutate([&](auto& model){neoloc::assign(model,field,*value);},"Edit localized "+field);refresh(*root_,resolver_);
                        }
                    }catch(const std::exception& e){wxui::showError(this,e);}});
                    grid->Add(row,0,wxEXPAND);
                } else if(actions_.openReference&&fieldType=="ResRef") {
                    auto* row=new wxBoxSizer(wxHORIZONTAL);row->Add(control,1,wxEXPAND);auto* open=new wxButton(properties_,wxID_ANY,"Open...");row->Add(open,0,wxLEFT,4);grid->Add(row,0,wxEXPAND);
                    open->Bind(wxEVT_BUTTON,[this,control](wxCommandEvent&){try {if(applyPending())actions_.openReference(wxui::toStd(static_cast<wxTextCtrl*>(control)->GetValue()),2009);}catch(const std::exception& e){wxui::showError(this,e);}});
                } else grid->Add(control,0);
            } else box->Add(control,0,wxEXPAND|wxALL,5);
        }
        rows_.push_back({std::move(field),std::move(label),kind,control,std::move(fieldType),std::move(defaultValue),caption});
        if(rows_.back().field=="MarkUp"||rows_.back().field=="MarkDown")control->SetToolTip("Percentage of item cost: 100 means the item cost before trading modifiers.");
        if(kind==Kind::LocalizedRef)control->SetToolTip("String number in dialog.tlk, used when the requested language has no embedded entry. -1 means no TLK reference.");
        if(kind==Kind::LocalizedText)control->SetToolTip("Embedded English text takes precedence over the TLK reference, even when empty. Edit text opens all translations and the Use TLK action.");
        if(rows_.back().field=="Plot"&&(type==2042))control->SetToolTip("Invulnerable takes precedence over Plot when both fields exist. Static objects are always treated as plot.");
    };
    const auto loc=[&](const std::string& field,const std::string& label){const auto* fieldType=(type==2051||type==2025)?"CExoLocString":"";add(field,label+((type==2051||type==2025)?" (English)":" — embedded English"),Kind::LocalizedText,fieldType);add(field,label+((type==2051||type==2025)?" StrRef":" — TLK reference (-1 = none)"),Kind::LocalizedRef,fieldType);};
    add("Tag","Tag",Kind::Value,(type==2051||type==2025)?"CExoString":"");
    if(type==2032||type==2025)loc("LocalizedName","Name");
    else if(type==2042||type==2051)loc("LocName","Name");
    if(type==2042) {
        loc("Description","Description");add("Appearance","Appearance row");add("Plot","Plot",Kind::Flag);add("Static","Static",Kind::Flag);add("Min1HP","Cannot fall below 1 HP",Kind::Flag);add("HP","Maximum hit points");add("CurrentHP","Current hit points");
        add("Locked","Locked",Kind::Flag);add("KeyRequired","Requires a key",Kind::Flag);add("KeyName","Key tag");add("OpenLockDC","Open lock difficulty");add("CloseLockDC","Close lock difficulty");
        add("GenericType","Door type row");add("OpenState","Open state");
    }
    if(type==2032||type==2042) {add("TrapDetectable","Trap detectable",Kind::Flag);add("TrapDisarmable","Trap disarmable",Kind::Flag);add("TrapOneShot","One-shot trap",Kind::Flag);add("TrapType","Trap type");}
    if(type==2032)add("Type","Trigger type");
    if(type==2035) {
        for(const auto* key:{"Active","Positional","Looping","Random","RandomPosition"})add(key,key,Kind::Flag);
        add("Volume","Volume");add("VolumeVrtn","Volume variation");add("MinDistance","Minimum distance");add("MaxDistance","Maximum distance");add("Interval","Interval");add("IntervalVrtn","Interval variation");add("PitchVariation","Pitch variation");add("RandomRangeX","Random range X");add("RandomRangeY","Random range Y");
    }
    if(type==2051) {
        add("BuySellFlag","Shop pages",Kind::StoreMode,"BYTE");
        prices=new wxWrapSizer(wxHORIZONTAL,wxREMOVE_LEADING_SPACES);box->Add(prices,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,6);
        add("MarkUp","Buy markup (%)",Kind::Value,"INT","0");add("MarkDown","Sell markdown (%)",Kind::Value,"INT","0");
        rows_.back().control->SetToolTip("Percentage of item value paid when the player sells to the merchant. The buy-page preview does not simulate player sales.");prices=nullptr;
        grid=new wxFlexGridSizer(2,FromDIP(6),FromDIP(8));grid->AddGrowableCol(1);box->Add(grid,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,6);
    }
    if(type==2025) {
        add("BaseItem","Base item row",Kind::Value,"INT","30");add("StackSize","Starting quantity",Kind::Value,"WORD","1");
        add("AddCost","Value (credits)",Kind::Value,"DWORD","0");
        rows_.back().control->SetToolTip("Item value before shop markup and markdown. Non-plot items are worth at least one credit; plot items are worth zero.");
        add("ModelVariation","Model variation",Kind::Value,"BYTE","1");
        add("TextureVar","Texture variation",Kind::Value,"BYTE","1");
        rows_.back().control->SetToolTip("Used by body-variation items (ModelType 1 in baseitems.2da).");
        add("Charges","Starting charges",Kind::Value,"BYTE","50");
        rows_.back().control->SetToolTip("Starting charge pool. The item's activation property determines how many charges each use consumes.");
        add("MaxCharges","Maximum charges",Kind::Value,"BYTE","50");
        add("Upgrades","Installed upgrades (bitmask)",Kind::Value,"DWORD","0");
        rows_.back().control->SetToolTip("Each set bit enables properties requiring that upgrade row. Zero means none installed.");
        if(game_==neomdl::model::GameVersion::Kotor2) {
            add("UpgradeLevel","Upgrade compatibility level",Kind::Value,"BYTE","0");
        }
        loc("DescIdentified","Description");
        add("Plot","Plot",Kind::Flag,"BYTE","0");add("Dropable","Droppable",Kind::Flag,"BYTE","0");
        add("NonEquippable","Cannot equip",Kind::Flag,"BYTE","0");
    }
    if(type==2042)add("Conversation","Conversation");
    std::vector<std::string> scripts;
    if(type==2042)scripts={"OnClosed","OnDamaged","OnDeath","OnDisarm","OnHeartbeat","OnLock","OnMeleeAttacked","OnOpen","OnSpellCastAt","OnUnlock","OnUserDefined","OnDialog","OnTrapTriggered"};
    if(type==2042)scripts.push_back("OnFailToOpen");
    if(type==2042)scripts.push_back("OnClick");
    if(type==2032)scripts={"ScriptHeartbeat","ScriptOnEnter","ScriptOnExit","ScriptUserDefine","OnTrapTriggered","OnDisarm","OnClick"};
    if(type==2051)scripts={"OnOpenStore"};
    for(const auto& name:scripts)add(name,name,Kind::Value,type==2051?"CResRef":"");
    if(type!=2051&&type!=2025) {auto* note=new wxStaticText(properties_,wxID_ANY,"Only fields present in the template are enabled. Other fields and translations are available through View GFF.");note->Wrap(FromDIP(300));box->Add(note,0,wxEXPAND|wxALL,6);}
    properties_->Layout();
}
void BlueprintPanel::open(std::uint16_t type,neomdl::model::GameVersion game,const std::string& title,const neogff::GffStruct& root,neomdl::ResourceResolver resolver,std::shared_ptr<neomdl::GameResourceSession> session,std::shared_ptr<neoshared::bif::LooseArchiveCatalog> catalog,const std::filesystem::path& directory) {
    if(type_!=type||game_!=game) {type_=type;game_=game;if(type==2051||type==2025)buildProperties(type);else {for(auto& r:rows_)if(auto* text=dynamic_cast<wxTextCtrl*>(r.control))text->DiscardEdits();rows_.clear();}preview_->clear();itemPreview_->clear();}
    preview_->clear();previewStatus_->SetLabel("Choose Game resources to load this merchant's preview.");previewStatus_->Show();
    session_=std::move(session);catalog_=std::move(catalog);directory_=directory;source_->SetLabel(wxui::toWx(title+actions_.sourceNote));
    const bool object=type!=2051&&type!=2025;split_->Show(!object);
    if(object) {
        if(!object_||object_->type()!=type) {
            if(object_) {object_->clear();GetSizer()->Detach(object_);object_->Destroy();}
            object_=createBlueprintControls(this,type,actions_.edit,actions_.mutate);GetSizer()->Add(object_,1,wxEXPAND|wxALL,4);
        }
        object_->setOpenReference(actions_.openReference);object_->setEmbedded(embedded_,actions_.embeddedItem);object_->setResourceContext(session_,catalog_,directory_);object_->Show();object_->Enable();object_->open(root,resolver,game);
    } else if(object_) {object_->clear();object_->Hide();}
    itemProperties_->Show(type==2025);
    if(type==2025)itemProperties_->setResources(resolver,session_?session_->installation()->tlkPath:std::filesystem::path{},game);
    const bool store=type==2051,item=type==2025;stockPage_->Show(store);previewPage_->Show(store);itemPreview_->Show(item);
    itemFields_->SetLabel(embedded_?"Edit item...":"Edit UTI fields");
    if(store)stock_->setResources(resolver,session_?neoshared::game::findExistingPathCaseInsensitive(session_->installation()->installPath/"dialog.tlk"):std::filesystem::path{},game);
    if(!store&&!item&&split_->IsSplit())split_->Unsplit(previews_);
    if((store||item)&&!split_->IsSplit()) {previews_->Show();split_->SplitVertically(details_,previews_,FromDIP(400));}
    details_->Layout();details_->FitInside();
    itemPreview_->setContext(session_?session_->installation()->tlkPath:std::filesystem::path{},game);
    add_->Enable(bool(session_));
    refresh(root,std::move(resolver));if(store&&session_)loadPreview();previews_->Layout();Layout();Show();Raise();
}
void BlueprintPanel::refresh(const neogff::GffStruct& root,neomdl::ResourceResolver resolver,bool itemsChanged) {
    root_=&root;resolver_=std::move(resolver);
    if(type_!=2051&&type_!=2025) {
        if(type_==2044&&itemsChanged)static_cast<ObjectEditor*>(object_)->refreshItems(resolver_);
        if(type_==2027&&itemsChanged)object_->open(root,resolver_,game_);else object_->refresh(root,resolver_);
        return;
    }
    const bool charged=type_==2025&&usesCharges(root);
    for(auto& row:rows_) {
        if((type_==2042)&&(row.field=="Plot"||row.field=="Invulnerable"))
            row.field=dynamic_cast<const neogff::GffByteField*>(root.GetFieldByLabel("Invulnerable"))?"Invulnerable":"Plot";
        const auto* field=root.GetFieldByLabel(row.field);row.control->Enable(field!=nullptr||!row.fieldType.empty());
        if(type_==2025) {
            if(row.field=="Charges"||row.field=="MaxCharges") {row.caption->Show(charged);row.control->Show(charged);}
            // These defaults depend on another field in LoadDataFromGff.
            if(!field&&row.field=="MaxCharges")field=root.GetFieldByLabel("Charges");
            if(!field&&row.field=="ModelVariation")field=root.GetFieldByLabel("ModelPart1");
            if(!field&&row.field=="UpgradeLevel")field=root.GetFieldByLabel("Upgrades");
            if(!field&&row.field=="DescIdentified")field=root.GetFieldByLabel("Description");
        }
        if(row.kind==Kind::Flag)static_cast<wxCheckBox*>(row.control)->SetValue(field?std::stoul(field->GetString())!=0:row.defaultValue=="1");
        else if(row.kind==Kind::StoreMode) {const int mode=field?std::stoi(field->GetString()):3;static_cast<wxChoice*>(row.control)->SetSelection(mode>=1&&mode<=3?mode-1:wxNOT_FOUND);}
        else {
            auto* text=static_cast<wxTextCtrl*>(row.control);if(text->IsModified())continue;std::string value=row.defaultValue;
            if(row.kind==Kind::LocalizedText) {const auto* loc=static_cast<const neogff::GffLocalizedStringField*>(field);if(loc)value=neogff::decodeGffText(loc->GetStringById(0));}
            else if(row.kind==Kind::LocalizedRef) {const auto* loc=static_cast<const neogff::GffLocalizedStringField*>(field);value=loc&&loc->strref!=0xffffffffu?std::to_string(loc->strref):"-1";}
            else if(field)value=neogff::decodeGffText(field->GetString());
            if(type_==2025&&row.field=="ModelVariation"&&!root.GetFieldByLabel("ModelVariation")&&value=="0")value="1";
            if(type_==2025&&row.field=="UpgradeLevel"&&!root.GetFieldByLabel("UpgradeLevel"))value=std::to_string(std::stoul(value)&255u);
            text->ChangeValue(wxui::toWx(value));text->DiscardEdits();
        }
    }
    const auto selected=stock_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);stock_->clearItems();
    if(type_==2051)if(const auto* list=inventory(root))for(std::size_t i=0;i<list->count();++i) {const auto& item=*list->GetStruct(i);const auto* ref=item.GetFieldByLabel("InventoryRes");const auto* flag=static_cast<const neogff::GffByteField*>(item.GetFieldByLabel("Infinite"));if(embedded_)stock_->appendItem("embedded_item_"+std::to_string(i),item,flag&&flag->value);else stock_->appendItem(ref?ref->GetString():"(missing InventoryRes)",flag&&flag->value);}
    if(selected>=0&&selected<stock_->GetItemCount())stock_->SetItemState(selected,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
    selectStock(selected<stock_->GetItemCount()?int(selected):-1);
    if(type_==2051)try {preview_->setStore(root,resolver_,int(selected),embedded_);}catch(const std::exception& e){preview_->clear();previewStatus_->SetLabel(wxui::toWx(e.what()));previewStatus_->Show();previewPage_->Layout();}
    if(type_==2025) {itemProperties_->refresh(root);properties_->Layout();details_->Layout();details_->FitInside();itemPreview_->refreshItem();}
}
bool BlueprintPanel::commit(std::size_t index) {
    try {
        auto& row=rows_[index];std::string value,path=row.field;
        if(row.kind==Kind::Flag)value=static_cast<wxCheckBox*>(row.control)->GetValue()?"1":"0";
        else if(row.kind==Kind::StoreMode)value=std::to_string(static_cast<wxChoice*>(row.control)->GetSelection()+1);
        else {auto* text=static_cast<wxTextCtrl*>(row.control);value=wxui::toStd(text->GetValue());
            if(row.kind==Kind::LocalizedRef)path+="(strref)";else if(row.kind==Kind::LocalizedText)path+="(lang0)";
        }
        actions_.edit(path,row.fieldType,value,row.label);
        if(auto* text=dynamic_cast<wxTextCtrl*>(row.control))text->DiscardEdits();
        return true;
    } catch(const std::exception& e){wxui::showError(this,e);return false;}
}
void BlueprintPanel::selectStock(int index) {
    const bool selected=index>=0;duplicate_->Enable(selected);remove_->Enable(selected);infinite_->Enable(selected);
    const auto* item=selected?inventory(*root_)->GetStruct(index):nullptr;const auto* ref=item?item->GetFieldByLabel("InventoryRes"):nullptr;itemFields_->Enable(embedded_?selected:ref&&!ref->GetString().empty());
    const auto* flag=item?static_cast<const neogff::GffByteField*>(item->GetFieldByLabel("Infinite")):nullptr;infinite_->SetValue(flag&&flag->value);
    stock_->SetToolTip(selected&&(embedded_||ref)?wxui::toWx(stock_->itemDetails(embedded_?"embedded_item_"+std::to_string(index):ref->GetString(),flag&&flag->value)):wxString{});
    preview_->selectInventory(index);
}
void BlueprintPanel::addItem() {
    wxDialog dialog(this,wxID_ANY,"Add shop inventory item",wxDefaultPosition,FromDIP(wxSize(960,640)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);auto* box=new wxBoxSizer(wxVERTICAL);
    auto* picker=new ObjectPalette(&dialog,true);picker->setResources(session_,catalog_,directory_);box->Add(picker,1,wxEXPAND|wxALL,6);box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALIGN_RIGHT|wxALL,6);dialog.SetSizer(box);
    auto* ok=static_cast<wxButton*>(dialog.FindWindow(wxID_OK));ok->SetLabel("Add item");ok->Disable();picker->Bind(EVT_BLUEPRINT_SELECTION_CHANGED,[ok,picker](wxCommandEvent&){ok->Enable(picker->selectedType()==2025);});
    if(dialog.ShowModal()==wxID_OK)actions_.addItem(picker->selectedBlueprint(),picker->selectedResources());
}
void BlueprintPanel::loadPreview() {
    try {
        neomdl::ResourceLoadScope loading(neomdl::resourceLoadJob());
        const auto& install=*session_->installation();const auto path=neoshared::game::findExistingPathCaseInsensitive(install.installPath/"dialog.tlk");
        const auto game=neoshared::game::gameIdFromString(install.id).value()==neoshared::game::GameId::Kotor1?neomdl::model::GameVersion::Kotor1:neomdl::model::GameVersion::Kotor2;
        preview_->load(game==neomdl::model::GameVersion::Kotor1?"store":"store_p",resolver_,path,game);preview_->setStore(*root_,resolver_,int(stock_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED)),embedded_);
        previewStatus_->Hide();
    } catch(const std::exception& e){preview_->clear();previewStatus_->SetLabel(wxui::toWx(e.what()));previewStatus_->Show();wxui::showError(this,e);}
    previewPage_->Layout();
}
bool BlueprintPanel::applyPending() {
    if(object_&&!object_->applyPending())return false;
    for(std::size_t i=0;i<rows_.size();++i)if(auto* text=dynamic_cast<wxTextCtrl*>(rows_[i].control))
        if(text->IsModified()&&!commit(i))return false;
    return true;
}
void BlueprintPanel::clear() {for(auto& row:rows_)if(auto* text=dynamic_cast<wxTextCtrl*>(row.control))text->DiscardEdits();root_=nullptr;itemProperties_->clear();preview_->clear();itemPreview_->clear();if(object_)object_->clear();Hide();}
void BlueprintPanel::setSaveLabel(const std::string& label) {save_->SetLabel(wxui::toWx(label));}
void BlueprintPanel::setHistory(bool undo,bool redo) {undo_->Enable(undo);redo_->Enable(redo);}
void BlueprintPanel::showInventory() {if(type_==2027||type_==2044)static_cast<ObjectEditor*>(object_)->showInventory();else if(type_==2051)stock_->SetFocus();}
void BlueprintPanel::selectInventory(std::size_t index) {stock_->SetItemState(long(index),wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);stock_->EnsureVisible(long(index));}

BlueprintEditor::BlueprintEditor(wxWindow* parent,Actions actions)
    :wxDialog(parent,wxID_ANY,"Blueprint",wxDefaultPosition,parent->FromDIP(wxSize(1120,720)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER) {
    auto fields=std::move(actions.fields);actions.fields=[this,fields=std::move(fields)]{clear();fields();};
    panel_=new BlueprintPanel(this,std::move(actions));auto* box=new wxBoxSizer(wxVERTICAL);box->Add(panel_,1,wxEXPAND);SetSizer(box);
    Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent& event){if(applyPending())clear();event.Veto();});
}
void BlueprintEditor::open(std::uint16_t type,neomdl::model::GameVersion game,const std::string& title,const neogff::GffStruct& root,
    neomdl::ResourceResolver resolver,std::shared_ptr<neomdl::GameResourceSession> session,
    std::shared_ptr<neoshared::bif::LooseArchiveCatalog> catalog,const std::filesystem::path& directory) {
    SetTitle(wxui::toWx(title));panel_->open(type,game,title,root,std::move(resolver),std::move(session),std::move(catalog),directory);Show();Raise();
}

}
