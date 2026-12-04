#pragma once

#include <gff/AppModel.hpp>
#include <core/ModelDocument.hpp>
#include <wx/panel.h>
#include <wx/image.h>
#include <wx/timer.h>
#include <functional>
#include <future>
#include <string>
#include <vector>

class wxButton;
class wxChoice;
class wxSlider;
class wxStaticText;
class wxTextCtrl;
class wxSimplebook;

namespace neotoolkit {

class AreaControls final : public wxPanel {
public:
    struct Actions {
        std::function<void(const std::string&,bool,const std::function<void(neogff::GffModel&)>&)> edit;
        std::function<void()> preview,save,viewGff,viewOverrides;
        std::function<neomdl::ResourceResolver()> resources;
        std::function<std::filesystem::path()> tlkPath;
    };
    AreaControls(wxWindow* parent,Actions actions);
    ~AreaControls() override;
    void load(const neogff::GffModel* model,bool k2,const std::string& area={},const neogff::GffStruct* git=nullptr);
    bool applyPending();
    void resourcesChanged();
    void enablePreview(bool enabled);
    void setGffVisible(bool visible);
    int previewPhase() const;
private:
    enum class Kind {Text,Number,Color,Flag,Wind,North};
    enum class Scope {Root,Room,Sound,Map};
    struct Row {
        Kind kind;Scope scope;
        std::string field,type,label,initial,tip;
        float maximum{},step{1};unsigned mask{};
        bool k2{},preview{};
        std::string boundPath{};
        wxWindow* control{};wxStaticText* caption{};
        wxSlider* slider{};wxTextCtrl* text{};
    };
    std::string path(const Row& row) const;
    const neogff::GffStruct* record(Scope scope) const;
    bool apply(std::size_t index,const std::string& value);
    void sliderChanged(std::size_t index,bool commit);
    void refreshRows();
    void refreshRooms();
    void refreshSounds();
    void showName();
    bool applyName(bool reference);
    void changeList(bool room,bool add);
    void paintMap();
    void mapClicked(wxPoint point);
    void tickMap();
    wxRect mapRect() const;
    std::vector<Row> rows_;
    const neogff::GffModel* model_{};
    bool k2_{};std::string area_;
    Actions actions_;
    wxChoice *phase_{},*category_{},*rooms_{},*sounds_{},*language_{},*mapPoint_{};
    wxSimplebook* pages_{};
    wxTextCtrl *nameReference_{},*nameText_{};
    std::vector<int> languageIds_;int nameLanguage_{};
    wxButton *save_{},*gff_{},*addRoom_{},*removeRoom_{},*addSound_{},*removeSound_{},*viewOverrides_{};
    wxStaticText *overrides_{},*mapStatus_{},*mapUnits_{};
    wxPanel* mapCanvas_{};wxImage mapImage_;
    std::future<std::unique_ptr<neomdl::ModelDocument>> mapLoading_;
    std::size_t mapRevision_{},loadingMapRevision_{};bool mapRequested_{};
    wxTimer mapTimer_;
};

}
