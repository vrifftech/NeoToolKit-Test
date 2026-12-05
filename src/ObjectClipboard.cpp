#include "ObjectClipboard.hpp"
#include "ObjectPalette.hpp"
#include "ItemData.hpp"
#include "core/ModelTransform.hpp"
#include <cmath>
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
    neomdl::model::Vec3 position,const neomdl::ResourceResolver& resolve,float heading) {
    neogff::GffFile source,target;source.LoadBytes(clipboard.git);target.LoadBytes(destination);
    const auto rotation=neomdl::planarTransform(heading);
    const auto number=[](const Root& record,const char* label) {
        const auto* field=dynamic_cast<const neogff::GffFloatField*>(record.GetFieldByLabel(label));return field?field->value:0.0f;
    };
    const auto rotatePoint=[&](Root& record,const char* x,const char* y,const char* z,bool relative) {
        const neomdl::model::Vec3 value{number(record,x),number(record,y),number(record,z)};
        const auto point=relative?rotation.direction(value):rotation.point(value,clipboard.center);
        set(record,std::make_unique<neogff::GffFloatField>(x,point.x));set(record,std::make_unique<neogff::GffFloatField>(y,point.y));
    };
    if(heading!=0) {
        for(const auto& kind:kObjectKinds)if(auto* list=dynamic_cast<neogff::GffList*>(source.root()->GetFieldByLabel(kind.list)))for(auto& record:list->allStructs()) {
            rotatePoint(*record,kind.shortCoordinates?"X":"XPosition",kind.shortCoordinates?"Y":"YPosition",kind.shortCoordinates?"Z":"ZPosition",false);
            if(kind.bearing)set(*record,std::make_unique<neogff::GffFloatField>("Bearing",number(*record,"Bearing")+heading*0.017453292519943295f));
            else if(record->GetFieldByLabel("XOrientation")||record->GetFieldByLabel("YOrientation"))
                rotatePoint(*record,"XOrientation","YOrientation","ZOrientation",true);
            if(auto* geometry=dynamic_cast<neogff::GffList*>(record->GetFieldByLabel("Geometry")))for(auto& vertex:geometry->allStructs())
                rotatePoint(*vertex,kind.type==2032?"PointX":"X",kind.type==2032?"PointY":"Y",kind.type==2032?"PointZ":"Z",true);
            if(auto* spawns=dynamic_cast<neogff::GffList*>(record->GetFieldByLabel("SpawnPointList")))for(auto& spawn:spawns->allStructs()) {
                rotatePoint(*spawn,"X","Y","Z",false);
                if(spawn->GetFieldByLabel("Orientation")) {
                    const auto a=number(*spawn,"Orientation");const auto direction=rotation.direction({std::sin(a),std::cos(a),0});
                    set(*spawn,std::make_unique<neogff::GffFloatField>("Orientation",std::atan2(direction.x,direction.y)));
                }
            }
        }
        if(auto* cameras=dynamic_cast<neogff::GffList*>(source.root()->GetFieldByLabel("CameraList")))for(auto& camera:cameras->allStructs()) {
            const auto& p=dynamic_cast<const neogff::GffPositionField&>(*camera->GetFieldByLabel("Position"));
            const auto point=rotation.point({p.value[0],p.value[1],p.value[2]},clipboard.center);
            set(*camera,std::make_unique<neogff::GffPositionField>("Position",point.x,point.y,point.z));
            const auto& q=dynamic_cast<const neogff::GffOrientationField&>(*camera->GetFieldByLabel("Orientation"));
            const auto facing=rotation.facing({q.value[1],q.value[2],q.value[3],q.value[0]});
            set(*camera,std::make_unique<neogff::GffOrientationField>("Orientation",facing.w,facing.x,facing.y,facing.z));
        }
    }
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

namespace {
template<class T> const T& groupField(const Root& root,const char* name) {
    const auto* field=dynamic_cast<const T*>(root.GetFieldByLabel(name));
    if(!field)throw std::runtime_error(std::string("Invalid object group field: ")+name);
    return *field;
}
}
void saveObjectGroup(const ObjectClipboard& group,const std::filesystem::path& path) {
    neogff::GffFile file;file.NewFile("NGRP");auto& root=*file.root();
    root.AddField(std::make_unique<neogff::GffUInt32Field>("FormatVersion",1));
    root.AddField(std::make_unique<neogff::GffByteField>("Game",group.game==neomdl::model::GameVersion::Kotor1?1:2));
    root.AddField(std::make_unique<neogff::GffExoStringField>("Source",group.source));
    root.AddField(std::make_unique<neogff::GffPositionField>("Center",group.center.x,group.center.y,group.center.z));
    root.AddField(std::make_unique<neogff::GffVoidField>("Placements",group.git));
    auto resources=std::make_unique<neogff::GffList>("Resources");
    for(const auto& [key,source]:group.dependencies.resources) {
        auto item=std::make_unique<Root>();item->typeid_=0;
        item->AddField(std::make_unique<neogff::GffResRefField>("ResRef",key.first));
        item->AddField(std::make_unique<neogff::GffWordField>("ResType",key.second));
        item->AddField(std::make_unique<neogff::GffVoidField>("Data",source.bytes));resources->AddStruct(std::move(item));
    }
    root.AddField(std::move(resources));auto issues=std::make_unique<neogff::GffList>("Issues");
    for(const auto& issue:group.dependencies.issues) {
        auto item=std::make_unique<Root>();item->typeid_=0;
        item->AddField(std::make_unique<neogff::GffResRefField>("ResRef",issue.resource.first));
        item->AddField(std::make_unique<neogff::GffWordField>("ResType",issue.resource.second));
        item->AddField(std::make_unique<neogff::GffExoStringField>("Path",issue.path));
        item->AddField(std::make_unique<neogff::GffExoStringField>("Category",issue.category));
        item->AddField(std::make_unique<neogff::GffExoStringField>("Message",issue.message));issues->AddStruct(std::move(item));
    }
    root.AddField(std::move(issues));file.SaveFile(path);
}
ObjectClipboard loadObjectGroup(const std::filesystem::path& path) {
    neogff::GffFile file;file.LoadFile(path);
    if(file.filetype()!="NGRP")throw std::runtime_error("This file is not a NeoToolKit object group.");
    const auto& root=*file.root();
    if(groupField<neogff::GffUInt32Field>(root,"FormatVersion").value!=1)throw std::runtime_error("Unsupported object group version.");
    const auto game=groupField<neogff::GffByteField>(root,"Game").value;
    if(game!=1&&game!=2)throw std::runtime_error("Invalid object group game.");
    ObjectClipboard group;group.game=game==1?neomdl::model::GameVersion::Kotor1:neomdl::model::GameVersion::Kotor2;
    group.source=groupField<neogff::GffExoStringField>(root,"Source").GetString();
    const auto& center=groupField<neogff::GffPositionField>(root,"Center").value;group.center={center[0],center[1],center[2]};
    if(!std::isfinite(center[0])||!std::isfinite(center[1])||!std::isfinite(center[2]))throw std::runtime_error("Invalid object group center.");
    group.git=groupField<neogff::GffVoidField>(root,"Placements").data;
    neogff::GffFile git;git.LoadBytes(group.git);
    if(git.filetype()!="GIT")throw std::runtime_error("Object group placements are not a GIT resource.");
    std::size_t count=0;
    for(const auto& kind:kObjectKinds)if(git.root()->GetFieldByLabel(kind.list))count+=groupField<neogff::GffList>(*git.root(),kind.list).count();
    if(git.root()->GetFieldByLabel("CameraList"))for(const auto& camera:groupField<neogff::GffList>(*git.root(),"CameraList").allStructs()) {
        groupField<neogff::GffPositionField>(*camera,"Position");groupField<neogff::GffOrientationField>(*camera,"Orientation");groupField<neogff::GffIntField>(*camera,"CameraID");++count;
    }
    if(count==0)throw std::runtime_error("The saved group contains no placements.");
    for(const auto& item:groupField<neogff::GffList>(root,"Resources").allStructs()) {
        const Key key{neomdl::resourceKey(groupField<neogff::GffResRefField>(*item,"ResRef").GetString()),groupField<neogff::GffWordField>(*item,"ResType").value};
        neoshared::ResourceDocument resource;resource.fileName=key.first+"."+neomdl::resourceExtension(key.second);
        resource.identity="object-group:"+neoshared::pathToUtf8(path)+":"+resource.fileName;
        resource.sourceDescription="Saved group: "+neoshared::pathToUtf8(path);resource.protectedInputs={path};
        resource.type=key.second;resource.bytes=groupField<neogff::GffVoidField>(*item,"Data").data;
        if(!group.dependencies.resources.emplace(key,std::move(resource)).second)throw std::runtime_error("Duplicate resource in object group: "+key.first);
    }
    for(const auto& item:groupField<neogff::GffList>(root,"Issues").allStructs())group.dependencies.issues.push_back({
        {groupField<neogff::GffResRefField>(*item,"ResRef").GetString(),groupField<neogff::GffWordField>(*item,"ResType").value},
        groupField<neogff::GffExoStringField>(*item,"Path").GetString(),groupField<neogff::GffExoStringField>(*item,"Category").GetString(),groupField<neogff::GffExoStringField>(*item,"Message").GetString()});
    return group;
}
}
