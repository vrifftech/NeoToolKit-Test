#pragma once
#include <gff/AppModel.hpp>
#include <core/ResourceContext.hpp>
class wxWindow;
namespace neotoolkit {
bool editGitProperties(wxWindow* parent,neogff::GffModel& git,const neogff::GffStruct* area,
    const neomdl::ResourceResolver& resources,bool k2,bool dark,bool& preview);
}
