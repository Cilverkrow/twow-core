// Arcane Power mana guard (twow-repo#602 ROT-01, HARM-UPSTREAM bug fix; design v0.4 after the OB-10 review 05.12.2026):
// AiPlayerbot.Rotation.ArcanePowerManaGuard. The bot side of ArcanePowerGuardPolicy.h: the own aura sample and the window line (every
// mage, switch on or off), the start rule shared by the trigger and CanCastSpell, the guard called from every
// PlayerbotAI::CanCastSpell overload (switch on), and the minute summary. Own file: the cost of a cast is computed here too, and
// PlayerbotAI.cpp keeps its single Spell::CalculatePowerCost (twow-repo#541 contract). Own bot data only.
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

namespace
{
// What the bot's own mana shields can still drain: remaining absorb x mana per damage of each (core Unit::CalculateAbsorbAndResist).
uint64 ManaShieldDrain(Player* bot)
{
    uint64 drain = 0;
    for (Aura* aura : bot->GetAurasByType(SPELL_AURA_MANA_SHIELD))
    {
        if (aura)
            drain += ai::ap_guard::ShieldDrain(aura->GetModifier()->m_amount, aura->GetSpellProto()->EffectMultipleValue[aura->GetEffIndex()]);
    }
    return drain;
}

// The amount the core hands the script on each tick: the live effect-1 aura's m_amount (SpellAuras.cpp periodic cases); the spell's
// base value only if that aura is missing.
int32 LiveAmount(SpellAuraHolder* holder)
{
    if (Aura* leech = holder->GetAuraByEffectIndex(EFFECT_INDEX_1))
        return leech->GetModifier()->m_amount;
    return holder->GetSpellProto()->CalculateSimpleValue(EFFECT_INDEX_1);
}
}

// Gate 1 for an Arcane Power spell entry (the trigger and CanCastSpell use the same rule). The amount is what the core gives the
// aura at apply (CalculateSpellDamage: base points, dice, level), the drain per tick the script's expression on it.
bool PlayerbotAI::ArcanePowerStartCheck(SpellEntry const* spellInfo, uint32 cost, bool& badData)
{
    ai::ap_guard::SpellFacts facts;
    facts.auraType = spellInfo->EffectApplyAuraName[EFFECT_INDEX_1];
    facts.amount = bot->CalculateSpellDamage(bot, spellInfo, EFFECT_INDEX_1);
    facts.amplitudeMs = spellInfo->EffectAmplitude[EFFECT_INDEX_1];
    facts.durationMs = GetSpellDuration(spellInfo);
    badData = !ai::ap_guard::Valid(facts);
    return ai::ap_guard::StartAllowed(facts, bot->GetPower(POWER_MANA), bot->GetMaxPower(POWER_MANA), cost,
        sPlayerbotAIConfig.rotationArcanePowerReservePct, ManaShieldDrain(bot));
}

// The trigger's view of gate 1 (ArcanePowerTrigger, before its D34 known/ready gate): with the guard on, Arcane Power is not tried
// while gate 1 would block it, so the ACTION_HIGH + 2 node does not fail on every tick. Guard off: always true.
bool PlayerbotAI::ArcanePowerStartReady()
{
    if (!sPlayerbotAIConfig.rotationArcanePowerManaGuard)
        return true;
    // Unknown or not ready: the trigger's own D34 gate answers, cheaply.
    if (bot->getClass() != CLASS_MAGE || !bot->HasSpell(ai::ap_guard::ArcanePowerSpellId) ||
        !bot->IsSpellReady(ai::ap_guard::ArcanePowerSpellId))
        return true;

    SpellEntry const* const spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(ai::ap_guard::ArcanePowerSpellId);
    if (!spellInfo)
        return false;

    bool badData = false;
    if (ArcanePowerStartCheck(spellInfo, 0, badData))
        return true;

    ai::ap_guard::Counters& c = ai::ap_guard::Global();
    c.startHeld.fetch_add(1, std::memory_order_relaxed);
    if (badData)
        c.badData.fetch_add(1, std::memory_order_relaxed);
    return false;
}

