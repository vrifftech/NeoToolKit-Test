#include "CreatureLists.hpp"
#include "CreatureTooltips.hpp"
#include "ItemData.hpp"
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textdlg.h>
#include <algorithm>

namespace neotoolkit {
namespace {
const char* paths[]={"SkillList","ClassList","FeatList","KnownList0","SpecAbilityList","Equip_ItemList","ItemList","SWVarTable\\BitArray","SWVarTable\\ByteArray"};
const char* skills[]={"Computer Use","Demolitions","Stealth","Awareness","Persuade","Repair","Security","Treat Injury"};
const std::vector<std::pair<unsigned,const char*>> slots={
    {1,"Head"},{2,"Armor"},{8,"Hands"},{16,"Right hand"},{32,"Left hand"},
    {128,"Left arm"},{256,"Right arm"},{512,"Implant"},{1024,"Belt"},
    {16384,"Creature weapon 1"},{32768,"Creature weapon 2"},{65536,"Creature weapon 3"},
    {131072,"Creature armor"},{4,"Legacy boots"},{64,"Legacy left ring"},{262144,"Alternate right hand (K2)"},{524288,"Alternate left hand (K2)"}};
}

CreatureLists::CreatureLists(wxWindow* parent,ObjectEditor::Mutate mutate):wxPanel(parent),mutate_(std::move(mutate)) {
    auto* box=new wxBoxSizer(wxVERTICAL);auto* toolbar=new wxBoxSizer(wxHORIZONTAL);
    kind_=new wxChoice(this,wxID_ANY);
    for(const auto* title:{"Skills","Classes","Feats","Force powers","Special abilities","Equipment","Inventory","Local booleans","Local numbers"})kind_->Append(title);
    kind_->SetSelection(0);toolbar->Add(kind_,0,wxALL,4);
    kind_->SetToolTip("Choose which creature list to edit: skills, classes, feats, Force powers, special abilities, equipment, inventory or initial local script variables.");
    class_=new wxChoice(this,wxID_ANY);toolbar->Add(class_,1,wxALL,4);class_->Hide();box->Add(toolbar,0,wxEXPAND);
    class_->SetToolTip("Choose the class whose known Force powers you are editing. Each class stores its own power list.");
    grid_=new wxGrid(this,wxID_ANY);grid_->CreateGrid(0,0);grid_->SetRowLabelSize(FromDIP(115));grid_->SetColLabelSize(FromDIP(30));
    box->Add(grid_,1,wxEXPAND|wxALL,4);
    auto* buttons=new wxBoxSizer(wxHORIZONTAL);add_=new wxButton(this,wxID_ANY,"Add");remove_=new wxButton(this,wxID_ANY,"Remove");
    add_->SetToolTip("Add an entry to the selected list. Complete its fields to choose the intended class, ability or item.");
    buttons->Add(add_,0,wxALL,4);buttons->Add(remove_,0,wxALL,4);box->Add(buttons);
    item_=new wxButton(this,wxID_ANY,"Edit item...");buttons->Add(item_,0,wxALL,4);
    item_->SetToolTip("Open the selected item's properties. Full item records edit this creature's copy; referenced items open their UTI template.");
    item_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {if(applyPending())editItem_(path()+"\\"+std::to_string(grid_->GetGridCursorRow()));}catch(const std::exception& e){wxui::showError(this,e);}});
    status_=new wxStaticText(this,wxID_ANY,"");status_->Wrap(FromDIP(420));box->Add(status_,0,wxEXPAND|wxALL,4);SetSizer(box);
    const auto tooltips=[this](wxWindow* window,bool rows,bool columns) {
        window->Bind(wxEVT_MOTION,[this,window,rows,columns](wxMouseEvent& event) {
            int x,y;grid_->CalcUnscrolledPosition(event.GetX(),event.GetY(),&x,&y);
            const int row=rows?grid_->YToRow(y):wxNOT_FOUND,col=columns?grid_->XToCol(x):wxNOT_FOUND;
            wxString text;
            if(kind_->GetSelection()==0&&row>=0&&row<8)text=wxui::toWx(creatureSkillTooltip(row));
            else if(col>=0&&col<int(columns_.size()))text=embedded_&&(kind_->GetSelection()==5||kind_->GetSelection()==6)?wxui::toWx(columns_[col].field.empty()?"Equipment slot for this embedded item.":"Edit the embedded item's "+columns_[col].title+". Edit item opens all authoring properties."):wxui::toWx(creatureColumnTooltip(kind_->GetSelection(),col));
            if(window->GetToolTipText()!=text)window->SetToolTip(text);
            event.Skip();
        });
    };
    tooltips(grid_->GetGridWindow(),true,true);
    tooltips(grid_->GetGridRowLabelWindow(),true,false);
    tooltips(grid_->GetGridColLabelWindow(),false,true);
    kind_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){
        const auto selected=kind_->GetSelection();kind_->SetSelection(kindSelection_);
        if(!applyPending())return;
        kindSelection_=selected;kind_->SetSelection(selected);selectList();
    });
    class_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){
        const auto selected=class_->GetSelection();class_->SetSelection(classSelection_);
        if(!applyPending())return;
        classSelection_=selected;class_->SetSelection(selected);refresh(*root_);
    });
    add_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {if(applyPending())add();}catch(const std::exception& e){wxui::showError(this,e);}});
    remove_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {if(applyPending())remove();}catch(const std::exception& e){wxui::showError(this,e);}});
    grid_->Bind(wxEVT_GRID_CELL_CHANGING,[this](wxGridEvent& event){try {validate(event.GetRow(),event.GetCol(),event.GetString());invalid_=false;event.Skip();}catch(const std::exception& e){invalid_=true;event.Veto();wxui::showError(this,e);}});
    grid_->Bind(wxEVT_GRID_CELL_CHANGED,[this](wxGridEvent& event){try {
        const auto row=event.GetRow(),col=event.GetCol();const auto value=validate(row,col,grid_->GetCellValue(row,col));auto column=columns_.at(col);const auto parent=path();
        if(embedded_&&column.type=="ResRef")column.field=storedItemReference(*list()->GetStruct(row))->GetLabel();
        if(kind_->GetSelection()>=7) {
            const bool bits=kind_->GetSelection()==7;const auto word=bits?row/32:row;
            change([&](neogff::GffModel& model) {
                if(!model.gff().GetFieldByLabel("SWVarTable"))model.addField("","SWVarTable","Struct");
                if(!model.gff().GetFieldByLabel(parent))model.addField("SWVarTable",bits?"BitArray":"ByteArray","List");
                auto& entries=static_cast<neogff::GffList&>(*model.gff().GetFieldByLabel(parent));
                while(entries.count()<=std::size_t(word)) {auto item=std::make_unique<neogff::GffStruct>();item->AddField(neogff::createField("Variable",bits?"DWORD":"BYTE","0"));entries.AddStruct(std::move(item));}
                const auto field=parent+"\\"+std::to_string(word)+"\\Variable";std::uint32_t stored=0;
                if(const auto* f=model.gff().GetFieldByLabel(field))stored=std::uint32_t(std::stoul(f->GetString()));
                const auto next=bits?((stored&~(1u<<(row%32)))|(std::uint32_t(std::stoul(value))<<(row%32))):std::uint32_t(std::stoul(value));
                editBlueprintField(model,field,bits?"DWORD":"BYTE",std::to_string(next));
            },"Edit initial local variable");
            invalid_=false;event.Skip();return;
        }
        change([=](neogff::GffModel& model){
            if(!model.gff().GetFieldByLabel(parent)) {
                const auto slash=parent.find_last_of('\\');model.addField(slash==std::string::npos?std::string{}:parent.substr(0,slash),paths[kind_->GetSelection()],"List");
            }
            auto& entries=static_cast<neogff::GffList&>(*model.gff().GetFieldByLabel(parent));
            // Skill IDs are list positions; materialize preceding ranks without moving them.
            while(entries.count()<=std::size_t(row)) {auto item=std::make_unique<neogff::GffStruct>();item->typeid_=0;item->AddField(std::make_unique<neogff::GffByteField>("Rank",0));entries.AddStruct(std::move(item));}
            if(column.field.empty()) {entries.GetStruct(row)->typeid_=std::uint32_t(std::stoul(value));model.gff().dirty(true);}
            else editBlueprintField(model,parent+"\\"+std::to_string(row)+"\\"+column.field,column.type,value);
        },"Edit creature "+column.title);
        invalid_=false;
    }catch(const std::exception& e){invalid_=true;wxui::showError(this,e);}event.Skip();});
    selectList();
}

