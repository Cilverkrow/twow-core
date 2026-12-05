// Arcane Power mana guard (twow-repo#602 ROT-01, HARM-UPSTREAM bug fix; design v0.3 c204fefe, OB-10 OK 05.12.2026):
// AiPlayerbot.Rotation.ArcanePowerManaGuard. The bot side of ArcanePowerGuardPolicy.h: the own aura sample (every mage, switch on or
// off), the guard called from every PlayerbotAI::CanCastSpell overload (switch on), and the minute summary. Own file: the cost of a
// cast is computed here too, and PlayerbotAI.cpp keeps its single Spell::CalculatePowerCost (twow-repo#541 contract).
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ArcanePowerGuardPolicy.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Objects/Player.h"
#include "Log.h"
#include "Timer.h"

#include <atomic>
#include <ctime>

// twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard): the bot's own Arcane Power sample, on its own map thread, with
// the guard on or off. The aura is gone once the bot is dead, so the first tick that sees the bot dead counts the death when the aura
// was seen within ai::ap_guard::DeathWindowMs (OB-10 05.12. (4)).
void PlayerbotAI::UpdateArcanePowerSample()
{
    uint32 const nowMs = WorldTimer::getMSTime();
    ai::ap_guard::Counters& c = ai::ap_guard::Global();
    if (!bot->IsAlive())
    {
        if (apSample.seenMs)
        {
            if (ai::ap_guard::DeathInWindow(apSample, nowMs))
            {
                c.deathsApWindow.fetch_add(1, std::memory_order_relaxed);
                if (apSample.nearKill)
                    c.deathsApNearKill.fetch_add(1, std::memory_order_relaxed);
            }
            apSample = ai::ap_guard::Sample();
        }
        return;
    }

    SpellAuraHolder const* const holder = bot->GetSpellAuraHolder(ai::ap_guard::ArcanePowerSpellId);
    if (!holder)
    {
        if (apSample.seenMs && !ai::ap_guard::DeathInWindow(apSample, nowMs))
            apSample = ai::ap_guard::Sample();
        return;
    }

    if (!apSample.seenMs)
        c.apSeen.fetch_add(1, std::memory_order_relaxed);
    uint32 const maxMana = bot->GetMaxPower(POWER_MANA);
    apSample.seenMs = nowMs ? nowMs : 1;
    apSample.nearKill = ai::ap_guard::NearKill(bot->GetPower(POWER_MANA), maxMana,
        ai::ap_guard::TickMana(maxMana, holder->GetSpellProto()->CalculateSimpleValue(EFFECT_INDEX_1)));
}

// twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard = 1; every CanCastSpell overload): true = the cast is blocked.
// Gate 1 (the spell is Arcane Power): the mana after its cost must cover floor + every tick + one tick + reserve, no mana shield up,
// and the spell data must look like the scripted spell (else blocked, bad_data). Gate 2 (the aura is up): a spell with a mana cost
// must leave floor + remaining ticks + one tick; a mana shield is always blocked. The drain per tick is the script's expression,
// max mana * effect 1 amount / 100 (spell_mage_arcane_power::OnPeriodicCalculateAmount). Own bot data only.
bool PlayerbotAI::ArcanePowerGuardBlocks(SpellEntry const* spellInfo, Spell* spell)
{
    if (!spellInfo || !spell || bot->getClass() != CLASS_MAGE)
        return false;

    bool const isArcanePower = spellInfo->Id == ai::ap_guard::ArcanePowerSpellId;
    SpellAuraHolder const* const holder = isArcanePower ? nullptr : bot->GetSpellAuraHolder(ai::ap_guard::ArcanePowerSpellId);
    if (!isArcanePower && !holder)
        return false;

    ai::ap_guard::Counters& c = ai::ap_guard::Global();
    c.checks.fetch_add(1, std::memory_order_relaxed);

    // The mana cost exactly as Spell::prepare computes it (as twow-repo#541 does), with every consumed mod charge handed back.
    uint32 cost = 0;
    if (spellInfo->powerType == POWER_MANA && !spell->GetCastItem())
    {
        cost = Spell::CalculatePowerCost(spellInfo, bot, spell, spell->GetCastItem());
        bot->RestoreSpellMods(spell);
        if (bot->HasOption(PLAYER_CHEAT_NO_POWER))
            cost = 0;
    }
    uint32 const mana = bot->GetPower(POWER_MANA);
    uint32 const maxMana = bot->GetMaxPower(POWER_MANA);

    if (isArcanePower)
    {
        ai::ap_guard::SpellFacts facts;
        facts.auraType = spellInfo->EffectApplyAuraName[EFFECT_INDEX_1];
        facts.amount = spellInfo->CalculateSimpleValue(EFFECT_INDEX_1);
        facts.amplitudeMs = spellInfo->EffectAmplitude[EFFECT_INDEX_1];
        facts.durationMs = GetSpellDuration(spellInfo);
        bool const manaShieldUp = bot->HasAuraType(SPELL_AURA_MANA_SHIELD);
        if (ai::ap_guard::StartAllowed(facts, mana, maxMana, cost, sPlayerbotAIConfig.rotationArcanePowerReservePct, manaShieldUp))
            return false;

        c.blockedStart.fetch_add(1, std::memory_order_relaxed);
        if (!ai::ap_guard::Valid(facts))
            c.badData.fetch_add(1, std::memory_order_relaxed);
        else if (manaShieldUp)
            c.blockedShield.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    SpellEntry const* const apInfo = holder->GetSpellProto();
    uint64 const tick = ai::ap_guard::TickMana(maxMana, apInfo->CalculateSimpleValue(EFFECT_INDEX_1));
    uint64 const ticksLeft = ai::ap_guard::Ticks(holder->GetAuraDuration(), apInfo->EffectAmplitude[EFFECT_INDEX_1]);
    if (ai::ap_guard::LowBeforeCast(mana, maxMana, tick, ticksLeft))
        c.lowManaSeen.fetch_add(1, std::memory_order_relaxed);

    bool const isManaShield = spellInfo->IsAuraAddedBySpell(SPELL_AURA_MANA_SHIELD);
    if (ai::ap_guard::CastAllowed(mana, maxMana, cost, tick, ticksLeft, isManaShield))
        return false;

    if (isManaShield)
        c.blockedShield.fetch_add(1, std::memory_order_relaxed);
    else
        c.blockedCast.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// The minute summary (world thread, RandomPlayerbotMgr): only when a count moved, so neither arm writes empty lines.
void ai::ap_guard::Report()
{
    static uint32 lastReport = 0;
    uint32 const now = uint32(time(nullptr));
    if (now < lastReport + 60)
        return;
    lastReport = now;
    Counters& c = Global();
    unsigned long long const checks = c.checks.exchange(0, std::memory_order_relaxed);
    unsigned long long const blockedStart = c.blockedStart.exchange(0, std::memory_order_relaxed);
    unsigned long long const blockedCast = c.blockedCast.exchange(0, std::memory_order_relaxed);
    unsigned long long const blockedShield = c.blockedShield.exchange(0, std::memory_order_relaxed);
    unsigned long long const badData = c.badData.exchange(0, std::memory_order_relaxed);
    unsigned long long const lowManaSeen = c.lowManaSeen.exchange(0, std::memory_order_relaxed);
    unsigned long long const apSeen = c.apSeen.exchange(0, std::memory_order_relaxed);
    unsigned long long const deathsApWindow = c.deathsApWindow.exchange(0, std::memory_order_relaxed);
    unsigned long long const deathsApNearKill = c.deathsApNearKill.exchange(0, std::memory_order_relaxed);
    if (!ai::ap_guard::AnyCount(checks, apSeen, deathsApWindow))
        return;
    sLog.outBasic("[ArcanePowerGuard] summary mode=%u reserve_pct=%u checks=%llu blocked_start=%llu blocked_cast=%llu blocked_shield=%llu "
        "bad_data=%llu low_mana_seen=%llu ap_seen=%llu deaths_ap_window=%llu deaths_ap_near_kill=%llu",
        sPlayerbotAIConfig.rotationArcanePowerManaGuard, sPlayerbotAIConfig.rotationArcanePowerReservePct, checks, blockedStart,
        blockedCast, blockedShield, badData, lowManaSeen, apSeen, deathsApWindow, deathsApNearKill);
}

