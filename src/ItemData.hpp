#pragma once
#include "core/AreaLoadTables.hpp"
#include <gff/GFFFile.hpp>
#include <neotlk/TlkLookup.hpp>
#include <array>

namespace neotoolkit {
// LoadItem checks EquippedRes, then InventoryRes, then reads embedded fields.
inline const neogff::GffResRefField* storedItemReference(const neogff::GffStruct& item) {
    if(const auto* ref=dynamic_cast<const neogff::GffResRefField*>(item.GetFieldByLabel("EquippedRes")))return ref;
    return dynamic_cast<const neogff::GffResRefField*>(item.GetFieldByLabel("InventoryRes"));
}
// A duplicated owner and its inventory must receive new runtime object IDs.
inline void clearStoredObjectIds(neogff::GffStruct& object) {
    if(object.GetFieldByLabel("ObjectId"))object.DeleteField("ObjectId");
    for(const auto* label:{"ItemList","Equip_ItemList"})
        if(auto* items=dynamic_cast<neogff::GffList*>(object.GetFieldByLabel(label)))
            for(const auto& item:items->allStructs())clearStoredObjectIds(*item);
}
struct ItemProperty {
    std::array<unsigned,8> fields{};
    bool active{},enabled{};
    unsigned type() const {return fields[0];}
    unsigned subtype() const {return fields[1];}
    unsigned value() const {return fields[3];}
};
struct ItemData {
    std::string name,description,icon,model,groundModel,texture,tag;
    std::uint32_t upgrades{},nameRef{0xffffffffu},cost{};
    std::map<int,std::string> names;
    std::vector<ItemProperty> properties;
    int baseItem{30};
    unsigned stack{1},maximumStack{},group{},modelType{},modelVariation{1},bodyVariation{},textureVariation{},charges{50},plot{},stolen{};
};
class ItemReader {
public:
    ItemReader(neomdl::ResourceResolver resolver,const neotlk::TlkLookup& tlk,bool k2)
        :tables_{std::move(resolver),{}},tlk_(tlk),k2_(k2) {}
    ItemData read(const neogff::GffStruct&);
    ItemData readInstance(const neogff::GffStruct& item) {
        if(const auto* ref=storedItemReference(item)) {
            const auto name=ref->GetString();const auto source=tables_.resolver(name,2025);
            if(!source)throw std::runtime_error("Item template not found: "+name+".uti");
            neogff::GffFile file;file.LoadBytes(source->bytes);return read(*file.root());
        }
        return read(item);
    }
private:
    int integer(const std::string& file,int row,const std::string& column,int initial=0);
    std::string caption(const std::string& file,int row,const std::string& column="Name",int minimum=0);
    std::string localized(const neogff::GffStruct&,const std::string&);
    std::string propertyText(const ItemProperty&);
    std::pair<int,int> damageRange(unsigned);
    std::string details(const ItemData&);
    neomdl::detail::AreaLoadTables tables_;
    const neotlk::TlkLookup& tlk_;
    bool k2_{};
};
bool stackCompatible(const ItemData&,const ItemData&);
}