void CreatureLists::setResources(neomdl::ResourceResolver resolver,neomdl::model::GameVersion game) {
    tables_={std::move(resolver),{}};game_=game;root_=nullptr;selectList();
}

std::string CreatureLists::path() const {
    return kind_->GetSelection()==3?"ClassList\\"+std::to_string(class_->GetSelection())+"\\KnownList0":paths[kind_->GetSelection()];
}
const neogff::GffList* CreatureLists::list() const {
    if(!root_)return nullptr;
    if(kind_->GetSelection()==3) {
        const auto* classes=dynamic_cast<const neogff::GffList*>(root_->GetFieldByLabel("ClassList"));
        return classes&&class_->GetSelection()!=wxNOT_FOUND?dynamic_cast<const neogff::GffList*>(classes->GetStruct(class_->GetSelection())->GetFieldByLabel("KnownList0")):nullptr;
    }
    if(kind_->GetSelection()>=7) {
        const auto* variables=dynamic_cast<const neogff::GffStruct*>(root_->GetFieldByLabel("SWVarTable"));
        return variables?dynamic_cast<const neogff::GffList*>(variables->GetFieldByLabel(kind_->GetSelection()==7?"BitArray":"ByteArray")):nullptr;
    }
    return dynamic_cast<const neogff::GffList*>(root_->GetFieldByLabel(path()));
}

