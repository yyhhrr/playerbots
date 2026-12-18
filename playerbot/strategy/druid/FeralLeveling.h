#pragma once

#include "playerbot/strategy/Action.h"
#include "playerbot/strategy/Trigger.h"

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
            !bot->InBattleGround() && !bot->GetMap()->IsDungeon() && !bot->IsMounted() &&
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
        return !target || IsLevelingTarget(bot, target);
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

    class FeralLevelingTrigger : public Trigger
    {
    public:
        FeralLevelingTrigger(PlayerbotAI* ai) : Trigger(ai, "feral leveling") {}

        bool IsActive() override
        {
            if (!UseFeralLeveling(ai, bot))
                return false;
            if (ai->GetState() == BotState::BOT_STATE_COMBAT)
                return IsLevelingTarget(bot, ai->GetUnit(AI_VALUE(ObjectGuid, "current target")));

            return !bot->IsInCombat() && ((bot->GetLevel() < 20 && bot->GetShapeshiftForm() == FORM_BEAR) ||
                bot->GetHealthPercent() < sPlayerbotAIConfig.almostFullHealth);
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
                default:
                    return false;
            }
        }

    private:
        enum class Step { None, Caster, Wrath, Bear, Maul, Heal, Hot, Cat, Unstealth, Fire, Fury, Claw, Bite };

        ObjectGuid approachTarget;
        time_t pullStarted = 0;
        bool usedFury = false;

        Unit* CurrentTarget() { return ai->GetUnit(AI_VALUE(ObjectGuid, "current target")); }

        SpellEntry const* KnownSpell(const char* name)
        {
            uint32 const id = AI_VALUE2(uint32, "spell id", name);
            return id && bot->HasSpell(id) ? sServerFacade.LookupSpellInfo(id) : nullptr;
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

        Step CatRecovery()
        {
            if (bot->GetHealthPercent() >= sPlayerbotAIConfig.almostFullHealth)
                return Step::None;
            bool const direct = bot->GetHealthPercent() < sPlayerbotAIConfig.mediumHealth;
            bool const hot = !ai->HasAura("rejuvenation", bot);
            if (!direct && !hot)
                return Step::None;

            // Recheck after shifting. Clearcasting can expire, and there may
            // be enough mana for Rejuvenation plus Cat Form but not Touch.
            bool const shifted = bot->GetShapeshiftForm() != FORM_NONE;
            auto form = KnownSpell("cat form");
            uint32 const reserve = form && bot->GetHealthPercent() >= sPlayerbotAIConfig.lowHealth ?
                Spell::CalculatePowerCost(form, bot) : 0;
            auto usable = [&](const char* name) {
                auto spell = KnownSpell(name);
                return spell && (ai->HasAura(16870, bot) ||
                    bot->GetPower(POWER_MANA) >= reserve + Spell::CalculatePowerCost(spell, bot)) &&
                    (shifted || ai->CanCastSpell(name, bot, 0));
            };
            if (direct && usable("healing touch"))
                return shifted ? Step::Caster : Step::Heal;
            if (hot && usable("rejuvenation"))
                return shifted ? Step::Caster : Step::Hot;
            return Step::None;
        }

        Step Choose()
        {
            bool const cat = bot->GetLevel() >= 20;
            if (!UseFeralLeveling(ai, bot))
                return Step::None;

            bool const bear = bot->GetShapeshiftForm() == FORM_BEAR;
            if (ai->GetState() == BotState::BOT_STATE_NON_COMBAT)
            {
                if (bot->IsInCombat() || bot->IsNonMeleeSpellCasted(false))
                    return Step::None;
                if (cat)
                    return CatRecovery();
                if (bear)
                    return Step::Caster;
                if (bot->GetHealthPercent() >= sPlayerbotAIConfig.almostFullHealth)
                    return Step::None;
                if (bot->GetHealthPercent() < sPlayerbotAIConfig.mediumHealth && ai->CanCastSpell("healing touch", bot, 0))
                    return Step::Heal;
                return !ai->HasAura("rejuvenation", bot) && ai->CanCastSpell("rejuvenation", bot, 0) ? Step::Hot : Step::None;
            }

            Unit* target = CurrentTarget();
            if (ai->GetState() != BotState::BOT_STATE_COMBAT || !IsLevelingTarget(bot, target))
                return Step::None;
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
