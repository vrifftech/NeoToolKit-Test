#include "ItemProperties.hpp"
#include "NeoWxUi.hpp"
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/listbox.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <algorithm>

namespace neotoolkit {
namespace {
using namespace neogff;
unsigned number(const GffStruct& row,const char* name,unsigned initial=0) {const auto* f=row.GetFieldByLabel(name);return f?unsigned(std::stoul(f->GetString())):initial;}
const GffList* properties(const GffStruct& root) {return dynamic_cast<const GffList*>(root.GetFieldByLabel("PropertiesList"));}
bool component(const GffStruct& row) {const auto slot=number(row,"PropUpgrade",255);return slot>=1&&slot<=6;}
void put(GffStruct& row,const char* name,const char* type,unsigned value) {
    auto replacement=createField(name,type,std::to_string(value));
    for(auto& f:row.allFields())if(f->GetLabel()==name) {f=std::move(replacement);return;}
    row.AddField(std::move(replacement));
}
std::string caption(neomdl::detail::AreaLoadTables& tables,const neotlk::TlkLookup& tlk,const std::string& table,unsigned id) {
    const auto& data=tables.table(table);int ref=-1;std::string label;
    if(neomdl::engine2da::getInt(data,int(id),"Name",ref)&&ref>=0) {
        const auto text=tlk.resolveKotor(unsigned(ref));
        if(!text)throw std::runtime_error(table+".2da row "+std::to_string(id)+" refers to missing TLK string "+std::to_string(ref));
        label=*text;
    } else neomdl::engine2da::getString(data,int(id),"Label",label);
    return std::to_string(id)+(label.empty()?"":": "+label);
}
class PropertyDialog final : public wxDialog {
    struct Choice {wxChoice* control{};std::vector<unsigned> values;unsigned value() const {return values.at(std::size_t(control->GetSelection()));}};
public:
    PropertyDialog(wxWindow* parent,neomdl::detail::AreaLoadTables& tables,const neotlk::TlkLookup& tlk,const GffStruct* source)
        :wxDialog(parent,wxID_ANY,source?"Edit item property":"Add item property",wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),tables_(tables),tlk_(tlk),new_(source==nullptr) {
        if(source)row_.reset(static_cast<GffStruct*>(source->Clone().release()));else {row_=std::make_unique<GffStruct>();row_->typeid_=0;}
        auto* box=new wxBoxSizer(wxVERTICAL);auto* grid=new wxFlexGridSizer(2,6,8);grid->AddGrowableCol(1);
        const char* labels[]={"Property","Subtype","Magnitude / use cost","Parameter","Required upgrade"};
        const char* tips[]={"Property type from itempropdef.2da.","Subtype selected from this property's SubTypeResRef table.","Value in this property's cost table. For activation properties this controls charges or uses; it is not the item's price.","Parameter selected from the property or subtype's parameter table.","Required bit in the item's Upgrades mask. None makes the property available without an installed upgrade bit."};
        for(unsigned i=0;i<5;++i) {grid->Add(new wxStaticText(this,wxID_ANY,labels[i]),0,wxALIGN_CENTER_VERTICAL);choices_[i].control=new wxChoice(this,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(340,-1)));choices_[i].control->SetToolTip(tips[i]);grid->Add(choices_[i].control,0,wxEXPAND);}
        fill(choices_[0],"itempropdef",number(*row_,"PropertyName"),65535);
        choices_[4].control->Append("None");choices_[4].values.push_back(255);
        for(unsigned i=0;i<32;++i) {choices_[4].control->Append(wxui::toWx("Upgrade bit "+std::to_string(i)));choices_[4].values.push_back(i);}
        choose(choices_[4],number(*row_,"UpgradeType",255));
        update(false);
        choices_[0].control->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){changed(true);});
        choices_[1].control->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){changed(false);});
        box->Add(grid,1,wxALL|wxEXPAND,12);box->Add(CreateButtonSizer(wxOK|wxCANCEL),0,wxALL|wxALIGN_RIGHT,8);SetSizerAndFit(box);SetMinSize(GetSize());
        Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {save();EndModal(wxID_OK);}catch(const std::exception& e){wxui::showError(this,e);}},wxID_OK);
    }
    std::unique_ptr<GffStruct> take() {return std::move(row_);}
