#pragma once

#include <map>
#include <string>

namespace neotoolkit {
inline const char* creatureFieldTooltip(const std::string& field) {
    static const std::map<std::string,const char*> text={
        {"Tag","Identifier used by scripts to find or recognize this creature. It can differ from the UTC filename."},
        {"FirstName","English first name stored in this UTC. An embedded English entry takes precedence, including an empty entry. Use TLK removes this override."},
        {"FirstName(strref)","String number in the game's dialogue text table for the first name. Used when the requested language has no embedded entry. -1 means no TLK reference."},
        {"LastName","English last name stored in this UTC. An embedded English entry takes precedence, including an empty entry. Use TLK removes this override."},
        {"LastName(strref)","String number in the game's dialogue text table for the last name. Used when the requested language has no embedded entry. -1 means no TLK reference."},
        {"Conversation","Default dialogue resource for this creature. Enter the DLG name without its extension. Dialogue scripts can choose a different conversation."},
        {"Gender","Gender used by dialogue, scripts and game rules. Choose the visible character model separately through Appearance."},
        {"Race","Rules race from racialtypes.2da, used for racial abilities, restrictions and effects. Choose the visible character model separately through Appearance."},
        {"GoodEvil","Light-side/dark-side alignment: 0 is fully dark, 50 is neutral and 100 is fully light. Used by alignment checks, Force-power costs and supported appearance changes."},
        {"FactionID","Initial faction, using the IDs defined by repute.2da. Faction relationships help determine who treats this creature as friendly or hostile; scripts can change them during play."},
        {"Gold","Credits carried by this creature. Party members use the shared party credit balance during play."},
        {"Appearance_Type","Appearance row that defines the creature's body, textures, default head and other appearance settings. Equipment can change the displayed body model and texture."},
        {"Hologram","Render the creature using K2's hologram effect."},
        {"PortraitId","Portrait row in portraits.2da. Values 65534 and 65535 select the custom portrait resource instead."},
        {"Portrait","Portrait resource name without its extension. Used when Portrait ID is 65534 or 65535."},
        {"SoundSetFile","Row in soundset.2da selecting the creature's voice reactions, such as combat and injury sounds. Use 65535 for no soundset."},
        {"Str","Base Strength before equipment and effects. Its modifier normally contributes to melee attack accuracy and damage."},
        {"Dex","Base Dexterity before equipment and effects. Its modifier contributes to ranged attacks, Defense and Reflex saves; armor can limit the Defense contribution."},
        {"Con","Base Constitution before equipment and effects. Its modifier contributes to hit points and Fortitude saves. K2 also uses base Constitution for implant requirements."},
        {"Int","Base Intelligence before equipment and effects. Affects skill points gained on level-up and Intelligence-based skill checks."},
        {"Wis","Base Wisdom before equipment and effects. Contributes to Force points, Force-power difficulty, Will saves and Wisdom-based skill checks."},
        {"Cha","Base Charisma before equipment and effects. Contributes to Persuade and Force-power difficulty. K1 also includes Charisma in Force-point totals; K2 does not."},
        {"NaturalAC","Innate bonus added to Defense alongside armor, Dexterity, class bonuses and effects."},
        {"HitPoints","Base maximum hit points before Constitution, feats and effects. Player-character rules can derive the maximum from level history, and K2 autobalancing can scale it on spawn."},
        {"CurrentHitPoints","Starting hit points before the game's stat adjustments. Match Base hit points for a creature starting at full health. K2 autobalancing can refill its health on spawn."},
        {"ForcePoints","Base Force-point pool before ability modifiers, feats and bonuses. K1 adds Wisdom and Charisma contributions; K2 adds Wisdom. Player-character rules can derive the pool from level history."},
        {"CurrentForce","Starting Force points before the game's stat adjustments. Match Base Force points for a full base pool. K1 applies Wisdom and Charisma contributions; K2 applies Wisdom."},
        {"fortbonus","Extra modifier added to Fortitude saves, in addition to class progression, Constitution and other bonuses. Negative values apply a penalty."},
        {"refbonus","Extra modifier added to Reflex saves, in addition to class progression, Dexterity and other bonuses. Negative values apply a penalty."},
        {"willbonus","Extra modifier added to Will saves, in addition to class progression, Wisdom and other bonuses. Negative values apply a penalty."},
        {"MovementRate","Walking and running speed profile from creaturespeed.2da. Choose 7: From appearance to use the movement profile selected by appearance.2da."},
        {"ChallengeRating","Rating used to calculate experience awarded for defeating this creature. K2 autobalancing can replace the effective rating using the player's level and the selected autobalance set."},
        {"MultiplierSet","Scaling profile from autobalance.2da for non-party creatures. 0 disables scaling; an omitted field uses row 3. Scaling can change combat stats and refill hit points on spawn."},
        {"Plot","Protects the creature from normal damage through the game's plot/invulnerability flag. If both fields exist, Invulnerable takes precedence."},
        {"Min1HP","Keeps hit points at a minimum of 1 when the game updates them. The creature can still lose health down to that limit."},
        {"PartyInteract","Allows party interaction with this creature when the main player character being incapacitated would otherwise block it."},
        {"NotReorienting","Keeps the creature from automatically turning to face the dialogue speaker. Scripts and dialogue animations can still change its orientation."},
        {"StealthMode","Loads the creature with stealth mode active. Detection still depends on the game's stealth and perception rules."},
        {"PerceptionRange","Sight and hearing distance profile from ranges.2da. Choose 11: From appearance to use appearance.2da. Player-character rules use the reserved PC profile instead."},
        {"ScriptHeartbeat","Script run periodically while this creature's AI is active. Enter the compiled script name without .ncs."},
        {"ScriptOnNotice","Script run when the creature gains or loses sight or hearing of another creature. Enter the compiled script name without .ncs."},
        {"ScriptSpellAt","Script handling a spell or Force power cast at this creature. Enter the compiled script name without .ncs."},
        {"ScriptAttacked","Script handling an attack attempt against the creature, including attacks that miss. Enter the compiled script name without .ncs."},
        {"ScriptDamaged","Script run when the creature takes damage. Enter the compiled script name without .ncs."},
        {"ScriptDisturbed","Script handling changes reported through the creature's inventory-disturbed event. Enter the compiled script name without .ncs."},
        {"ScriptEndRound","Script run when the creature finishes a combat round. Enter the compiled script name without .ncs."},
        {"ScriptDialogue","Script handling requests to talk to this creature. Empty or default uses k_hen_dialogue01. Enter the compiled script name without .ncs."},
        {"ScriptSpawn","Initialization script run when the creature first becomes active. K2 applies autobalancing before this hook. Enter the compiled script name without .ncs."},
        {"ScriptDeath","Script run when the creature dies. Enter the compiled script name without .ncs."},
        {"ScriptUserDefine","Script handling user-defined events sent to this creature. Read the event number with GetUserDefinedEventNumber(). Enter the compiled script name without .ncs."},
        {"ScriptOnBlocked","Script handling a blocked-path event for an NPC, such as a blocking door. Enter the compiled script name without .ncs."},
        {"ScriptEndDialogu","Script run when this creature's dialogue ends. Enter the compiled script name without .ncs."},
        {"Description","English description stored in this UTC. An embedded English entry takes precedence, including an empty entry. Use TLK removes this override. The game does not display this text in every creature interface."},
        {"Description(strref)","String number in the game's dialogue text table for the description. Used when the requested language has no embedded entry. -1 means no TLK reference."},
        {"DuplicatingHead","Explicit heads.2da row for an appearance with a separate head. 255 uses the appearance's head selection. An explicit override takes precedence over Use backup head."},
        {"UseBackupHead","Selects the appearance row's backuphead instead of normalhead. Applies to appearances with a separate head when Head override is 255."},
        {"IsPC","Uses player-character rules, including level-history-based stats and the PC perception profile. This flag alone does not recruit the creature into the party."},
        {"Disarmable","Allows the engine's disarm effect to remove the creature's right-hand weapon. Turning this off blocks that effect's weapon removal. It does not control mine disarming or scripts that directly remove items."},
        {"Commandable","Allows the creature to accept new action commands. Turning this off can prevent movement and other queued actions from being assigned."},
        {"IgnoreCrePath","Plans movement paths without treating other creatures as obstacles. Area walkmesh and other path restrictions still apply."},
        {"WillNotRender","Hides the creature's visual model. Its game object remains present for scripts and gameplay."},
        {"BaseCNPCAlignmen","Starting alignment used by the companion influence system. Use -1 to copy Alignment when the creature loads; otherwise use 0 for fully dark through 100 for fully light."},
        {"ItemComponent","Crafting components carried by this creature. Party members use the shared party component balance during play."},
        {"Chemicals","Crafting chemicals carried by this creature. Party members use the shared party chemical balance during play."},
        {"Experience","Experience already accumulated by this creature. Defeat rewards are calculated separately using Challenge rating."},
        {"SkillPoints","Skill points available to spend on level-up. Edit skill ranks under Abilities / equipment > Skills."},
        {"BonusForcePoints","Extra points added to the maximum Force-point pool, in addition to the base pool and Wisdom contribution."},
        {"CurrentForm","Active lightsaber or Force-form ID from spells.2da. Use 0 for no selected form. Selecting a form does not add it to the creature's known powers."},
        {"BodyBag","Row in bodybag.2da selecting the appearance used when the creature leaves a loot container after death."},
        {"BlindSpot","Width, in degrees, of the rear cone used for the NPC's -10 spot-check penalty against a player character. A larger value widens that cone; the engine's initial value is 120."},
    };
    return text.at(field);
}

inline const char* creatureColumnTooltip(int list,int column) {
    static const char* const text[][3]={
        {"Skill ranks before ability modifiers, equipment and effects. Each row corresponds to a fixed skill."},
        {"Class from classes.2da, used for class progression and abilities. The creature needs at least one class and can have up to three distinct classes.","Levels in this class. The creature's total level is the sum of its class levels. The game stores levels in a byte; the total must also fit 0 to 255. Editing this value does not populate feats, powers or skill ranks, or rewrite LvlStatList history."},
        {"Feat from feat.2da granted to the creature. Choose the intended feat or upgrade tier; the editor does not automatically add prerequisite entries."},
        {"Force power from spells.2da known by the selected class. Add each intended power or upgrade tier to that class's list."},
        {"Spell or ability from spells.2da granted through the creature's special-ability list, separately from its class power lists.","Makes this special-ability entry available for use. Checked stores 1; unchecked stores 0. This field is a readiness value, not a use count.","Caster level supplied for this special ability. Its script determines how the value affects duration, damage or other results."},
        {"Slot in which the item starts equipped. The item must be compatible with that slot. Alternate weapon slots are available in K2.","UTI resource used to create the equipped item. Enter the item filename without .uti, up to 16 characters.","Whether this equipped item can be left as loot when the creature dies. Use 1 for droppable or 0 for undroppable."},
        {"UTI resource used to create an item carried in the creature's inventory. Enter the item filename without .uti, up to 16 characters.","Whether this carried item can be left as loot when the creature dies. Use 1 for droppable or 0 for undroppable."},
    };
    if(list==7)return "Initial local boolean read by creature scripts. Each numbered row maps to one packed bit in SWVarTable; unrelated bits are preserved.";
    if(list==8)return "Initial local number read by creature scripts. Values range from 0 to 255; the row is the script variable index.";
    return text[list][column];
}
inline const char* creatureSkillTooltip(int row) {
    static const char* const text[]={
        "Computer Use ranks for computer-related checks, before ability modifiers and other bonuses.",
        "Demolitions ranks for setting, disabling and recovering mines, before ability modifiers and other bonuses.",
        "Stealth ranks used to avoid detection in stealth mode, before ability modifiers and other bonuses.",
        "Awareness ranks used to detect hidden creatures and mines, before ability modifiers and other bonuses.",
        "Persuade ranks used by dialogue persuasion checks, before ability modifiers and other bonuses.",
        "Repair ranks for repair-related checks and droid repair actions, before ability modifiers and other bonuses.",
        "Security ranks used to open locks, before ability modifiers and other bonuses.",
        "Treat Injury ranks used for medical healing, such as medpac use, before ability modifiers and other bonuses.",
    };
    return text[row];
}
} // namespace neotoolkit
