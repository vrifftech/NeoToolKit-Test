#include "AreaControls.hpp"
#include "NeoLocalizedText.hpp"
#include "NeoWxUi.hpp"
#include <gff/Common.hpp>
#include <gff/GffText.hpp>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/clrpicker.h>
#include <wx/dcbuffer.h>
#include <wx/scrolwin.h>
#include <wx/simplebook.h>
#include <wx/sizer.h>
#include <wx/slider.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/textdlg.h>
#include <wx/wrapsizer.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace neotoolkit {
namespace {
enum {General,Scripts,Lighting,Fog,Grass,Weather,Rooms,Map,PageCount};
const neogff::GffStruct* child(const neogff::GffStruct* parent,const char* name) {
    const auto* field=parent?parent->GetFieldByLabel(name):nullptr;
    return field?&dynamic_cast<const neogff::GffStruct&>(*field):nullptr;
}
const neogff::GffList* list(const neogff::GffStruct* parent,const char* name) {
    const auto* field=parent?parent->GetFieldByLabel(name):nullptr;
    return field?&dynamic_cast<const neogff::GffList&>(*field):nullptr;
}
std::string value(const neogff::GffStruct* record,const std::string& name,const std::string& initial={}) {
    const auto* field=record?record->GetFieldByLabel(name):nullptr;
    return field?neogff::decodeGffText(field->GetString()):initial;
}
void setValue(neogff::GffModel& model,const std::string& path,const std::string& type,const std::string& value) {
    const auto fieldPath=path.substr(0,path.find('('));
    if(fieldPath.rfind("Map\\",0)==0&&!model.gff().root()->GetFieldByLabel("Map")) {
        model.addField({},"Map","Struct");
        // A newly authored map uses the normalized FLOAT representation.
        for(const auto* name:{"MapPt1X","MapPt1Y","MapPt2X","MapPt2Y"})model.addField("Map",name,"FLOAT","0");
        model.addField("Map","MapZoom","INT","1");
    }
    if(const auto* field=model.gff().GetFieldByLabel(fieldPath)) {
        if(field->fieldtype!=neogff::fieldTypeFromName(type))throw std::runtime_error("Unexpected field type for "+fieldPath+". Use View GFF to inspect it.");
    } else {
        const auto slash=fieldPath.find_last_of('\\');
        model.addField(slash==std::string::npos?"":fieldPath.substr(0,slash),
            slash==std::string::npos?fieldPath:fieldPath.substr(slash+1),type,type=="CExoLocString"?"-1":value);
    }
    model.setValue(path,value);
}
}

