#pragma once

#include "playerbot/ServerFacade.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/Action.h"
#include "playerbot/strategy/Multiplier.h"
#include "playerbot/strategy/Trigger.h"
#include "playerbot/strategy/values/MountValues.h"

namespace ai
{
namespace druid
{
    // Installed only by the Vanilla DPS feral PvE strategy. Recheck on use
    // because the bot may level up or join a party while an action is queued.
    inline bool IsSoloFeralLeveling(Player* bot)
    {
        return bot->GetLevel() >= 10 && bot->GetLevel() <= 60 && (bot->GetLevel() < 20 || bot->HasSpell(768)) &&
            bot->IsInWorld() && !bot->GetGroup() &&
            !bot->InBattleGround() && !bot->GetMap()->IsDungeon() &&
            !bot->IsTaxiFlying() && bot->IsAlive() && !bot->duel;
    }

    inline bool IsLevelingTarget(Player* bot, Unit* target)
    {
        return target && target->IsCreature() && !target->IsPlayerControlled() &&
            target->IsAlive() && bot->CanAttack(target);
    }

    inline bool UseFeralLeveling(PlayerbotAI* ai, Player* bot)
    {
        return IsSoloFeralLeveling(bot) &&
            ai->HasStrategy("dps feral pve", BotState::BOT_STATE_COMBAT) &&
            !ai->HasStrategy("tank feral", BotState::BOT_STATE_COMBAT);
    }