// One line per Arcane Power window (rare: a 3 min cooldown talent), with the guard on or off: mana at the first and the last tick the
// aura was seen, the time between, the ticks and the drain per tick from the formula, for the smoke's measured drop (OB-10 (3)).
void PlayerbotAI::LogArcanePowerWindow(bool died)
{
    uint32 const windowMs = apSample.seenMs - apSample.startMs;
    unsigned long long const ticks = ai::ap_guard::WindowTicks(apSample.durStart, apSample.durEnd, apSample.amplitudeMs);
    unsigned long long const tick = ai::ap_guard::TickMana(apSample.maxMana, apSample.amount);
    sLog.outBasic("[ArcanePowerGuard] window guid=%u mode=%u mana_start=%u mana_end=%u max_mana=%u window_ms=%u dur_start=%d dur_end=%d "
        "ticks=%llu amount=%d tick_formula=%llu shield_max=%llu allowed_checks=%u died=%u",
        bot->GetGUIDLow(), sPlayerbotAIConfig.rotationArcanePowerManaGuard, apSample.startMana, apSample.lastMana, apSample.maxMana,
        windowMs, apSample.durStart, apSample.durEnd, ticks, apSample.amount, tick, (unsigned long long)apSample.shieldMax,
        apSample.casts, died ? 1u : 0u);
}

// The bot's own Arcane Power sample, on its own map thread, with the guard on or off (OB-10 05.12. (a)). The aura is gone once the
// bot is dead, so the first tick that sees the bot dead counts the death when the aura was seen within ai::ap_guard::DeathWindowMs
// (OB-10 (4)).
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
            if (sPlayerbotAIConfig.rotationArcanePowerTrace && apSample.open)
                TraceArcanePowerDeath(nowMs);
            if (apSample.open)
                LogArcanePowerWindow(true);
            apSample = ai::ap_guard::Sample();
        }
        return;
    }

    SpellAuraHolder* const holder = bot->GetSpellAuraHolder(ai::ap_guard::ArcanePowerSpellId);
    if (!holder)
    {
        if (apSample.open)
        {
            LogArcanePowerWindow(false);
            apSample.open = false;
        }
        if (apSample.seenMs && !ai::ap_guard::DeathInWindow(apSample, nowMs))
            apSample = ai::ap_guard::Sample();
        return;
    }

    uint32 const mana = bot->GetPower(POWER_MANA);
    uint32 const maxMana = bot->GetMaxPower(POWER_MANA);
    int32 const amount = LiveAmount(holder);
    uint64 const shieldDrain = ManaShieldDrain(bot);
    if (!apSample.open)
    {
        c.apSeen.fetch_add(1, std::memory_order_relaxed);
        apSample = ai::ap_guard::Sample();
        apSample.open = true;
        apSample.startMs = nowMs;
        apSample.startMana = mana;
        apSample.maxMana = maxMana;
        apSample.amount = amount;
        apSample.amplitudeMs = holder->GetSpellProto()->EffectAmplitude[EFFECT_INDEX_1];
        apSample.durStart = holder->GetAuraDuration();
    }
    apSample.seenMs = nowMs ? nowMs : 1;
    apSample.lastMana = mana;
    apSample.durEnd = holder->GetAuraDuration();
    if (shieldDrain > apSample.shieldMax)
        apSample.shieldMax = shieldDrain;
    apSample.nearKill = ai::ap_guard::NearKill(mana, maxMana, ai::ap_guard::TickMana(maxMana, amount), shieldDrain);
    if (sPlayerbotAIConfig.rotationArcanePowerTrace)
        TraceArcanePowerSample(nowMs, mana, maxMana, amount, shieldDrain, holder->GetAuraMaxDuration() - holder->GetAuraDuration(),
            holder->GetAuraDuration());
}

