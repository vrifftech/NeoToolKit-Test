#pragma once
#include "ObjectPalette.hpp"

namespace neotoolkit {
struct NewBlueprint {
    neoshared::ResourceDocument source;
    neomdl::ResourceResolver resources;
    bool editProperties{};
};
std::optional<NewBlueprint> runBlueprintWizard(wxWindow* parent,std::uint16_t type,
    const std::function<void(ObjectPalette&)>& configure,const neomdl::ResourceResolver& destination,std::optional<NewBlueprint> seed={});
}
