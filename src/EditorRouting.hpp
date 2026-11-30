#pragma once
#include <neoshared/bif/KeyBifArchive.hpp>
#include <gff/AppModel.hpp>
#include <core/ArchiveDocument.hpp>
#include <core/ModelFilenames.hpp>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
namespace neotoolkit {
enum class EditorKind : std::size_t {
    Tables, Soundsets, TalkTables, Gff, Dialogues, Journals, Models, Textures, Archives, Modules, Gui, Items, Placeables, Creatures, Stores, Doors, Encounters, Sounds, Triggers, Waypoints
};
inline constexpr std::size_t kEditorCount=20;
struct EditorChoice { EditorKind kind; std::string id; std::string label; };
inline std::string editorExtensionForPath(const std::filesystem::path& path) {
    return neomdl::asciiModelSuffix(path) ? ".mdl" : neoshared::pathToUtf8(path.extension());
}
inline std::vector<EditorChoice> editorsForExtension(std::string ext) {
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    if(!ext.empty() && ext.front()!='.')ext='.'+ext;
    if(ext==".rim"||ext==".mod"||ext==".mzd")return {{EditorKind::Archives,"neoerf","Open with NeoERF"},
        {EditorKind::Modules,"module","Open with Live Module Editor"}};
    if(ext==".git"||ext==".are"||ext==".ifo")return {{EditorKind::Modules,"module","Open with Live Module Editor"},
        {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(neoerf::isArchiveExtension(ext))return {{EditorKind::Archives,"neoerf","Open with NeoERF"}};
    if(ext==".2da"||ext==".gda")return {{EditorKind::Tables,"neo2da","Open with Neo2DA"}};
    if(ext==".ssf")return {{EditorKind::Soundsets,"neossf","Open with NeoSSF"}};
    if(ext==".tlk")return {{EditorKind::TalkTables,"neotlk","Open with NeoTLK"}};
    if(ext==".mdl"||ext==".mdx")return {{EditorKind::Models,"neomdl","Open with NeoMDL"}};
    if(ext==".tpc"||ext==".txb"||ext==".tga"||ext==".dds"||ext==".png"||
       ext==".jpg"||ext==".jpeg"||ext==".jpe"||ext==".bmp"||ext==".txi")
        return {{EditorKind::Textures,"neotpc","Open with NeoTPC"}};
    if(ext==".gui")return {{EditorKind::Gui,"neogui","Open with NeoGUI"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".dlg")return {{EditorKind::Dialogues,"neodlg","Open with NeoDLG"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".jrl")return {{EditorKind::Journals,"neojrl","Open with NeoJRL"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".utm")return {{EditorKind::Stores,"store","Open with Merchant Editor"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".uti")return {{EditorKind::Items,"item","Open with Item Editor"},
                            {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".utc")return {{EditorKind::Creatures,"creature","Open with Creature Editor"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".utp")return {{EditorKind::Placeables,"placeable","Open with Placeable Editor"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".utd")return {{EditorKind::Doors,"door","Open with Door Editor"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".ute")return {{EditorKind::Encounters,"encounter","Open with Encounter Editor"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".uts")return {{EditorKind::Sounds,"sound","Open with Sound Editor"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".utt")return {{EditorKind::Triggers,"trigger","Open with Trigger Editor"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(ext==".utw")return {{EditorKind::Waypoints,"waypoint","Open with Waypoint Editor"},
                           {EditorKind::Gff,"neogff","Open with NeoGFF"}};
    if(neogff::isKnownGffResourceExtension(ext))return {{EditorKind::Gff,"neogff","Open with NeoGFF"}};
    return {};
}
inline std::vector<EditorChoice> editorsForType(std::uint16_t type) {
    return editorsForExtension(neoshared::bif::resourceTypeExtension(type));
}
inline EditorKind selectResourceEditor(const std::vector<EditorChoice>& choices,const std::string& requested={}) {
    if(choices.empty())throw std::runtime_error("No integrated editor for this resource type.");
    if(requested.empty())return choices.front().kind;
    for(const auto& choice:choices)if(choice.id==requested)return choice.kind;
    throw std::runtime_error("The requested editor cannot open this resource type.");
}
} // namespace neotoolkit