// AiPlayerbot.Rotation.ArcanePowerManaGuard = 1, every CanCastSpell overload: true = the cast is blocked. Gate 1 (the spell is Arcane
// Power): ArcanePowerStartCheck with the real cost (bad data blocks). Gate 2 (the aura is up): a spell with a mana cost must leave
// floor + remaining ticks + one tick, with the drain from the live aura's amount; a mana shield is always blocked while it is up.
bool PlayerbotAI::ArcanePowerGuardBlocks(SpellEntry const* spellInfo, Spell* spell)
{
    if (!spellInfo || !spell || bot->getClass() != CLASS_MAGE)
        return false;

    bool const isArcanePower = spellInfo->Id == ai::ap_guard::ArcanePowerSpellId;
    SpellAuraHolder* const holder = isArcanePower ? nullptr : bot->GetSpellAuraHolder(ai::ap_guard::ArcanePowerSpellId);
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

    if (isArcanePower)
    {
        bool badData = false;
        if (ArcanePowerStartCheck(spellInfo, cost, badData))
            return false;

        c.blockedStart.fetch_add(1, std::memory_order_relaxed);
        if (badData)
            c.badData.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    uint32 const mana = bot->GetPower(POWER_MANA);
    uint32 const maxMana = bot->GetMaxPower(POWER_MANA);
    SpellEntry const* const apInfo = holder->GetSpellProto();
    uint64 const tick = ai::ap_guard::TickMana(maxMana, LiveAmount(holder));
    uint64 const ticksLeft = ai::ap_guard::Ticks(holder->GetAuraDuration(), apInfo->EffectAmplitude[EFFECT_INDEX_1]);
    uint64 const shieldDrain = ManaShieldDrain(bot);
    if (ai::ap_guard::LowBeforeCast(mana, maxMana, tick, ticksLeft, shieldDrain))
        c.lowManaSeen.fetch_add(1, std::memory_order_relaxed);

    bool const isManaShield = spellInfo->IsAuraAddedBySpell(SPELL_AURA_MANA_SHIELD);
    if (sPlayerbotAIConfig.rotationArcanePowerTrace)
        TraceArcanePowerCheck(spellInfo->Id, cost, mana, maxMana, tick, ticksLeft, shieldDrain, isManaShield);
    if (ai::ap_guard::CastAllowed(mana, maxMana, cost, tick, ticksLeft, isManaShield, shieldDrain))
    {
        if (cost)
            ++apSample.casts;
        return false;
    }

    if (isManaShield)
        c.blockedShield.fetch_add(1, std::memory_order_relaxed);
    else
        c.blockedCast.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// twow-repo#602 ROT-01 f1 (AiPlayerbot.Rotation.ArcanePowerTrace, log only; OB-10 07.12.2026): both near-kill deaths of casters48
// arm A were alive below the kill floor, which gate 2 should keep them above; the core kills only at an effect-1 tick end
// (spell_mage_arcane_power::OnPeriodicTickEnd). These lines tell the candidates apart: (1) the cost charged at the cast above the
// cost of the check, (2) several casts on the same mana, (3) mana lost to others, (4) a cast outside CanCastSpell, (5) a tick
// larger than the formula. Only a mage with the aura up writes them.

// One line per gate-2 check (guard on): the check's numbers and verdict; an allowed check with a cost is kept for the cast line.
void PlayerbotAI::TraceArcanePowerCheck(uint32 spellId, uint32 cost, uint32 mana, uint32 maxMana, uint64 tick, uint64 ticksLeft,
    uint64 shieldDrain, bool isManaShield)
{
    bool const allowed = ai::ap_guard::CastAllowed(mana, maxMana, cost, tick, ticksLeft, isManaShield, shieldDrain);
    if (allowed && cost)
    {
        apSample.lastCheckSpell = spellId;
        apSample.lastCheckCost = cost;
        apSample.lastCheckMana = mana;
        apSample.lastCheckMs = WorldTimer::getMSTime();
    }
    ai::ap_guard::TraceGlobal().checkLines.fetch_add(1, std::memory_order_relaxed);
    sLog.outBasic("[APTrace] check guid=%u spell=%u cost=%u mana=%u max_mana=%u floor=%llu tick=%llu ticks_left=%llu keep=%llu "
        "shield=%llu verdict=%s",
        bot->GetGUIDLow(), spellId, cost, mana, maxMana, (unsigned long long)ai::ap_guard::KillFloor(maxMana),
        (unsigned long long)tick, (unsigned long long)ticksLeft,
        (unsigned long long)(ai::ap_guard::Keep(maxMana, tick, ticksLeft) + shieldDrain), (unsigned long long)shieldDrain,
        allowed ? "allow" : (isManaShield ? "block_shield" : "block"));
}

// One line per cast the server confirmed (SMSG_CAST_RESULT ok) while the aura is up: the mana now against the last allowed check.
void PlayerbotAI::TraceArcanePowerServer(uint32 spellId, bool ok)
{
    if (!ok || bot->getClass() != CLASS_MAGE || !apSample.open)
        return;
    SpellAuraHolder* const holder = bot->GetSpellAuraHolder(ai::ap_guard::ArcanePowerSpellId);
    if (!holder)
        return;

    ++apSample.serverOk;
    uint32 const nowMs = WorldTimer::getMSTime();
    ai::ap_guard::TraceGlobal().castLines.fetch_add(1, std::memory_order_relaxed);
    sLog.outBasic("[APTrace] cast guid=%u spell=%u mana=%u max_mana=%u remaining_ms=%d last_check_spell=%u last_check_cost=%u "
        "last_check_mana=%u last_check_age_ms=%u",
        bot->GetGUIDLow(), spellId, bot->GetPower(POWER_MANA), bot->GetMaxPower(POWER_MANA), holder->GetAuraDuration(),
        apSample.lastCheckSpell, apSample.lastCheckCost, apSample.lastCheckMana,
        apSample.lastCheckMs ? uint32(nowMs - apSample.lastCheckMs) : 0u);
}

// Every sample with the aura up: the first sample below the kill floor, the victim's health, and one line when effect-1 ticks lay
// between the previous and this sample (OB-10 07.12. (1): the samples' distance to the ticks; "unscharf" above SharpAgeMs or > 1 tick).
void PlayerbotAI::TraceArcanePowerSample(uint32 nowMs, uint32 mana, uint32 maxMana, int32 amount, uint64 shieldDrain, int32 elapsedMs,
    int32 remainingMs)
{
    uint64 const killFloor = ai::ap_guard::KillFloor(maxMana);
    if (!apSample.belowFloorMs && mana < killFloor)
        apSample.belowFloorMs = nowMs ? nowMs : 1;
    Unit* const victim = bot->GetVictim();
    apSample.targetHpPct = victim && victim->GetMaxHealth() ? int32(victim->GetHealthPercent()) : -1;

    if (apSample.prevMs)
    {
        ai::ap_guard::TickCross const t = ai::ap_guard::Cross(apSample.prevElapsed, elapsedMs, apSample.amplitudeMs);
        if (t.n)
        {
            bool const blurred = ai::ap_guard::Unscharf(t);
            ai::ap_guard::TraceCounters& tc = ai::ap_guard::TraceGlobal();
            tc.tickLines.fetch_add(1, std::memory_order_relaxed);
            if (blurred)
                tc.unscharf.fetch_add(1, std::memory_order_relaxed);
            sLog.outBasic("[APTrace] tick guid=%u n=%u age_before_ms=%u age_after_ms=%u gap_ms=%u unscharf=%u mana_before=%u mana_after=%u "
                "max_mana=%u amount=%d tick_formula=%llu floor=%llu checks_between=%u server_ok_between=%u shield=%llu elapsed_ms=%d "
                "remaining_ms=%d",
                bot->GetGUIDLow(), t.n, t.ageBeforeMs, t.ageAfterMs, uint32(nowMs - apSample.prevMs), blurred ? 1u : 0u,
                apSample.prevMana, mana, maxMana, amount, (unsigned long long)ai::ap_guard::TickMana(maxMana, amount),
                (unsigned long long)killFloor, apSample.casts - apSample.castsAtPrev, apSample.serverOk - apSample.serverOkAtPrev,
                (unsigned long long)shieldDrain, elapsedMs, remainingMs);
        }
    }
    apSample.prevMs = nowMs ? nowMs : 1;
    apSample.prevMana = mana;
    apSample.prevElapsed = elapsedMs;
    apSample.castsAtPrev = apSample.casts;
    apSample.serverOkAtPrev = apSample.serverOk;
}

// The death of a bot whose window was still open (OB-10 07.12. (2)): the last sample and its age, the mana against the floor, the
// checks and confirmed casts after it, the time since the first sample below the floor, the victim's health at the last sample.
void PlayerbotAI::TraceArcanePowerDeath(uint32 nowMs)
{
    uint64 const killFloor = ai::ap_guard::KillFloor(bot->GetMaxPower(POWER_MANA));
    ai::ap_guard::TraceGlobal().deathLines.fetch_add(1, std::memory_order_relaxed);
    sLog.outBasic("[APTrace] death guid=%u last_mana=%u floor=%llu mana_minus_floor=%lld sample_age_ms=%u remaining_ms=%d target_hp_pct=%d "
        "checks_since_sample=%u server_ok_since_sample=%u below_floor_ms=%lld last_check_spell=%u last_check_cost=%u last_check_mana=%u "
        "last_check_age_ms=%u near_kill=%u",
        bot->GetGUIDLow(), apSample.lastMana, (unsigned long long)killFloor, (long long)apSample.lastMana - (long long)killFloor,
        uint32(nowMs - apSample.seenMs), apSample.durEnd, apSample.targetHpPct, apSample.casts - apSample.castsAtPrev,
        apSample.serverOk - apSample.serverOkAtPrev,
        apSample.belowFloorMs ? (long long)uint32(nowMs - apSample.belowFloorMs) : -1LL,
        apSample.lastCheckSpell, apSample.lastCheckCost, apSample.lastCheckMana,
        apSample.lastCheckMs ? uint32(nowMs - apSample.lastCheckMs) : 0u, apSample.nearKill ? 1u : 0u);
}

// "[APTrace] summary" (world thread, RandomPlayerbotMgr): the trace lines of the minute, and how many tick lines were unscharf.
void ai::ap_guard::TraceReport()
{
    static uint32 lastReport = 0;
    uint32 const now = uint32(time(nullptr));
    if (now < lastReport + 60)
        return;
    lastReport = now;
    TraceCounters& tc = TraceGlobal();
    unsigned long long const checks = tc.checkLines.exchange(0, std::memory_order_relaxed);
    unsigned long long const casts = tc.castLines.exchange(0, std::memory_order_relaxed);
    unsigned long long const ticks = tc.tickLines.exchange(0, std::memory_order_relaxed);
    unsigned long long const unscharf = tc.unscharf.exchange(0, std::memory_order_relaxed);
    unsigned long long const deaths = tc.deathLines.exchange(0, std::memory_order_relaxed);
    if (checks == 0 && casts == 0 && ticks == 0 && deaths == 0)
        return;
    sLog.outBasic("[APTrace] summary mode=%u checks=%llu casts=%llu ticks=%llu unscharf=%llu deaths=%llu",
        sPlayerbotAIConfig.rotationArcanePowerTrace, checks, casts, ticks, unscharf, deaths);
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
    unsigned long long const startHeld = c.startHeld.exchange(0, std::memory_order_relaxed);
    unsigned long long const blockedStart = c.blockedStart.exchange(0, std::memory_order_relaxed);
    unsigned long long const blockedCast = c.blockedCast.exchange(0, std::memory_order_relaxed);
    unsigned long long const blockedShield = c.blockedShield.exchange(0, std::memory_order_relaxed);
    unsigned long long const badData = c.badData.exchange(0, std::memory_order_relaxed);
    unsigned long long const lowManaSeen = c.lowManaSeen.exchange(0, std::memory_order_relaxed);
    unsigned long long const apSeen = c.apSeen.exchange(0, std::memory_order_relaxed);
    unsigned long long const deathsApWindow = c.deathsApWindow.exchange(0, std::memory_order_relaxed);
    unsigned long long const deathsApNearKill = c.deathsApNearKill.exchange(0, std::memory_order_relaxed);
    if (!ai::ap_guard::AnyCount(checks, apSeen, deathsApWindow, startHeld))
        return;
    sLog.outBasic("[ArcanePowerGuard] summary mode=%u reserve_pct=%u checks=%llu start_held=%llu blocked_start=%llu blocked_cast=%llu "
        "blocked_shield=%llu bad_data=%llu low_mana_seen=%llu ap_seen=%llu deaths_ap_window=%llu deaths_ap_near_kill=%llu",
        sPlayerbotAIConfig.rotationArcanePowerManaGuard, sPlayerbotAIConfig.rotationArcanePowerReservePct, checks, startHeld,
        blockedStart, blockedCast, blockedShield, badData, lowManaSeen, apSeen, deathsApWindow, deathsApNearKill);
}
