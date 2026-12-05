#include "EditorResults.hpp"
#include "NeoWxUi.hpp"
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/listctrl.h>
#include <wx/srchctrl.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <set>
#include <utility>

namespace neotoolkit {
EditorResultsPanel::EditorResultsPanel(wxWindow* parent,const std::array<std::string,4>& columns,
    const std::string& action,Actions actions,const std::string& initialSearch,const std::string& closeLabel)
    :wxPanel(parent),actions_(std::move(actions)) {
    auto* box=new wxBoxSizer(wxVERTICAL);auto* filters=new wxBoxSizer(wxHORIZONTAL);
    category_=new wxChoice(this,wxID_ANY);category_->Append("All");category_->SetSelection(0);
    search_=new wxSearchCtrl(this,wxID_ANY,wxui::toWx(initialSearch));search_->ShowCancelButton(true);search_->SetDescriptiveText("Filter results");
    filters->Add(category_,0,wxALL,6);filters->Add(search_,1,wxALL|wxEXPAND,6);
    if(actions_.refresh) {
        auto* refresh=new wxButton(this,wxID_ANY,"Refresh");filters->Add(refresh,0,wxALL,6);
        refresh->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){actions_.refresh();});
    }
    go_=new wxButton(this,wxID_ANY,wxui::toWx(action));go_->Disable();filters->Add(go_,0,wxALL,6);
    auto* close=new wxButton(this,wxID_ANY,wxui::toWx(closeLabel));filters->Add(close,0,wxALL,6);
    close->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){actions_.close();});
    box->Add(filters,0,wxEXPAND);
    list_=new wxListCtrl(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxLC_REPORT|wxLC_SINGLE_SEL);
    const int widths[]={115,190,230,380};for(unsigned i=0;i<4;++i)list_->InsertColumn(i,wxui::toWx(columns[i]),wxLIST_FORMAT_LEFT,FromDIP(widths[i]));
    box->Add(list_,1,wxLEFT|wxRIGHT|wxEXPAND,6);
    auto* footer=new wxBoxSizer(wxHORIZONTAL);
    count_=new wxStaticText(this,wxID_ANY,"0 results");footer->Add(count_,0,wxALL,6);
    status_=new wxStaticText(this,wxID_ANY,"Click Refresh to load results.",wxDefaultPosition,wxDefaultSize,wxST_ELLIPSIZE_END|wxST_NO_AUTORESIZE);
    status_->SetMinSize(FromDIP(wxSize(100,-1)));footer->Add(status_,1,wxALL|wxEXPAND,6);box->Add(footer,0,wxEXPAND);
    SetSizer(box);
    search_->Bind(wxEVT_TEXT,[this](wxCommandEvent&){filter();});category_->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){filter();});
    list_->Bind(wxEVT_LIST_ITEM_SELECTED,[this](wxListEvent&){updateAction();});
    list_->Bind(wxEVT_LIST_ITEM_DESELECTED,[this](wxListEvent&){updateAction();});
    list_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent&){activate();});
    go_->Bind(wxEVT_BUTTON,[this](wxCommandEvent&){activate();});
}

void EditorResultsPanel::setRows(std::vector<EditorResult> rows,const std::string& status) {
    rows_=std::move(rows);current_=true;
    const auto selected=category_->GetStringSelection();std::set<std::string> categories;
    for(const auto& row:rows_)categories.insert(row.category);
    // Keep the chosen category even when a refresh finds no matches for it.
    if(selected!="All")categories.insert(wxui::toStd(selected));
    category_->Clear();category_->Append("All");
    for(const auto& value:categories)category_->Append(wxui::toWx(value));
    category_->SetStringSelection(selected);
    status_->SetLabel(wxui::toWx(status));status_->SetToolTip(wxui::toWx(status));filter();Layout();
}

void EditorResultsPanel::invalidate(const std::string& reason) {
    current_=false;go_->Disable();status_->SetLabel(wxui::toWx(reason));status_->SetToolTip(wxui::toWx(reason));
}

void EditorResultsPanel::filter() {
    list_->Freeze();list_->DeleteAllItems();const auto term=search_->GetValue().Lower();
    for(std::size_t i=0;i<rows_.size();++i) {
        const auto& row=rows_[i];
        if(category_->GetSelection()>0&&category_->GetStringSelection()!=wxui::toWx(row.category))continue;
        if(!term.empty()&&!wxui::toWx(row.category+" "+row.resource+" "+row.location+" "+row.message).Lower().Contains(term))continue;
        const auto index=list_->InsertItem(list_->GetItemCount(),wxui::toWx(row.category));
        list_->SetItem(index,1,wxui::toWx(row.resource));list_->SetItem(index,2,wxui::toWx(row.location));list_->SetItem(index,3,wxui::toWx(row.message));list_->SetItemData(index,i);
    }
    list_->Thaw();go_->Disable();count_->SetLabel(wxString::Format("%ld of %zu results",list_->GetItemCount(),rows_.size()));Layout();
}

void EditorResultsPanel::updateAction() {go_->Enable(current_&&list_->GetSelectedItemCount()!=0);}
void EditorResultsPanel::focusSearch() {search_->SetFocus();}
void EditorResultsPanel::activate() {
    const auto index=list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);
    if(current_&&index!=wxNOT_FOUND)actions_.activate(std::size_t(list_->GetItemData(index)));
}

std::optional<std::size_t> showEditorResults(wxWindow* parent,const std::string& title,
    const std::vector<EditorResult>& rows,const std::array<std::string,4>& columns,
    const std::string& action,const std::string& initialSearch) {
    wxDialog dialog(parent,wxID_ANY,wxui::toWx(title),wxDefaultPosition,parent->FromDIP(wxSize(960,560)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    std::optional<std::size_t> chosen;
    EditorResultsPanel::Actions actions;
    actions.activate=[&](std::size_t index){chosen=index;dialog.EndModal(wxID_OK);};
    actions.close=[&]{dialog.EndModal(wxID_CANCEL);};
    auto* panel=new EditorResultsPanel(&dialog,columns,action,std::move(actions),initialSearch,"Close");panel->setRows(rows);
    auto* box=new wxBoxSizer(wxVERTICAL);box->Add(panel,1,wxEXPAND);dialog.SetSizer(box);
    dialog.Bind(wxEVT_CHAR_HOOK,[&](wxKeyEvent& event){if(event.GetKeyCode()==WXK_ESCAPE)dialog.EndModal(wxID_CANCEL);else event.Skip();});
    wxui::applyTheme(&dialog,wxui::currentDarkMode());
    if(dialog.ShowModal()!=wxID_OK)return {};
    return chosen;
}
}
