#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using uint32 = unsigned;
enum class BotState { BOT_STATE_COMBAT, BOT_STATE_NON_COMBAT };
enum { FORM_BEAR = 1, POWER_MANA, POWER_RAGE, CURRENT_MELEE_SPELL, UNIT_STAT_MELEE_ATTACKING, CAST_ANGLE_IN_FRONT };
struct Config
{
    uint32 mediumHealth = 70, almostFullHealth = 90, reactDelay = 100, globalCoolDown = 1500, sightDistance = 60;
} sPlayerbotAIConfig;

struct Unit
{
    bool creature = true, controlled = false, alive = true;
    bool IsCreature() const { return creature; }
    bool IsPlayerControlled() const { return controlled; }
    bool IsAlive() const { return alive; }
};

struct Player : Unit
{
    uint32 level = 10, mana = 300, rage = 0, hp = 100;
    bool group = false, bg = false, dungeon = false, duel = false, mounted = false;
    bool bear = false, melee = false, combat = false, queued = false, moving = false, facing = true;
    Unit* victim = nullptr;
    uint32 GetLevel() const { return level; }
    bool IsInWorld() const { return true; }
    bool GetGroup() const { return group; }
    bool InBattleGround() const { return bg; }
    Player* GetMap() { return this; }
    bool IsDungeon() const { return dungeon; }
    bool IsMounted() const { return mounted; }
    bool IsTaxiFlying() const { return false; }
    bool IsInCombat() const { return combat; }
    int GetShapeshiftForm() const { return bear ? FORM_BEAR : 0; }
    uint32 GetHealthPercent() const { return hp; }
    bool IsNonMeleeSpellCasted(bool) const { return false; }
    bool CanAttack(Unit*) const { return true; }
    bool CanReachWithMeleeAttack(Unit*) const { return melee; }
    bool HasSpell(uint32 id) const { return id == 768 ? level >= 20 : id != 0; }
    uint32 GetPower(int power) const { return power == POWER_MANA ? mana : rage; }
    bool GetCurrentSpell(int) const { return queued; }
    Unit* GetVictim() { return victim; }
    bool hasUnitState(int) const { return victim != nullptr; }
};

struct SpellEntry { uint32 cost; };
struct Spell
{
    static uint32 CalculatePowerCost(const SpellEntry* info, Player*) { return info->cost; }
};
struct Facade
{
    SpellEntry spells[4] = {{0}, {35}, {110}, {150}};
    SpellEntry const* LookupSpellInfo(uint32 id) { return &spells[id]; }
    bool IsInFront(Player* p, Unit*, uint32, int) { return p->facing; }
    void SetFacingTo(Player* p, Unit*) { p->facing = true; }
    bool isMoving(Player* p) { return p->moving; }
} sServerFacade;

struct PlayerbotAI
{
    Player player;
    Unit enemy;
    BotState state = BotState::BOT_STATE_COMBAT;
    bool hot = false, blocked = false, knowsBear = true, knowsMaul = true;
    std::vector<std::string> casts;
    Unit* GetUnit(int) { return &enemy; }
    BotState GetState() const { return state; }
    void RemoveShapeshift() { player.bear = false; }
    bool HasAura(std::string name, Player*) const { return name == "rejuvenation" && hot; }
    void StopMoving() { player.moving = false; }
    uint32 Value(std::string key, std::string spell) const
    {
        if (key == "spell cast useful") return true;
        if (spell == "wrath") return 1;
        if (spell == "bear form" && knowsBear) return 2;
        if (spell == "maul" && knowsMaul) return 3;
        return 0;
    }
    bool CanCastSpell(std::string spell, Unit*, int) const
    {
        if (blocked) return false;
        if (spell == "bear form") return knowsBear && player.mana >= sServerFacade.spells[2].cost;
        if (spell == "maul") return knowsMaul && player.bear;
        return !player.bear;
    }
    bool CastSpell(std::string spell, Unit* target, void*, bool, uint32* duration)
    {
        if (target != ((spell == "wrath" || spell == "maul") ? &enemy : &player)) return false;
        casts.push_back(spell);
        if (spell == "wrath") player.mana -= sServerFacade.spells[1].cost;
        if (spell == "bear form") player.bear = true;
        if (spell == "maul") player.queued = true;
        if (spell == "rejuvenation") hot = true;
        *duration = 2000;
        return true;
    }
};