void CreatureLists::showInventory() {if(applyPending()) {kind_->SetSelection(6);selectList();}}
void CreatureLists::selectList() {
    invalid_=false;grid_->DisableCellEditControl();columns_.clear();
    switch(kind_->GetSelection()) {
    case 0:columns_={{"Rank","Rank","BYTE","0",{},0,127}};break;
    case 1:columns_={{"Class","Class","INT","0","classes",0,255},{"ClassLevel","Level","SHORT","1",{},1,255}};break;
    case 2:columns_={{"Feat","Feat","WORD","0","feat",0,65535}};break;
    case 3:columns_={{"Spell","Power","WORD","0","spells",0,65535}};break;
    case 4:columns_={{"Spell","Spell","WORD","0","spells",0,65535},{"SpellFlags","Ready","BYTE","0",{},0,1},{"SpellCasterLevel","Caster level","BYTE","0",{},0,255}};break;
    case 5:columns_={{"","Slot","DWORD","1",{},1,524288},{"EquippedRes","Item resref","ResRef","",{},0,0},{"Dropable","Droppable","BYTE","0",{},0,1}};break;
    case 6:columns_={{"InventoryRes","Item resref","ResRef","",{},0,0},{"Dropable","Droppable","BYTE","0",{},0,1}};break;
    case 7:columns_={{"Variable","Initial value","BYTE","0",{},0,1}};break;
    case 8:columns_={{"Variable","Initial value","BYTE","0",{},0,255}};break;
    }
    item_->Show(embedded_&&(kind_->GetSelection()==5||kind_->GetSelection()==6));
    if(grid_->GetNumberRows())grid_->DeleteRows(0,grid_->GetNumberRows());
    if(grid_->GetNumberCols())grid_->DeleteCols(0,grid_->GetNumberCols());
    grid_->AppendCols(int(columns_.size()));
    for(std::size_t i=0;i<columns_.size();++i) {grid_->SetColLabelValue(int(i),wxui::toWx(columns_[i].title));grid_->SetColSize(int(i),FromDIP(columns_[i].table.empty()?135:270));}
    grid_->SetRowLabelSize(FromDIP(kind_->GetSelection()==0?115:40));
    class_->Show(kind_->GetSelection()==3);add_->Show(kind_->GetSelection()>0&&kind_->GetSelection()<7);remove_->Show(kind_->GetSelection()>0&&kind_->GetSelection()<7);
    if(root_)refresh(*root_);
    Layout();
}