AreaControls::AreaControls(wxWindow* parent,Actions actions)
    :wxPanel(parent),actions_(std::move(actions)),mapTimer_(this) {
    auto* box=new wxBoxSizer(wxVERTICAL);
    auto* tools=new wxWrapSizer(wxHORIZONTAL);
    save_=new wxButton(this,wxID_ANY,"Save ARE...");gff_=new wxButton(this,wxID_ANY,"View GFF");
    tools->Add(save_,0,wxALL,3);tools->Add(gff_,0,wxALL,3);box->Add(tools,0,wxEXPAND);
    save_->SetToolTip("Save the selected area's ARE file. Other module resources are not exported.");
    gff_->SetToolTip("Show or hide the complete GFF, including legacy fields and saved-game state.");
    save_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){if(applyPending())actions_.save();});
    gff_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){if(applyPending())actions_.viewGff();});
    auto* phaseLine=new wxBoxSizer(wxHORIZONTAL);
    phaseLine->Add(new wxStaticText(this,wxID_ANY,"Preview time"),0,wxALIGN_CENTER_VERTICAL|wxRIGHT,6);
    phase_=new wxChoice(this,wxID_ANY);
    for(const auto* name:{"Area / module clock","Day","Night"})phase_->Append(name);
    phase_->SetSelection(0);phaseLine->Add(phase_,1);box->Add(phaseLine,0,wxEXPAND|wxALL,5);
    phase_->SetToolTip("Preview only. This does not change the area's day/night settings or the module clock.");
    phase_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){actions_.preview();});
    category_=new wxChoice(this,wxID_ANY);pages_=new wxSimplebook(this);
    wxScrolledWindow* page[PageCount];wxBoxSizer* content[PageCount];wxFlexGridSizer* form[PageCount];
    const char* names[]={"General","Scripts","Lighting","Fog","Grass","Weather","Room properties","Map calibration"};
    for(int i=0;i<PageCount;++i) {
        category_->Append(names[i]);page[i]=new wxScrolledWindow(pages_);page[i]->SetScrollRate(0,FromDIP(12));
        content[i]=new wxBoxSizer(wxVERTICAL);page[i]->SetSizer(content[i]);pages_->AddPage(page[i],names[i]);
        form[i]=new wxFlexGridSizer(2,5,6);form[i]->AddGrowableCol(1);
    }
    category_->SetSelection(0);
    category_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){
        if(!applyPending()) {category_->SetSelection(pages_->GetSelection());return;}
        pages_->SetSelection(category_->GetSelection());
        if(category_->GetSelection()==Map&&!mapImage_.IsOk()) {mapRequested_=true;tickMap();}
    });
    box->Add(category_,0,wxEXPAND|wxALL,5);box->Add(pages_,1,wxEXPAND);
    const auto textControl=[&](wxWindow* parent,const char* initial="") {
        return new wxTextCtrl(parent,wxID_ANY,initial,wxDefaultPosition,FromDIP(wxSize(90,-1)),wxTE_PROCESS_ENTER);
    };
    nameReference_=textControl(page[General],"-1");
    form[General]->Add(new wxStaticText(page[General],wxID_ANY,"Name TLK reference"),0,wxALIGN_CENTER_VERTICAL);
    form[General]->Add(nameReference_,0,wxEXPAND);
    nameReference_->SetToolTip("dialog.tlk reference for the area name. -1 means no TLK reference. Embedded text takes precedence.");
    language_=new wxChoice(page[General],wxID_ANY);
    form[General]->Add(new wxStaticText(page[General],wxID_ANY,"Name language"),0,wxALIGN_CENTER_VERTICAL);form[General]->Add(language_,0,wxEXPAND);
    language_->SetToolTip("Language and gender of the embedded area name. Other translations are preserved.");
    nameText_=textControl(page[General]);
    form[General]->Add(new wxStaticText(page[General],wxID_ANY,"Embedded name"),0,wxALIGN_CENTER_VERTICAL);form[General]->Add(nameText_,0,wxEXPAND);
    nameText_->SetToolTip("Localized area name shown by the game. English uses the ungendered entry.");
    auto* localized=new wxButton(page[General],wxID_ANY,"Edit text...");
    form[General]->Add(new wxStaticText(page[General],wxID_ANY,"Name translations"),0,wxALIGN_CENTER_VERTICAL);form[General]->Add(localized,0);
    localized->Bind(wxEVT_UPDATE_UI,[this](wxUpdateUIEvent& e){e.Enable(model_!=nullptr);});
    localized->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){try {
        if(!applyPending())return;
        const auto* source=model_->gff().root()->GetFieldByLabel("Name");
        const auto current=source?dynamic_cast<const neogff::GffLocalizedStringField&>(*source):neogff::GffLocalizedStringField("Name",0xffffffffu);
        neoloc::Context context{k2_?neoloc::Game::Kotor2:neoloc::Game::Kotor1,&model_->tlk(),actions_.tlkPath(),actions_.resources()};
        if(auto value=neoloc::edit(this,"Area name",current,std::move(context)))
            actions_.edit("localized name",false,[&](auto& model){neoloc::assign(model,"Name",*value);});
    }catch(const std::exception& e){wxui::showError(this,e);}});
    language_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){if(nameText_->IsModified()&&!applyName(false))return;showName();});
    for(const bool reference:{true,false}) {
        auto* control=reference?nameReference_:nameText_;
        control->Bind(wxEVT_TEXT_ENTER,[this,reference](wxCommandEvent&){applyName(reference);});
        control->Bind(wxEVT_KILL_FOCUS,[this,reference,control](wxFocusEvent& e){if(control->IsModified())applyName(reference);e.Skip();});
    }
    rooms_=new wxChoice(page[Rooms],wxID_ANY);content[Rooms]->Add(rooms_,0,wxEXPAND|wxALL,5);
    auto* roomTools=new wxWrapSizer(wxHORIZONTAL);
    addRoom_=new wxButton(page[Rooms],wxID_ANY,"Add room...");removeRoom_=new wxButton(page[Rooms],wxID_ANY,"Remove room");
    roomTools->Add(addRoom_,0,wxALL,3);roomTools->Add(removeRoom_,0,wxALL,3);content[Rooms]->Add(roomTools,0,wxEXPAND);
    rooms_->SetToolTip("ARE room properties, matched to LYT room model names. Removing a record does not remove the room model.");
    rooms_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){if(!applyPending())return;refreshSounds();refreshRows();});
    addRoom_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){changeList(true,true);});
    removeRoom_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){changeList(true,false);});
    struct Control {
        int page;Kind kind;Scope scope;const char* field;const char* type;const char* label;const char* initial;const char* tip;
        float maximum{},step{1};unsigned mask{};bool k2{},preview{};
    };
    using K=Kind;using S=Scope;
    const Control controls[]={
        {General,K::Text,S::Root,"Tag","CExoString","Tag","","Area identifier used by scripts."},
        {General,K::Text,S::Root,"CameraStyle","INT","Camera style","0","Row in camerastyle.2da controlling the gameplay camera and turn rates."},
        {General,K::Text,S::Root,"LoadScreenID","WORD","Loading screen","0","Loading-screen ID passed to the game's area-transition screen selection."},
        {General,K::Text,S::Root,"DefaultEnvMap","ResRef","Default env. map","","Environment texture used when a material requests the area's default. Enter a resource name without an extension. Area-default environment maps are saved but not currently applied by the 3D preview."},
        {General,K::Flag,S::Root,"Unescapable","BYTE","Restrict party changes","0","Blocks party selection. In K1 it also disables map transit; K2 has a separate Disable transit field."},
        {General,K::Flag,S::Root,"DisableTransit","BYTE","Disable transit (K2)","0","Disables map transit in K2. Separate from the party-selection restriction.",0,1,0,true},
        {General,K::Text,S::Root,"RestrictMode","BYTE","Restricted player mode","0","0 disables restrictions. Nonzero values restrict equipment and player actions and remove the party from stealth when the mode changes."},
        {General,K::Flag,S::Root,"NoRest","BYTE","Prevent resting","0","Makes the creature Rest action report that resting is not allowed in this area."},
        {General,K::Text,S::Root,"ModListenCheck","INT","Listen modifier","0","Added to hearing-based detection checks against creatures using stealth. Positive values make detection easier."},
        {General,K::Flag,S::Root,"StealthXPEnabled","BYTE","Enable stealth XP","0","Enables the area's stealth XP award. The current balance is runtime state and remains in View GFF."},
        {General,K::Text,S::Root,"StealthXPMax","DWORD","Stealth XP maximum","0","Maximum stealth XP pool. A missing current balance starts at this amount. GIT AreaProperties can override it."},
        {General,K::Text,S::Root,"StealthXPLoss","DWORD","Stealth XP loss","0","Amount removed from the area's stealth XP pool when a party creature is detected."},
        {Scripts,K::Text,S::Root,"OnEnter","ResRef","On enter","","Compiled area-entry script, without .ncs. Runs for the area's enter event."},
        {Scripts,K::Text,S::Root,"OnExit","ResRef","On exit","","Compiled area-exit script, without .ncs. Runs for the area's exit event."},
        {Scripts,K::Text,S::Root,"OnHeartbeat","ResRef","On heartbeat","","Compiled script run by the area's periodic heartbeat, without .ncs."},
        {Scripts,K::Text,S::Root,"OnUserDefined","ResRef","On user defined","","Compiled script for user-defined events sent to this area, without .ncs."},
        {Lighting,K::Color,S::Root,"DynAmbientColor","DWORD","Scene ambient","0","Ambient color supplied to the scene, separate from the sun/moon ambient lights.",0,1,0,false,true},
        {Lighting,K::Color,S::Root,"SunAmbientColor","DWORD","Day ambient","0","Day ambient color used by the area's sun lighting.",0,1,0,false,true},
        {Lighting,K::Color,S::Root,"SunDiffuseColor","DWORD","Day diffuse","0","Day diffuse color used by the area's sun lighting.",0,1,0,false,true},
        {Lighting,K::Color,S::Root,"MoonAmbientColor","DWORD","Night ambient","0","Night ambient color used by the area's sun lighting.",0,1,0,false,true},
        {Lighting,K::Color,S::Root,"MoonDiffuseColor","DWORD","Night diffuse","0","Night diffuse color used by the area's sun lighting.",0,1,0,false,true},
        {Lighting,K::Number,S::Root,"ShadowOpacity","BYTE","Shadow opacity (%)","50","Shadow alpha is this value divided by 100. The normal editing range is 0 to 100; existing byte values are preserved.",100,1,0,false,true},
        {Lighting,K::Flag,S::Root,"DayNightCycle","BYTE","Day/night cycle","0","Uses the module clock and its dawn/dusk settings. Otherwise Is night selects a static phase.",0,1,0,false,true},
        {Lighting,K::Flag,S::Root,"IsNight","BYTE","Is night","0","Selects night lighting when the day/night cycle is disabled.",0,1,0,false,true},
        {Fog,K::Flag,S::Root,"SunFogOn","BYTE","Enable fog","0","Enables scene fog for both day and night. MoonFogOn does not independently enable night fog.",0,1,0,false,true},
        {Fog,K::Color,S::Root,"SunFogColor","DWORD","Day color","0","Day fog color. GIT AreaProperties/SunFogColor overrides this ARE value when present.",0,1,0,false,true},
        {Fog,K::Number,S::Root,"SunFogNear","FLOAT","Day near distance","10000","Distance where day fog starts. The engine clamps negative distances to zero.",500,.1f,0,false,true},
        {Fog,K::Number,S::Root,"SunFogFar","FLOAT","Day far distance","10000","Distance where day fog reaches its far endpoint. The engine clamps negative distances to zero.",500,.1f,0,false,true},
        {Fog,K::Color,S::Root,"MoonFogColor","DWORD","Night color","0","Night fog color, used when scene fog is enabled.",0,1,0,false,true},
        {Fog,K::Number,S::Root,"MoonFogNear","FLOAT","Night near distance","10000","Distance where night fog starts. The engine clamps negative distances to zero.",500,.1f,0,false,true},
        {Fog,K::Number,S::Root,"MoonFogFar","FLOAT","Night far distance","10000","Distance where night fog reaches its far endpoint. The engine clamps negative distances to zero.",500,.1f,0,false,true},
        {Grass,K::Text,S::Root,"Grass_TexName","ResRef","Texture","grass","Grass atlas resource name, without an extension. The game uses grass when this reference is empty.",0,1,0,false,true},
        {Grass,K::Number,S::Root,"Grass_Density","FLOAT","Density","0","Grass blades per square unit on eligible room surfaces.",20,.1f,0,false,true},
        {Grass,K::Number,S::Root,"Grass_QuadSize","FLOAT","Blade size","0","Size of grass billboards in game units.",5,.05f,0,false,true},
        {Grass,K::Color,S::Root,"Grass_Ambient","DWORD","Ambient","0","Grass ambient color.",0,1,0,false,true},
        {Grass,K::Color,S::Root,"Grass_Diffuse","DWORD","Diffuse","0","Grass diffuse color.",0,1,0,false,true},
        {Grass,K::Color,S::Root,"Grass_Emissive","DWORD","Emissive (K2)","0","Grass emissive color, read by K2.",0,1,0,true,true},
        {Grass,K::Number,S::Root,"Grass_Prob_LL","FLOAT","Lower-left weight","0","Relative selection weight for the lower-left atlas cell. The engine normalizes the four weights.",1,.01f,0,false,true},
        {Grass,K::Number,S::Root,"Grass_Prob_LR","FLOAT","Lower-right weight","0","Relative selection weight for the lower-right atlas cell.",1,.01f,0,false,true},
        {Grass,K::Number,S::Root,"Grass_Prob_UL","FLOAT","Upper-left weight","0","Relative selection weight for the upper-left atlas cell.",1,.01f,0,false,true},
        {Grass,K::Number,S::Root,"Grass_Prob_UR","FLOAT","Upper-right weight","0","Relative selection weight for the upper-right atlas cell.",1,.01f,0,false,true},
        {Weather,K::Flag,S::Root,"Flags","DWORD","Suppress weather","0","Flags bit 0 suppresses weather and wind. It also affects hearing through obstructions. Other flag bits are preserved.",0,1,1,false,true},
        {Weather,K::Flag,S::Root,"Flags","DWORD","Heat shimmer","0","Flags bit 3 attaches the heat-shimmer effect to the controlled character. Other flag bits are preserved.",0,1,8},
        {Weather,K::Flag,S::Root,"Flags","DWORD","Room sound paths","0","Flags bit 1 uses room sound paths for hearing through obstructions. The weather-suppression bit also enables this behavior.",0,1,2},
        {Weather,K::Wind,S::Root,"WindPower","INT","Wind strength","0","None, Low or High. Weather suppression disables wind.",0,1,0,false,true},
        {Weather,K::Number,S::Root,"ChanceRain","INT","Rain chance (%)","0","Rain is checked before snow. A positive rain chance prevents the automatic snow branch from being selected.",100,1,0,false,true},
        {Weather,K::Number,S::Root,"ChanceSnow","INT","Snow chance (%)","0","Automatic snow chance, checked only when rain chance is zero.",100,1,0,false,true},
        {Weather,K::Number,S::Root,"ChanceLightning","INT","Lightning chance (%)","0","Controls lightning in both games. K2 also uses this to select rainy weather when rain and snow chances are zero.",100,1,0,false,true},
        {Rooms,K::Text,S::Room,"RoomName","CExoString","Room model","","LYT room model name to which these properties apply."},
        {Rooms,K::Text,S::Room,"EnvAudio","INT","Environmental audio","0","Environmental audio preset ID for this room."},
        {Rooms,K::Text,S::Room,"AmbientScale","FLOAT","Ambient sound scale","0","Volume multiplier for the room's environmental audio."},
        {Rooms,K::Text,S::Room,"ForceRating","INT","Force rating (K2)","0","Room modifier used by K2's Force power cost and use calculations.",0,1,0,true},
        {Rooms,K::Flag,S::Room,"DisableWeather","BYTE","Suppress weather (K2)","0","Suppresses the player's weather and lightning effects while inside this room in K2.",0,1,0,true},
        {Map,K::Text,S::Map,"MapResX","INT","Exploration resolution","0","Horizontal fog-of-war grid resolution. 0 disables the map; the game caps enabled resolution at 88."},
        {Map,K::North,S::Map,"NorthAxis","INT","Orientation","0","Rotation applied to world coordinates before map calibration."},
        {Map,K::Text,S::Map,"MapZoom","INT","Zoom","1","Positive map zoom divisor. The engine divides by this value."},
        {Map,K::Text,S::Map,"MapPt1X","FLOAT","Map point 1 X","0","First calibration point in the map image. Existing FLOAT or INT representation is preserved."},
        {Map,K::Text,S::Map,"MapPt1Y","FLOAT","Map point 1 Y","0","First calibration point in the map image, measured from its top edge."},
        {Map,K::Text,S::Map,"WorldPt1X","FLOAT","World point 1 X","0","World X coordinate corresponding to map point 1, before the selected rotation."},
        {Map,K::Text,S::Map,"WorldPt1Y","FLOAT","World point 1 Y","0","World Y coordinate corresponding to map point 1, before the selected rotation."},
        {Map,K::Text,S::Map,"MapPt2X","FLOAT","Map point 2 X","0","Second calibration point in the map image. Choose points separated along both map axes."},
        {Map,K::Text,S::Map,"MapPt2Y","FLOAT","Map point 2 Y","0","Second calibration point in the map image, measured from its top edge."},
        {Map,K::Text,S::Map,"WorldPt2X","FLOAT","World point 2 X","0","World X coordinate corresponding to map point 2, before the selected rotation."},
        {Map,K::Text,S::Map,"WorldPt2Y","FLOAT","World point 2 Y","0","World Y coordinate corresponding to map point 2, before the selected rotation."}
    };
    const auto addRow=[&](int pageIndex,wxFlexGridSizer* grid,const Control& c) {
        const auto index=rows_.size();rows_.push_back({c.kind,c.scope,c.field,c.type,c.label,c.initial,c.tip,c.maximum,c.step,c.mask,c.k2,c.preview});
        auto& row=rows_.back();auto* parentPage=page[pageIndex];
        row.caption=new wxStaticText(parentPage,wxID_ANY,c.label);row.caption->Wrap(FromDIP(145));grid->Add(row.caption,0,wxALIGN_CENTER_VERTICAL);
        auto* line=new wxBoxSizer(wxHORIZONTAL);
        if(c.kind==Kind::Flag) {
            auto* control=new wxCheckBox(parentPage,wxID_ANY,"");row.control=control;
            control->Bind(wxEVT_CHECKBOX,[this,index,control](wxCommandEvent&){apply(index,control->GetValue()?"1":"0");});
        } else if(c.kind==Kind::Color) {
            auto* control=new wxColourPickerCtrl(parentPage,wxID_ANY);row.control=control;
            control->Bind(wxEVT_COLOURPICKER_CHANGED,[this,index](wxColourPickerEvent& e){
                const auto color=e.GetColour();apply(index,std::to_string(std::uint32_t(color.Red())|(std::uint32_t(color.Green())<<8u)|(std::uint32_t(color.Blue())<<16u)));
            });
        } else if(c.kind==Kind::Wind||c.kind==Kind::North) {
            auto* control=new wxChoice(parentPage,wxID_ANY);row.control=control;
            if(c.kind==Kind::Wind)for(const auto* name:{"None","Low","High"})control->Append(name);
            else for(const auto* name:{"0: No rotation","1: Half turn","2: Clockwise","3: Counterclockwise"})control->Append(name);
            control->Bind(wxEVT_CHOICE,[this,index,control](wxCommandEvent&){apply(index,std::to_string(control->GetSelection()));});
        } else {
            if(c.kind==Kind::Number) {
                row.slider=new wxSlider(parentPage,wxID_ANY,0,0,int(std::lround(c.maximum/c.step)));
                row.slider->SetMinSize(FromDIP(wxSize(45,-1)));line->Add(row.slider,1,wxALIGN_CENTER_VERTICAL|wxRIGHT,4);
                row.slider->SetToolTip(c.tip);
                row.slider->Bind(wxEVT_SCROLL_THUMBTRACK,[this,index](wxScrollEvent&){sliderChanged(index,false);});
                const auto commit=[this,index](wxScrollEvent&){sliderChanged(index,true);};
                row.slider->Bind(wxEVT_SCROLL_THUMBRELEASE,commit);row.slider->Bind(wxEVT_SCROLL_CHANGED,commit);
                row.slider->Bind(wxEVT_SCROLL_LINEUP,commit);row.slider->Bind(wxEVT_SCROLL_LINEDOWN,commit);
                row.slider->Bind(wxEVT_SCROLL_PAGEUP,commit);row.slider->Bind(wxEVT_SCROLL_PAGEDOWN,commit);
                row.slider->Bind(wxEVT_SCROLL_TOP,commit);row.slider->Bind(wxEVT_SCROLL_BOTTOM,commit);
            }
            row.text=textControl(parentPage);row.control=row.text;
            if(row.type=="ResRef")row.text->SetMaxLength(16);
            row.text->Bind(wxEVT_TEXT_ENTER,[this,index](wxCommandEvent&){apply(index,wxui::toStd(rows_[index].text->GetValue()));});
            row.text->Bind(wxEVT_KILL_FOCUS,[this,index](wxFocusEvent& e){
                if(rows_[index].text->IsModified())apply(index,wxui::toStd(rows_[index].text->GetValue()));
                e.Skip();
            });
        }
        row.control->SetToolTip(c.tip);row.caption->SetToolTip(c.tip);
        line->Add(row.control,c.kind==K::Text||c.kind==K::Wind||c.kind==K::North?1:0,wxALIGN_CENTER_VERTICAL);
        grid->Add(line,1,wxEXPAND);
    };
    for(const auto& c:controls)addRow(c.page,form[c.page],c);
    for(int i=0;i<PageCount;++i)content[i]->Add(form[i],0,wxEXPAND|wxALL,6);
    sounds_=new wxChoice(page[Rooms],wxID_ANY);content[Rooms]->Add(sounds_,0,wxEXPAND|wxALL,5);
    sounds_->SetToolTip("Sounds attached to this room's model parts or animation events.");
    auto* soundTools=new wxWrapSizer(wxHORIZONTAL);
    addSound_=new wxButton(page[Rooms],wxID_ANY,"Add sound");removeSound_=new wxButton(page[Rooms],wxID_ANY,"Remove sound");
    soundTools->Add(addSound_,0,wxALL,3);soundTools->Add(removeSound_,0,wxALL,3);content[Rooms]->Add(soundTools,0,wxEXPAND);
    sounds_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){if(applyPending())refreshRows();});
    addSound_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){changeList(false,true);});removeSound_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){changeList(false,false);});
    auto* soundForm=new wxFlexGridSizer(2,5,6);soundForm->AddGrowableCol(1);
    const Control soundControls[]={
        {Rooms,K::Text,S::Sound,"Sound","ResRef","Sound","","Sound resource name to attach to the room, without an extension."},
        {Rooms,K::Text,S::Sound,"ModelPart","CExoString","Model part","","Room model node to which the sound is attached."},
        {Rooms,K::Text,S::Sound,"OmenEvent","CExoString","Animation event","","Animation event that triggers the sound. Empty uses the room's normal attachment behavior."},
        {Rooms,K::Flag,S::Sound,"Looping","BYTE","Loop sound","0","Repeats the attached sound."}
    };
    for(const auto& c:soundControls)addRow(Rooms,soundForm,c);
    content[Rooms]->Add(soundForm,0,wxEXPAND|wxALL,6);
    mapUnits_=new wxStaticText(page[Map],wxID_ANY,"");content[Map]->Insert(0,mapUnits_,0,wxEXPAND|wxALL,5);
    mapCanvas_=new wxPanel(page[Map],wxID_ANY,wxDefaultPosition,FromDIP(wxSize(300,170)));mapCanvas_->SetBackgroundStyle(wxBG_STYLE_PAINT);
    content[Map]->Insert(0,mapCanvas_,0,wxEXPAND|wxALL,5);
    mapCanvas_->Bind(wxEVT_PAINT,[this](wxPaintEvent&){paintMap();});
    mapCanvas_->Bind(wxEVT_SIZE,[this](wxSizeEvent& e){mapCanvas_->Refresh();e.Skip();});
    mapCanvas_->Bind(wxEVT_LEFT_DOWN,[this](wxMouseEvent& e){mapClicked(e.GetPosition());});
    mapCanvas_->SetToolTip("Select a calibration point below, then click the map to set its image coordinates. World coordinates are edited separately.");
    auto* mapTools=new wxBoxSizer(wxHORIZONTAL);mapPoint_=new wxChoice(page[Map],wxID_ANY);
    for(const auto* name:{"Inspect map","Place map point 1","Place map point 2"})mapPoint_->Append(name);
    mapPoint_->SetSelection(0);mapTools->Add(mapPoint_,1,wxALL,3);
    auto* reload=new wxButton(page[Map],wxID_ANY,"Reload image");mapTools->Add(reload,0,wxALL,3);
    reload->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){resourcesChanged();});content[Map]->Insert(1,mapTools,0,wxEXPAND);
    mapStatus_=new wxStaticText(page[Map],wxID_ANY,"");content[Map]->Insert(2,mapStatus_,0,wxEXPAND|wxALL,5);
    overrides_=new wxStaticText(this,wxID_ANY,"");box->Add(overrides_,0,wxEXPAND|wxALL,5);
    viewOverrides_=new wxButton(this,wxID_ANY,"Edit GIT settings...");box->Add(viewOverrides_,0,wxLEFT|wxRIGHT|wxBOTTOM,5);
    viewOverrides_->SetToolTip("Edit area music, ambience and the effective GIT overrides without changing the ARE.");
    viewOverrides_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){if(applyPending())actions_.viewOverrides();});
    SetSizer(box);Bind(wxEVT_TIMER,[this](wxTimerEvent&){tickMap();},mapTimer_.GetId());
    mapTimer_.Start(100);load(nullptr,true);enablePreview(false);
}

