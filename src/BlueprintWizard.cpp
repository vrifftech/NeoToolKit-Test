#include "BlueprintWizard.hpp"
#include "ItemData.hpp"
#include "PlaceableEditor.hpp"
#include "TemplateFields.hpp"
#include <wx/wizard.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/sizer.h>
#include <algorithm>

namespace neotoolkit {
namespace {
using K=TemplateFieldKind;
std::vector<TemplateField> setupFields(std::uint16_t type) {
    std::vector<TemplateField> result;
    const auto add=[&](const char* name,const char* storage,const char* label,K kind,const char* initial,const char* tip) -> TemplateField& {
        TemplateField f;f.name=name;f.type=storage;f.label=label;f.kind=kind;f.initial=initial;f.tooltip=tip;
        result.push_back(std::move(f));return result.back();
    };
    if(type==2027) {
        add("Gender","BYTE","Gender",K::Choice,"0","Gender used by dialogue and game rules.").choices={{0,"Male"},{1,"Female"},{2,"Both"},{3,"Other"},{4,"None"}};
        add("GoodEvil","BYTE","Alignment (0 dark / 100 light)",K::Number,"0","Initial alignment. Appearance, classes, equipment and scripts are copied from the base creature.");
    } else if(type==2044) {
        add("Static","BYTE","Static",K::Flag,"0","Static placeables are plot protected and do not offer normal interaction.");
        add("Useable","BYTE","Usable",K::Flag,"0","Allow interaction with this placeable when it is not static.");
    } else if(type==2025) {
        add("StackSize","WORD","Starting quantity",K::Number,"1","Number of items in the initial stack. The item type and properties are copied from the base item.");
        add("Plot","BYTE","Plot item",K::Flag,"0","Apply the game's plot-item restrictions to this item.");
    } else if(type==2051) {
        add("BuySellFlag","BYTE","Shop pages",K::Choice,"3","Choose whether the player can buy, sell, or both.").choices={{1,"Player buys only"},{2,"Player sells only"},{3,"Buy and sell"}};
        add("MarkUp","INT","Buy markup (%)",K::Number,"0","Percentage of item cost charged before trading modifiers. 100 means the item cost.");
        add("MarkDown","INT","Sell markdown (%)",K::Number,"0","Percentage of item cost paid before trading modifiers. 100 means the item cost.");
    } else {
        std::vector<std::string> names;
        if(type==2042)names={"Lockable","Locked","OpenState"};
        if(type==2040)names={"Active","PlayerOnly","MaxCreatures","RecCreatures"};
        if(type==2035)names={"Active","Positional","Looping"};
        if(type==2032)names={"Type"};
        if(type==2058)names={"HasMapNote","MapNoteEnabled","MapNote"};
        for(const auto& field:templateFields(type))
            if(std::find(names.begin(),names.end(),field.name)!=names.end()&&field.kind!=K::LocalizedRef)result.push_back(field);
    }
    return result;
}
const char* nameField(std::uint16_t type) {
    if(type==2027)return "FirstName";
    if(type==2044||type==2042||type==2051)return "LocName";
    return "LocalizedName";
}
}

std::optional<NewBlueprint> runBlueprintWizard(wxWindow* parent,std::uint16_t type,
    const std::function<void(ObjectPalette&)>& configure,const neomdl::ResourceResolver& destination,std::optional<NewBlueprint> seed) {
    const auto& kind=*std::find_if(kObjectKinds.begin(),kObjectKinds.end(),[type](const auto& k){return k.type==type;});
    wxWizard wizard(parent,wxID_ANY,wxString("New blueprint: ")+kind.label);
    auto* base=new wxWizardPageSimple(&wizard);auto* setup=new wxWizardPageSimple(&wizard);
    wxWizardPageSimple::Chain(base,setup);
    auto* baseBox=new wxBoxSizer(wxVERTICAL);
    baseBox->Add(new wxStaticText(base,wxID_ANY,"Choose a starting template. Its appearance, scripts and other properties will be copied."),0,wxALL,8);
    auto* picker=new ObjectPalette(base);configure(*picker);picker->restrictType(type);picker->setPickerMode("Select a starting template, then choose Next.");
    baseBox->Add(picker,1,wxEXPAND|wxALL,5);
    if(seed) {picker->Hide();baseBox->Add(new wxStaticText(base,wxID_ANY,wxui::toWx("Copying "+seed->source.fileName+". Choose Next to name the new blueprint.")),0,wxALL,8);}
    base->SetSizer(baseBox);
    auto* box=new wxBoxSizer(wxVERTICAL);auto* grid=new wxFlexGridSizer(2,8,8);grid->AddGrowableCol(1);
    const auto text=[&](const char* label){grid->Add(new wxStaticText(setup,wxID_ANY,label),0,wxALIGN_CENTER_VERTICAL);auto* c=new wxTextCtrl(setup,wxID_ANY);grid->Add(c,1,wxEXPAND);return c;};
    auto* resref=text("Resource name");resref->SetMaxLength(16);resref->SetToolTip("Unique name, up to 16 letters, digits or underscores. Do not include a path or extension.");
    auto* name=type==2035?nullptr:text(type==2027?"First name (English)":"Name (English)");
    auto* tag=text("Tag");tag->SetHint("Same as resource name if blank");tag->SetToolTip("Identifier used by scripts to find this object. It can differ from its resource name.");
    const auto specs=setupFields(type);std::vector<wxWindow*> inputs;
    for(const auto& field:specs) {
        grid->Add(new wxStaticText(setup,wxID_ANY,wxui::toWx(field.label)),0,wxALIGN_CENTER_VERTICAL);
        wxWindow* input;
        if(field.kind==K::Flag)input=new wxCheckBox(setup,wxID_ANY,{});
        else if(field.kind==K::Choice) {
            auto* c=new wxChoice(setup,wxID_ANY);for(const auto& option:field.choices)c->Append(wxui::toWx(option.second));input=c;
        } else if(field.kind==K::Number) {
            auto* c=new wxSpinCtrlDouble(setup,wxID_ANY);c->SetDigits(0);
            c->SetRange(field.type=="INT"?-2147483648.0:0,field.type=="BYTE"?100:field.type=="WORD"?65535:2147483647.0);input=c;
        } else input=new wxTextCtrl(setup,wxID_ANY);
        input->SetToolTip(wxui::toWx(field.tooltip));grid->Add(input,0,wxEXPAND);inputs.push_back(input);
    }
    box->Add(grid,0,wxEXPAND|wxALL,10);
    auto* properties=new wxCheckBox(setup,wxID_ANY,"Open full properties after creating");properties->SetValue(true);box->Add(properties,0,wxALL,10);
    auto* note=new wxStaticText(setup,wxID_ANY,"Finish adds a reusable blueprint to this module. Use Paint to place copies. Save resources, Update parent archive or Package MOD writes the blueprint with your module edits.");
    note->Wrap(parent->FromDIP(620));box->Add(note,0,wxALL,10);setup->SetSizer(box);
    wizard.SetPageSize(parent->FromDIP(wxSize(720,540)));wizard.GetPageAreaSizer()->Add(base);
    neogff::GffModel model;std::optional<neoshared::ResourceDocument> source;neomdl::ResourceResolver resolver;
    std::optional<NewBlueprint> result;std::vector<std::string> initial;
    const auto read=[&](std::size_t i) {
        const auto& f=specs[i];auto* input=inputs[i];
        if(f.kind==K::Flag)return std::string(static_cast<wxCheckBox*>(input)->GetValue()?"1":"0");
        if(f.kind==K::Choice) {
            const auto selected=static_cast<wxChoice*>(input)->GetSelection();
            if(selected==wxNOT_FOUND)throw std::invalid_argument("Choose a value for "+f.label+".");
            return std::to_string(f.choices.at(selected).first);
        }
        if(f.kind==K::Number)return std::to_string(static_cast<std::int64_t>(static_cast<wxSpinCtrlDouble*>(input)->GetValue()));
        return wxui::toStd(static_cast<wxTextCtrl*>(input)->GetValue());
    };
    wizard.Bind(wxEVT_WIZARD_PAGE_CHANGING,[&](wxWizardEvent& event){
        if(!event.GetDirection())return;
        try {
            if(event.GetPage()==base) {
                if(!seed&&!picker->selectedType())throw std::invalid_argument("Select a starting template.");
                auto chosen=seed?seed->source:picker->selectedBlueprint();
                if(!source||source->identity!=chosen.identity) {
                    source.reset();model.gff().LoadBytes(chosen.bytes);initial.clear();
                    for(std::size_t i=0;i<specs.size();++i) {
                        const auto& f=specs[i];const auto* value=model.gff().root()->GetFieldByLabel(f.name);
                        auto v=value?value->GetString():f.initial;
                        if(type==2044&&f.name=="Static"&&!value) {
                            const auto* usable=model.gff().root()->GetFieldByLabel("Useable");v=usable&&usable->GetString()=="1"?"0":"1";
                        }
                        if(f.kind==K::Flag)static_cast<wxCheckBox*>(inputs[i])->SetValue(std::stoi(v)!=0);
                        else if(f.kind==K::Choice) {
                            const auto option=std::find_if(f.choices.begin(),f.choices.end(),[&](const auto& c){return c.first==std::stoi(v);});
                            static_cast<wxChoice*>(inputs[i])->SetSelection(option==f.choices.end()?wxNOT_FOUND:int(option-f.choices.begin()));
                        } else if(f.kind==K::Number) {
                            auto* input=static_cast<wxSpinCtrlDouble*>(inputs[i]);const auto number=std::stod(v);
                            if(number<input->GetMin()||number>input->GetMax())throw std::invalid_argument("The starting template has an out-of-range value for "+f.label+".");
                            input->SetValue(number);
                        }
                        else {
                            const auto* loc=dynamic_cast<const neogff::GffLocalizedStringField*>(value);
                            static_cast<wxTextCtrl*>(inputs[i])->ChangeValue(wxui::toWx(loc?neogff::decodeGffText(loc->GetStringById(0),0):v));
                        }
                        initial.push_back(f.kind==K::LocalizedText?read(i):std::string{});
                    }
                    source=std::move(chosen);resolver=seed?seed->resources:picker->selectedResources();
                    if(seed) {
                        const auto stem=source->fileName.substr(0,source->fileName.find_last_of('.'));resref->ChangeValue(wxui::toWx(stem.substr(0,11)+"_copy"));
                        if(name)if(const auto* field=dynamic_cast<const neogff::GffLocalizedStringField*>(model.gff().root()->GetFieldByLabel(nameField(type))))name->ChangeValue(wxui::toWx(neogff::decodeGffText(field->GetStringById(0),0)));
                    }
                }
            } else {
                const auto id=neomdl::resourceKey(wxui::toStd(resref->GetValue()));
                if(id.empty()||id.size()>16||id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos)
                    throw std::invalid_argument("Resource name must contain 1 to 16 letters, digits or underscores.");
                if(destination(id,type))throw std::invalid_argument("A resource named "+id+"."+neomdl::resourceExtension(type)+" already exists. Choose a different name.");
                if(!seed&&name&&name->GetValue().IsEmpty())throw std::invalid_argument("Enter a name for the new blueprint.");
                // Rebuild from the source on each Finish attempt so validation cannot leave partial edits.
                model.gff().LoadBytes(source->bytes);clearStoredObjectIds(*model.gff().root());
                editBlueprintField(model,"TemplateResRef","ResRef",id);
                editBlueprintField(model,"Tag","CExoString",tag->GetValue().IsEmpty()?id:wxui::toStd(tag->GetValue()));
                if(name&&!name->GetValue().IsEmpty())editBlueprintField(model,std::string(nameField(type))+"(lang0)","CExoLocString",wxui::toStd(name->GetValue()));
                for(std::size_t i=0;i<specs.size();++i)if(const auto value=read(i);specs[i].kind!=K::LocalizedText||value!=initial[i])
                    editBlueprintField(model,specs[i].name+(specs[i].kind==K::LocalizedText?"(lang0)":""),specs[i].type,value);
                if(type==2040) {
                    const auto count=[&](const char* key){return std::stoi(model.gff().root()->GetFieldByLabel(key)->GetString());};
                    if(count("RecCreatures")<0||count("MaxCreatures")<count("RecCreatures"))throw std::invalid_argument("Creature counts must be nonnegative, and maximum must be at least recommended.");
                }
                auto created=*source;created.identity.clear();
                created.fileName=id+"."+neomdl::resourceExtension(type);created.sourcePath.clear();
                created.sourceDescription="New module blueprint based on "+source->fileName;created.priority=neoshared::ResourcePriority::Working;
                created.bytes=model.gff().SaveBytes();result=NewBlueprint{std::move(created),resolver,properties->GetValue()};
            }
        }catch(const std::exception& e){event.Veto();wxui::showError(&wizard,e);}
    });
    wxui::applyTheme(&wizard,wxui::currentDarkMode());wizard.CallAfter([picker]{picker->focusSearch();});
    if(!wizard.RunWizard(base))return {};
    return result;
}
}
