#pragma once
#include <core/GameResourceSession.hpp>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <optional>
#include <stdexcept>
namespace neotoolkit {
using TemplateGame=std::optional<neomdl::model::GameVersion>;
inline TemplateGame templateGame(const std::shared_ptr<neomdl::GameResourceSession>& session) {
    if(!session)return {};
    if(session->installation()->id=="kotor")return neomdl::model::GameVersion::Kotor1;
    if(session->installation()->id=="kotor2")return neomdl::model::GameVersion::Kotor2;
    throw std::invalid_argument("These template editors support K1 and K2 game resources.");
}
inline wxChoice* templateGameChoice(wxWindow* parent,wxSizer* row) {
    row->Add(new wxStaticText(parent,wxID_ANY,"Target game"),0,wxALIGN_CENTER_VERTICAL|wxALL,4);
    auto* choice=new wxChoice(parent,wxID_ANY);choice->Append("Choose game");choice->Append("K1");choice->Append("K2");choice->SetSelection(0);
    choice->SetToolTip("Game targeted by this document. Selecting a game does not rewrite its fields. Game resources selects matching preview assets separately.");row->Add(choice,0,wxALL,4);return choice;
}
inline TemplateGame templateGame(wxChoice* choice) {
    if(choice->GetSelection()==0)return {};
    return choice->GetSelection()==1?neomdl::model::GameVersion::Kotor1:neomdl::model::GameVersion::Kotor2;
}
inline void showTemplateGame(wxChoice* choice,TemplateGame game) {choice->SetSelection(!game?0:*game==neomdl::model::GameVersion::Kotor1?1:2);}
inline void retainTemplateGame(TemplateGame& target,std::shared_ptr<neomdl::GameResourceSession>& resources) {
    if(!target)target=templateGame(resources);
    else if(resources&&templateGame(resources)!=target)resources.reset();
}
}