AreaControls::~AreaControls() {mapTimer_.Stop();if(mapLoading_.valid())mapLoading_.wait();}
const neogff::GffStruct* AreaControls::record(Scope scope) const {
    const auto* root=model_?model_->gff().root():nullptr;
    if(scope==Scope::Root)return root;
    if(scope==Scope::Map)return child(root,"Map");
    const auto* rooms=list(root,"Rooms");const auto room=rooms_->GetSelection();
    const auto* selected=rooms&&room!=wxNOT_FOUND?rooms->GetStruct(room):nullptr;
    if(scope==Scope::Room)return selected;
    const auto* sounds=list(selected,"PartSounds");const auto sound=sounds_->GetSelection();
    return sounds&&sound!=wxNOT_FOUND?sounds->GetStruct(sound):nullptr;
}
std::string AreaControls::path(const Row& row) const {
    if(row.scope==Scope::Root)return row.field;
    if(row.scope==Scope::Map)return "Map\\"+row.field;
    const auto room="Rooms\\"+std::to_string(rooms_->GetSelection());
    return room+(row.scope==Scope::Sound?"\\PartSounds\\"+std::to_string(sounds_->GetSelection()):"")+"\\"+row.field;
}
void AreaControls::load(const neogff::GffModel* model,bool k2,const std::string& area,const neogff::GffStruct* git) {
    const bool changed=model_!=model||area_!=area||k2_!=k2;
    model_=model;k2_=k2;area_=area;
    if(changed) {rooms_->SetSelection(wxNOT_FOUND);sounds_->SetSelection(wxNOT_FOUND);resourcesChanged();}
    save_->Enable(model);gff_->Enable(model);category_->Enable(model);nameReference_->Enable(model);nameText_->Enable(model);language_->Enable(model);
    const auto* root=record(Scope::Root);const auto* name=root?root->GetFieldByLabel("Name"):nullptr;
    const auto* localized=name?&dynamic_cast<const neogff::GffLocalizedStringField&>(*name):nullptr;
    const auto id=language_->GetSelection()==wxNOT_FOUND?0:languageIds_.at(language_->GetSelection());
    std::map<int,std::string> languages;
    const std::map<int,std::string> base={{0,"English"},{1,"French"},{2,"German"},{3,"Italian"},{4,"Spanish"},{5,"Polish"},{128,"Korean"},{129,"Chinese (traditional)"},{130,"Chinese (simplified)"},{131,"Japanese"}};
    for(const auto& [key,label]:base) {
        languages[key*2]=label+(key?" / male":"");if(key)languages[key*2+1]=label+" / female";
    }
    if(localized)for(const auto& s:localized->substrings)languages.emplace(s.stringid,"String ID "+std::to_string(s.stringid));
    languages.emplace(id,"String ID "+std::to_string(id));language_->Clear();languageIds_.clear();
    for(const auto& [key,label]:languages) {languageIds_.push_back(key);language_->Append(wxui::toWx(label));}
    language_->SetSelection(int(std::find(languageIds_.begin(),languageIds_.end(),id)-languageIds_.begin()));
    nameReference_->ChangeValue(localized&&localized->strref!=0xffffffffu?wxui::toWx(std::to_string(localized->strref)):wxString("-1"));nameReference_->DiscardEdits();showName();
    refreshRooms();refreshRows();
    std::string overridden;const auto* props=child(git,"AreaProperties");
    if(props)for(const auto* field:{"Unescapable","StealthXPMax","StealthXPLoss","StealthXPEnabled","SunFogColor"})if(const auto* entry=props->GetFieldByLabel(field)) {
        const auto type=std::string(field)=="Unescapable"||std::string(field)=="StealthXPEnabled"?neogff::FIELD_TYPE_BYTE:neogff::FIELD_TYPE_DWORD;
        if(entry->fieldtype==type) {if(!overridden.empty())overridden+=", ";overridden+=field;}
    }
    overrides_->SetLabel(overridden.empty()?wxString{}:wxui::toWx("GIT overrides: "+overridden+". Edit GIT settings to change the effective module values."));
    overrides_->Wrap(FromDIP(325));overrides_->Show(!overridden.empty());viewOverrides_->Show(git!=nullptr);Layout();
}
void AreaControls::refreshRooms() {
    const auto index=rooms_->GetSelection();rooms_->Clear();const auto* entries=list(record(Scope::Root),"Rooms");
    if(entries)for(std::size_t i=0;i<entries->count();++i)rooms_->Append(wxui::toWx(std::to_string(i)+": "+value(entries->GetStruct(i),"RoomName")));
    if(rooms_->GetCount())rooms_->SetSelection(std::clamp(index,0,int(rooms_->GetCount())-1));
    rooms_->Enable(rooms_->GetCount()!=0);addRoom_->Enable(model_);removeRoom_->Enable(rooms_->GetCount()!=0);refreshSounds();
}
void AreaControls::refreshSounds() {
    const auto index=sounds_->GetSelection();sounds_->Clear();const auto* entries=list(record(Scope::Room),"PartSounds");
    if(entries)for(std::size_t i=0;i<entries->count();++i)sounds_->Append(wxui::toWx(std::to_string(i)+": "+value(entries->GetStruct(i),"Sound")));
    if(sounds_->GetCount())sounds_->SetSelection(std::clamp(index,0,int(sounds_->GetCount())-1));
    sounds_->Enable(sounds_->GetCount()!=0);addSound_->Enable(record(Scope::Room));removeSound_->Enable(sounds_->GetCount()!=0);
}
void AreaControls::refreshRows() {
    const auto* map=record(Scope::Map);const auto* mapFirst=map?map->GetFieldByLabel("MapPt1X"):nullptr;
    const bool normalized=!map||(mapFirst&&mapFirst->fieldtype==neogff::FIELD_TYPE_FLOAT);
    for(auto& row:rows_) {
        row.boundPath=path(row);
        const auto* source=record(row.scope);const bool enabled=model_&&(!row.k2||k2_)&&(source||row.scope==Scope::Map);
        row.control->Enable(enabled);row.caption->Show(!row.k2||k2_);row.control->Show(!row.k2||k2_);if(row.slider)row.slider->Enable(enabled);
        if(row.scope==Scope::Map&&row.field.rfind("MapPt",0)==0)row.type=normalized?"FLOAT":"INT";
        const auto current=value(source,row.field,row.initial);
        switch(row.kind) {
        case Kind::Text:row.text->ChangeValue(wxui::toWx(current));row.text->DiscardEdits();break;
        case Kind::Number: {
            const auto scalar=neogff::ParseFloatDecimal(current);
            row.slider->SetRange(int(std::floor(std::min(0.0f,scalar)/row.step)),int(std::ceil(std::max(row.maximum,scalar)/row.step)));
            row.slider->SetValue(int(std::lround(scalar/row.step)));row.text->ChangeValue(wxui::toWx(current));row.text->DiscardEdits();break;
        }
        case Kind::Flag: {
            const auto n=neogff::ParseUInt32Decimal(current);static_cast<wxCheckBox*>(row.control)->SetValue(row.mask?(n&row.mask)!=0:n!=0);break;
        }
        case Kind::Color: {
            const auto n=neogff::ParseUInt32Decimal(current);static_cast<wxColourPickerCtrl*>(row.control)->SetColour(wxColour(n&255u,(n>>8u)&255u,(n>>16u)&255u));break;
        }
        case Kind::Wind:case Kind::North: {
            const auto n=neogff::ParseInt32Decimal(current);auto* choice=static_cast<wxChoice*>(row.control);
            choice->SetSelection(n>=0&&n<int(choice->GetCount())?n:wxNOT_FOUND);
            choice->SetToolTip(wxui::toWx(row.tip+" Stored value: "+current));break;
        }
        }
    }
    std::string units=normalized?"Map points: normalized FLOATs. X spans 440 map pixels; Y spans 256.":"Map points: integer pixels on a 440 x 256 map.";
    const auto resolution=neogff::ParseInt32Decimal(value(map,"MapResX","0"));
    if(resolution==0)units+="\nThe in-game map is disabled until its exploration resolution is set.";
    if(resolution>0) {
        const auto coordinate=[&](const char* field){return neogff::ParseFloatDecimal(value(map,field,"0"));};
        const auto pixel=[&](const char* field,float scale){return std::floor(coordinate(field)*(normalized?scale:1.0f)+.5f);};
        if(pixel("MapPt1X",440)==pixel("MapPt2X",440)||pixel("MapPt1Y",256)==pixel("MapPt2Y",256))
            units+="\nCalibration needs map points separated along both axes.";
        if(coordinate("WorldPt1X")==coordinate("WorldPt2X")||coordinate("WorldPt1Y")==coordinate("WorldPt2Y"))
            units+="\nCalibration needs world points separated along both axes.";
    }
    if(neogff::ParseInt32Decimal(value(map,"MapZoom","1"))<=0)units+="\nMap zoom must be greater than zero.";
    mapUnits_->SetLabel(wxui::toWx(units));
    mapUnits_->Wrap(FromDIP(325));mapCanvas_->Refresh();
    for(std::size_t i=0;i<pages_->GetPageCount();++i) {pages_->GetPage(i)->Layout();static_cast<wxScrolledWindow*>(pages_->GetPage(i))->FitInside();}
}
bool AreaControls::apply(std::size_t index,const std::string& input) {
    const auto row=rows_.at(index);const auto field=row.boundPath;
    if(row.text)row.text->DiscardEdits();
    try {
        auto newValue=input;
        const auto oldValue=value(record(row.scope),row.field,row.initial);
        if(row.mask)newValue=std::to_string((neogff::ParseUInt32Decimal(oldValue)&~row.mask)|(input=="1"?row.mask:0));
        if(row.kind==Kind::Color)newValue=std::to_string((neogff::ParseUInt32Decimal(oldValue)&0xff000000u)|neogff::ParseUInt32Decimal(input));
        if(row.field=="MapZoom"&&neogff::ParseInt32Decimal(newValue)<=0)throw std::invalid_argument("Map zoom must be greater than zero.");
        if(row.field=="MapResX"&&neogff::ParseInt32Decimal(newValue)<0)throw std::invalid_argument("Map resolution cannot be negative.");
        actions_.edit(row.label,row.preview,[&](neogff::GffModel& model){setValue(model,field,row.type,newValue);});
        return true;
    } catch(const std::exception& e) {refreshRows();wxui::showError(this,e);return false;}
}
void AreaControls::sliderChanged(std::size_t index,bool commit) {
    auto& row=rows_.at(index);const auto value=neogff::FormatNumber(row.slider->GetValue()*row.step);
    row.text->ChangeValue(wxui::toWx(value));if(commit)apply(index,value);
}
void AreaControls::showName() {
    const auto* root=record(Scope::Root);const auto* field=root?root->GetFieldByLabel("Name"):nullptr;
    const auto id=languageIds_.at(language_->GetSelection());nameLanguage_=id;
    const auto text=field?neogff::decodeGffText(dynamic_cast<const neogff::GffLocalizedStringField&>(*field).GetStringById(id),id/2):std::string{};
    nameText_->ChangeValue(wxui::toWx(text));nameText_->DiscardEdits();
}
bool AreaControls::applyName(bool reference) {
    auto* control=reference?nameReference_:nameText_;const auto text=wxui::toStd(control->GetValue());
    const auto path=reference?"Name(strref)":"Name(lang"+std::to_string(nameLanguage_)+")";
    try {control->DiscardEdits();actions_.edit("name",false,[&](neogff::GffModel& model){setValue(model,path,"CExoLocString",text);});return true;}
    catch(const std::exception& e){wxui::showError(this,e);return false;}
}
bool AreaControls::applyPending() {
    if(!model_)return true;
    if(nameReference_->IsModified()&&!applyName(true))return false;
    if(nameText_->IsModified()&&!applyName(false))return false;
    for(std::size_t i=0;i<rows_.size();++i)if(rows_[i].text&&rows_[i].text->IsModified()&&!apply(i,wxui::toStd(rows_[i].text->GetValue())))return false;
    return true;
}
void AreaControls::changeList(bool room,bool add) {
    if(!applyPending())return;
    const auto roomIndex=rooms_->GetSelection(),soundIndex=sounds_->GetSelection();
    const auto listPath=room?"Rooms":"Rooms\\"+std::to_string(roomIndex)+"\\PartSounds";
    std::string name;
    if(room&&add) {
        wxTextEntryDialog dialog(this,"LYT room model name","Add room properties");if(dialog.ShowModal()!=wxID_OK)return;
        name=wxui::toStd(dialog.GetValue());if(name.empty()){wxui::showError(this,std::invalid_argument("Enter a room model name."));return;}
    }
    try {
        actions_.edit(std::string(add?"Add ":"Remove ")+(room?"room properties":"room sound"),false,[&](neogff::GffModel& model){
            if(add) {
                if(!model.gff().GetFieldByLabel(listPath)) {
                    const auto slash=listPath.find_last_of('\\');model.addField(slash==std::string::npos?"":listPath.substr(0,slash),room?"Rooms":"PartSounds","List");
                }
                const auto* entries=static_cast<const neogff::GffList*>(model.gff().GetFieldByLabel(listPath));
                const auto index=entries->count();model.addField(listPath,"","Struct");
                const auto record=listPath+"\\"+std::to_string(index);
                if(room) {model.addField(record,"RoomName","CExoString",name);model.addField(record,"EnvAudio","INT","0");model.addField(record,"AmbientScale","FLOAT","1");}
                else model.addField(record,"Sound","ResRef","");
            } else model.deleteField(listPath+"\\"+std::to_string(room?roomIndex:soundIndex));
        });
        if(add) {auto* choice=room?rooms_:sounds_;choice->SetSelection(int(choice->GetCount())-1);if(room)refreshSounds();refreshRows();}
    } catch(const std::exception& e){wxui::showError(this,e);}
}

