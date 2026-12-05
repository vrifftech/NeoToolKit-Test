#pragma once

#include "ModulePackage.hpp"

namespace neotoolkit {

struct ObjectClipboard {
    neomdl::model::GameVersion game;
    std::string source;
    neomdl::model::Vec3 center;
    std::vector<std::uint8_t> git;
    ModulePackage dependencies;
};

struct ObjectPaste {
    std::vector<std::uint8_t> git;
    std::map<std::pair<std::string,std::uint16_t>,neoshared::ResourceDocument> resources;
    std::vector<std::string> paths;
};

ObjectPaste prepareObjectPaste(const ObjectClipboard&,const std::vector<std::uint8_t>& destination,
    neomdl::model::Vec3 position,const neomdl::ResourceResolver&,float heading=0);
void saveObjectGroup(const ObjectClipboard&,const std::filesystem::path&);
ObjectClipboard loadObjectGroup(const std::filesystem::path&);

}
