#pragma once
#include "ArchiveContext.hpp"
#include <gff/AppModel.hpp>
#include <neoshared/bif/LooseArchiveCatalog.hpp>
#include <wx/panel.h>
#include <functional>
#include <stdexcept>

namespace neotoolkit {
struct BlueprintType {
    std::uint16_t type;
    const char* signature;
    const char* title;
};
inline constexpr BlueprintType blueprintTypes[]={
    {2027,"UTC","Creature"},{2044,"UTP","Placeable"},{2042,"UTD","Door"},
    {2040,"UTE","Encounter"},{2035,"UTS","Sound"},{2032,"UTT","Trigger"},{2058,"UTW","Waypoint"}
};
inline const BlueprintType& blueprintType(std::uint16_t type) {
    for(const auto& entry:blueprintTypes)if(entry.type==type)return entry;
    throw std::invalid_argument("Unsupported specialized blueprint type: "+std::to_string(type));
}
class BlueprintControls : public wxPanel {
public:
    using wxPanel::wxPanel;
    using Edit=std::function<void(const std::string&,const std::string&,const std::string&,const std::string&)>;
    using Mutate=std::function<void(const std::function<void(neogff::GffModel&)>&,const std::string&)>;
    virtual std::uint16_t type() const noexcept=0;
    virtual void open(const neogff::GffStruct&,neomdl::ResourceResolver,neomdl::model::GameVersion)=0;
    virtual void refresh(const neogff::GffStruct&)=0;
    virtual void refresh(const neogff::GffStruct&,const neomdl::ResourceResolver&)=0;
    virtual bool applyPending()=0;
    virtual void clear()=0;
    virtual std::vector<std::filesystem::path> openPaths() const=0;
    void setOpenReference(std::function<void(const std::string&,std::uint16_t)> open) {
        openReference_=std::move(open);for(auto* button:referenceButtons_) {button->Show(bool(openReference_));button->GetParent()->Layout();}
    }
    void openReference(const std::string& name,std::uint16_t type) {openReference_(name,type);}
    void addReferenceButton(wxWindow* button) {referenceButtons_.push_back(button);button->Hide();}
    void setEmbedded(bool embedded,std::function<void(const std::string&)> editItem={}) {embedded_=embedded;editItem_=std::move(editItem);}
    void setResourceContext(std::shared_ptr<neomdl::GameResourceSession> session,
            std::shared_ptr<neoshared::bif::LooseArchiveCatalog> catalog={},std::filesystem::path directory={},std::shared_ptr<ArchiveContext> archive={}) {
        session_=std::move(session);catalog_=std::move(catalog);directory_=std::move(directory);archive_=std::move(archive);
    }
protected:
    std::function<void(const std::string&,std::uint16_t)> openReference_;
    std::vector<wxWindow*> referenceButtons_;
    bool embedded_{};
    std::function<void(const std::string&)> editItem_;
    std::shared_ptr<neomdl::GameResourceSession> session_;
    std::shared_ptr<neoshared::bif::LooseArchiveCatalog> catalog_;
    std::filesystem::path directory_;
    std::shared_ptr<ArchiveContext> archive_;
};
BlueprintControls* createBlueprintControls(wxWindow*,std::uint16_t,BlueprintControls::Edit,BlueprintControls::Mutate);
}
