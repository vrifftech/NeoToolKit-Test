#include "ObjectClipboard.hpp"
#include "ObjectPalette.hpp"
#include "ItemData.hpp"
#include <gff/AppModel.hpp>
#include <algorithm>
#include <cctype>
#include <set>

namespace neotoolkit {
namespace {
using Key=std::pair<std::string,std::uint16_t>;
using Root=neogff::GffStruct;
void set(Root& root,std::unique_ptr<neogff::GffField> value) {
    const auto name=value->GetLabel();
    if(root.GetFieldByLabel(name))root.DeleteField(name);
    root.AddField(std::move(value));
}
std::unique_ptr<Root> clone(const Root& root) {
    auto copy=root.Clone();return std::unique_ptr<Root>(static_cast<Root*>(copy.release()));
}
bool templates(const Root& root) {
    const auto* flag=root.GetFieldByLabel("UseTemplates");return flag&&flag->GetString()!="0";
}
bool spatial(const std::string& name) {
    static const std::set<std::string> names{"ObjectId","X","Y","Z","XPosition","YPosition","ZPosition",
        "XOrientation","YOrientation","ZOrientation","Bearing","Position","Orientation","Geometry","SpawnPointList",
        "LinkedTo","LinkedToModule","LinkedToFlags","TransitionDestin","GeneratedType"};
    return names.count(name)!=0;
}
void move(Root& root,const char* x,const char* y,const char* z,neomdl::model::Vec3 offset) {
    const char* labels[]{x,y,z};const float delta[]{offset.x,offset.y,offset.z};
    for(unsigned i=0;i<3;++i) {
        const auto* field=dynamic_cast<const neogff::GffFloatField*>(root.GetFieldByLabel(labels[i]));
        set(root,std::make_unique<neogff::GffFloatField>(labels[i],(field?field->value:0)+delta[i]));
    }
}
}

ObjectPaste prepareObjectPaste(const ObjectClipboard& clipboard,const std::vector<std::uint8_t>& destination,
    neomdl::model::Vec3 position,const neomdl::ResourceResolver& resolve) {
    neogff::GffFile source,target;source.LoadBytes(clipboard.git);target.LoadBytes(destination);
    const bool sourceTemplates=templates(*source.root()),targetTemplates=templates(*target.root());
    const neomdl::model::Vec3 offset{position.x-clipboard.center.x,position.y-clipboard.center.y,position.z-clipboard.center.z};
    ObjectPaste result;result.resources=clipboard.dependencies.resources;
    const auto uniqueName=[&](std::string base,std::uint16_t type) {
        base=neomdl::resourceKey(base);if(base.empty())base="object";
        std::size_t count=1;std::string name;
        do {const auto suffix="_copy"+std::to_string(count++);name=base.substr(0,16-suffix.size())+suffix;}
        while(result.resources.count({name,type})||resolve(name,type));
        return name;
    };
    const auto saveTemplate=[&](const Root& record,const std::string& name,std::uint16_t type) {
        neogff::GffModel model;auto signature=neomdl::resourceExtension(type);
        std::transform(signature.begin(),signature.end(),signature.begin(),[](unsigned char c){return char(std::toupper(c));});
        model.newFile(signature);
        for(const auto& field:record.allFields())model.gff().root()->AddField(field->Clone());
        clearStoredObjectIds(*model.gff().root());
        set(*model.gff().root(),std::make_unique<neogff::GffResRefField>("TemplateResRef",name));
        neoshared::ResourceDocument resource;resource.fileName=name+"."+neomdl::resourceExtension(type);resource.type=type;
        resource.identity="clipboard:"+resource.fileName;resource.sourceDescription="Copied from "+clipboard.source;
        resource.bytes=model.gff().SaveBytes();result.resources.emplace(Key{name,type},std::move(resource));
    };
    const auto blueprint=[&](const std::string& name,std::uint16_t type) {
        const auto found=result.resources.find({neomdl::resourceKey(name),type});
        if(found==result.resources.end())throw std::runtime_error("Cannot convert this placement: missing copied blueprint "+name+"."+neomdl::resourceExtension(type));
        neogff::GffFile file;file.LoadBytes(found->second.bytes);return clone(*file.root());
    };
    for(const auto& kind:kObjectKinds) {
        const auto* list=dynamic_cast<const neogff::GffList*>(source.root()->GetFieldByLabel(kind.list));
        if(!list)continue;
        if(!target.root()->GetFieldByLabel(kind.list))target.root()->AddField(std::make_unique<neogff::GffList>(kind.list));
        auto& output=static_cast<neogff::GffList&>(*target.root()->GetFieldByLabel(kind.list));
        for(const auto& input:list->allStructs()) {
            auto record=clone(*input);
            if(kind.type!=2058&&sourceTemplates&&!targetTemplates) {
                record=blueprint(input->GetFieldByLabel(kind.reference)->GetString(),kind.type);
                for(const auto& field:input->allFields()) {
                    const auto name=field->GetLabel();
                    if(spatial(name)||name==kind.reference||(clipboard.game==neomdl::model::GameVersion::Kotor2&&
                        ((kind.type==2042&&name=="Tag")||((kind.type==2042||kind.type==2044)&&(name=="UseTweakColor"||name=="TweakColor")))))
                        set(*record,field->Clone());
                }
            } else if(kind.type!=2058&&!sourceTemplates&&targetTemplates) {
                auto authored=clone(*input);
                if(kind.type==2025)if(const auto* ref=storedItemReference(*input))authored=blueprint(ref->GetString(),2025);
                const auto* ref=input->GetFieldByLabel(kind.reference);
                const auto name=uniqueName(ref?ref->GetString():"object",kind.type);
                // Inline inventories contain complete items; template inventories contain references.
                for(const auto* label:{"ItemList","Equip_ItemList"})if(auto* items=dynamic_cast<neogff::GffList*>(authored->GetFieldByLabel(label)))
                    for(auto& entry:items->allStructs()) {
                        const auto* itemRef=storedItemReference(*entry);
                        const auto itemName=itemRef?neomdl::resourceKey(itemRef->GetString()):uniqueName(name,2025);
                        if(!itemRef) {
                            auto item=clone(*entry);
                            for(const auto* field:{"Repos_PosX","Repos_PosY","Infinite"})if(item->GetFieldByLabel(field))item->DeleteField(field);
                            saveTemplate(*item,itemName,2025);
                        }
                        auto sparse=std::make_unique<Root>();sparse->typeid_=entry->typeid_;
                        for(const auto* field:{"Repos_PosX","Repos_PosY","Infinite"})if(const auto* value=entry->GetFieldByLabel(field))sparse->AddField(value->Clone());
                        sparse->AddField(std::make_unique<neogff::GffResRefField>(std::string(label)=="Equip_ItemList"?"EquippedRes":"InventoryRes",itemName));
                        entry=std::move(sparse);
                    }
                auto& fields=authored->allFields();fields.erase(std::remove_if(fields.begin(),fields.end(),[](const auto& f){return spatial(f->GetLabel());}),fields.end());
                saveTemplate(*authored,name,kind.type);
                record=std::make_unique<Root>();
                for(const auto& field:input->allFields())if(spatial(field->GetLabel())||field->GetLabel()=="Tag"||field->GetLabel()=="UseTweakColor"||field->GetLabel()=="TweakColor")record->AddField(field->Clone());
                set(*record,std::make_unique<neogff::GffResRefField>(kind.reference,name));
            }
            record->typeid_=kind.structure;clearStoredObjectIds(*record);
            move(*record,kind.shortCoordinates?"X":"XPosition",kind.shortCoordinates?"Y":"YPosition",kind.shortCoordinates?"Z":"ZPosition",offset);
            if(kind.type==2040)if(auto* spawns=dynamic_cast<neogff::GffList*>(record->GetFieldByLabel("SpawnPointList")))
                for(auto& spawn:spawns->allStructs())move(*spawn,"X","Y","Z",offset);
            result.paths.push_back(std::string(kind.list)+"\\"+std::to_string(output.count()));output.AddStruct(std::move(record));
        }
    }
    if(const auto* cameras=dynamic_cast<const neogff::GffList*>(source.root()->GetFieldByLabel("CameraList"))) {
        if(!target.root()->GetFieldByLabel("CameraList"))target.root()->AddField(std::make_unique<neogff::GffList>("CameraList"));
        auto& output=static_cast<neogff::GffList&>(*target.root()->GetFieldByLabel("CameraList"));
        if(output.count()+cameras->count()>(clipboard.game==neomdl::model::GameVersion::Kotor1?50u:70u))throw std::runtime_error("Pasting this group would exceed the game's camera limit.");
        std::set<int> ids;for(const auto& camera:output.allStructs())ids.insert(std::stoi(camera->GetFieldByLabel("CameraID")->GetString()));
        for(const auto& camera:cameras->allStructs()) {
            auto record=clone(*camera);const auto& p=static_cast<const neogff::GffPositionField&>(*record->GetFieldByLabel("Position"));
            set(*record,std::make_unique<neogff::GffPositionField>("Position",p.value[0]+offset.x,p.value[1]+offset.y,p.value[2]+offset.z));
            int id=0;while(ids.count(id))++id;ids.insert(id);set(*record,std::make_unique<neogff::GffIntField>("CameraID",id));
            result.paths.push_back("CameraList\\"+std::to_string(output.count()));output.AddStruct(std::move(record));
        }
    }
    result.git=target.SaveBytes();return result;
}
}
