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
        return bot->GetLevel() >= 10 && bot->GetLevel() < 20 && bot->IsInWorld() && !bot->GetGroup() &&
            !bot->InBattleGround() && !bot->GetMap()->IsDungeon() && !bot->IsMounted() &&
            !bot->IsTaxiFlying() && bot->IsAlive() && !bot->duel;
    }

    class FeralLevelingTrigger : public Trigger
    {
    public:
        FeralLevelingTrigger(PlayerbotAI* ai) : Trigger(ai, "feral leveling") {}

        bool IsActive() override
        {
            if (!IsSoloFeralLeveling(bot))
                return false;
            if (ai->GetState() == BotState::BOT_STATE_COMBAT)
                return true;

            return !bot->IsInCombat() && (bot->GetShapeshiftForm() == FORM_BEAR ||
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
            if (step == Step::Maul && (bot->GetVictim() != CurrentTarget() || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING)))
                return NextAction::array(0, new NextAction("melee"), nullptr);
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
                case Step::Heal:
                    return Cast("healing touch", bot, true);
                case Step::Hot:
                    return Cast("rejuvenation", bot);
                default:
                    return false;
            }
        }

    private:
        enum class Step { None, Caster, Wrath, Bear, Maul, Heal, Hot };

        Unit* CurrentTarget() { return ai->GetUnit(AI_VALUE(ObjectGuid, "current target")); }

        SpellEntry const* KnownSpell(const char* name)
        {
            uint32 const id = AI_VALUE2(uint32, "spell id", name);
            return id && bot->HasSpell(id) ? sServerFacade.LookupSpellInfo(id) : nullptr;
        }

        Step Choose()
        {
            if (!IsSoloFeralLeveling(bot))
                return Step::None;

            bool const bear = bot->GetShapeshiftForm() == FORM_BEAR;
            if (ai->GetState() == BotState::BOT_STATE_NON_COMBAT)
            {
                if (bot->IsInCombat() || bot->IsNonMeleeSpellCasted(false))
                    return Step::None;
                if (bear)
                    return Step::Caster;
                if (bot->GetHealthPercent() >= sPlayerbotAIConfig.almostFullHealth)
                    return Step::None;
                if (bot->GetHealthPercent() < sPlayerbotAIConfig.mediumHealth && ai->CanCastSpell("healing touch", bot, 0))
                    return Step::Heal;
                return !ai->HasAura("rejuvenation", bot) && ai->CanCastSpell("rejuvenation", bot, 0) ? Step::Hot : Step::None;
            }

            Unit* target = CurrentTarget();
            if (ai->GetState() != BotState::BOT_STATE_COMBAT || !target || !target->IsCreature() ||
                target->IsPlayerControlled() || !target->IsAlive() || !bot->CanAttack(target))
                return Step::None;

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
