#include <cstdlib>
#include <ctime>
#include <iostream>
#include <string>
#include <vector>

using uint32 = unsigned;
using ObjectGuid = unsigned;
enum class BotState { BOT_STATE_COMBAT, BOT_STATE_NON_COMBAT };
enum class BotCheatMask { item };
enum { UNIT_STAND_STATE_STAND };
enum SpellCastResult { SPELL_CAST_OK, SPELL_FAILED_NOT_SHAPESHIFT, SPELL_FAILED_ONLY_SHAPESHIFT };
enum { UNIT_FIELD_FLAGS, UNIT_FLAG_SILENCED };
enum { FORM_NONE, FORM_BEAR, FORM_CAT, FORM_DIREBEAR, FORM_TRAVEL, POWER_MANA, POWER_RAGE, POWER_ENERGY, CURRENT_MELEE_SPELL,
    UNIT_STAT_MELEE_ATTACKING, CAST_ANGLE_IN_FRONT, MOVE_RUN, DIST_CALC_COMBAT_REACH_WITH_MELEE };
struct Config
{
    uint32 mediumMana = 40;
    uint32 lowHealth = 50, mediumHealth = 70, almostFullHealth = 90, reactDelay = 100, globalCoolDown = 1500, sightDistance = 60;
} sPlayerbotAIConfig;

struct Unit
{
    bool creature = true, controlled = false, alive = true;
    bool moving = false;
    Unit* victim = nullptr;
    Unit* GetVictim() { return victim; }
    ObjectGuid guid = 1;
    ObjectGuid GetObjectGuid() const { return guid; }
    float GetSpeed(int) const { return 7.0f; }
    bool IsCreature() const { return creature; }
    bool IsPlayerControlled() const { return controlled; }
    bool IsAlive() const { return alive; }
};

struct Player : Unit
{
    uint32 level = 10, mana = 300, rage = 0, hp = 100;
    bool group = false, bg = false, dungeon = false, duel = false, mounted = false;
    bool bear = false, melee = false, combat = false, queued = false, facing = true;
    bool cat = false, learnedCat = true, primalFury = false;
    bool sitting = false, travel = false, casting = false, gcd = false, silenced = false, charm = false;
    bool eating = false, drinking = false;
    uint32 maxMana = 500;
    bool HasAura(uint32 id) const { return id == 24005 ? eating : id == 24355 && drinking; }
    void SetStandState(int) { sitting = eating = drinking = false; }
    void RemoveSpellCooldown(const struct SpellEntry&) {}
    float GetPowerPercent(int power) const { return 100.f * GetPower(power) / GetMaxPower(power); }
    uint32 energy = 100, points = 0;
    float gap = 16;
    ObjectGuid combo = 1;
    ObjectGuid GetComboTargetGuid() const { return combo; }
    uint32 GetComboPoints() const { return points; }
    uint32 GetMapId() const { return dungeon ? 33 : 1; }
    float GetDistance(Unit*, bool, int) const { return gap; }
    uint32 GetLevel() const { return level; }
    bool IsInWorld() const { return true; }
    bool GetGroup() const { return group; }
    bool InBattleGround() const { return bg; }
    Player* GetMap() { return this; }
    bool IsDungeon() const { return dungeon; }
    bool IsMounted() const { return mounted; }
    bool IsTaxiFlying() const { return false; }
    bool IsInCombat() const { return combat; }
    int GetShapeshiftForm() const { return travel ? FORM_TRAVEL : bear ? FORM_BEAR : cat ? FORM_CAT : FORM_NONE; }
    bool IsSitState() const { return sitting; }
    bool HasCharm() const { return charm; }
    bool HasFlag(int, int) const { return silenced; }
    bool HasGCD(const struct SpellEntry*) const { return gcd; }
    uint32 GetHealthPercent() const { return hp; }
    bool IsNonMeleeSpellCasted(bool) const { return casting; }
    bool CanAttack(Unit*) const { return true; }
    bool CanReachWithMeleeAttack(Unit*) const { return melee; }
    bool HasSpell(uint32 id) const
    {
        if (id == 16961 || id == 16958) return primalFury;
        return id == 768 ? learnedCat && level >= 20 : id != 0;
    }
    uint32 GetPower(int power) const { return power == POWER_MANA ? mana : power == POWER_ENERGY ? energy : rage; }
    uint32 GetMaxPower(int power) const { return power == POWER_MANA ? maxMana : 100; }
    bool GetCurrentSpell(int) const { return queued; }
    bool hasUnitState(int) const { return victim != nullptr; }
};
#include "feral_spec.inc"

