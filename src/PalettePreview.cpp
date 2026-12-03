#include "PalettePreview.hpp"
#include "ItemData.hpp"
#include "core/CreatureAppearance.hpp"
#include "core/Engine2DA.hpp"
#include "wx/ModelCanvas.hpp"
#include "NeoWxUi.hpp"
#include <gff/GffText.hpp>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace neotoolkit {
PalettePreview::PalettePreview(wxWindow* parent,std::function<void()> changed):wxPanel(parent),changed_(std::move(changed)),timer_(this) {
    auto* box=new wxBoxSizer(wxVERTICAL);summary_=new wxStaticText(this,wxID_ANY,"Select a blueprint to preview it.");box->Add(summary_,0,wxALL|wxEXPAND,5);
    canvas_=new neomdl::ui::ModelCanvas(this);canvas_->SetMinSize(FromDIP(wxSize(240,180)));box->Add(canvas_,1,wxEXPAND);
    status_=new wxStaticText(this,wxID_ANY,{});box->Add(status_,0,wxALL|wxEXPAND,5);SetSizer(box);
    Bind(wxEVT_TIMER,[this](wxTimerEvent&){tick();},timer_.GetId());
}
PalettePreview::~PalettePreview() {timer_.Stop();if(cancel_)cancel_->store(true);if(loading_.valid())loading_.wait();canvas_->setDocument(nullptr);DestroyChildren();}
void PalettePreview::clear() {
    if(cancel_)cancel_->store(true);
    requested_.reset();canvas_->setDocument(nullptr);model_.reset();placementModel_.reset();
    canvas_->setLoading(false);summary_->SetLabel("Select a blueprint to preview it.");status_->SetLabel({});changed_();
}
void PalettePreview::open(neoshared::ResourceDocument source,neomdl::ResourceResolver resolver,neomdl::model::GameVersion game,std::filesystem::path tlk) {
    clear();summary_->SetLabel(wxui::toWx(source.fileName));status_->SetLabel("Loading preview...");canvas_->setLoading(true);
    requested_=Request{std::move(source),std::move(resolver),game,std::move(tlk)};timer_.Start(50);
}
PalettePreview::Result PalettePreview::load(const Request& request,const neoshared::bif::JobControl& job) {
    neomdl::ResourceLoadScope work(job);neogff::GffFile file;file.LoadBytes(request.source.bytes);const auto& root=*file.root();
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
        const auto state=neomdl::readCreatureAppearance(root,true,request.resolver,diagnostics,job,request.game);creature=state;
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
                canvas_->setDocument(result.model.get());model_=std::move(result.model);placementModel_=std::move(result.placement);canvas_->setLoading(false);
                summary_->SetLabel(wxui::toWx(result.summary));summary_->Wrap(FromDIP(300));status_->SetLabel(wxui::toWx(result.status));status_->Wrap(FromDIP(300));Layout();changed_();
            }
        } catch(const neoshared::bif::JobCancelled&) {
            // Selection changed while this request was loading.
        } catch(const std::exception& error) {
            if(!cancel_->load()) {canvas_->setLoading(false);status_->SetLabel(wxui::toWx(error.what()));status_->Wrap(FromDIP(300));Layout();wxui::showError(this,error);}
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