void CreatureLists::refresh(const neogff::GffStruct& root) {
    root_=&root;if(changing_)return;
    wxGridUpdateLocker lock(grid_);
    const auto cursor=grid_->GetGridCursorRow();
    if(kind_->GetSelection()==3) {
        const auto selected=class_->GetSelection();class_->Clear();
        const auto* classes=dynamic_cast<const neogff::GffList*>(root.GetFieldByLabel("ClassList"));
        if(classes)for(std::size_t i=0;i<classes->count();++i) {
            const auto* value=classes->GetStruct(i)->GetFieldByLabel("Class");class_->Append(wxui::toWx("Class "+std::to_string(i+1)+" (ID "+(value?value->GetString():"0")+")"));
        }
        if(class_->GetCount())class_->SetSelection(selected>=0&&unsigned(selected)<class_->GetCount()?selected:0);
        classSelection_=class_->GetSelection();
    }
    const auto* entries=list();const auto count=kind_->GetSelection()==0?8:kind_->GetSelection()==7?160:kind_->GetSelection()==8?32:entries?int(entries->count()):0;
    if(grid_->GetNumberRows()>count)grid_->DeleteRows(count,grid_->GetNumberRows()-count);
    if(grid_->GetNumberRows()<count)grid_->AppendRows(count-grid_->GetNumberRows());
    status_->SetLabel("");
    for(std::size_t col=0;col<columns_.size();++col) {
        const auto& column=columns_[col];wxArrayString choices;
        if(!column.table.empty())try {
            const auto& table=tables_.table(column.table);
            for(std::size_t i=0;i<table.rowCount()&&i<=std::size_t(column.maximum);++i) {
                std::string label;neomdl::engine2da::getString(table,int(i),"label",label);choices.Add(wxui::toWx(std::to_string(i)+": "+label));
            }
        }catch(const std::exception& e){status_->SetLabel(wxui::toWx(column.table+".2da: "+e.what()));}
        if(column.field.empty())for(const auto& [id,title]:slots)if(id<262144||game_==neomdl::model::GameVersion::Kotor2)choices.Add(wxui::toWx(std::to_string(id)+": "+title));
        for(int row=0;row<count;++row) {
            const auto entry=kind_->GetSelection()==7?row/32:row;
            const auto* item=entries&&std::size_t(entry)<entries->count()?entries->GetStruct(entry):nullptr;
            const auto* field=item&&!column.field.empty()?item->GetFieldByLabel(column.field):nullptr;
            const bool itemReference=embedded_&&(kind_->GetSelection()==5||kind_->GetSelection()==6)&&column.type=="ResRef";
            if(itemReference)field=storedItemReference(*item);
            std::string value=column.field.empty()?std::to_string(item->typeid_):field?field->GetString():column.initial;
            if(itemReference&&!field)value="(embedded item)";
            grid_->SetReadOnly(row,int(col),itemReference&&!field);
            for(const auto& choice:choices)if(wxui::toStd(choice).substr(0,wxui::toStd(choice).find(": "))==value) {value=wxui::toStd(choice);break;}
            if(kind_->GetSelection()==7)value=std::to_string((std::stoul(value)>>(row%32))&1u);
            if(column.field=="SpellFlags"||kind_->GetSelection()==7) {
                grid_->SetCellValue(row,int(col),value=="1"?"1":"");
                grid_->SetCellRenderer(row,int(col),new wxGridCellBoolRenderer);
                grid_->SetCellEditor(row,int(col),new wxGridCellBoolEditor);
            } else {
                grid_->SetCellValue(row,int(col),wxui::toWx(value));
                grid_->SetCellEditor(row,int(col),choices.empty()?static_cast<wxGridCellEditor*>(new wxGridCellTextEditor):new wxGridCellChoiceEditor(choices,true));
            }
            grid_->SetRowLabelValue(row,kind_->GetSelection()==0?wxString(skills[row]):wxString::Format("%d",row));
        }
    }
    add_->Enable(bool(mutate_)&&(kind_->GetSelection()!=3||class_->GetSelection()!=wxNOT_FOUND)&&(kind_->GetSelection()!=1||count<3));remove_->Enable(bool(mutate_)&&count>(kind_->GetSelection()==1?1:0));
    item_->Enable(count!=0);
    remove_->SetToolTip(kind_->GetSelection()==1?"Remove the selected class and its stored power list. At least one class must remain.":"Remove the selected list entry.");
    if(cursor>=0&&count)grid_->SetGridCursor(std::min(cursor,count-1),0);
    if(kind_->GetSelection()==1)if(const auto* history=dynamic_cast<const neogff::GffList*>(root.GetFieldByLabel("LvlStatList"));history&&history->count()) {
        status_->SetLabel(status_->GetLabel()+wxui::toWx("\nThis UTC has "+std::to_string(history->count())+" level-history entries. Class edits do not rewrite them. Use View GFF > LvlStatList to review per-level class, hit/Force gains, skills, feats and powers."));
    }
    status_->Wrap(FromDIP(420));Layout();
}

