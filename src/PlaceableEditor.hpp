#pragma once

#include "NeoModulePanel.hpp"
#include "BlueprintControls.hpp"
#include "ArchiveContext.hpp"
#include <core/AreaLoadTables.hpp>
#include <core/ModelDocument.hpp>
#include <core/CreatureAppearance.hpp>
#include <gff/AppModel.hpp>
#include <wx/panel.h>
#include <wx/timer.h>
#include <atomic>
#include <functional>
#include <future>

class wxStaticText;
class wxTextCtrl;
class wxButton;
class wxChoice;
class wxChoicebook;
namespace neomdl::ui {class ModelCanvas;}

namespace neotoolkit {

class CreatureLists;
class ItemListView;

class ObjectEditor final : public BlueprintControls {
public:
    ObjectEditor(wxWindow* parent,std::uint16_t type,Edit edit,Mutate mutate={});
    std::uint16_t type() const noexcept {return type_;}
    ~ObjectEditor() override;
    void open(const neogff::GffStruct& root,neomdl::ResourceResolver resolver,neomdl::model::GameVersion game);
    void refresh(const neogff::GffStruct& root);
    void refresh(const neogff::GffStruct& root,const neomdl::ResourceResolver& resolver) {tables_.resolver=resolver;refresh(root);}
    void refreshItems(const neomdl::ResourceResolver& resolver);
    bool applyPending();
    void showInventory();
    void clear();
    std::vector<std::filesystem::path> openPaths() const;
private:
    enum class Kind {Text,Number,Flag,Choice,LocalizedText,LocalizedRef,Color};
    struct Row {
        std::string field,type,label;Kind kind;wxWindow* control;
        double initial{};bool k2{};std::vector<unsigned> values;bool edited{};
        std::string tooltip;
    };
    struct CreaturePreview {
        neomdl::detail::AreaLoadTables tables;
        neomdl::CreatureAppearanceState state;
        neomdl::CreatureAppearance appearance;
        std::shared_ptr<neomdl::ModelDocument> document;
        std::string resourceErrors,status;
        bool choices{},replace{};
    };
    bool commit(std::size_t index);
    void loadChoices();
    void refreshInventory();
    void selectInventory(long index);
    void changeInventory(int action);
    void updatePreview();
    void updateCreaturePreview();
    void tickCreaturePreview();
    Edit edit_;
    Mutate mutate_;
    std::uint16_t type_;
    const neogff::GffStruct* root_{};
    neomdl::model::GameVersion game_{neomdl::model::GameVersion::Kotor2};
    neomdl::detail::AreaLoadTables tables_;
    std::vector<Row> rows_;
    std::shared_ptr<neomdl::ModelDocument> document_;
    std::vector<std::string> creatureKey_;
    std::optional<neomdl::CreatureAppearanceState> creatureState_;
    std::optional<neomdl::CreatureAppearance> creatureAppearance_;
    wxTimer previewTimer_;
    std::future<CreaturePreview> loading_;
    std::shared_ptr<std::atomic<bool>> previewCancel_;
    bool creatureRequested_{},loadChoiceTables_{};
    wxChoicebook* tabs_{};
    CreatureLists* lists_{};
    ItemListView* inventory_{};
    wxTextCtrl* itemDescription_{};
    wxButton* addItem_{};wxButton* duplicateItem_{};wxButton* removeItem_{};wxButton* editInventoryItem_{};
    std::vector<std::string> inventoryKey_;
    std::vector<std::uint8_t> inventorySnapshot_;
    std::string resourceErrors_,previewStatus_;
    wxChoice* animationPicker_{};
    neomdl::ui::ModelCanvas* canvas_{};
    wxStaticText* status_{};
    std::string modelName_;
    std::optional<std::uint16_t> animation_;
};

class ObjectEditorPanel : public neomodules::Panel {
public:
    using Panel::Panel;
    virtual bool openFile(const std::filesystem::path& path)=0;
    virtual bool openResource(neoshared::ResourceDocument resource,std::shared_ptr<ArchiveContext> archive={})=0;
};
ObjectEditorPanel* createObjectEditorPanel(wxWindow* parent,neomodules::Context context,std::uint16_t type,GameResources games);

// Remove only the English embedded override, preserving other translations.
void useBlueprintTlk(neogff::GffModel& model,const std::string& field);

// Materialize an omitted optional property only when the user edits it.
void editBlueprintField(neogff::GffModel& model,const std::string& path,const std::string& type,const std::string& value);

}