struct Event {};
struct NextAction
{
    std::string name;
    NextAction(std::string n) : name(n) {}
    static NextAction** array(int, NextAction* first, void*) { return new NextAction*[2]{first, nullptr}; }
};
struct Trigger
{
    PlayerbotAI* ai;
    Player* bot;
    Trigger(PlayerbotAI* a, const char*) : ai(a), bot(&a->player) {}
    virtual bool IsActive() = 0;
};
struct Action
{
    PlayerbotAI* ai;
    Player* bot;
    uint32 duration = 0;
    Action(PlayerbotAI* a, const char*) : ai(a), bot(&a->player) {}
    virtual bool isUseful() = 0;
    virtual NextAction** getPrerequisites() = 0;
    virtual bool Execute(Event&) = 0;
    void SetDuration(uint32 value) { duration = value; }
};
#define AI_VALUE(type, key) 0
#define AI_VALUE2(type, key, name) ai->Value(key, name)
#include "feral_leveling.inc"
namespace ai
{
    using BuffTrigger = Trigger;
    #include "cat_form.inc"
}

static void Check(bool ok, const char* message)
{
    if (!ok) { std::cerr << message << '\n'; std::exit(EXIT_FAILURE); }
}

int main()
{
    PlayerbotAI ai;
    Player& p = ai.player;
    ai::druid::FeralLevelingTrigger trigger(&ai);
    ai::druid::FeralLevelingAction action(&ai);
    ai::CatFormTrigger cat(&ai);
    Event event;
    auto prerequisite = [&]() {
        NextAction** list = action.getPrerequisites();
        if (!list) return std::string{};
        std::string name = list[0]->name;
        delete list[0];
        delete[] list;
        return name;
    };
    for (uint32 level : {9u, 10u, 19u, 20u, 60u})
    {
        p.level = level;
        Check(trigger.IsActive() == (level >= 10 && level < 20), "level gate");
    }
    p.level = 14;
    for (bool* excluded : {&p.bg, &p.group, &p.dungeon, &p.duel, &p.mounted})
    {
        Check(action.isUseful(), "queued solo action");
        *excluded = true;
        Check(!trigger.IsActive() && !action.Execute(event), "scope changed before execution");
        *excluded = false;
    }
    ai.enemy.controlled = true;
    Check(!action.isUseful(), "player pet");
    ai.enemy.controlled = false;
    ai.enemy.creature = false;
    Check(!action.isUseful(), "enemy player");
    ai.enemy.creature = true;
    Check(prerequisite() == "reach spell::wrath::current target", "use Wrath range");
    p.moving = true;
    p.facing = false;
    Check(action.Execute(event) && p.facing && action.Execute(event) && !p.moving && ai.casts.empty(), "turn and stop");
    sServerFacade.spells[1].cost = 55;
    p.mana = 220;
    Check(action.Execute(event) && action.duration == 2000, "first Wrath");
    p.combat = true;
    Check(action.Execute(event) && p.mana == 110 && !action.isUseful(), "preserve bear mana");
    p.mana = 200;
    Check(!prerequisite().empty(), "ranged decision");
    p.melee = true;
    Check(action.Execute(event) && p.bear, "target arrived during approach");
    p.rage = 149;
    Check(!action.isUseful() && !cat.IsActive(), "keep bear form while waiting for rage");
    p.rage = 150;
    Check(prerequisite() == "melee", "start swings before Maul");
    p.victim = &ai.enemy;
    Check(prerequisite().empty() && action.Execute(event) && !action.isUseful(), "queue once at 15 rage");
    p.queued = false;
    sServerFacade.spells[3].cost = 100;
    p.rage = 100;
    Check(action.Execute(event), "talent-modified Maul cost");
    p.melee = false;
    Check(!action.isUseful(), "pursue in bear");
    Check(ai.casts == std::vector<std::string>{"wrath", "wrath", "bear form", "maul", "maul"}, "combat sequence");
    ai.state = BotState::BOT_STATE_NON_COMBAT;
    Check(!action.isUseful(), "no recovery before combat ends");
    p.combat = false;
    Check(action.Execute(event) && !p.bear, "leave bear");
    p.hp = 69;
    Check(action.Execute(event) && ai.casts.back() == "healing touch", "direct heal");
    p.hp = 70;
    Check(action.Execute(event) && ai.casts.back() == "rejuvenation" && !action.isUseful(), "no duplicate HoT");
    ai.hot = false;
    p.hp = 90;
    Check(!trigger.IsActive() && !action.isUseful(), "ready to pull");
    ai.state = BotState::BOT_STATE_COMBAT;
    ai.blocked = true;
    Check(!action.Execute(event), "respect native spell failure");
    ai.blocked = false;
    ai.knowsBear = false;
    Check(!action.isUseful(), "unlearned form");
    ai.knowsBear = true;
    p.level = 20;
    Check(!action.Execute(event) && cat.IsActive(), "hand off to cat at level 20");
    std::cout << "Feral leveling checks passed\n";
}