private:
    void choose(Choice& choice,unsigned value) {
        const auto found=std::find(choice.values.begin(),choice.values.end(),value);
        if(found==choice.values.end()) {choice.control->Append(wxui::toWx("Stored ID "+std::to_string(value)));choice.values.push_back(value);choice.control->SetSelection(int(choice.values.size()-1));}
        else choice.control->SetSelection(int(found-choice.values.begin()));
    }
    void fill(Choice& choice,const std::string& table,unsigned stored,unsigned maximum) {
        choice.control->Clear();choice.values.clear();choice.control->Enable(!table.empty());
        if(!table.empty()) {
            const auto& data=tables_.table(table);
            for(std::size_t i=0;i<data.rowCount()&&i<=maximum;++i) {choice.control->Append(wxui::toWx(caption(tables_,tlk_,table,unsigned(i))));choice.values.push_back(unsigned(i));}
        }
        if(table.empty()) {choice.control->Append("Not applicable");choice.values.push_back(stored);choice.control->SetSelection(0);}
        else choose(choice,stored);
    }
    void update(bool newType) {
        const auto type=choices_[0].value();const auto& defs=tables_.table("itempropdef");std::string sub;
        neomdl::engine2da::getString(defs,int(type),"SubTypeResRef",sub);sub=neomdl::resourceKey(sub);
        fill(choices_[1],sub,newType?0:number(*row_,"Subtype"),65535);
        updateParameter(newType);
        cost_=-1;const bool cost=neomdl::engine2da::getInt(defs,int(type),"CostTableResRef",cost_);
        fill(choices_[2],cost?neomdl::resourceKey(tables_.cell("iprp_costtable",unsigned(cost_),"Name",true)):"",newType?(cost?0:65535):number(*row_,"CostValue",cost?0:65535),65535);
    }
    void updateParameter(bool reset) {
        const auto type=choices_[0].value();const auto& defs=tables_.table("itempropdef");param_=-1;
        bool present=neomdl::engine2da::getInt(defs,int(type),"Param1ResRef",param_);
        if(!present) {
            std::string sub;if(neomdl::engine2da::getString(defs,int(type),"SubTypeResRef",sub))present=neomdl::engine2da::getInt(tables_.table(neomdl::resourceKey(sub)),int(choices_[1].value()),"Param1ResRef",param_);
        }
        fill(choices_[3],present?neomdl::resourceKey(tables_.cell("iprp_paramtable",unsigned(param_),"TableResRef",true)):"",reset?(present?0:255):number(*row_,"Param1Value",present?0:255),255);
    }
    void changed(bool type) {
        try {if(type)update(true);else updateParameter(true);FindWindow(wxID_OK)->Enable();}
        catch(const std::exception& e){FindWindow(wxID_OK)->Disable();wxui::showError(this,e);}
    }
    void save() {
        const auto type=choices_[0].value(),subtype=choices_[1].value(),cost=choices_[2].value();
        const bool changedType=type!=number(*row_,"PropertyName");
        const bool changedSubtype=subtype!=number(*row_,"Subtype");
        const bool changedCost=cost!=number(*row_,"CostValue",cost_>=0?0:65535);
        const auto update=[&](const char* name,const char* format,unsigned value,bool changed) {if(new_||changedType||changed)put(*row_,name,format,value);};
        update("PropertyName","WORD",type,false);
        update("Subtype","WORD",choices_[1].control->IsEnabled()?subtype:0,changedSubtype);
        update("CostTable","BYTE",cost_>=0?unsigned(cost_):0,changedCost);
        update("CostValue","WORD",cost_>=0?cost:65535,changedCost);
        const auto parameter=choices_[3].value();
        const bool changedParameter=parameter!=number(*row_,"Param1Value",param_>=0?0:255);
        update("Param1","BYTE",param_>=0?unsigned(param_):0,changedParameter||changedSubtype);
        update("Param1Value","BYTE",param_>=0?parameter:255,changedParameter||changedSubtype);
        update("UpgradeType","BYTE",choices_[4].value(),choices_[4].value()!=number(*row_,"UpgradeType",255));
        if(changedType||changedSubtype||changedCost) {
            auto& fields=row_->allFields();
            fields.erase(std::remove_if(fields.begin(),fields.end(),[](const auto& f){return f->GetLabel()=="UsesPerDay"||f->GetLabel()=="Useable";}),fields.end());
        }
    }
    neomdl::detail::AreaLoadTables& tables_;const neotlk::TlkLookup& tlk_;
    Choice choices_[5];std::unique_ptr<GffStruct> row_;int cost_{-1},param_{-1};bool new_{};
};
}
ItemProperties::ItemProperties(wxWindow* parent,BlueprintControls::Mutate mutate,std::function<bool()> apply):wxPanel(parent),mutate_(std::move(mutate)),apply_(std::move(apply)) {
    auto* box=new wxBoxSizer(wxVERTICAL);auto* title=new wxStaticText(this,wxID_ANY,"Effects / item properties");title->SetFont(title->GetFont().Bold());box->Add(title,0,wxALL,5);
    list_=new wxListBox(this,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(-1,145)));box->Add(list_,1,wxALL|wxEXPAND,4);
    auto* buttons=new wxBoxSizer(wxHORIZONTAL);add_=new wxButton(this,wxID_ANY,"Add property...");edit_=new wxButton(this,wxID_ANY,"Edit...");duplicate_=new wxButton(this,wxID_ANY,"Duplicate");remove_=new wxButton(this,wxID_ANY,"Remove");
    int action=0;for(auto* button:{add_,edit_,duplicate_,remove_}) {buttons->Add(button,0,wxALL,3);button->Bind(wxEVT_BUTTON,[this,action](wxCommandEvent&){try {if(apply_())change(action);}catch(const std::exception& e){wxui::showError(this,e);}});++action;}
    box->Add(buttons,0);status_=new wxStaticText(this,wxID_ANY,"");box->Add(status_,0,wxALL|wxEXPAND,4);SetSizer(box);
    list_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent&){select();});
    list_->SetToolTip("Item effects and activation properties. Installed component properties retain their slot provenance and are available in View GFF.");
}
void ItemProperties::setResources(neomdl::ResourceResolver resolver,const std::filesystem::path& talk,neomdl::model::GameVersion game) {
    k2_=game==neomdl::model::GameVersion::Kotor2;tables_={std::move(resolver),{}};tlk_.clear();ready_=false;status_->SetLabel("");
    try {if(talk.empty())throw std::runtime_error("Choose Game resources to edit table-driven item properties.");tlk_.load(talk);tables_.table("itempropdef");ready_=true;}
    catch(const std::exception& e){status_->SetLabel(wxui::toWx(e.what()));status_->Wrap(FromDIP(420));}
}
void ItemProperties::refresh(const GffStruct& root) {
    root_=&root;const auto selected=list_->GetSelection();list_->Clear();const auto* entries=properties(root);
    if(entries)for(const auto& row:entries->allStructs()) {
        const auto type=number(*row,"PropertyName");std::string title="Property ID "+std::to_string(type);
        if(ready_)try {title=caption(tables_,tlk_,"itempropdef",type);}catch(const std::exception& e){status_->SetLabel(wxui::toWx(e.what()));}
        title+=" [subtype "+std::to_string(number(*row,"Subtype"))+", value "+std::to_string(number(*row,"CostValue"))+"]";
        if(k2_&&component(*row))title+=" [component slot "+std::to_string(number(*row,"PropUpgrade")-1)+"]";
        list_->Append(wxui::toWx(title));
    }
    if(selected>=0&&selected<int(list_->GetCount()))list_->SetSelection(selected);
    select();status_->Wrap(FromDIP(420));Layout();
}
void ItemProperties::select() {
    const auto index=list_->GetSelection();const bool selected=index!=wxNOT_FOUND;
    const bool editable=selected&&!(k2_&&component(*properties(*root_)->GetStruct(std::size_t(index))));
    add_->Enable(ready_);edit_->Enable(editable&&ready_);duplicate_->Enable(editable);remove_->Enable(editable);
}
void ItemProperties::change(int action) {
    auto index=list_->GetSelection();const auto* entries=properties(*root_);std::unique_ptr<GffStruct> replacement;
    if(action<2) {PropertyDialog dialog(this,tables_,tlk_,action==1?entries->GetStruct(std::size_t(index)):nullptr);if(dialog.ShowModal()!=wxID_OK)return;replacement=dialog.take();}
    mutate_([&](GffModel& model) {
        if(!model.gff().GetFieldByLabel("PropertiesList"))model.addField("","PropertiesList","List");
        auto& list=static_cast<GffList&>(*model.gff().GetFieldByLabel("PropertiesList"));
        if(action==0) {list.AddStruct(std::move(replacement));index=int(list.count())-1;}
        else if(action==1)list.allStructs().at(std::size_t(index))=std::move(replacement);
        else if(action==2) {list.AddStruct(std::unique_ptr<GffStruct>(static_cast<GffStruct*>(list.GetStruct(std::size_t(index))->Clone().release())));index=int(list.count())-1;}
        else list.DeleteStruct(unsigned(index));
        model.gff().dirty(true);
    },action==0?"Add item property":action==1?"Edit item property":action==2?"Duplicate item property":"Remove item property");
    refresh(*root_);if(index>=0&&index<int(list_->GetCount()))list_->SetSelection(index);select();
}
void ItemProperties::clear() {root_=nullptr;list_->Clear();ready_=false;select();}
}
