#pragma once
#include "BlueprintControls.hpp"
#include <memory>

namespace neotoolkit {
class TemplateEditor final : public BlueprintControls {
public:
    TemplateEditor(wxWindow*,std::uint16_t,Edit,Mutate,bool instanceOverrides=false);
    ~TemplateEditor() override;
    std::uint16_t type() const noexcept override;
    void open(const neogff::GffStruct&,neomdl::ResourceResolver,neomdl::model::GameVersion) override;
    void refresh(const neogff::GffStruct&) override;
    void refresh(const neogff::GffStruct&,const neomdl::ResourceResolver&) override;
    bool applyPending() override;
    void clear() override;
    std::vector<std::filesystem::path> openPaths() const override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
