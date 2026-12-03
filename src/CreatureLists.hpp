#pragma once
#include "PlaceableEditor.hpp"
#include <wx/grid.h>

class wxButton;

namespace neotoolkit {

class CreatureLists final : public wxPanel {
public:
    CreatureLists(wxWindow* parent,ObjectEditor::Mutate mutate);
    void setResources(neomdl::ResourceResolver resolver,neomdl::model::GameVersion game);
    void setEmbedded(bool value,std::function<void(const std::string&)> editItem) {embedded_=value;editItem_=std::move(editItem);}
    void refresh(const neogff::GffStruct& root);
    bool applyPending();
    void clear();
    void showInventory();
private:
    struct Column {std::string field,title,type,initial,table;long long minimum{},maximum{};};
    void selectList();
    std::string path() const;
    const neogff::GffList* list() const;
    std::string validate(int row,int column,const wxString& text) const;
    void change(const std::function<void(neogff::GffModel&)>& action,const std::string& label);
    void add();
    void remove();
    ObjectEditor::Mutate mutate_;
    neomdl::detail::AreaLoadTables tables_;
    neomdl::model::GameVersion game_{};
    const neogff::GffStruct* root_{};
    std::vector<Column> columns_;
    wxChoice* kind_{};wxChoice* class_{};
    wxGrid* grid_{};wxButton* add_{};wxButton* remove_{};wxButton* item_{};wxStaticText* status_{};
    bool embedded_{};std::function<void(const std::string&)> editItem_;
    int kindSelection_{},classSelection_{wxNOT_FOUND};
    bool changing_{},invalid_{};
};

}
