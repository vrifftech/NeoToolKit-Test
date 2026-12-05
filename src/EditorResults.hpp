#pragma once
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <wx/panel.h>
class wxButton;
class wxChoice;
class wxListCtrl;
class wxSearchCtrl;
class wxStaticText;
namespace neotoolkit {
struct EditorResult {
    std::string category,resource,location,message;
};
class EditorResultsPanel final : public wxPanel {
public:
    struct Actions {
        std::function<void(std::size_t)> activate;
        std::function<void()> refresh,close;
    };
    EditorResultsPanel(wxWindow*,const std::array<std::string,4>& columns,
        const std::string& action,Actions,const std::string& initialSearch={},const std::string& closeLabel="Hide");
    void setRows(std::vector<EditorResult>,const std::string& status={});
    void invalidate(const std::string& reason="Results are out of date. Refresh before navigating.");
    void focusSearch();
    bool current() const {return current_;}
private:
    void filter();
    void updateAction();
    void activate();
    wxChoice* category_{};
    wxSearchCtrl* search_{};
    wxListCtrl* list_{};
    wxStaticText* count_{};
    wxStaticText* status_{};
    wxButton* go_{};
    std::vector<EditorResult> rows_;
    Actions actions_;
    bool current_{};
};
std::optional<std::size_t> showEditorResults(wxWindow*,const std::string& title,
    const std::vector<EditorResult>&,const std::array<std::string,4>& columns,
    const std::string& action="Go to",const std::string& initialSearch={});
}
