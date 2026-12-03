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

namespace neotoolkit {
std::optional<std::size_t> showEditorResults(wxWindow* parent,const std::string& title,
    const std::vector<EditorResult>& rows,const std::array<std::string,4>& columns,
    const std::string& action,const std::string& initialSearch) {
    wxDialog dialog(parent,wxID_ANY,wxui::toWx(title),wxDefaultPosition,parent->FromDIP(wxSize(960,560)),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto* box=new wxBoxSizer(wxVERTICAL);auto* filters=new wxBoxSizer(wxHORIZONTAL);
    auto* category=new wxChoice(&dialog,wxID_ANY);category->Append("All");
    std::set<std::string> categories;for(const auto& row:rows)categories.insert(row.category);
    for(const auto& value:categories)category->Append(wxui::toWx(value));
    category->SetSelection(0);
    auto* search=new wxSearchCtrl(&dialog,wxID_ANY,wxui::toWx(initialSearch));search->ShowCancelButton(true);search->SetDescriptiveText("Filter results");
    filters->Add(category,0,wxALL,6);filters->Add(search,1,wxALL|wxEXPAND,6);box->Add(filters,0,wxEXPAND);
    auto* list=new wxListCtrl(&dialog,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxLC_REPORT|wxLC_SINGLE_SEL);
    const int widths[]={115,190,230,380};for(unsigned i=0;i<4;++i)list->InsertColumn(i,wxui::toWx(columns[i]),wxLIST_FORMAT_LEFT,parent->FromDIP(widths[i]));
    box->Add(list,1,wxALL|wxEXPAND,6);
    auto* count=new wxStaticText(&dialog,wxID_ANY,{});box->Add(count,0,wxLEFT|wxRIGHT,8);
    auto* buttons=dialog.CreateButtonSizer(wxOK|wxCANCEL);auto* go=static_cast<wxButton*>(dialog.FindWindow(wxID_OK));go->SetLabel(wxui::toWx(action));go->Disable();
    static_cast<wxButton*>(dialog.FindWindow(wxID_CANCEL))->SetLabel("Close");box->Add(buttons,0,wxALL|wxALIGN_RIGHT,8);dialog.SetSizer(box);
    const auto filter=[&] {
        list->Freeze();list->DeleteAllItems();const auto term=search->GetValue().Lower();
        for(std::size_t i=0;i<rows.size();++i) {
            const auto& row=rows[i];
            if(category->GetSelection()>0&&category->GetStringSelection()!=wxui::toWx(row.category))continue;
            if(!term.empty()&&!wxui::toWx(row.category+" "+row.resource+" "+row.location+" "+row.message).Lower().Contains(term))continue;
            const auto index=list->InsertItem(list->GetItemCount(),wxui::toWx(row.category));
            list->SetItem(index,1,wxui::toWx(row.resource));list->SetItem(index,2,wxui::toWx(row.location));list->SetItem(index,3,wxui::toWx(row.message));list->SetItemData(index,i);
        }
        list->Thaw();go->Disable();count->SetLabel(wxString::Format("%ld of %zu results",list->GetItemCount(),rows.size()));
    };
    search->Bind(wxEVT_TEXT,[&](wxCommandEvent&){filter();});category->Bind(wxEVT_CHOICE,[&](wxCommandEvent&){filter();});
    list->Bind(wxEVT_LIST_ITEM_SELECTED,[&](wxListEvent&){go->Enable();});
    list->Bind(wxEVT_LIST_ITEM_DESELECTED,[&](wxListEvent&){go->Enable(list->GetSelectedItemCount()!=0);});
    list->Bind(wxEVT_LIST_ITEM_ACTIVATED,[&](wxListEvent&){dialog.EndModal(wxID_OK);});
    filter();wxui::applyTheme(&dialog,wxui::currentDarkMode());
    if(dialog.ShowModal()!=wxID_OK)return {};
    return std::size_t(list->GetItemData(list->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED)));
}
}