std::string CreatureLists::validate(int row,int column,const wxString& text) const {
    const auto& spec=columns_.at(column);auto value=wxui::toStd(text);
    if((spec.field=="SpellFlags"||kind_->GetSelection()==7)&&value.empty())value="0";
    if(spec.type=="ResRef") {if(value.size()>16)throw std::invalid_argument("An item resref must be at most 16 bytes.");return value;}
    value=value.substr(0,value.find(": "));wxLongLong_t number{};
    if(!wxui::toWx(value).ToLongLong(&number)||number<spec.minimum||number>spec.maximum)throw std::invalid_argument(spec.title+" must be a whole number from "+std::to_string(spec.minimum)+" to "+std::to_string(spec.maximum)+".");
    if(spec.field=="ClassLevel") {
        unsigned total=unsigned(number);const auto* entries=list();
        if(entries)for(std::size_t i=0;i<entries->count();++i)if(int(i)!=row) {
            const auto* level=entries->GetStruct(i)->GetFieldByLabel("ClassLevel");total+=level?unsigned(std::stoul(level->GetString())):1u;
        }
        if(total>255)throw std::invalid_argument("Total class levels must fit the game's 0 to 255 level storage.");
    }
    if(spec.field.empty()) {
        const auto found=std::find_if(slots.begin(),slots.end(),[&](const auto& slot){return slot.first==number;});
        if(found==slots.end()||(game_==neomdl::model::GameVersion::Kotor1&&number>=262144))throw std::invalid_argument("Choose an equipment slot supported by this game.");
    }
    if(spec.field.empty()||spec.field=="Class") {
        const auto* entries=list();
        if(entries)for(std::size_t i=0;i<entries->count();++i)if(int(i)!=row) {
            const auto& item=*entries->GetStruct(i);const auto* field=item.GetFieldByLabel(spec.field);
            const auto existing=spec.field.empty()?item.typeid_:field?std::stoll(field->GetString()):0;
            if(existing==number)throw std::invalid_argument(spec.title+" is already in use.");
        }
    }
    return std::to_string(number);
}

