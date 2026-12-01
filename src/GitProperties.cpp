#include "GitProperties.hpp"
#include "NeoWxUi.hpp"
#include "core/AreaLoadTables.hpp"
#include <gff/Common.hpp>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/clrpicker.h>
#include <wx/combobox.h>
#include <wx/dialog.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <array>

namespace neotoolkit {
bool editGitProperties(wxWindow* parent,neogff::GffModel& git,const neogff::GffStruct* area,
    const neomdl::ResourceResolver& resources,bool k2,bool dark,bool& preview) {
    struct Field {const char* name;const char* type;const char* label;const char* initial;const char* tip;};
    const Field fields[]={
        {"MusicDay","INT","Day music","2","Day track from ambientmusic.2da."},
        {"MusicNight","INT","Night music","3","Night track from ambientmusic.2da."},
        {"MusicBattle","INT","Battle music","1","Combat track from ambientmusic.2da."},
        {"MusicDelay","INT","Music delay (ms)","5000","Delay between music tracks in milliseconds."},
        {"AmbientSndDay","INT","Day ambience","1","Day loop from ambientsound.2da."},
        {"AmbientSndNight","INT","Night ambience","2","Night loop from ambientsound.2da."},
        {"AmbientSndDayVol","INT","Day volume (%)","0","Day ambient sound volume, from 0 to 100."},
        {"AmbientSndNitVol","INT","Night volume (%)","0","Night ambient sound volume, from 0 to 100."},
        {"Unescapable","BYTE","Restrict party changes","0",k2?"Override the ARE party-selection restriction. K2 transit is controlled separately in the ARE.":"Override the ARE restriction on party selection and map transit."},
        {"StealthXPEnabled","BYTE","Enable stealth XP","0","Override whether the area awards stealth XP."},
        {"StealthXPMax","DWORD","Stealth XP maximum","0","Override the initial stealth XP pool. Saved current XP is preserved."},
        {"StealthXPLoss","DWORD","Stealth XP loss","0","Override the XP removed from the stealth pool when a party creature is detected."},
        {"SunFogColor","DWORD","Day fog color","0","Override the ARE day fog color. The 3D area preview uses this effective color."}
    };
    const auto* properties=dynamic_cast<const neogff::GffStruct*>(git.gff().root()->GetFieldByLabel("AreaProperties"));
    struct Row {wxWindow* value{};wxCheckBox* override{};std::string initial;bool present{};};
    std::array<Row,13> rows;
    wxDialog dialog(parent,wxID_ANY,"GIT area settings",wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);auto* columns=new wxBoxSizer(wxHORIZONTAL);
    auto* audio=new wxStaticBoxSizer(wxVERTICAL,&dialog,"Music and ambience");
    auto* overrides=new wxStaticBoxSizer(wxVERTICAL,&dialog,"ARE overrides");
    auto* audioForm=new wxFlexGridSizer(2,8,10);auto* overrideForm=new wxFlexGridSizer(2,8,10);
    audioForm->AddGrowableCol(1);overrideForm->AddGrowableCol(1);
    neomdl::detail::AreaLoadTables tables{resources,{}};std::string errors;
    std::array<wxArrayString,2> tracks;
    for(unsigned i=0;i<2;++i)try {
        const auto& table=tables.table(i?"ambientsound":"ambientmusic");
        for(std::size_t n=0;n<table.rowCount();++n) {
            std::string label,resource;neomdl::engine2da::getString(table,int(n),"label",label);neomdl::engine2da::getString(table,int(n),"Resource",resource);
            tracks[i].Add(wxui::toWx(std::to_string(n)+": "+label+" ("+resource+")"));
        }
    }catch(const std::exception& e){errors+=std::string(i?"ambientsound":"ambientmusic")+".2da: "+e.what()+"\n";}
    for(std::size_t i=0;i<rows.size();++i) {
        const auto& field=fields[i];auto& row=rows[i];auto* form=i<8?audioForm:overrideForm;
        const auto* stored=properties?properties->GetFieldByLabel(field.name):nullptr;
        const auto* inherited=i>=8&&area?area->GetFieldByLabel(field.name):nullptr;
        row.present=stored!=nullptr;row.initial=stored?stored->GetString():inherited?inherited->GetString():field.initial;
        if(i>=8) {
            row.override=new wxCheckBox(&dialog,wxID_ANY,field.label);row.override->SetValue(row.present);
            row.override->SetToolTip(wxui::toWx(std::string(field.tip)+" Uncheck to inherit from the ARE."));form->Add(row.override,0,wxALIGN_CENTER_VERTICAL);
        } else form->Add(new wxStaticText(&dialog,wxID_ANY,field.label),0,wxALIGN_CENTER_VERTICAL);
        if(i==0||i==1||i==2||i==4||i==5) {
            auto* control=new wxComboBox(&dialog,wxID_ANY,wxui::toWx(row.initial),wxDefaultPosition,parent->FromDIP(wxSize(265,-1)),tracks[i>=4?1:0]);row.value=control;
            for(unsigned n=0;n<control->GetCount();++n)if(wxui::toStd(control->GetString(n)).substr(0,wxui::toStd(control->GetString(n)).find(':'))==row.initial) {control->SetSelection(int(n));break;}
        } else if(i==8||i==9) {
            auto* control=new wxCheckBox(&dialog,wxID_ANY,"");control->SetValue(neogff::ParseUInt32Decimal(row.initial)!=0);row.value=control;
        } else if(i==12) {
            const auto color=neogff::ParseUInt32Decimal(row.initial);
            row.value=new wxColourPickerCtrl(&dialog,wxID_ANY,wxColour(color&255,(color>>8)&255,(color>>16)&255));
        } else row.value=new wxTextCtrl(&dialog,wxID_ANY,wxui::toWx(row.initial),wxDefaultPosition,parent->FromDIP(wxSize(110,-1)));
        row.value->SetToolTip(field.tip);row.value->Enable(i<8||row.present);form->Add(row.value,0,wxALIGN_CENTER_VERTICAL);
        if(row.override)row.override->Bind(wxEVT_CHECKBOX,[control=row.value,check=row.override,i,inheritedValue=inherited?inherited->GetString():std::string(field.initial)](wxCommandEvent&){
            control->Enable(check->GetValue());if(check->GetValue())return;
            if(i==8||i==9)static_cast<wxCheckBox*>(control)->SetValue(neogff::ParseUInt32Decimal(inheritedValue)!=0);
            else if(i==12) {const auto color=neogff::ParseUInt32Decimal(inheritedValue);static_cast<wxColourPickerCtrl*>(control)->SetColour(wxColour(color&255,(color>>8)&255,(color>>16)&255));}
            else static_cast<wxTextCtrl*>(control)->ChangeValue(wxui::toWx(inheritedValue));
        });
    }
    audio->Add(audioForm,0,wxALL,10);overrides->Add(overrideForm,0,wxALL,10);
    columns->Add(audio,1,wxALL|wxEXPAND,6);columns->Add(overrides,0,wxALL|wxEXPAND,6);box->Add(columns,1,wxEXPAND);
    const std::string inheritance=area?"Unchecked overrides display the ARE value.":"The ARE is not loaded; unchecked overrides display engine defaults.";
    auto* note=new wxStaticText(&dialog,wxID_ANY,wxui::toWx(inheritance+" Changes are saved with the GIT through Save resources or Update parent archive."));
    note->Wrap(parent->FromDIP(700));box->Add(note,0,wxALL,8);
    if(!errors.empty()) {auto* status=new wxStaticText(&dialog,wxID_ANY,wxui::toWx("Track names could not be loaded; numeric IDs remain editable.\n"+errors));status->Wrap(parent->FromDIP(700));box->Add(status,0,wxALL,8);}
    box->Add(dialog.CreateButtonSizer(wxOK|wxCANCEL),0,wxALL|wxALIGN_RIGHT,8);dialog.SetSizerAndFit(box);
    static_cast<wxButton*>(dialog.FindWindow(wxID_OK))->SetLabel("Apply to GIT");
    bool changed=false;preview=false;
    dialog.Bind(wxEVT_BUTTON,[&](wxCommandEvent&){try {
        neogff::GffModel edited;edited.gff().LoadBytes(git.gff().SaveBytes());
        for(std::size_t i=0;i<rows.size();++i) {
            const auto& row=rows[i];const auto& spec=fields[i];const std::string path="AreaProperties\\"+std::string(spec.name);
            if(row.override&&!row.override->GetValue()) {
                if(row.present){edited.deleteField(path);changed=true;preview|=i==12;}continue;
            }
            std::string value;
            if(i==8||i==9) {const auto checked=static_cast<wxCheckBox*>(row.value)->GetValue();value=checked==(neogff::ParseUInt32Decimal(row.initial)!=0)?row.initial:checked?"1":"0";}
            else if(i==12) {const auto c=static_cast<wxColourPickerCtrl*>(row.value)->GetColour();value=std::to_string((neogff::ParseUInt32Decimal(row.initial)&0xff000000u)|c.Red()|(unsigned(c.Green())<<8)|(unsigned(c.Blue())<<16));}
            else {
                const auto text=dynamic_cast<wxComboBox*>(row.value)?static_cast<wxComboBox*>(row.value)->GetValue():static_cast<wxTextCtrl*>(row.value)->GetValue();
                value=wxui::toStd(text);if(i==0||i==1||i==2||i==4||i==5)value=value.substr(0,value.find(':'));
                value=std::string(spec.type)=="INT"?std::to_string(neogff::ParseInt32Decimal(value)):std::to_string(neogff::ParseUInt32Decimal(value));
            }
            if(value==row.initial&&(!row.override||row.present))continue;
            if((i==6||i==7)&&(neogff::ParseInt32Decimal(value)<0||neogff::ParseInt32Decimal(value)>100))throw std::invalid_argument("Ambient volume must be from 0 to 100.");
            if(!edited.gff().root()->GetFieldByLabel("AreaProperties")) {edited.addField({},"AreaProperties","Struct");static_cast<neogff::GffStruct*>(edited.gff().root()->GetFieldByLabel("AreaProperties"))->typeid_=100;}
            if(!edited.gff().GetFieldByLabel(path))edited.addField("AreaProperties",spec.name,spec.type,value);else edited.setValue(path,value);
            changed=true;preview|=i==12;
        }
        if(changed) {
            auto copy=edited.gff().root()->GetFieldByLabel("AreaProperties")->Clone();auto& fields=git.gff().root()->allFields();
            const auto current=std::find_if(fields.begin(),fields.end(),[](const auto& field){return field->GetLabel()=="AreaProperties";});
            if(current==fields.end())git.gff().root()->AddField(std::move(copy));else *current=std::move(copy);
            git.gff().dirty(true);
        }
        dialog.EndModal(wxID_OK);
    }catch(const std::exception& e){changed=false;preview=false;wxui::showError(&dialog,e);}},wxID_OK);
    wxui::applyTheme(&dialog,dark);return dialog.ShowModal()==wxID_OK&&changed;
}
}