    inline bool BlockStandardFeralAction(PlayerbotAI* ai, Player* bot)
    {
        if (!UseFeralLeveling(ai, bot))
            return false;
        AiObjectContext* context = ai->GetAiObjectContext();
        Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, "current target"));
        return !target || IsLevelingTarget(bot, target) ||
            (!target->IsAlive() && (bot->IsMounted() || bot->GetShapeshiftForm() == FORM_TRAVEL));
    }

    // Keep legacy actions and their prerequisites out even when the leveling
    // action yields to save shift mana, wait for rage/energy or queue Maul.
    template<class Base>
    class StandardFeralAction : public Base
    {
    public:
        using Base::Base;

        bool isUseful() override
        {
            return !BlockStandardFeralAction(this->ai, this->bot) && Base::isUseful();
        }
    };

    inline bool UseFeralRecovery(PlayerbotAI* ai, Player* bot)
    {
        if (ai->GetState() != BotState::BOT_STATE_NON_COMBAT || !UseFeralLeveling(ai, bot) ||
            !ai->HasStrategy("dps feral pve", BotState::BOT_STATE_NON_COMBAT))
            return false;
        AiObjectContext* context = ai->GetAiObjectContext();
        Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, "current target"));
        return !target || !target->IsAlive() || IsLevelingTarget(bot, target);
    }

    inline SpellEntry const* FeralSpell(PlayerbotAI* ai, Player* bot, const char* name)
    {
        AiObjectContext* context = ai->GetAiObjectContext();
        uint32 const id = AI_VALUE2(uint32, "spell id", name);
        return id && bot->HasSpell(id) ? sServerFacade.LookupSpellInfo(id) : nullptr;
    }

    inline bool NeedsFeralDrink(PlayerbotAI* ai, Player* bot, uint32 travelCost = 0)
    {
        // HasMana() only checks the visible resource. Zero mana is also
        // significant, even though the generic "has mana" value is false.
        uint32 const current = bot->GetPower(POWER_MANA);
        uint32 const mana = current > travelCost ? current - travelCost : 0;
        uint32 const maxMana = bot->GetMaxPower(POWER_MANA);
        if (!maxMana || mana * 100 >= maxMana * 90)
            return false;
        uint32 const floor = (maxMana * sPlayerbotAIConfig.mediumMana + 99) / 100;
        if (mana < floor)
            return true;
        auto cost = [&](const char* name) {
            auto spell = FeralSpell(ai, bot, name);
            return spell ? Spell::CalculatePowerCost(spell, bot) : 0u;
        };
        if (bot->GetLevel() < 20)
            return mana < cost("bear form") + cost("wrath");

        // Leave enough for the next heal and shift. Cap the requirement at
        // what a cat can have after shifting from the drinking target.
        uint32 const shift = cost("cat form");
        bool const inCat = !travelCost && bot->GetShapeshiftForm() == FORM_CAT;
        uint32 const projected = inCat ? mana : (mana > shift ? mana - shift : 0);
        return projected < floor || (projected < shift + cost("rejuvenation") &&
            (projected + shift) * 100 < maxMana * 90);
    }

    inline bool FeralEnRoute(Player* bot)
    {
        return bot->IsMounted() || bot->GetShapeshiftForm() == FORM_TRAVEL;
    }

    inline constexpr float CatDistance = 30.0f, TravelFormDistance = 80.0f;

    // Distance to an actual journey, not just a nearby potential interaction.
    // A missing destination must not cancel an existing ride.
    inline float FeralTravelDistance(PlayerbotAI* ai, Player* bot)
    {
        AiObjectContext* context = ai->GetAiObjectContext();
        if (IsLevelingTarget(bot, ai->GetUnit(AI_VALUE(ObjectGuid, "current target"))))
            return 0;
        float distance = -1;
        if (ai->HasStrategy("guard", BotState::BOT_STATE_NON_COMBAT))
            distance = AI_VALUE2(float, "distance", "position_guard");
        else if (ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT))
            distance = AI_VALUE2(float, "distance", "position_stay");
        else
        {
            TravelTarget* trip = AI_VALUE(TravelTarget*, "travel target");
            if (trip && trip->GetPosition() && (trip->GetStatus() == TravelStatus::TRAVEL_STATUS_TRAVEL ||
                trip->GetStatus() == TravelStatus::TRAVEL_STATUS_READY))
                distance = trip->Distance(bot);
            else if (AI_VALUE(GuidPosition, "rpg target"))
                distance = AI_VALUE2(float, "distance", "rpg target");
            else if (trip && trip->GetStatus() == TravelStatus::TRAVEL_STATUS_WORK)
                return 0;
        }
        if (distance <= sPlayerbotAIConfig.sightDistance && ai->HasStrategy("grind", BotState::BOT_STATE_NON_COMBAT) &&
            IsLevelingTarget(bot, ai->GetUnit(AI_VALUE(ObjectGuid, "grind target"))))
            return 0;
        return distance;
    }

    // Only the solo rotation may initiate a meal. Do not select a fresh
    // grind target between stopping, unshifting and actually sitting down.
    class FeralRecoveryMultiplier : public Multiplier
    {
    public:
        FeralRecoveryMultiplier(PlayerbotAI* ai) : Multiplier(ai, "feral recovery") {}

        float GetValue(Action* action) override
        {
            auto const& name = action->getName();
            if ((name != "food" && name != "drink" && name != "attack anything") ||
                !UseFeralRecovery(ai, bot) || !ai->HasStrategy("food", BotState::BOT_STATE_NON_COMBAT))
                return 1.0f;
            if (name != "attack anything")
                return 0.0f;
            return bot->IsSitState() || bot->GetHealthPercent() < sPlayerbotAIConfig.mediumHealth ||
                NeedsFeralDrink(ai, bot) ? 0.0f : 1.0f;
        }
    };

    // Block caster-form prerequisites too. Party buff actions can select
    // nearby strangers even when the bot is solo.
    template<class Base>
    class StandardFeralBuff : public Base
    {
    public:
        using Base::Base;

        bool isUseful() override
        {
            return !UseFeralRecovery(this->ai, this->bot) && Base::isUseful();
        }
    };

    struct FeralSelfBuff
    {
        const char* name;
        const char* conflict;

        bool Missing(PlayerbotAI* ai, Player* bot) const
        {
            return ai->HasSpell(name) && !ai->HasAura(name, bot) && (!conflict || !ai->HasAura(conflict, bot));
        }
    };

    inline constexpr FeralSelfBuff feralSelfBuffs[] = {
        { "mark of the wild", "gift of the wild" },
        { "thorns", "fire shield" },
        { "omen of clarity", nullptr }
    };

    class FeralLevelingTrigger : public Trigger
    {
    public:
        FeralLevelingTrigger(PlayerbotAI* ai) : Trigger(ai, "feral leveling") {}

        bool IsActive() override
        {
            if (ai->GetState() == BotState::BOT_STATE_COMBAT)
                return UseFeralLeveling(ai, bot) && IsLevelingTarget(bot, ai->GetUnit(AI_VALUE(ObjectGuid, "current target")));
            if (!UseFeralRecovery(ai, bot) || bot->IsInCombat())
                return false;
            if (bot->GetHealthPercent() < sPlayerbotAIConfig.almostFullHealth ||
                FeralEnRoute(bot) || bot->GetShapeshiftForm() != (bot->GetLevel() < 20 ? FORM_NONE : FORM_CAT))
                return true;
            if (bot->GetLevel() >= 30 && ai->HasStrategy("mount", BotState::BOT_STATE_NON_COMBAT) &&
                FeralTravelDistance(ai, bot) > CatDistance)
                return true;
            if (ai->HasStrategy("food", BotState::BOT_STATE_NON_COMBAT) &&
                (bot->IsSitState() || NeedsFeralDrink(ai, bot)))
                return true;
            if (ai->HasStrategy("buff dps feral pve", BotState::BOT_STATE_NON_COMBAT))
                for (auto const& buff : feralSelfBuffs)
                    if (buff.Missing(ai, bot))
                        return true;
            return false;
        }
    };

    class FeralLevelingAction : public Action
    {
    public:
        FeralLevelingAction(PlayerbotAI* ai) : Action(ai, "feral leveling") {}

        bool isUseful() override { return Choose() != Step::None; }

        NextAction** getPrerequisites() override
        {
            // Use the normal spell reach action, including range talents and LOS.
            Step const step = Choose();
            if (step == Step::Wrath)
                return NextAction::array(0, new NextAction("reach spell::wrath::current target"), nullptr);
            // Maul replaces the next swing. A ranged approach may have left
            // the target selected without actually starting melee attacks.
            if ((step == Step::Maul || step == Step::Claw || step == Step::Bite) &&
                (bot->GetVictim() != CurrentTarget() || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING)))
                return NextAction::array(0, new NextAction("melee"), nullptr);
            if (step == Step::Fire)
                return NextAction::array(0, new NextAction("reach spell::faerie fire (feral)::current target"), nullptr);
            if (step == Step::Cat && bot->GetShapeshiftForm() != FORM_NONE)
                return NextAction::array(0, new NextAction("caster form"), nullptr);
            if (step == Step::Unstealth)
                return NextAction::array(0, new NextAction("unstealth"), nullptr);
            return nullptr;
        }

        bool Execute(Event& event) override
        {
            // A target can reach melee while we are moving into spell range.
            Step const step = Choose();
            SetDuration(sPlayerbotAIConfig.reactDelay);
            switch (step)
            {
                case Step::Dismount:
                    ai->Unmount();
                    return true;
                case Step::Depart:
                    return Depart();
                case Step::Caster:
                    ai->RemoveShapeshift();
                    return true;
                case Step::Wrath:
                    return Cast("wrath", CurrentTarget(), true);
                case Step::Bear:
                    return Cast("bear form", bot);
                case Step::Maul:
                    return Cast("maul", CurrentTarget());
                case Step::Cat:
                    return Cast("cat form", bot);
                case Step::Fire:
                    return Cast("faerie fire (feral)", CurrentTarget());
                case Step::Fury:
                    if (!Cast("tiger's fury", bot))
                        return false;
                    usedFury = true;
                    return true;
                case Step::Claw:
                    return Cast("claw", CurrentTarget());
                case Step::Bite:
                    return Cast("ferocious bite", CurrentTarget());
                case Step::Heal:
                    return Cast("healing touch", bot, true);
                case Step::Hot:
                    return Cast("rejuvenation", bot);
                case Step::Buff:
                    return Cast(buffName, bot);
                case Step::Rest:
                    return Rest();
                default:
                    return false;
            }
        }

    private:
        enum class Step { None, Caster, Wrath, Bear, Maul, Heal, Hot, Buff, Rest, Cat, Unstealth, Fire, Fury, Claw, Bite,
            Dismount, Depart };

        uint32 rideSpell = 0;
        Action* rideItem = nullptr;
        time_t retryMount = 0, retryTravel = 0;
        const char* buffName = nullptr;
        ObjectGuid approachTarget;
        time_t pullStarted = 0;
        bool usedFury = false;

        Unit* CurrentTarget() { return ai->GetUnit(AI_VALUE(ObjectGuid, "current target")); }

        SpellEntry const* KnownSpell(const char* name)
        {
            return FeralSpell(ai, bot, name);
        }

        bool CanUseFury(Unit* target)
        {
            if (usedFury || bot->GetLevel() < 24 || ai->HasAura("tiger's fury", bot))
                return false;

            // One normal Classic energy tick restores 20. Spend only if that
            // tick would overflow and the first Claw will still be affordable.
            uint32 const energy = bot->GetPower(POWER_ENERGY);
            if (energy + 20 <= bot->GetMaxPower(POWER_ENERGY))
                return false;
            float closingSpeed = bot->GetSpeed(MOVE_RUN);
            if (target->GetVictim() == bot && sServerFacade.isMoving(target))
                closingSpeed += target->GetSpeed(MOVE_RUN);
            if (closingSpeed <= 0 || bot->GetDistance(target, true, DIST_CALC_COMBAT_REACH_WITH_MELEE) < 2 * closingSpeed)
                return false;
            auto fury = KnownSpell("tiger's fury");
            auto claw = KnownSpell("claw");
            return fury && claw && energy >= Spell::CalculatePowerCost(fury, bot) + Spell::CalculatePowerCost(claw, bot)
                && ai->CanCastSpell("tiger's fury", bot, 0);
        }

        Step CatCombat(Unit* target)
        {
            if (bot->GetShapeshiftForm() != FORM_CAT)
                return Step::Cat;
            if (ai->HasAura("prowl", bot))
                return Step::Unstealth;
            time_t const started = AI_VALUE(time_t, "combat start time");
            if (approachTarget != target->GetObjectGuid() || pullStarted != started)
            {
                approachTarget = target->GetObjectGuid();
                pullStarted = started;
                usedFury = false;
            }
            if (bot->CanReachWithMeleeAttack(target))
            {
                usedFury = true; // Do not spend energy chasing a fleeing mob.
                // Leave the energy check to the server, including talent
                // discounts and Clearcasting. Never downgrade a pending Bite.
                if (bot->GetLevel() >= 32 && bot->GetComboTargetGuid() == target->GetObjectGuid() &&
                    bot->GetComboPoints() >= 5 && KnownSpell("ferocious bite"))
                    return Step::Bite;
                return Step::Claw;
            }
            if (!bot->IsInCombat() && bot->GetLevel() >= 30 && KnownSpell("faerie fire (feral)") &&
                !ai->HasAura("faerie fire (feral)", target) &&
                ai->CanCastSpell("faerie fire (feral)", target, 0, nullptr, true))
                return Step::Fire;
            return CanUseFury(target) ? Step::Fury : Step::None;
        }

        bool CanRecoverWith(const char* name, uint32 reserve, bool heal)
        {
            auto spell = KnownSpell(name);
            if (!spell || bot->HasGCD(spell) || !AI_VALUE2(bool, "spell cast useful", name))
                return false;
            uint32 const cost = heal && ai->HasAura(16870, bot) ? 0 : Spell::CalculatePowerCost(spell, bot);
            if (bot->GetPower(POWER_MANA) < reserve + cost)
                return false;
            SpellCastResult result = SPELL_CAST_OK;
            return ai->CanCastSpell(name, bot, 0, nullptr, false, false, false, &result) ||
                (bot->GetShapeshiftForm() != FORM_NONE &&
                    (result == SPELL_FAILED_NOT_SHAPESHIFT || result == SPELL_FAILED_ONLY_SHAPESHIFT));
        }

        static constexpr uint32 Food = 24005, Drink = 24355;

        bool HasSupply(const char* name)
        {
            return ai->HasCheat(BotCheatMask::item) || AI_VALUE2(uint32, "item count", name);
        }

        uint32 UseSupply(const char* name)
        {
            Action* use = ai->GetAiObjectContext()->GetAction(name);
            Event event;
            return use && use->Execute(event) ? use->GetDuration() : 0;
        }

        bool Rest()
        {
            if (bot->IsSitState())
            {
                // Recheck both resources instead of sleeping for only the
                // first consumable's duration. Combat can interrupt this wait.
                if ((bot->HasAura(Drink) && bot->GetPowerPercent(POWER_MANA) < 90.0f) ||
                    (bot->HasAura(Food) && bot->GetHealthPercent() < sPlayerbotAIConfig.almostFullHealth))
                    SetDuration(1500);
                else
                    bot->SetStandState(UNIT_STAND_STATE_STAND);
                return true;
            }
            if (sServerFacade.isMoving(bot))
            {
                ai->StopMoving();
                return true;
            }
            bool const drink = NeedsFeralDrink(ai, bot) && HasSupply("drink");
            bool const eat = bot->GetHealthPercent() < sPlayerbotAIConfig.mediumHealth && HasSupply("food");
            if (!drink && !eat)
                return false;
            if (!ai->HasCheat(BotCheatMask::item))
            {
                // Use the normal inventory path, including its item checks.
                uint32 const drinkTime = drink ? UseSupply("drink") : 0;
                uint32 const eatTime = eat ? UseSupply("food") : 0;
                if (!drinkTime && !eatTime)
                    return false;
                SetDuration(drinkTime > eatTime ? drinkTime : eatTime);
                return true;
            }
            uint32 const spellId = drink ? Drink : Food;
            auto spell = sServerFacade.LookupSpellInfo(spellId);
            if (!spell || !ai->CastSpell(spellId, bot, nullptr, false))
                return false;
            bot->RemoveSpellCooldown(*spell);
            if (eat && drink)
                ai->AddAura(bot, Food);
            SetDuration(1500);
            return true;
        }

        bool CanRideHere()
        {
            return !bot->IsInWater() && !bot->GetTransport() && !bot->IsBeingTeleported() &&
                bot->GetMap()->IsMountAllowed() &&
                bot->GetMap()->GetTerrain()->IsOutdoors(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        }

        bool CanStartRide(uint32 id, bool learned)
        {
            auto spell = sServerFacade.LookupSpellInfo(id);
            if (!spell || bot->HasGCD(spell))
                return false;
            SpellCastResult result = SPELL_CAST_OK;
            return ai->CanCastSpell(id, bot, 0, learned, nullptr, false, false, false, &result) ||
                (bot->GetShapeshiftForm() != FORM_NONE &&
                    (result == SPELL_FAILED_NOT_SHAPESHIFT || result == SPELL_FAILED_ONLY_SHAPESHIFT));
        }

        bool SelectRide()
        {
            if (bot->GetLevel() < 30 || !ai->HasStrategy("mount", BotState::BOT_STATE_NON_COMBAT) ||
                AI_VALUE(bool, "has attackers") || AI_VALUE(bool, "has enemy player targets"))
                return false;
            float const distance = FeralTravelDistance(ai, bot);
            if (distance <= CatDistance || !CanRideHere() || !AI_VALUE(bool, "can move around"))
                return false;

            rideSpell = 0;
            rideItem = nullptr;
            if (distance > TravelFormDistance && bot->GetLevel() >= 40 && time(nullptr) >= retryMount)
            {
                uint32 bestSpeed = 0;
                for (auto& mount : AI_VALUE(std::vector<MountValue>, "mount list"))
                {
                    uint32 const id = mount.GetSpellId();
                    uint32 const speed = mount.GetSpeed(false);
                    if (id == 783 || speed <= bestSpeed || !mount.IsValidLocation(bot))
                        continue;
                    auto proto = mount.GetItemProto();
                    Action* use = nullptr;
                    if (proto)
                    {
                        use = ai->GetAiObjectContext()->GetAction("use id::" + std::to_string(proto->ItemId));
                        if (!bot->GetItemByEntry(proto->ItemId) || !use || !use->isPossible())
                            continue;
                    }
                    if (!bot->IsSpellReady(id, proto) || !CanStartRide(id, !proto))
                        continue;
                    bestSpeed = speed;
                    rideSpell = id;
                    rideItem = use;
                }
                if (rideSpell)
                    return true;
            }
            // Instant Travel Form is only worthwhile if we can still afford
            // the recovery and Cat Form at the other end of this trip.
            if (time(nullptr) < retryTravel || !bot->HasSpell(783))
                return false;
            auto travel = sServerFacade.LookupSpellInfo(783);
            if (!travel || NeedsFeralDrink(ai, bot, Spell::CalculatePowerCost(travel, bot)) ||
                !CanStartRide(783, true))
                return false;
            rideSpell = 783;
            return true;
        }

        bool Depart()
        {
            if (rideSpell != 783 && sServerFacade.isMoving(bot))
            {
                ai->StopMoving();
                return true; // Revalidate after stopping, before losing Cat Form.
            }
            if (bot->GetShapeshiftForm() != FORM_NONE)
                ai->RemoveShapeshift();
            uint32 duration = sPlayerbotAIConfig.globalCoolDown;
            bool success;
            if (rideItem)
            {
                Event event;
                success = rideItem->Execute(event);
                if (success)
                    duration = rideItem->GetDuration();
            }
            else
                success = ai->CastSpell(rideSpell, bot, nullptr, false, &duration);
            if (!success)
            {
                (rideSpell == 783 ? retryTravel : retryMount) = time(nullptr) + 30;
                return false;
            }
            SetDuration(duration);
            return true;
        }

        Step Recovery(bool cat)
        {
            if (!UseFeralRecovery(ai, bot) || bot->IsInCombat() || bot->IsNonMeleeSpellCasted(false) ||
                bot->HasCharm() || bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_SILENCED))
                return Step::None;
            bool const supplies = ai->HasStrategy("food", BotState::BOT_STATE_NON_COMBAT);
            if (bot->IsSitState())
                return supplies && (bot->HasAura(Drink) || bot->HasAura(Food)) ? Step::Rest : Step::None;
            auto const form = bot->GetShapeshiftForm();
            if (FeralEnRoute(bot))
            {
                float const distance = FeralTravelDistance(ai, bot);
                bool const arrive = distance >= 0 && distance <= CatDistance;
                bool const recover = bot->GetHealthPercent() < sPlayerbotAIConfig.mediumHealth ||
                    (supplies && bot->GetPowerPercent(POWER_MANA) < sPlayerbotAIConfig.mediumMana && HasSupply("drink"));
                if (!arrive && !recover && !bot->GetTransport() && !AI_VALUE(bool, "has attackers"))
                    return Step::None;
                return bot->IsMounted() ? Step::Dismount : Step::Caster;
            }
            if (form != FORM_NONE && form != FORM_CAT && form != FORM_BEAR && form != FORM_DIREBEAR)
                return Step::None;
            bool const shifted = form != FORM_NONE;
            if (!cat && shifted)
                return Step::Caster; // Open the next pull with Wrath.

            // Recompute after every cast. Only an emergency heal may spend
            // the next shift's mana, and Clearcasting can expire mid-sequence.
            auto shift = KnownSpell(cat ? "cat form" : "bear form");
            uint32 const reserve = shift ? Spell::CalculatePowerCost(shift, bot) : 0;
            auto const hp = bot->GetHealthPercent();
            if (hp < sPlayerbotAIConfig.almostFullHealth)
            {
                bool const urgent = hp < sPlayerbotAIConfig.lowHealth;
                uint32 const keep = urgent ? 0 : reserve;
                if (hp < sPlayerbotAIConfig.mediumHealth && CanRecoverWith("healing touch", keep, true))
                    return shifted ? Step::Caster : Step::Heal;
                if (!ai->HasAura("rejuvenation", bot) && CanRecoverWith("rejuvenation", keep, true))
                    return shifted ? Step::Caster : Step::Hot;
            }
            if (supplies)
            {
                bool const thirsty = NeedsFeralDrink(ai, bot);
                bool const hungry = hp < sPlayerbotAIConfig.mediumHealth;
                // A short cooldown alone is no reason to break form to eat.
                if (hungry && !thirsty)
                    if (auto heal = KnownSpell("healing touch"); heal && bot->HasGCD(heal))
                        return Step::None;
                if ((thirsty && HasSupply("drink")) || (hungry && HasSupply("food")))
                    return shifted ? Step::Caster : Step::Rest;
            }
            if (hp < sPlayerbotAIConfig.lowHealth)
                return Step::None;
            if (ai->HasStrategy("buff dps feral pve", BotState::BOT_STATE_NON_COMBAT))
            {
                for (auto const& buff : feralSelfBuffs)
                {
                    if (buff.Missing(ai, bot) && CanRecoverWith(buff.name, reserve, false))
                    {
                        buffName = buff.name;
                        return shifted ? Step::Caster : Step::Buff;
                    }
                }
            }
            if (cat && hp >= sPlayerbotAIConfig.mediumHealth && SelectRide())
                return Step::Depart;
            if (cat && form != FORM_CAT && CanRecoverWith("cat form", 0, false))
                return shifted ? Step::Caster : Step::Cat;
            return Step::None;
        }

        Step Choose()
        {
            bool const cat = bot->GetLevel() >= 20;
            if (ai->GetState() == BotState::BOT_STATE_NON_COMBAT)
                return Recovery(cat);
            if (!UseFeralLeveling(ai, bot))
                return Step::None;

            bool const bear = bot->GetShapeshiftForm() == FORM_BEAR;

            Unit* target = CurrentTarget();
            if (ai->GetState() != BotState::BOT_STATE_COMBAT || !IsLevelingTarget(bot, target))
                return Step::None;
            if (bot->IsMounted())
                return Step::Dismount;
            if (cat)
                return CatCombat(target);

            if (bot->CanReachWithMeleeAttack(target))
            {
                if (!bear)
                    return ai->CanCastSpell("bear form", bot, 0) ? Step::Bear : Step::None;
                // Use the learned rank's actual rage cost, not the tank's rage reserve.
                SpellEntry const* maul = KnownSpell("maul");
                if (maul && !bot->GetCurrentSpell(CURRENT_MELEE_SPELL) &&
                    bot->GetPower(POWER_RAGE) >= Spell::CalculatePowerCost(maul, bot))
                    return Step::Maul;
                return Step::None;
            }

            // Stay in bear once engaged. If mana is short, let the normal
            // melee strategy close the gap instead of spending the shift reserve.
            if (bear)
                return bot->IsInCombat() ? Step::None : Step::Caster;
            SpellEntry const* wrath = KnownSpell("wrath");
            SpellEntry const* form = KnownSpell("bear form");
            if (!wrath || !form || bot->GetPower(POWER_MANA) <
                Spell::CalculatePowerCost(wrath, bot) + Spell::CalculatePowerCost(form, bot))
                return Step::None;
            return Step::Wrath;
        }

        bool Cast(const char* name, Unit* target, bool stationary = false)
        {
            if (!target || !AI_VALUE2(bool, "spell cast useful", name) || !ai->CanCastSpell(name, target, 0))
                return false;

            // Turning or stopping can consume a tick. Do not fall through to
            // the generic melee chase while preparing a ranged cast.
            if (target != bot && !sServerFacade.IsInFront(bot, target, sPlayerbotAIConfig.sightDistance, CAST_ANGLE_IN_FRONT))
            {
                sServerFacade.SetFacingTo(bot, target);
                return true;
            }
            if (stationary && sServerFacade.isMoving(bot))
            {
                ai->StopMoving();
                return true;
            }
            uint32 duration = sPlayerbotAIConfig.globalCoolDown;
            if (!ai->CastSpell(name, target, nullptr, false, &duration))
                return false;
            SetDuration(duration);
            return true;
        }
    };
}
}