void CreatureLists::change(const std::function<void(neogff::GffModel&)>& action,const std::string& label) {
    changing_=true;
    try {mutate_(action,label);}catch(...) {changing_=false;throw;}
    changing_=false;refresh(*root_);
}
void CreatureLists::add() {
    const auto parent=path();const auto kind=kind_->GetSelection();
    neogff::GffFile itemTemplate;bool copyItem=embedded_&&(kind==5||kind==6);
    if(copyItem) {
        wxTextEntryDialog dialog(this,"Item template resource name, without .uti","Add embedded item");if(dialog.ShowModal()!=wxID_OK)return;
        const auto name=neomdl::resourceKey(wxui::toStd(dialog.GetValue()));const auto resource=tables_.resolver(name,2025);
        if(!resource)throw std::runtime_error("Item template not found: "+name+".uti");
        itemTemplate.LoadBytes(resource->bytes);
    }
    if(kind==1) {
        unsigned total=1;if(const auto* classes=list())for(const auto& entry:classes->allStructs()) {const auto* level=entry->GetFieldByLabel("ClassLevel");total+=level?unsigned(std::stoul(level->GetString())):1u;}
        if(total>255)throw std::invalid_argument("Adding a class would overflow the game's 0 to 255 total level storage.");
    }
    change([&](neogff::GffModel& model){
        if(!model.gff().GetFieldByLabel(parent)) {const auto slash=parent.find_last_of('\\');model.addField(slash==std::string::npos?std::string{}:parent.substr(0,slash),paths[kind],"List");}
        auto& entries=static_cast<neogff::GffList&>(*model.gff().GetFieldByLabel(parent));auto item=std::make_unique<neogff::GffStruct>();item->typeid_=kind==1?2:kind==2?1:kind==3?3:kind==4?4:0;
        if(copyItem)for(const auto& field:itemTemplate.root()->allFields())if(field->GetLabel()!="ObjectId"&&field->GetLabel()!="EquippedRes"&&field->GetLabel()!="InventoryRes")item->AddField(field->Clone());
        for(const auto& column:columns_) {
            if(column.field.empty()) {
                const auto slot=std::find_if(slots.begin(),slots.end(),[&](const auto& slot){return (slot.first<262144||game_==neomdl::model::GameVersion::Kotor2)&&std::none_of(entries.allStructs().begin(),entries.allStructs().end(),[&](const auto& entry){return entry->typeid_==slot.first;});});
                if(slot==slots.end())throw std::invalid_argument("Every equipment slot is occupied.");
                item->typeid_=slot->first;
            } else {
                if(copyItem&&(column.type=="ResRef"||item->GetFieldByLabel(column.field)))continue;
                auto value=column.initial;
                if(column.field=="SpellFlags")value="1";
                if(column.field=="Class") {unsigned id=0;while(std::any_of(entries.allStructs().begin(),entries.allStructs().end(),[&](const auto& entry){const auto* field=entry->GetFieldByLabel("Class");return field&&std::stoul(field->GetString())==id;}))++id;value=std::to_string(id);}
                item->AddField(neogff::createField(column.field,column.type,value));
            }
        }
        entries.AddStruct(std::move(item));model.gff().dirty(true);
    },"Add creature "+wxui::toStd(kind_->GetStringSelection()));
    grid_->SetGridCursor(grid_->GetNumberRows()-1,0);grid_->MakeCellVisible(grid_->GetNumberRows()-1,0);
}
void CreatureLists::remove() {
    const auto row=grid_->GetGridCursorRow();if(row<0)return;
    const auto parent=path();change([&](neogff::GffModel& model){static_cast<neogff::GffList&>(*model.gff().GetFieldByLabel(parent)).DeleteStruct(unsigned(row));model.gff().dirty(true);},"Remove creature "+wxui::toStd(kind_->GetStringSelection()));
}
bool CreatureLists::applyPending() {
    if(grid_->IsCellEditControlEnabled()) {grid_->SaveEditControlValue();if(!invalid_)grid_->DisableCellEditControl();}
    return !invalid_;
}
void CreatureLists::clear() {root_=nullptr;invalid_=false;grid_->DisableCellEditControl();if(grid_->GetNumberRows())grid_->DeleteRows(0,grid_->GetNumberRows());}

}
