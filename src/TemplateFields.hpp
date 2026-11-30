#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace neotoolkit {
enum class TemplateFieldKind {Text,Number,Flag,Choice,LocalizedText,LocalizedRef,Color,Hours};
struct TemplateField {
    std::string group,name,type,label,tooltip,initial;
    TemplateFieldKind kind{TemplateFieldKind::Text};
    bool k2{};
    std::string table;
    std::uint16_t resourceType{};
    std::vector<std::pair<int,std::string>> choices;
    std::string k2Tooltip;
};
std::vector<TemplateField> templateFields(std::uint16_t type,bool instanceOverrides=false);
}
