#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>
class wxWindow;
namespace neotoolkit {
struct EditorResult {
    std::string category,resource,location,message;
};
std::optional<std::size_t> showEditorResults(wxWindow*,const std::string& title,
    const std::vector<EditorResult>&,const std::array<std::string,4>& columns,
    const std::string& action="Go to",const std::string& initialSearch={});
}
