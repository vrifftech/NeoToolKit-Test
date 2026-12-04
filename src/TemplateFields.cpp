#include "TemplateFields.hpp"
#include <algorithm>

namespace neotoolkit {
std::vector<TemplateField> templateFields(std::uint16_t type,bool instanceOverrides) {
    using K=TemplateFieldKind;std::vector<TemplateField> fields;
    const auto add=[&](const char* group,const char* name,const char* format,const char* label,const char* tip,const char* initial="0",K kind=K::Number,bool k2=false)->TemplateField& {
        fields.push_back({group,name,format,label,tip,initial,kind,k2,{},{},{},{}});return fields.back();
    };
    const auto loc=[&](const char* group,const char* name,const char* label,const char* tip) {
        const auto english=std::string(label)+" (English)";
        const auto embedded=std::string(tip)+" Embedded English text takes precedence over the TLK reference, even when empty. Edit text opens all translations and the Use TLK action.";
        add(group,name,"CExoLocString",english.c_str(),embedded.c_str(),"",K::LocalizedText);
        add(group,name,"CExoLocString",(std::string(label)+" TLK reference").c_str(),"String number in dialog.tlk, used when the requested language has no embedded entry. -1 means no TLK reference.","-1",K::LocalizedRef);
    };
    if(type==2042) {
        add("General","Tag","CExoString","Tag","Identifier used by scripts to find this door. K2 can override it on the placed GIT object.","",K::Text,false);
        loc("General","LocName","Name","Name used for this door in the game interface and object-name queries.");
        loc("General","Description","Description","Description supplied by the door's Examine data.");
        add("General","Conversation","ResRef","Conversation","DLG resource associated with this door's conversation handling. Enter its resource name without .dlg.","",K::Text,false).resourceType=2029;
        add("General","Faction","DWORD","Faction","Faction used for the door's hostility relationships, including which creatures can trigger its attached trap.","0",K::Choice,false).table="repute";
        add("General","Static","BYTE","Static","Treat this as a static door. The game forces plot protection and uses the static-animation handling for its door type.","0",K::Flag,false);
        add("General","Plot","BYTE","Plot / invulnerable","Protect the door from destruction through its plot state. If Invulnerable exists, the game reads it instead of Plot. Static also forces plot protection.","0",K::Flag,false);
        add("Appearance","Appearance","DWORD","Door appearance","Nonzero values select a row in doortypes.2da. Zero selects the Generic door value instead. The game retains the low byte of this field.","0",K::Choice,false).table="doortypes";
        add("Appearance","GenericType","BYTE","Generic door","Row in genericdoors.2da used when Door appearance is zero. This table also supplies static-door animation information.","0",K::Choice,false).table="genericdoors";
        add("Appearance","OpenState","BYTE","Initial state","Initial closed, open-side-1, open-side-2 or destroyed state. The door type's animation support can override this state.","0",K::Choice,false).choices={{0,"Closed"},{1,"Open, side 1"},{2,"Open, side 2"},{3,"Destroyed"}};
        add("Appearance","UseTweakColor","BYTE","Use tint (K2)","Apply the stored tint color to the door model's illumination. A placed door's GIT settings override this template setting.","0",K::Flag,true);
        add("Appearance","TweakColor","DWORD","Tint color (K2)","Color applied to the door model when Use tint is enabled. A placed door can override this color.","0",K::Color,true);
        add("Locks","Lockable","BYTE","Lock interaction","Enable the door's lock-related interaction options, including Security where applicable. Initially locked controls the starting lock state separately.","0",K::Flag,false);
        add("Locks","Locked","BYTE","Initially locked","Start with this door locked. Opening then requires the appropriate key, Security action, or a script that changes the lock state.","0",K::Flag,false);
        add("Locks","KeyRequired","BYTE","Requires a key","Require the key item identified by Key tag rather than allowing the normal Security unlock attempt.","0",K::Flag,false);
        add("Locks","AutoRemoveKey","BYTE","Consume key","Remove the matching key item when it is used on this door.","0",K::Flag,false);
        add("Locks","KeyName","CExoString","Key tag","Tag of the key item accepted by the door. Enter an item tag, not a UTI resource name.","",K::Text,false);
        add("Locks","OpenLockDC","BYTE","Unlock DC","Security difficulty for unlocking this door. In K2, this is used in fixed-DC mode and is still adjusted by the game's difficulty setting.","0",K::Number,false);
        add("Locks","CloseLockDC","BYTE","Lock DC","Security difficulty for the action that locks an unlocked door. The locking action treats values below 1 as 1. Scripts can also read this value.","0",K::Number,false);
        add("Locks","OpenLockDiff","BYTE","Lock difficulty mode (K2)","Modes 0, 1 and 2 use 21 + Lock modifier + game difficulty adjustment. Mode 3 also adds the player's level at spawn + 7. Mode 4 uses Unlock DC + game difficulty adjustment. The desktop game's integer division makes modes 0 through 2 equivalent.","1",K::Choice,true).choices={{0,"Difficulty + modifier (0)"},{1,"Difficulty + modifier (1)"},{2,"Difficulty + modifier (2)"},{3,"Difficulty + level + modifier"},{4,"Fixed DC + difficulty"}};
        add("Locks","OpenLockDiffMod","CHAR","Lock modifier (K2)","Signed adjustment to K2's level-based unlock difficulty. It is not applied in fixed-DC mode.","0",K::Number,true);
        add("Durability","NotBlastable","BYTE","Disable mine placement (K2)","Remove the door's mine-placement actions from the Demolitions interface. Plot and hit-point settings control damage protection.","0",K::Flag,true);
        add("Durability","HP","SHORT","Maximum hit points","Base maximum hit points of the door.","1",K::Number,false);
        add("Durability","CurrentHP","SHORT","Starting hit points","Hit points when this template is loaded. The template loader limits this value to the door's maximum hit points.","1",K::Number,false);
        add("Durability","Min1HP","BYTE","Cannot fall below 1 HP","Keep subsequent hit-point reductions from taking the door below 1 HP.","0",K::Flag,false);
        add("Durability","Hardness","BYTE","Hardness","Permanent resistance applied to all damage types when the door is loaded.","0",K::Number,false);
        add("Durability","Fort","BYTE","Fortitude save","Door's Fortitude saving-throw value, used by the corresponding script saving-throw command.","0",K::Number,false);
        add("Durability","Ref","BYTE","Reflex save","Door's Reflex saving-throw value, used by the corresponding script saving-throw command.","0",K::Number,false);
        add("Durability","Will","BYTE","Will save","Door's Will saving-throw value, used by the corresponding script saving-throw command.","0",K::Number,false);
        add("Traps","TrapFlag","BYTE","Trapped","Enable the attached door trap. The trap type and event script determine its effect.","0",K::Flag,false);
        add("Traps","TrapType","BYTE","Trap type","Row in traps.2da for the attached trap. Its MineScript supplies the trap event script when On trap triggered is blank or default.","255",K::Choice,false).table="traps";
        add("Traps","TrapDetectable","BYTE","Detectable","Allow this door's attached trap to be detected.","1",K::Flag,false);
        add("Traps","TrapDisarmable","BYTE","Disarmable","Allow this door's attached trap to be disarmed.","1",K::Flag,false);
        add("Traps","TrapOneShot","BYTE","One shot","Disable the attached trap after it fires. The door itself remains.","1",K::Flag,false);
        add("Traps","TrapDetectDC","BYTE","Detection DC","Base difficulty for detecting the door trap. K2 also applies its game-difficulty adjustment.","0",K::Number,false);
        add("Traps","DisarmDC","BYTE","Disarm DC","Base difficulty for disarming the door trap. K2 also applies its game-difficulty adjustment.","0",K::Number,false);
        add("Appearance","PortraitId","WORD","Portrait ID","Door portrait row in portraits.2da. Reserved IDs allow a custom portrait; zero or an empty custom selection uses the game's door portrait behavior.","65535",K::Number,false);
        add("Appearance","Portrait","ResRef","Custom portrait","Portrait resource used when Portrait ID selects a custom portrait. Enter the complete resource name without its file extension.","",K::Text,false).resourceType=3007;
        add("Transition","LinkedToModule","ResRef","Destination module","Module resource name for this transition. A placed door's GIT record supplies the effective value when templates are enabled.","",K::Text,false).resourceType=2011;
        add("Transition","LinkedTo","CExoString","Destination tag","Tag of the linked destination door or waypoint. A placed door's GIT record supplies the effective value when templates are enabled.","",K::Text,false);
        add("Transition","LinkedToFlags","BYTE","Destination type","Door link type: 0 is unlinked, 1 links to a door, and 2 links to a waypoint. A placed GIT record can replace this value.","0",K::Choice,false).choices={{0,"Unlinked"},{1,"Door"},{2,"Waypoint"}};
        loc("Transition","TransitionDestin","Destination label","Text shown for the door's transition destination. A placed GIT object can override this label.");
        add("Transition","LoadScreenID","WORD","Loading screen","Loading-screen entry requested when using this door's transition. Zero leaves the transition without this explicit loading-screen override.","0",K::Choice,false).table="loadscreens";
        add("Scripts","OnOpen","ResRef","On open","Script run when the door opens. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnClosed","ResRef","On close","Script run when the door closes. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnLock","ResRef","On lock","Script run when the door receives a successful lock event. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnUnlock","ResRef","On unlock","Script run when the door receives a successful unlock event. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnFailToOpen","ResRef","On failed opening","Script run when an opening or unlocking attempt produces the failed-to-open event. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnDamaged","ResRef","On damaged","Script run when the door receives a damage event. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnDeath","ResRef","On destroyed","Script run when the door receives its destruction event. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnMeleeAttacked","ResRef","On attacked","Script run when the door receives an attack event, whether or not the attack damages it. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnSpellCastAt","ResRef","On spell cast at door","Script run when a Force power or spell-cast event targets the door. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnHeartbeat","ResRef","On heartbeat","Script run by the door's periodic heartbeat event. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnUserDefined","ResRef","On user-defined event","Script run when a user-defined event is delivered to the door. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnDialog","ResRef","On dialogue","Script handling the door's dialogue event. The default script name selects the game's standard door dialogue handler. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnClick","ResRef","On click","Script handling the door's click event. For a linked door, a blank or default script selects the game's transition handler. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnDisarm","ResRef","On disarm","Script run when the attached door trap is disarmed. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnTrapTriggered","ResRef","On trap triggered","Script run when the attached trap fires. Blank or default selects MineScript from the chosen traps.2da row. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
    }
    if(type==2040) {
        add("General","Tag","CExoString","Tag","Identifier used by scripts to find this encounter.","",K::Text,false);
        loc("General","LocalizedName","Name","Localized object name available to the game's object-name queries. It does not name the creatures spawned by the encounter.");
        add("Spawning","Active","BYTE","Initially active","Allow this encounter to activate and spawn when its conditions are met. Scripts can change the active state during play.","1",K::Flag,false);
        add("Spawning","PlayerOnly","BYTE","Player party only","Restrict activation to the player character or a current party member. Hostility and activation-area checks still apply.","0",K::Flag,false);
        add("Spawning","Faction","DWORD","Faction","Faction used to determine which creatures are hostile to this encounter and can activate it.","1",K::Choice,false).table="repute";
        add("Spawning","DifficultyIndex","INT","Difficulty","Row in encdifficulty.2da whose VALUE adjusts the encounter challenge budget. This does not directly change creature levels or stats.","-1",K::Choice,false).table="encdifficulty";
        fields.back().k2Tooltip="Row in encdifficulty.2da whose VALUE is returned by GetEncounterDifficulty. Scripts can use this value; the built-in K2 spawn selector does not use it.";
        add("Spawning","MaxCreatures","INT","Maximum creatures","Upper limit used when assembling the spawn list. Keep this at least as large as Recommended creatures.","8",K::Number,false).k2Tooltip="Upper end of the initial random creature count. Keep this at least as large as Recommended creatures.";
        add("Spawning","RecCreatures","INT","Recommended creatures","Preferred count used by encounter budgeting and refill logic. Keep this no greater than Maximum creatures.","2",K::Number,false).k2Tooltip="Lower end of the initial random creature count. Keep this no greater than Maximum creatures.";
        add("Spawning","SpawnOption","INT","Spawn mode","Once disables automatic continuous resetting. Continuous allows the reset logic to reactivate the encounter when Reset encounter and its respawn conditions permit it.","0",K::Choice,false).choices={{0,"Once"},{1,"Continuous"}};
        add("Spawning","Reset","BYTE","Reset encounter","Allow an exhausted continuous encounter to reactivate after the reset delay, subject to the respawn limit.","0",K::Flag,false);
        add("Spawning","ResetTime","INT","Reset delay (seconds)","Delay before an exhausted resettable encounter can reactivate. Used with Continuous spawn mode and Reset encounter.","60",K::Number,false);
        add("Spawning","Respawns","INT","Respawns (-1 = unlimited)","Limit on automatic reactivations after exhaustion. Zero allows no automatic respawns; -1 removes the limit.","0",K::Number,false);
        add("Scripts","OnEntered","ResRef","On enter","Script run for an object-enter event. The encounter processes its activation attempt before running this script. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnExit","ResRef","On exit","Script run for an object-exit event after the encounter updates its activation-area tracking. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnExhausted","ResRef","On exhausted","Script run when the encounter's spawned-creature count reaches exhaustion. Reset and respawn settings control subsequent reactivation. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnHeartbeat","ResRef","On heartbeat","Periodic script event while this encounter is active. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnUserDefined","ResRef","On user-defined event","Script run when a user-defined event is delivered to this encounter. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
    }
    if(type==2035) {
        add("General","Tag","CExoString","Tag","Identifier used by scripts to find and control this sound emitter.","",K::Text,false);
        add("Playback","Active","BYTE","Initially active","Start this emitter enabled when it loads. Its time schedule still decides whether it can play now.","1",K::Flag,false);
        add("Playback","Positional","BYTE","Positional sound","Locate this sound at the placed emitter and apply positional audio behavior. Distance settings matter for positional playback.","1",K::Flag,false);
        add("Playback","Looping","BYTE","Loop first sound","Use the game's looping streaming path to continuously replay the first sound. Use Repeat sound list for a sequence of separate sounds.","0",K::Flag,false);
        add("Playback","Continuous","BYTE","Repeat sound list","Start another pass after the last sound in the list finishes. A one-sound list with zero interval can use the game's loop optimization.","0",K::Flag,false);
        add("Playback","Random","BYTE","Shuffle repeated passes","Shuffle the list between repeated passes. The first pass follows the stored order.","0",K::Flag,false);
        add("Playback","Volume","BYTE","Volume","Base volume on the game's 0 to 127 scale. Positional attenuation and audio-group settings can further change the audible level.","127",K::Number,false);
        add("Playback","VolumeVrtn","BYTE","Volume variation","Random amount subtracted from or added to the base volume for sequential sound starts, limited to the game's volume range. The initial looping branch uses the base volume directly.","0",K::Number,false);
        add("Playback","PitchVariation","FLOAT","Pitch variation","Random pitch amount for sequential non-streaming playback, clamped by the game to 0 through 1. A valid Fixed pitch multiplier takes precedence.","0",K::Number,false);
        add("Playback","FixedVariance","FLOAT","Fixed pitch multiplier","Pitch multiplier for sequential non-streaming playback. Values from 0.5 through 2 are accepted; 1 keeps normal pitch. Use 0 to leave random pitch variation available.","1",K::Number,false);
        add("Playback","Interval","DWORD","Interval (milliseconds)","Delay before the initial scheduled sound and between separate sounds, after the previous sound finishes. Explicitly starting playback by script clears the initial delay. Looping playback does not use this sequence delay.","0",K::Number,false);
        add("Playback","IntervalVrtn","DWORD","Interval variation (milliseconds)","Random variation around a nonzero interval. Zero interval does not gain a delay from this value alone.","0",K::Number,false);
        add("Position / range","MinDistance","FLOAT","Full-volume distance","Inner distance used by positional attenuation. Inside this distance, distance attenuation does not reduce the configured source volume.","10",K::Number,false);
        add("Position / range","MaxDistance","FLOAT","Outer distance","Outer distance supplied to positional audio attenuation and range handling. Keep it beyond the full-volume distance.","20",K::Number,false);
        add("Playback","RandomPosition","BYTE","Vary single-sound repeats","Prevent a continuous one-sound list with zero interval from becoming an optimized loop. The desktop games do not move the sound source randomly.","0",K::Flag,false);
        add("Schedule","Times","BYTE","When to play","Play during the module's day phase, night phase, both, or the selected-hour mask. These use game time, not the computer clock.","3",K::Choice,false).choices={{0,"Selected hours"},{1,"Day"},{2,"Night"},{3,"Day and night"}};
        add("Schedule","Hours","DWORD","Selected hours","Allow playback during the checked game hours when When to play is Selected hours.","0",K::Hours,false);
    }
    if(type==2032) {
        add("General","Tag","CExoString","Tag","Identifier used by scripts to find this trigger.","",K::Text,false);
        loc("General","LocalizedName","Name","Localized name sent to the client for this trigger or mine.");
        add("General","Type","INT","Trigger type","Generic runs ordinary trigger events. Area transition enables transition behavior. Trap enables the mine-trigger path.","0",K::Choice,false).choices={{0,"Generic"},{1,"Area transition"},{2,"Trap"}};
        add("General","Faction","DWORD","Faction","Faction used when deciding which creatures are hostile to this mine trigger. A live trap creator can also affect the hostility check.","0",K::Choice,false).table="repute";
        add("General","Cursor","BYTE","Cursor style","Row in cursors.2da used to obtain the interaction cursor. Transition and mine types override the stored selection.","0",K::Choice,false).table="cursors";
        add("General","HighlightHeight","FLOAT","Highlight height","Vertical offset above and below the trigger footprint used to draw its highlight. Nonpositive input leaves the loader's existing height in place.","0.1",K::Number,false);
        add("Traps","TrapType","BYTE","Trap type","traps.2da row supplying the mine's model, detection/disarm difficulty values and default TrapScript.","255",K::Choice,false).table="traps";
        add("Traps","TrapDetectable","BYTE","Detectable","Allow this mine trigger to be detected. Difficulty comes from the selected traps.2da row.","0",K::Flag,false);
        add("Traps","TrapDisarmable","BYTE","Disarmable","Allow this mine trigger to be disarmed. Difficulty comes from the selected traps.2da row.","0",K::Flag,false);
        add("Traps","TrapOneShot","BYTE","One shot","Remove this mine trigger after it fires.","1",K::Flag,false);
        add("Traps","KeyName","CExoString","Disarming item tag","Tag of an item that disarms and removes this mine when its carrier would otherwise trigger it. The game checks carried and equipped items.","",K::Text,false);
        add("Traps","AutoRemoveKey","BYTE","Consume disarming item","Also remove the matching item when it disarms this mine trigger. The trigger is removed either way.","0",K::Flag,false);
        add("Transition","LinkedToModule","ResRef","Destination module","Module resource name for an area transition. A placed trigger's GIT record supplies the effective value when templates are enabled.","",K::Text,false).resourceType=2011;
        add("Transition","LinkedTo","CExoString","Destination tag","Tag identifying the transition destination. Direct cross-module trigger transitions use it as the destination waypoint tag. A placed GIT record can replace it.","",K::Text,false);
        add("Transition","LinkedToFlags","BYTE","Destination lookup","Value 2 makes GetWaypointByTrigger search waypoint tags. Other values use ordinary object-tag lookup. Zero does not disable an area-transition trigger.","0",K::Choice,false).choices={{0,"Object tag (0)"},{1,"Object tag (1)"},{2,"Waypoint tag"}};
        loc("Transition","TransitionDestin","Destination label","Localized label shown for the trigger's transition destination. A placed GIT object can override it.");
        add("Transition","LoadScreenID","WORD","Loading screen","Loading-screen entry requested by this trigger's click/transition handling. Zero leaves this explicit override unset.","0",K::Choice,false).table="loadscreens";
        add("Scripts","ScriptOnEnter","ResRef","On enter","Script for ordinary entry handling. Mine triggers call it after firing; area-transition triggers use their dedicated entry path. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","ScriptOnExit","ResRef","On exit","Script run for an object leaving the trigger. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","ScriptHeartbeat","ResRef","On heartbeat","Script run by the trigger's periodic heartbeat processing. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","ScriptUserDefine","ResRef","On user-defined event","Script handling a user-defined event delivered to this trigger. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnClick","ResRef","On click","Script handling a click on this trigger. A blank or default script selects the standard transition handler for an area transition. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnDisarm","ResRef","On disarm","Script run when the mine trigger is disarmed, including disarming through a matching item tag. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
        add("Scripts","OnTrapTriggered","ResRef","On trap triggered","Script run when the mine fires. Blank or default selects TrapScript from the chosen traps.2da row. Use the compiled script resource name without .ncs.","",K::Text,false).resourceType=2010;
    }
    if(type==2058) {
        add("General","Tag","CExoString","Tag","Identifier used by scripts and transitions to find this waypoint.","",K::Text,false);
        loc("General","LocalizedName","Name","Localized object name returned by object-name queries. Map marker text comes from Map note.");
        add("Map note","HasMapNote","BYTE","Has map note","Attach a map note to this waypoint. Initially visible controls whether that note starts enabled.","0",K::Flag,false);
        add("Map note","MapNoteEnabled","BYTE","Initially visible","Enable this waypoint's map note when the area loads. Requires Has map note; scripts can change visibility during play.","0",K::Flag,false);
        loc("Map note","MapNote","Map note","Localized text displayed for this waypoint's map marker.");
    }
    if(type==2044&&instanceOverrides) {
        add("Appearance","UseTweakColor","BYTE","Use tint (K2)","Apply the placed object's tint instead of the template's tint.","0",K::Flag,true);
        add("Appearance","TweakColor","DWORD","Tint color (K2)","Tint applied to this placed object's model illumination.","0",K::Color,true);
    }
    if(instanceOverrides) {
        fields.erase(std::remove_if(fields.begin(),fields.end(),[&](const auto& f) {
            return f.name!="LinkedToModule"&&f.name!="LinkedTo"&&f.name!="LinkedToFlags"&&f.name!="TransitionDestin"&&
                !((type==2042&&f.name=="Tag")||((type==2042||type==2044)&&(f.name=="UseTweakColor"||f.name=="TweakColor")));
        }),fields.end());
        for(auto& f:fields) {
            if(f.name=="Tag") {f.k2=true;f.tooltip="Tag of this placed door. If absent from the GIT, the game uses the blueprint's tag.";}
            if(f.name=="LinkedToModule")f.tooltip="Destination module for this placed transition, without a file extension.";
            if(f.name=="LinkedTo")f.tooltip=type==2042?"Destination door or waypoint tag for this placed door.":"Destination tag for this placed trigger. Direct cross-module transitions use a waypoint tag.";
            if(f.name=="LinkedToFlags"&&type==2042)f.tooltip="Link type for this placed door: 0 is unlinked, 1 links to a door, and 2 links to a waypoint.";
            if(f.name=="TransitionDestin"&&f.kind==K::LocalizedText)f.tooltip="English label shown at this transition. An embedded entry takes precedence over the TLK reference, including when empty. If the entire field is absent from the GIT, the blueprint supplies it.";
            if(f.name=="UseTweakColor")f.tooltip="Apply this placed object's tint color to its model illumination. This setting overrides the blueprint.";
            if(f.name=="TweakColor")f.tooltip="Tint color for this placed object when Use tint is enabled. This color overrides the blueprint.";
        }
    }
    return fields;
}
}
