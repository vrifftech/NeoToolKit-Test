#pragma once
#include "BlueprintControls.hpp"
#include <core/AreaLoadTables.hpp>
#include <neotlk/TlkLookup.hpp>

class wxListBox;
class wxButton;
class wxStaticText;
namespace neotoolkit {
class ItemProperties final : public wxPanel {
public:
    ItemProperties(wxWindow* parent,BlueprintControls::Mutate mutate,std::function<bool()> apply);
    void setResources(neomdl::ResourceResolver resolver,const std::filesystem::path& tlk,neomdl::model::GameVersion game);
    void refresh(const neogff::GffStruct& root);
    void clear();
private:
    void change(int action);
    void select();
    BlueprintControls::Mutate mutate_;
    std::function<bool()> apply_;
    neomdl::detail::AreaLoadTables tables_;
    neotlk::TlkLookup tlk_;
    const neogff::GffStruct* root_{};
    wxListBox* list_{};wxButton* add_{};wxButton* edit_{};wxButton* duplicate_{};wxButton* remove_{};wxStaticText* status_{};
    bool ready_{},k2_{};
};
}
