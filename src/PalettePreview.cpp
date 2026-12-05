#include "PalettePreview.hpp"
#include "ItemData.hpp"
#include "ObjectPalette.hpp"
#include "core/CreatureAppearance.hpp"
#include "core/Engine2DA.hpp"
#include "wx/ModelCanvas.hpp"
#include "NeoWxUi.hpp"
#include <gff/GffText.hpp>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace neotoolkit {
PalettePreview::PalettePreview(wxWindow* parent,std::function<void()> changed,bool groupView):wxPanel(parent),changed_(std::move(changed)),groupView_(groupView),timer_(this) {
    auto* box=new wxBoxSizer(wxVERTICAL);summary_=new wxStaticText(this,wxID_ANY,groupView_?"Select a saved group. Choose game resources to load its preview.":"Select a blueprint to preview it.");summary_->Wrap(FromDIP(300));box->Add(summary_,0,wxALL|wxEXPAND,5);
    canvas_=new neomdl::ui::ModelCanvas(this);canvas_->SetMinSize(FromDIP(wxSize(240,180)));canvas_->Show(!groupView_);box->Add(canvas_,1,wxEXPAND);
    status_=new wxStaticText(this,wxID_ANY,{});box->Add(status_,0,wxALL|wxEXPAND,5);SetSizer(box);
    Bind(wxEVT_TIMER,[this](wxTimerEvent&){tick();},timer_.GetId());
}
PalettePreview::~PalettePreview() {timer_.Stop();if(cancel_)cancel_->store(true);if(loading_.valid())loading_.wait();canvas_->setDocument(nullptr);DestroyChildren();}
void PalettePreview::clear() {
    if(cancel_)cancel_->store(true);
    requested_.reset();canvas_->setDocument(nullptr);model_.reset();placementModel_.reset();groupModels_.clear();groupOutlines_.clear();group_.reset();
    canvas_->setLoading(false);summary_->SetLabel(groupView_?"Select a saved group. Choose game resources to load its preview.":"Select a blueprint to preview it.");summary_->Wrap(FromDIP(300));status_->SetLabel({});changed_();
}
void PalettePreview::open(neoshared::ResourceDocument source,neomdl::ResourceResolver resolver,neomdl::model::GameVersion game,std::filesystem::path tlk) {
    clear();canvas_->Show();summary_->SetLabel(wxui::toWx(source.fileName));status_->SetLabel("Loading preview...");canvas_->setLoading(true);
    requested_=Request{std::move(source),std::move(resolver),game,std::move(tlk),{},true,{}};timer_.Start(50);
}
void PalettePreview::openGroup(const std::filesystem::path& path,neomdl::model::GameVersion game,neomdl::ResourceResolver resolver,std::filesystem::path tlk) {
    clear();canvas_->Hide();summary_->SetLabel("Loading group preview...");
    requested_=Request{{},std::move(resolver),game,std::move(tlk),{},true,path};timer_.Start(50);Layout();
}
PalettePreview::Result PalettePreview::loadGroup(const Request& request,const neoshared::bif::JobControl& job) {
    const auto& group=*request.group;neogff::GffFile git;git.LoadBytes(group.git);Result result;
    const auto resolver=[saved=request.group,base=request.resolver](const std::string& name,std::uint16_t type)->std::optional<neoshared::ResourceDocument> {
        const auto found=saved->dependencies.resources.find({neomdl::resourceKey(name),type});
        if(found!=saved->dependencies.resources.end())return found->second;
        return base(name,type);
    };
    const auto number=[](const neogff::GffStruct& record,const char* label) {
        const auto* f=dynamic_cast<const neogff::GffFloatField*>(record.GetFieldByLabel(label));return f?f->value:0.0f;
    };
    const auto local=[&](neomdl::model::Vec3 p){return neomdl::model::Vec3{p.x-group.center.x,p.y-group.center.y,p.z-group.center.z};};
    const auto marker=[&](neomdl::model::Vec3 p) {
        result.outlines.push_back({{p.x-.15f,p.y,p.z},{p.x+.15f,p.y,p.z}});
        result.outlines.push_back({{p.x,p.y-.15f,p.z},{p.x,p.y+.15f,p.z}});
    };
    const auto* flag=git.root()->GetFieldByLabel("UseTemplates");const bool templates=flag&&flag->GetString()!="0";
    std::size_t count=0;
    for(const auto& kind:kObjectKinds)if(const auto* list=dynamic_cast<const neogff::GffList*>(git.root()->GetFieldByLabel(kind.list)))for(const auto& record:list->allStructs()) {
        job.check();++count;
        const auto p=local({number(*record,kind.shortCoordinates?"X":"XPosition"),number(*record,kind.shortCoordinates?"Y":"YPosition"),number(*record,kind.shortCoordinates?"Z":"ZPosition")});
        const auto frame=kind.bearing?neomdl::gitBearingFrame(p,number(*record,"Bearing")):
            neomdl::gitCreatureFrame(p,{number(*record,"XOrientation"),number(*record,"YOrientation"),number(*record,"ZOrientation")});
        marker(p);
        if(const auto* geometry=dynamic_cast<const neogff::GffList*>(record->GetFieldByLabel("Geometry"))) {
            std::vector<neomdl::model::Vec3> outline;
            for(const auto& v:geometry->allStructs())outline.push_back({p.x+number(*v,kind.type==2032?"PointX":"X"),p.y+number(*v,kind.type==2032?"PointY":"Y"),p.z+number(*v,kind.type==2032?"PointZ":"Z")});
            if(!outline.empty())outline.push_back(outline.front());
            result.outlines.push_back(std::move(outline));
        }
        if(const auto* spawns=dynamic_cast<const neogff::GffList*>(record->GetFieldByLabel("SpawnPointList")))for(const auto& spawn:spawns->allStructs())marker(local({number(*spawn,"X"),number(*spawn,"Y"),number(*spawn,"Z")}));
        if(kind.type!=2027&&kind.type!=2042&&kind.type!=2044&&kind.type!=2025)continue;
        neoshared::ResourceDocument source;bool templateRecord=templates;
        const neogff::GffField* ref=kind.type==2025?storedItemReference(*record):nullptr;
        if(templates||ref) {
            if(!ref)ref=record->GetFieldByLabel(kind.reference);
            if(!ref)throw std::runtime_error("Group placement has no blueprint reference.");
            auto resolved=resolver(ref->GetString(),kind.type);
            if(!resolved)throw std::runtime_error("Missing group blueprint: "+ref->GetString());
            source=std::move(*resolved);templateRecord=true;
            if(request.game==neomdl::model::GameVersion::Kotor2&&(kind.type==2042||kind.type==2044)) {
                neogff::GffFile blueprint;blueprint.LoadBytes(source.bytes);
                for(const auto* label:{"UseTweakColor","TweakColor"})if(const auto* value=record->GetFieldByLabel(label)) {
                    if(blueprint.root()->GetFieldByLabel(label))blueprint.root()->DeleteField(label);
                    blueprint.root()->AddField(value->Clone());
                }
                source.bytes=blueprint.SaveBytes();
            }
        } else {
            neogff::GffFile blueprint;blueprint.NewFile("GFF");for(const auto& field:record->allFields())blueprint.root()->AddField(field->Clone());
            source.fileName=std::string(kind.label)+" "+std::to_string(count);source.type=kind.type;source.bytes=blueprint.SaveBytes();
        }
        auto loaded=load({std::move(source),resolver,request.game,request.tlk,{},templateRecord,{}},job);
        if(loaded.placement)result.models.push_back({std::move(loaded.placement),frame});
        if(!loaded.status.empty())result.status+=loaded.summary.substr(0,loaded.summary.find('\n'))+": "+loaded.status+"\n";
    }
    if(const auto* cameras=dynamic_cast<const neogff::GffList*>(git.root()->GetFieldByLabel("CameraList")))for(const auto& camera:cameras->allStructs()) {
        const auto& p=dynamic_cast<const neogff::GffPositionField&>(*camera->GetFieldByLabel("Position"));marker(local({p.value[0],p.value[1],p.value[2]}));++count;
    }
    result.summary=std::to_string(count)+" objects. Paint group to preview the arrangement in the area.";
    for(const auto& issue:group.dependencies.issues)result.status+="Unresolved: "+issue.message+"\n";
    return result;
}
PalettePreview::Result PalettePreview::load(const Request& request,const neoshared::bif::JobControl& job) {
    neomdl::ResourceLoadScope work(job);
    if(!request.groupPath.empty()) {
        auto ready=request;ready.group=std::make_shared<const ObjectClipboard>(loadObjectGroup(request.groupPath));
        job.check();
        if(ready.group->game!=request.game)throw std::runtime_error("This group belongs to the other game. Open an area from the matching K1 or K2 installation.");
        auto result=loadGroup(ready,job);result.group=std::move(ready.group);return result;
    }
    neogff::GffFile file;file.LoadBytes(request.source.bytes);const auto& root=*file.root();
    const auto text=[&](const char* key){const auto* f=root.GetFieldByLabel(key);return f?f->GetString():std::string{};};
    const auto number=[&](const char* key){const auto v=text(key);return v.empty()?0u:unsigned(std::stoul(v));};
    neotlk::TlkLookup tlk;tlk.load(request.tlk);Result result;
    const auto nameField=request.source.type==2027?"FirstName":request.source.type==2044||request.source.type==2042||request.source.type==2051?"LocName":"LocalizedName";
    std::string name;
    if(const auto* field=dynamic_cast<const neogff::GffLocalizedStringField*>(root.GetFieldByLabel(nameField))) {
        bool embedded=false;for(const auto& value:field->substrings)if(unsigned(value.stringid)==tlk.languageId()*2) {name=neotlk::decodeTextBytes(value.GetString(),tlk.textEncoding());embedded=true;break;}
        if(!embedded&&field->strref!=0xffffffffu)name=tlk.resolveKotor(field->strref).value();
    }
    result.summary=(name.empty()?std::string{}:name+"\n")+request.source.fileName+"\nTag: "+text("Tag");
    neomdl::detail::AreaLoadTables tables{request.resolver,{}};std::string model,texture;
    neomdl::ObjectVisualStateLayer visual;
    auto kind=neomdl::AreaObjectKind::Placeable;
    std::optional<neomdl::CreatureAppearanceState> creature;
    if(request.source.type==2027) {
        kind=neomdl::AreaObjectKind::Creature;
        std::vector<std::string> diagnostics;
        const auto state=neomdl::readCreatureAppearance(root,request.templateRecord,request.resolver,diagnostics,job,request.game);creature=state;
        const auto appearance=neomdl::resolveCreatureAppearance(state,request.resolver,nullptr,job);
        result.model=neomdl::assembleCreatureAppearance(appearance,request.resolver,":palette",job);result.status=appearance.bodyModel;
        for(const auto& error:diagnostics)result.status+="\n"+error;
        for(const auto& error:appearance.diagnostics)result.status+="\n"+error;
    } else if(request.source.type==2044) {
        model=neomdl::resourceKey(tables.stringValue("placeables",number("Appearance"),"modelname"));
        if(number("Open"))visual.animation=neomdl::placeableServerAnimation(0x275bu);
        else if(const auto* animation=dynamic_cast<const neogff::GffIntField*>(root.GetFieldByLabel("Animation")))
            visual.animation=neomdl::placeableServerAnimation(static_cast<std::uint16_t>(animation->value));
        else visual.animation=neomdl::placeableServerAnimation(neomdl::placeableAnimationState(std::uint8_t(number("AnimationState"))).serverAnimation);
    } else if(request.source.type==2042) {
        kind=neomdl::AreaObjectKind::Door;
        const auto appearance=number("Appearance")&255u;
        if(appearance) {int visible=1;neomdl::engine2da::getInt(tables.table("doortypes"),int(appearance),"visiblemodel",visible);if(!visible) {result.status="This door appearance has no visible model.";return result;}}
        model=neomdl::resourceKey(tables.stringValue(appearance?"doortypes":"genericdoors",appearance?appearance:number("GenericType"),appearance?"model":"modelname"));
        const bool isStatic=number("Static")!=0;
        visual.animation=neomdl::doorTemplateAnimation(std::uint8_t(number("OpenState")),true,isStatic,
            isStatic?tables.stringValue("genericdoors",number("GenericType"),"StaticAnim"):std::string{});
    } else if(request.source.type==2025) {
        const auto item=ItemReader(request.resolver,tlk,request.game==neomdl::model::GameVersion::Kotor2).read(root);
        model=item.model;texture=item.texture;if(model.empty())result.status="This item has no standalone model.";result.summary+="\nQuantity: "+std::to_string(item.stack)+" | Value: "+std::to_string(item.cost);
    } else {
        result.status="This object uses a placement marker.";
        for(const auto* key:{"Conversation","Type","MaxCreatures","BuySellFlag","Positional","HasMapNote"})if(root.GetFieldByLabel(key))result.summary+="\n"+std::string(key)+": "+text(key);
    }
    if(!model.empty()) {
        auto source=request.resolver(model,2002);if(!source)throw std::runtime_error("Missing preview model: "+model+".mdl");
        auto document=std::make_shared<neomdl::ModelDocument>();document->openResource(std::move(*source),request.resolver,job,request.game);
        if(!texture.empty()) {std::string error;if(!document->loadRuntimeTexture(texture,request.resolver,error))throw std::runtime_error(error);}
        result.model=texture.empty()?document:neomdl::ModelDocument::visualView(document,":palette",texture);result.status=model;
    }
    if(result.model) {
        if(request.game==neomdl::model::GameVersion::Kotor2&&(request.source.type==2042||request.source.type==2044)&&number("UseTweakColor")) {
            const auto tint=number("TweakColor");
            visual.perObjectIllumination=neomdl::ObjectIllumination{true,{float(tint&255u)/255.0f,float((tint>>8u)&255u)/255.0f,float((tint>>16u)&255u)/255.0f}};
        }
        if(visual.animation) {
            std::string diagnostic;
            neomdl::resolveObjectAnimation(*visual.animation,request.resolver,*result.model,diagnostic);
            if(!diagnostic.empty())result.status+="\n"+diagnostic;
        }
        result.placement=std::make_shared<neomdl::AreaObject>(0x90000000u,kind,request.source.fileName,result.model,neomdl::model::EngineFrame{},std::nullopt);
        if(creature)result.placement->initializeCreatureForceSight(creature->alignment,creature->race);
        std::string error;if(!result.placement->applyAuthoredVisualState(visual,error))throw std::runtime_error(error);
        for(const auto& message:result.model->messages())result.status+="\n"+message;
    }
    job.check();return result;
}
void PalettePreview::tick() {
    if(loading_.valid()&&loading_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto result=loading_.get();if(!cancel_->load()) {
                canvas_->setDocument(result.model.get());model_=std::move(result.model);placementModel_=std::move(result.placement);group_=std::move(result.group);groupModels_=std::move(result.models);groupOutlines_=std::move(result.outlines);canvas_->setLoading(false);
                summary_->SetLabel(wxui::toWx(result.summary));summary_->Wrap(FromDIP(300));status_->SetLabel(wxui::toWx(result.status));status_->Wrap(FromDIP(300));Layout();changed_();
            }
        } catch(const neoshared::bif::JobCancelled&) {
            // Selection changed while this request was loading.
        } catch(const std::exception& error) {
            if(!cancel_->load()) {canvas_->setLoading(false);status_->SetLabel(wxui::toWx(error.what()));status_->Wrap(FromDIP(300));Layout();changed_();wxui::showError(this,error);}
        }
    }
    if(requested_&&!loading_.valid()) {
        auto request=std::move(*requested_);requested_.reset();cancel_=std::make_shared<std::atomic<bool>>(false);
        loading_=std::async(std::launch::async,[request=std::move(request),cancel=cancel_] {
            neoshared::bif::JobControl job;job.cancelled=[cancel]{return cancel->load();};return load(request,job);
        });
    }
    if(!loading_.valid()&&!requested_)timer_.Stop();
}
}
