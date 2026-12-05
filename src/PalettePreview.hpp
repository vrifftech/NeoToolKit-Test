#pragma once
#include "core/ModelDocument.hpp"
#include "core/AreaObject.hpp"
#include "wx/ModelCanvas.hpp"
#include "ObjectClipboard.hpp"
#include <wx/panel.h>
#include <wx/timer.h>
#include <atomic>
#include <future>
class wxStaticText;
namespace neomdl::ui {class ModelCanvas;}
namespace neotoolkit {
class PalettePreview final : public wxPanel {
public:
    PalettePreview(wxWindow*,std::function<void()> changed,bool groupView=false);
    ~PalettePreview() override;
    void open(neoshared::ResourceDocument,neomdl::ResourceResolver,neomdl::model::GameVersion,std::filesystem::path);
    void clear();
    void openGroup(const std::filesystem::path&,neomdl::model::GameVersion,neomdl::ResourceResolver,std::filesystem::path);
    std::shared_ptr<const ObjectClipboard> group() const {return group_;}
    const std::vector<neomdl::ui::AreaPlacementModel>& groupModels() const {return groupModels_;}
    const std::vector<std::vector<neomdl::model::Vec3>>& groupOutlines() const {return groupOutlines_;}
    std::shared_ptr<neomdl::AreaObject> placementModel() const {return placementModel_;}
private:
    struct Request {neoshared::ResourceDocument source;neomdl::ResourceResolver resolver;neomdl::model::GameVersion game;std::filesystem::path tlk;std::shared_ptr<const ObjectClipboard> group;bool templateRecord{true};std::filesystem::path groupPath;};
    struct Result {std::shared_ptr<neomdl::ModelDocument> model;std::shared_ptr<neomdl::AreaObject> placement;std::string summary,status;std::vector<neomdl::ui::AreaPlacementModel> models;std::vector<std::vector<neomdl::model::Vec3>> outlines;std::shared_ptr<const ObjectClipboard> group;};
    void tick();
    static Result load(const Request&,const neoshared::bif::JobControl&);
    static Result loadGroup(const Request&,const neoshared::bif::JobControl&);
    std::function<void()> changed_;bool groupView_{};
    neomdl::ui::ModelCanvas* canvas_{};wxStaticText* summary_{};wxStaticText* status_{};
    wxTimer timer_;std::future<Result> loading_;std::optional<Request> requested_;
    std::shared_ptr<std::atomic<bool>> cancel_;
    std::shared_ptr<neomdl::ModelDocument> model_;
    std::shared_ptr<neomdl::AreaObject> placementModel_;
    std::shared_ptr<const ObjectClipboard> group_;
    std::vector<neomdl::ui::AreaPlacementModel> groupModels_;
    std::vector<std::vector<neomdl::model::Vec3>> groupOutlines_;
};
}
