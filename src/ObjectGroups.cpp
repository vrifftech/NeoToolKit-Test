#include "ObjectGroups.hpp"
#include "NeoSettings.hpp"
#include "NeoWxUi.hpp"
#include <gff/Common.hpp>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/filedlg.h>
#include <wx/listctrl.h>
#include <wx/sizer.h>
#include <wx/srchctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/tglbtn.h>
#include <wx/wrapsizer.h>
#include <limits>
namespace neotoolkit {
wxDEFINE_EVENT(EVT_GROUP_CHANGED,wxCommandEvent);
namespace {constexpr auto allGroups=std::numeric_limits<std::size_t>::max();}
ObjectGroups::ObjectGroups(wxWindow* parent,std::function<void()> save)
    :wxScrolledWindow(parent) {
    SetScrollRate(0,FromDIP(12));auto* box=new wxBoxSizer(wxVERTICAL);auto* buttons=new wxWrapSizer(wxHORIZONTAL);
    save_=new wxButton(this,wxID_ANY,"Save selection...");auto* open=new wxButton(this,wxID_ANY,"Open group...");remove_=new wxButton(this,wxID_ANY,"Remove");
    for(auto* button:{save_,open,remove_})buttons->Add(button,0,wxALL,3);
    box->Add(buttons,0,wxEXPAND);
    remove_->SetToolTip("Remove the group from this palette. Its file is kept.");
    search_=new wxSearchCtrl(this,wxID_ANY);search_->SetDescriptiveText("Find a saved group...");box->Add(search_,0,wxEXPAND|wxALL,5);
    list_=new wxListCtrl(this,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(-1,160)),wxLC_REPORT|wxLC_SINGLE_SEL);
    list_->AppendColumn("Group",wxLIST_FORMAT_LEFT,FromDIP(170));list_->AppendColumn("File",wxLIST_FORMAT_LEFT,FromDIP(250));box->Add(list_,1,wxEXPAND|wxALL,5);
    surface_=new wxChoice(this,wxID_ANY);surface_->Append("Place on surface");surface_->Append("Place on height plane");surface_->SetSelection(0);box->Add(surface_,0,wxALL,5);
    auto* options=new wxFlexGridSizer(2,5,5);
    options->Add(new wxStaticText(this,wxID_ANY,"Group rotation (degrees)"),0,wxALIGN_CENTER_VERTICAL);
    heading_=new wxTextCtrl(this,wxID_ANY,"0",wxDefaultPosition,FromDIP(wxSize(80,-1)));options->Add(heading_);
    heading_->SetToolTip("Rotate the complete arrangement around its saved center. Zero keeps its original facing.");
    heightLabel_=new wxStaticText(this,wxID_ANY,"Z offset");options->Add(heightLabel_,0,wxALIGN_CENTER_VERTICAL);
    height_=new wxTextCtrl(this,wxID_ANY,"0",wxDefaultPosition,FromDIP(wxSize(80,-1)));options->Add(height_);box->Add(options,0,wxALL,5);
    place_=new wxToggleButton(this,wxID_ANY,"Paint group");box->Add(place_,0,wxALL,5);
    auto* hint=new wxStaticText(this,wxID_ANY,"Select a group, then choose Paint group. Esc or right-click stops painting. Each placement is one undo step.");hint->Wrap(FromDIP(290));box->Add(hint,0,wxEXPAND|wxALL,5);
    preview_=new PalettePreview(this,[this]{changed();},true);box->Add(preview_,0,wxEXPAND|wxALL,5);SetSizer(box);
    save_->Bind(wxEVT_BUTTON,[this,save](wxCommandEvent&){try {save();}catch(const std::exception& e){wxui::showError(this,e);}});
    open->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){
        wxFileDialog dialog(this,"Open saved object group",{},{},"NeoToolKit object groups (*.neogroup)|*.neogroup",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
        if(dialog.ShowModal()==wxID_OK)addFile(neosettings::pathFromWx(dialog.GetPath()));
    });
    remove_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){
        const auto row=list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);const auto index=list_->GetItemData(row);
        paths_.erase(paths_.begin()+index);neosettings::AppSettings("NeoToolKit-Test").setRecentPaths("ObjectGroups",paths_,allGroups);rebuild();
    });
    search_->Bind(wxEVT_TEXT,[this](wxCommandEvent&){rebuild();});
    list_->Bind(wxEVT_LIST_ITEM_SELECTED,[this](wxListEvent&){select();});
    list_->Bind(wxEVT_LIST_ITEM_DESELECTED,[this](wxListEvent&){select();});
    list_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent&){if(place_->IsEnabled()){place_->SetValue(true);changed();}});
    place_->Bind(wxEVT_TOGGLEBUTTON,[this](wxCommandEvent&){changed();});
    surface_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){heightLabel_->SetLabel(surface_->GetSelection()==0?"Z offset":"Plane Z");Layout();});
    paths_=neosettings::AppSettings("NeoToolKit-Test").recentPaths("ObjectGroups",allGroups);rebuild();
}
void ObjectGroups::rebuild() {
    place_->SetValue(false);preview_->clear();list_->DeleteAllItems();const auto term=search_->GetValue().Lower();
    for(std::size_t i=0;i<paths_.size();++i) {
        const auto path=neosettings::pathToWx(paths_[i]);if(!term.empty()&&!path.Lower().Contains(term))continue;
        const auto row=list_->InsertItem(list_->GetItemCount(),neosettings::pathToWx(paths_[i].stem()));list_->SetItem(row,1,path);list_->SetItemData(row,i);
    }
    remove_->Disable();changed();
}
void ObjectGroups::addFile(const std::filesystem::path& path) {
    auto settings=neosettings::AppSettings("NeoToolKit-Test");settings.addRecentPath("ObjectGroups",path,allGroups);paths_=settings.recentPaths("ObjectGroups",allGroups);
    search_->ChangeValue({});rebuild();list_->SetItemState(0,wxLIST_STATE_SELECTED|wxLIST_STATE_FOCUSED,wxLIST_STATE_SELECTED|wxLIST_STATE_FOCUSED);list_->EnsureVisible(0);
}
void ObjectGroups::select() {
    place_->SetValue(false);preview_->clear();const auto row=list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);remove_->Enable(row!=-1);
    if(row!=-1&&resolver_)preview_->openGroup(paths_.at(list_->GetItemData(row)),game_,resolver_,tlk_);
    changed();
}
void ObjectGroups::clearContext() {resolver_={};place_->SetValue(false);preview_->clear();}
void ObjectGroups::setContext(neomdl::model::GameVersion game,neomdl::ResourceResolver resolver,std::filesystem::path tlk) {
    game_=game;resolver_=std::move(resolver);tlk_=std::move(tlk);select();
}
void ObjectGroups::setPlacementEnabled(bool save,bool place) {save_->Enable(save);placementEnabled_=place;place_->Enable(place&&bool(group()));}
void ObjectGroups::changed() {place_->Enable(placementEnabled_&&bool(group()));FitInside();Layout();wxCommandEvent event(EVT_GROUP_CHANGED,GetId());event.SetEventObject(this);ProcessWindowEvent(event);}
bool ObjectGroups::placing() const {return place_->GetValue();}
void ObjectGroups::stopPlacing() {place_->SetValue(false);changed();}
ObjectPlacementOptions ObjectGroups::placementOptions() const {
    ObjectPlacementOptions result;result.heading=neogff::ParseFloatDecimal(wxui::toStd(heading_->GetValue()));
    const auto height=neogff::ParseFloatDecimal(wxui::toStd(height_->GetValue()));
    if(surface_->GetSelection()==0)result.zOffset=height;else result.planeZ=height;return result;
}
}
