#pragma once
#include "core/ModelDocument.hpp"
#include "core/AreaObject.hpp"
#include <wx/panel.h>
#include <wx/timer.h>
#include <atomic>
#include <future>
class wxStaticText;
namespace neomdl::ui {class ModelCanvas;}
namespace neotoolkit {
class PalettePreview final : public wxPanel {
public:
    PalettePreview(wxWindow*,std::function<void()> changed);
    ~PalettePreview() override;
    void open(neoshared::ResourceDocument,neomdl::ResourceResolver,neomdl::model::GameVersion,std::filesystem::path);
    void clear();
    std::shared_ptr<neomdl::AreaObject> placementModel() const {return placementModel_;}
private:
    struct Request {neoshared::ResourceDocument source;neomdl::ResourceResolver resolver;neomdl::model::GameVersion game;std::filesystem::path tlk;};
    struct Result {std::shared_ptr<neomdl::ModelDocument> model;std::shared_ptr<neomdl::AreaObject> placement;std::string summary,status;};
    void tick();
    static Result load(const Request&,const neoshared::bif::JobControl&);
    std::function<void()> changed_;
    neomdl::ui::ModelCanvas* canvas_{};wxStaticText* summary_{};wxStaticText* status_{};
    wxTimer timer_;std::future<Result> loading_;std::optional<Request> requested_;
    std::shared_ptr<std::atomic<bool>> cancel_;
    std::shared_ptr<neomdl::ModelDocument> model_;
    std::shared_ptr<neomdl::AreaObject> placementModel_;
};
}
