#pragma once
#include "ObjectPalette.hpp"
#include "PalettePreview.hpp"
namespace neotoolkit {
wxDECLARE_EVENT(EVT_GROUP_CHANGED,wxCommandEvent);
class ObjectGroups final : public wxScrolledWindow {
public:
    ObjectGroups(wxWindow*,std::function<void()> save);
    void addFile(const std::filesystem::path&);
    void clearContext();
    void setContext(neomdl::model::GameVersion,neomdl::ResourceResolver,std::filesystem::path tlk);
    void setPlacementEnabled(bool save,bool place);
    bool placing() const;
    void stopPlacing();
    ObjectPlacementOptions placementOptions() const;
    std::shared_ptr<const ObjectClipboard> group() const {return preview_->group();}
    const auto& models() const {return preview_->groupModels();}
    const auto& outlines() const {return preview_->groupOutlines();}
private:
    void rebuild();
    void select();
    void changed();

    std::vector<std::filesystem::path> paths_;
    wxListCtrl* list_{};wxSearchCtrl* search_{};wxButton* save_{};wxButton* remove_{};
    wxToggleButton* place_{};wxChoice* surface_{};wxTextCtrl* heading_{};wxTextCtrl* height_{};wxStaticText* heightLabel_{};
    PalettePreview* preview_{};
    neomdl::model::GameVersion game_{};neomdl::ResourceResolver resolver_;std::filesystem::path tlk_;
    bool placementEnabled_{};
};
}