void AreaControls::resourcesChanged() {
    ++mapRevision_;mapImage_=wxImage{};mapRequested_=true;
    mapStatus_->SetLabel("Map image loads when Map calibration is opened.");mapCanvas_->Refresh();
}
void AreaControls::tickMap() {
    if(mapLoading_.valid()&&mapLoading_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto document=mapLoading_.get();
            if(loadingMapRevision_==mapRevision_) {
                const auto& pixels=document->texture("lbl_map"+area_)->layers.front();
                mapImage_=wxImage(int(pixels.width),int(pixels.height));mapImage_.InitAlpha();
                for(std::size_t i=0;i<pixels.rgba.size()/4;++i) {for(unsigned c=0;c<3;++c)mapImage_.GetData()[i*3+c]=pixels.rgba[i*4+c];mapImage_.GetAlpha()[i]=pixels.rgba[i*4+3];}
                mapStatus_->SetLabel(wxui::toWx("lbl_map"+area_+". Dashed border: playable map extent."));mapStatus_->Wrap(FromDIP(325));mapCanvas_->Refresh();
            }
        } catch(const std::exception& e) {
            if(loadingMapRevision_==mapRevision_) {mapStatus_->SetLabel(wxui::toWx("Map image unavailable: "+std::string(e.what())));mapStatus_->Wrap(FromDIP(325));}
        }
        pages_->GetPage(Map)->Layout();static_cast<wxScrolledWindow*>(pages_->GetPage(Map))->FitInside();
    }
    if(model_&&pages_->GetSelection()==Map&&mapRequested_&&!mapLoading_.valid()) {
        mapRequested_=false;loadingMapRevision_=mapRevision_;mapStatus_->SetLabel("Loading map image...");
        try {
            const auto resolver=actions_.resources();const auto name="lbl_map"+area_;const auto k2=k2_;
            mapLoading_=std::async(std::launch::async,[resolver,name,k2]{
                if(!resolver(name,3)&&!resolver(name,3007))throw std::runtime_error("The game requires "+name+".tga or .tpc to enable this map.");
                auto document=neomdl::ModelDocument::emptySceneDocument("area-map:"+name,name,k2?neomdl::model::GameVersion::Kotor2:neomdl::model::GameVersion::Kotor1);
                std::string error;if(!document->loadRuntimeTexture(name,resolver,error))throw std::runtime_error(error);return document;
            });
        } catch(const std::exception& e) {mapStatus_->SetLabel(wxui::toWx("Map image unavailable: "+std::string(e.what())));mapStatus_->Wrap(FromDIP(325));}
    }
}
wxRect AreaControls::mapRect() const {
    const auto size=mapCanvas_->GetClientSize();const auto scale=std::min(size.x/512.0,size.y/256.0);
    const wxSize imageSize(int(512*scale),int(256*scale));return {(size.x-imageSize.x)/2,(size.y-imageSize.y)/2,imageSize.x,imageSize.y};
}
void AreaControls::paintMap() {
    wxAutoBufferedPaintDC dc(mapCanvas_);dc.SetBackground(wxBrush(wxColour(20,22,25)));dc.Clear();
    if(!mapImage_.IsOk())return;
    const auto rect=mapRect();if(rect.width<=0||rect.height<=0)return;
    dc.DrawBitmap(wxBitmap(mapImage_.Scale(rect.width,rect.height,wxIMAGE_QUALITY_HIGH)),rect.x,rect.y,true);
    dc.SetPen(wxPen(wxColour(180,180,180),1,wxPENSTYLE_SHORT_DASH));dc.SetBrush(*wxTRANSPARENT_BRUSH);
    dc.DrawRectangle(rect.x,rect.y,int(rect.width*440.0/512.0),rect.height);
    const auto* map=record(Scope::Map);if(!map)return;
    const auto* first=map->GetFieldByLabel("MapPt1X");const bool normalized=first&&first->fieldtype==neogff::FIELD_TYPE_FLOAT;
    for(unsigned i=1;i<=2;++i) {
        const auto prefix="MapPt"+std::to_string(i);
        const auto x=neogff::ParseFloatDecimal(value(map,prefix+"X","0"))*(normalized?440.0:1.0);
        const auto y=neogff::ParseFloatDecimal(value(map,prefix+"Y","0"))*(normalized?256.0:1.0);
        if(x<0||x>440||y<0||y>256)continue;
        const wxPoint point(rect.x+int(std::floor(x+.5)*rect.width/512.0),rect.y+int(std::floor(y+.5)*rect.height/256.0));
        const auto color=i==1?wxColour(255,210,40):wxColour(40,220,255);dc.SetPen(wxPen(color,2));dc.SetTextForeground(color);
        dc.DrawCircle(point,FromDIP(5));dc.DrawText(wxui::toWx(std::to_string(i)),point+wxPoint(7,-14));
    }
}
void AreaControls::mapClicked(wxPoint point) {
    const auto selection=mapPoint_->GetSelection();if(!selection||!mapImage_.IsOk()||!applyPending())return;
    const auto rect=mapRect();if(!rect.Contains(point))return;
    const auto x=(point.x-rect.x)*512.0/rect.width,y=(point.y-rect.y)*256.0/rect.height;if(x>440)return;
    const auto* map=record(Scope::Map);const auto* first=map?map->GetFieldByLabel("MapPt1X"):nullptr;
    const bool normalized=!map||(first&&first->fieldtype==neogff::FIELD_TYPE_FLOAT);
    const auto prefix="Map\\MapPt"+std::to_string(selection);
    try {actions_.edit("map calibration point",false,[&](neogff::GffModel& model){
        setValue(model,prefix+"X",normalized?"FLOAT":"INT",normalized?neogff::FormatNumber(x/440.0):std::to_string(std::lround(x)));
        setValue(model,prefix+"Y",normalized?"FLOAT":"INT",normalized?neogff::FormatNumber(y/256.0):std::to_string(std::lround(y)));
    });}catch(const std::exception& e){wxui::showError(this,e);}
}
void AreaControls::enablePreview(bool enabled) {phase_->Enable(enabled);}
void AreaControls::setGffVisible(bool visible) {gff_->SetLabel(visible?"Hide GFF":"View GFF");}
int AreaControls::previewPhase() const {return phase_->GetSelection();}

}