struct SpellEntry { uint32 cost; };
struct Spell
{
    static uint32 CalculatePowerCost(const SpellEntry* info, Player*) { return info->cost; }
};
struct Facade
{
    SpellEntry spells[14] = {{0}, {35}, {110}, {150}, {100}, {45}, {30}, {0}, {35}, {130}, {65}, {40}, {30}, {20}};
    SpellEntry const* LookupSpellInfo(uint32 id) { return &spells[id == 24005 || id == 24355 ? 0 : id]; }
    bool IsInFront(Player* p, Unit*, uint32, int) { return p->facing; }
    void SetFacingTo(Player* p, Unit*) { p->facing = true; }
    bool isMoving(Unit* p) { return p->moving; }
} sServerFacade;

struct Action;
struct AiObjectContext
{
    Action* drink = nullptr;
    Action* food = nullptr;
    Action* GetAction(std::string name) { return name == "drink" ? drink : food; }
};
struct PlayerbotAI
{
    Player player;
    Unit enemy;
    BotState state = BotState::BOT_STATE_COMBAT;
    bool hot = false, blocked = false, knowsBear = true, knowsMaul = true;
    bool fire = false, bite = true, clear = false, prowl = false, pve = true, tank = false;
    AiObjectContext context;
    AiObjectContext* GetAiObjectContext() { return &context; }
    bool food = false, freeItems = true, water = false, rations = false;
    bool HasCheat(BotCheatMask) const { return freeItems; }
    bool buffs = true, mark = true, thorns = true, omen = true, gift = false, shield = false, knowsOmen = false;
    bool HasStrategy(std::string name, BotState) const
    {
        if (name == "food") return food;
        return name == "dps feral pve" ? pve : name == "buff dps feral pve" ? buffs : tank;
    }
    bool HasSpell(std::string name) const { return Value("spell id", name) != 0; }
    std::vector<std::string> casts;
    Unit* GetUnit(int) { return &enemy; }
    BotState GetState() const { return state; }
    void RemoveShapeshift() { player.bear = player.cat = false; }
    bool HasAura(std::string name, Unit*) const
    {
        if (name == "mark of the wild") return mark;
        if (name == "gift of the wild") return gift;
        if (name == "thorns") return thorns;
        if (name == "fire shield") return shield;
        if (name == "omen of clarity") return omen;
        return name == "prowl" ? prowl : name == "rejuvenation" && hot;
    }
    bool HasAura(uint32 id, Unit*) const { return id == 16870 && clear; }
    void StopMoving() { player.moving = false; }
    uint32 Value(std::string key, std::string spell) const
    {
        if (key == "item count") return spell == "drink" ? water : rations;
        if (key == "spell cast useful") return true;
        if (spell == "wrath") return 1;
        if (spell == "bear form" && knowsBear) return 2;
        if (spell == "maul" && knowsMaul) return 3;
        if (spell == "cat form") return 4;
        if (spell == "claw") return 5;
        if (spell == "tiger's fury") return 6;
        if (spell == "faerie fire (feral)" && fire) return 7;
        if (spell == "ferocious bite" && bite) return 8;
        if (spell == "healing touch") return 9;
        if (spell == "rejuvenation") return 10;
        if (spell == "mark of the wild") return 11;
        if (spell == "thorns") return 12;
        if (spell == "omen of clarity" && knowsOmen) return 13;
        return 0;
    }
    bool CanCastSpell(std::string spell, Unit*, int, void* = nullptr, bool = false,
        bool = false, bool = false, SpellCastResult* result = nullptr) const
    {
        if (blocked) return false;
        if (spell == "bear form") return knowsBear && player.mana >= sServerFacade.spells[2].cost;
        if (spell == "maul") return knowsMaul && player.bear;
        uint32 id = Value("spell id", spell);
        if (!id) return false;
        if (id >= 5 && id <= 8)
            return player.cat && (clear || player.energy >= sServerFacade.spells[id].cost);
        if (result && (player.bear || player.cat)) *result = SPELL_FAILED_NOT_SHAPESHIFT;
        return !player.bear && !player.cat && (clear || player.mana >= sServerFacade.spells[id].cost);
    }
    bool AddAura(Player* target, uint32 id)
    {
        if (target != &player || player.cat || player.bear || player.combat || player.moving) return false;
        player.sitting = true;
        if (id == 24005) player.eating = true;
        if (id == 24355) player.drinking = true;
        casts.push_back(id == 24005 ? "food" : "drink");
        return true;
    }
    bool CastSpell(uint32 id, Player* target, void*, bool) { return !blocked && AddAura(target, id); }
    bool CastSpell(std::string spell, Unit* target, void*, bool, uint32* duration)
    {
        bool hostile = spell == "wrath" || spell == "maul" || spell == "claw" ||
            spell == "ferocious bite" || spell == "faerie fire (feral)";
        if (target != (hostile ? &enemy : &player)) return false;
        casts.push_back(spell);
        if (spell == "wrath") player.mana -= sServerFacade.spells[1].cost;
        if (spell == "bear form") player.bear = true;
        if (spell == "maul") player.queued = true;
        if (spell == "cat form") player.cat = true;
        if (spell == "faerie fire (feral)") player.combat = true;
        if (spell == "claw" && player.points < 5) ++player.points;
        if (spell == "ferocious bite") player.points = 0;
        if ((spell == "claw" || spell == "ferocious bite" || spell == "tiger's fury") && !clear)
            player.energy -= sServerFacade.spells[Value("spell id", spell)].cost;
        if (spell == "rejuvenation") hot = true;
        if (spell == "mark of the wild") mark = true;
        if (spell == "thorns") thorns = true;
        if (spell == "omen of clarity") omen = true;
        if (state == BotState::BOT_STATE_NON_COMBAT)
        {
            if (!clear || (spell != "healing touch" && spell != "rejuvenation"))
                player.mana -= sServerFacade.spells[Value("spell id", spell)].cost;
        }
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
    std::string name;
    Action(PlayerbotAI* a, const char* n) : ai(a), bot(&a->player), name(n) {}
    std::string getName() const { return name; }
    uint32 GetDuration() const { return duration; }
    virtual bool isUseful() = 0;
    virtual NextAction** getPrerequisites() = 0;
    virtual bool Execute(Event&) = 0;
    void SetDuration(uint32 value) { duration = value; }
};
struct Multiplier
{
    PlayerbotAI* ai;
    Player* bot;
    Multiplier(PlayerbotAI* a, const char*) : ai(a), bot(&a->player) {}
    virtual float GetValue(Action*) = 0;
};
#define AI_VALUE(type, key) 0
#define AI_VALUE2(type, key, name) ai->Value(key, name)
#include "feral_leveling.inc"
struct OldAttack : Action
{
    using Action::Action;
    bool isUseful() override { return true; }
    NextAction** getPrerequisites() override { return nullptr; }
    bool Execute(Event&) override { return true; }
};
namespace ai
{
    using BuffTrigger = Trigger;
    #include "cat_form.inc"
}

static void Check(bool ok, const char* message)
{
    if (!ok) { std::cerr << message << '\n'; std::exit(EXIT_FAILURE); }
}

static void CheckMeals()
{
    PlayerbotAI ai;
    Player& p = ai.player;
    ai.state = BotState::BOT_STATE_NON_COMBAT;
    ai.food = true;
    ai::druid::FeralLevelingTrigger trigger(&ai);
    ai::druid::FeralLevelingAction action(&ai);
    ai::druid::FeralRecoveryMultiplier guard(&ai);
    OldAttack eat(&ai, "food"), drink(&ai, "drink"), pull(&ai, "attack anything"), defend(&ai, "melee");
    Event event;
    auto tick = [&]() { return trigger.IsActive() && action.isUseful() && action.Execute(event); };

    p.level = 10;
    p.bear = true;
    p.mana = 0;
    p.hp = 45;
    Check(!guard.GetValue(&pull) && !guard.GetValue(&eat) && !guard.GetValue(&drink) &&
        guard.GetValue(&defend), "protect the meal without blocking defense");
    Check(tick() && !p.bear && tick() && p.sitting && p.eating && p.drinking, "empty mana and low health");
    p.hp = 92;
    p.mana = 449;
    Check(tick() && p.sitting && action.duration > 1000 && ai.casts.size() == 2, "wait for slower mana recovery");
    p.mana = 450;
    Check(tick() && !p.sitting && !tick() && guard.GetValue(&pull), "resume in caster at 90 percent");
    p.mana = 200;
    Check(!tick(), "no unnecessary drink at 40 percent");
    p.maxMana = 300;
    p.mana = 140;
    Check(tick() && p.drinking && !p.eating, "reserve Wrath and bear even above 40 percent");
    p.SetStandState(UNIT_STAND_STATE_STAND);
    p.maxMana = 500;
    p.level = 20;
    p.cat = true;
    p.mana = 200;
    Check(!tick() && p.cat && guard.GetValue(&pull), "healthy cat at mana boundary");
    p.mana = 199;
    p.moving = true;
    ai.casts.clear();
    Check(tick() && !p.cat && tick() && !p.moving && !p.sitting, "unshift then stop moving");
    Check(tick() && p.drinking && !p.eating && !guard.GetValue(&pull), "read hidden mana and drink before pulling");
    p.combat = true;
    Check(!action.Execute(event), "combat interrupts sitting");
    p.combat = false;
    p.mana = 450;
    ai.mark = false;
    Check(tick() && !p.sitting && tick() && ai.mark && tick() && p.cat && !tick(), "drink, buff, cat");
    Check(ai.casts == std::vector<std::string>{"drink", "mark of the wild", "cat form"}, "no duplicate casts");

    p.cat = false;
    p.mana = 299;
    Check(tick() && p.drinking && !p.cat, "do not spend the recovery reserve on cat");
    p.SetStandState(UNIT_STAND_STATE_STAND);
    p.mana = 300;
    Check(tick() && p.cat && p.mana == 200 && !tick(), "safe projected mana after cat");
    p.level = 60;
    p.hp = 60;
    p.mana = 500;
    p.gcd = true;
    Check(!tick() && p.cat, "do not eat during a short healing cooldown");
    p.gcd = false;
    p.mana = 0;
    Check(tick() && !p.cat && tick() && p.drinking && p.eating, "low mana fallback above old food threshold");
    p.mana = 500;
    p.hp = 89;
    Check(tick() && p.sitting, "wait for slower health recovery");
    p.hp = 90;
    Check(tick() && !p.sitting && tick() && p.cat, "recover cat after both resources");
    p.hp = 40;
    p.mana = 130;
    Check(tick() && !p.cat && tick() && ai.casts.back() == "healing touch", "urgent healing before food");
    p.hp = 100;
    Check(tick() && p.drinking, "drink after urgent heal exhausts mana");
    p.SetStandState(UNIT_STAND_STATE_STAND);
    p.cat = true;
    for (bool* excluded : {&p.group, &p.bg, &p.dungeon, &p.duel, &p.mounted, &ai.tank, &ai.enemy.controlled})
    {
        Check(action.isUseful(), "pending drink at zero mana");
        *excluded = true;
        Check(!action.Execute(event) && guard.GetValue(&drink) && guard.GetValue(&eat) &&
            guard.GetValue(&pull) && p.cat, "release other strategies immediately");
        *excluded = false;
    }
    ai.food = false;
    Check(!tick() && guard.GetValue(&drink) && guard.GetValue(&pull), "honor disabled food strategy");
    ai.food = true;
    ai.freeItems = false;
    Check(!tick() && p.cat, "no unshift when no water is available");
    ai.water = true;
    drink.SetDuration(24000);
    ai.context.drink = &drink;
    Check(tick() && !p.cat && tick() && action.GetDuration() == 24000 && !p.drinking, "use real supplies without item cheat");
    ai.rations = true;
    p.hp = 48;
    eat.SetDuration(27000);
    ai.context.food = &eat;
    Check(tick() && action.GetDuration() == 27000 && !p.eating, "wait for the longer inventory action");
    drink.SetDuration(30000);
    Check(tick() && action.GetDuration() == 30000, "respect slower inventory drink");
    ai.water = false;
    Check(tick() && action.GetDuration() == 27000, "food alone when out of water");
}

static void CheckRecovery()
{
    PlayerbotAI ai;
    Player& p = ai.player;
    ai.state = BotState::BOT_STATE_NON_COMBAT;
    ai.enemy.alive = false;
    ai::druid::FeralLevelingTrigger trigger(&ai);
    ai::druid::FeralLevelingAction action(&ai);
    ai::druid::StandardFeralBuff<OldAttack> legacy(&ai, "thorns");
    Event event;
    auto tick = [&]() { return trigger.IsActive() && action.isUseful() && action.Execute(event); };

    p.level = 19;
    p.bear = true;
    ai.mark = ai.thorns = ai.omen = false;
    p.mana = 180;
    Check(tick() && !p.bear && !legacy.isUseful(), "leave bear even with a dead target selected");
    Check(tick() && ai.mark && tick() && ai.thorns && p.mana == 110 && !tick(), "keep bear mana and stay caster");
    ai.mark = false;
    p.mana = 149;
    Check(!tick() && !legacy.isUseful(), "no fallback below bear reserve");

    p.level = 20;
    p.cat = true;
    p.mana = 139;
    ai.clear = true;
    Check(!tick() && p.cat && !legacy.isUseful(), "clearcasting cannot fund a buff");
    ai.clear = false;
    p.mana = 140;
    for (bool* skip : {&p.sitting, &p.casting, &p.travel, &p.gcd, &p.combat, &ai.blocked, &p.silenced, &p.charm})
    {
        *skip = true;
        Check(!tick() && p.cat && !legacy.isUseful(), "no premature unshift");
        *skip = false;
    }
    ai.buffs = false;
    Check(!trigger.IsActive() && !action.isUseful(), "honor disabled buff strategy");
    ai.buffs = true;
    Check(tick() && !p.cat && tick() && ai.mark && tick() && p.cat && !tick() && !p.mana,
        "full health mark at exact reserve followed by cat");
    p.cat = false;
    p.bear = true;
    p.mana = 100;
    Check(tick() && !p.bear && tick() && p.cat, "return to cat from bear after learning cat form");
    p.mana = 400;
    ai.mark = ai.thorns = false;
    ai.gift = ai.shield = true;
    Check(!trigger.IsActive() && !action.isUseful(), "respect conflicts and untrained Omen");
    ai.gift = ai.shield = false;
    for (bool* excluded : {&p.group, &p.bg, &p.dungeon, &p.duel, &p.mounted, &ai.tank})
    {
        Check(action.isUseful(), "pending buff");
        *excluded = true;
        Check(!action.Execute(event) && legacy.isUseful() && p.cat, "give back group and non-leveling buffs");
        *excluded = false;
    }
    ai.enemy.alive = ai.enemy.controlled = true;
    Check(!tick() && legacy.isUseful(), "player-controlled target");
    ai.enemy.controlled = false;
    p.level = 54;
    ai.knowsOmen = true;
    p.mana = 320;
    p.hp = 60;
    ai.casts.clear();
    Check(tick() && !p.cat && tick() && ai.casts.back() == "healing touch", "heal before buffs");
    p.hp = 100;
    Check(tick() && tick() && tick() && tick() && p.cat && !p.mana && !tick(), "one shift for all missing buffs");
    Check(ai.casts == std::vector<std::string>{"healing touch", "mark of the wild", "thorns",
        "omen of clarity", "cat form"}, "heal, mark, thorns, trained Omen, cat");
    ai.omen = false;
    p.mana = 120;
    Check(tick() && !p.cat, "prepare Omen");
    p.combat = true;
    Check(!action.Execute(event) && !ai.omen, "combat interrupted buff sequence");
    p.combat = false;
    Check(tick() && ai.omen && tick() && p.cat, "resume after combat");
    p.hp = 80;
    p.mana = 100;
    ai.clear = true;
    Check(tick() && !p.cat, "prepare free heal");
    ai.clear = false;
    Check(tick() && p.cat && !ai.hot && !tick(), "reserve survives expired Clearcasting");
    p.hp = 45;
    p.mana = 130;
    ai.mark = false;
    Check(tick() && tick() && !p.mana && !tick() && !ai.mark, "emergency heal can use reserve");
}

int main()
{
    CheckMeals();
    CheckRecovery();
    PlayerbotAI ai;
    Player& p = ai.player;
    ai::druid::FeralLevelingTrigger trigger(&ai);
    ai::druid::FeralLevelingAction action(&ai);
    ai::CatFormTrigger cat(&ai);
    ai::druid::StandardFeralAction<OldAttack> oldWrath(&ai, "wrath"), oldMoonfire(&ai, "moonfire"),
        oldMaul(&ai, "maul"), oldSwipe(&ai, "swipe (bear)");
    Event event;
    auto prerequisite = [&]() {
        NextAction** list = action.getPrerequisites();
        if (!list) return std::string{};
        std::string name = list[0]->name;
        delete list[0];
        delete[] list;
        return name;
    };
    for (uint32 level : {9u, 10u, 19u, 20u, 60u, 61u})
    {
        p.level = level;
        bool const active = level >= 10 && level <= 60;
        Check(trigger.IsActive() == active && oldWrath.isUseful() == !active, "level gate and isolation");
    }
    p.level = 14;
    for (bool* excluded : {&p.bg, &p.group, &p.dungeon, &p.duel, &p.mounted, &ai.tank})
    {
        Check(action.isUseful() && !oldWrath.isUseful(), "queued solo action");
        *excluded = true;
        Check(!trigger.IsActive() && !action.Execute(event) && oldWrath.isUseful() && oldMaul.isUseful(),
            "scope changed before execution");
        *excluded = false;
    }
    ai.pve = false;
    Check(!trigger.IsActive() && !action.isUseful() && oldWrath.isUseful() && oldMoonfire.isUseful(),
        "other druid specs retain their spells below 20");
    ai.pve = true;
    ai.enemy.controlled = true;
    Check(!trigger.IsActive() && !action.isUseful() && oldMaul.isUseful(), "player pet");
    ai.enemy.controlled = false;
    ai.enemy.creature = false;
    Check(!trigger.IsActive() && !action.isUseful() && oldMoonfire.isUseful(), "enemy player");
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
    Check(!oldWrath.isUseful() && !oldMoonfire.isUseful(), "legacy casts cannot spend the shift reserve");
    p.mana = 200;
    Check(!prerequisite().empty(), "ranged decision");
    p.melee = true;
    Check(action.Execute(event) && p.bear, "target arrived during approach");
    p.rage = 149;
    Check(!action.isUseful() && !cat.IsActive(), "keep bear form while waiting for rage");
    Check(!oldMaul.isUseful() && !oldSwipe.isUseful() && !oldMoonfire.isUseful(), "isolate rage wait");
    p.rage = 150;
    Check(prerequisite() == "melee", "start swings before Maul");
    p.victim = &ai.enemy;
    Check(prerequisite().empty() && action.Execute(event) && !action.isUseful(), "queue once at 15 rage");
    Check(p.queued && !oldMaul.isUseful() && !oldSwipe.isUseful(), "protect queued Maul");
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
    p.mana = 305;
    p.hp = 69;
    Check(action.Execute(event) && ai.casts.back() == "healing touch", "direct heal");
    p.hp = 70;
    Check(action.Execute(event) && ai.casts.back() == "rejuvenation" && !action.isUseful(), "no duplicate HoT");
    ai.hot = false;
    p.hp = 90;
    Check(!trigger.IsActive() && !action.isUseful(), "ready to pull");
    ai.state = BotState::BOT_STATE_COMBAT;
    ai.blocked = true;
    Check(!action.Execute(event) && !oldWrath.isUseful() && !oldMoonfire.isUseful(),
        "failed Wrath cannot fall back to legacy spells");
    ai.blocked = false;
    ai.knowsBear = false;
    Check(!action.isUseful(), "unlearned form");
    ai.knowsBear = true;
    p.level = 20;
    ai::druid::StandardFeralAction<OldAttack> old(&ai, "rip");
    p.primalFury = true;
    p.learnedCat = false;
    Check(!trigger.IsActive() && DefaultFeralTank(&p) && old.isUseful(), "cat form not trained");
    p.learnedCat = true;
    Check(PreferSoloFeralCat(&p) && !DefaultFeralTank(&p), "solo cat despite Primal Fury");
    for (bool* excluded : {&p.bg, &p.group, &p.dungeon, &p.duel, &p.mounted, &ai.tank})
    {
        Check(action.isUseful() && !old.isUseful(), "solo queue and isolation");
        *excluded = true;
        Check(!trigger.IsActive() && !action.Execute(event) && old.isUseful(), "release old strategy immediately");
        if (excluded != &p.mounted && excluded != &ai.tank)
            Check(DefaultFeralTank(&p), "retain initial tank spec outside solo");
        *excluded = false;
    }
    ai.pve = false;
    Check(!action.isUseful() && old.isUseful(), "PvP strategy");
    ai.pve = true;
    for (bool* invalid : {&ai.enemy.controlled, &ai.enemy.creature, &ai.enemy.alive})
    {
        *invalid = !*invalid;
        Check(!action.isUseful() && old.isUseful(), "non-PvE target");
        *invalid = !*invalid;
    }
    p.mana = 300;
    Check(action.Execute(event) && p.cat && !old.isUseful(), "hand off to cat at level 20");
    Check(!action.isUseful() && !old.isUseful(), "approach without old opener");
    ai.prowl = true;
    Check(prerequisite() == "unstealth", "clear leftover prowl");
    ai.prowl = false;
    p.level = 24;
    p.gap = 13.9f;
    Check(!action.isUseful(), "less than two seconds");
    p.gap = 14;
    p.energy = 80;
    Check(!action.isUseful(), "no energy overflow");
    p.energy = 100;
    ai.enemy.victim = &p;
    ai.enemy.moving = true;
    Check(!action.isUseful(), "incoming enemy reduces approach time");
    ai.enemy.moving = false;
    Check(action.Execute(event) && ai.casts.back() == "tiger's fury", "two seconds until contact");
    p.energy = 100;
    Check(!action.isUseful(), "one Fury per approach");
    p.level = 30;
    Check(!action.isUseful(), "no feral fire talent");
    ai.fire = true;
    Check(prerequisite() == "reach spell::faerie fire (feral)::current target", "use ranged pull");
    Check(action.Execute(event) && ai.casts.back() == "faerie fire (feral)" && !action.isUseful(), "fire only on pull");
    p.melee = true;
    p.victim = nullptr;
    Check(prerequisite() == "melee", "ensure auto attack");
    p.victim = &ai.enemy;
    p.points = 5;
    p.level = 31;
    Check(action.Execute(event) && ai.casts.back() == "claw", "no early bite");
    p.level = 32;
    p.points = 3;
    for (int i = 0; i < 2; ++i)
    {
        p.energy = 45;
        Check(!old.isUseful() && action.Execute(event) && ai.casts.back() == "claw", "no three-point rip");
    }
    Check(p.points == 5 && !action.Execute(event) && !old.isUseful(), "empty energy at five points");
    p.energy = 34;
    Check(!action.Execute(event) && !old.isUseful() && p.points == 5, "wait for bite");
    p.energy = 35;
    Check(action.Execute(event) && ai.casts.back() == "ferocious bite" && !p.points, "bite at five");
    p.melee = false;
    p.energy = 100;
    Check(!action.isUseful() && !old.isUseful(), "no Fury when chasing after melee");
    p.melee = true;
    p.level = 60;
    p.points = 5;
    p.energy = 100;
    ai.blocked = true;
    Check(!action.Execute(event) && !old.isUseful(), "blocked cast cannot fall back to old rotation");
    ai.blocked = false;
    p.combo = 2;
    Check(action.Execute(event) && ai.casts.back() == "claw", "points belong to another target");
    p.combo = 1;
    ai.bite = false;
    Check(action.Execute(event) && ai.casts.back() == "claw", "missing bite rank");
    ai.bite = true;
    ai.clear = true;
    Check(action.Execute(event) && ai.casts.back() == "ferocious bite", "free bite at level 60");
    ai.clear = false;
    ai.state = BotState::BOT_STATE_NON_COMBAT;
    p.combat = false;
    p.hp = 90;
    Check(!trigger.IsActive() && p.cat, "stay in cat at healthy threshold");
    p.hp = 80;
    p.mana = 100;
    Check(!action.isUseful() && p.cat, "reserve next shift");
    ai.clear = true;
    Check(action.Execute(event) && !p.cat && action.Execute(event) && ai.hot, "clearcasting recovery");
    p.cat = true;
    Check(!action.isUseful() && p.cat, "no shift for duplicate HoT");
    p.hp = 60;
    Check(action.Execute(event) && action.Execute(event) && ai.casts.back() == "healing touch", "direct recovery");
    ai.hot = ai.clear = false;
    p.cat = true;
    p.mana = 165;
    Check(action.Execute(event) && action.Execute(event) && ai.casts.back() == "rejuvenation", "reserve after shifting");
    std::cout << "Feral leveling checks passed\n";
}
