#pragma once
#include "playerbot/strategy/triggers/GenericTriggers.h"

namespace ai
{
    DEFLECT_TRIGGER(ShadowWardTrigger, "shadow ward");

	class DemonArmorTrigger : public BuffTrigger
	{
	public:
		DemonArmorTrigger(PlayerbotAI* ai) : BuffTrigger(ai, "demon armor") {}
		virtual bool IsActive() override;
	};

    class SpellstoneTrigger : public BuffTrigger
    {
    public:
        SpellstoneTrigger(PlayerbotAI* ai) : BuffTrigger(ai, "spellstone") {}
        virtual bool IsActive() override;
    };

    class NoCurseTrigger : public Trigger
    {
    public:
        NoCurseTrigger(PlayerbotAI* ai) : Trigger(ai, "no curse") {}
        bool IsActive() override;

    private:
        std::string GetTargetName() override { return "current target"; }
    };

    class NoCurseOnAttackerTrigger : public Trigger
    {
    public:
        NoCurseOnAttackerTrigger(PlayerbotAI* ai) : Trigger(ai, "no curse on attacker") {}
        bool IsActive() override;
    };

    DEBUFF_TRIGGER_A(CorruptionTrigger, "corruption");
    // twow-repo#568 (D24): siphon life, dark pact, shadowburn and
    // conflagrate are talents (no trainer row for rank 1). Without the talent their nodes ran PREREQ, a reach
    // spell push and IMPOSSIBLE (spell id 0, no alternative). These triggers wait for a known
    // spell.
    class SiphonLifeTrigger : public DebuffTrigger
    {
    public:
        SiphonLifeTrigger(PlayerbotAI* ai) : DebuffTrigger(ai, "siphon life") {}
        virtual bool IsActive() override
        {
            if (!AI_VALUE2(uint32, "spell id", spell))
                return false;
            return DebuffTrigger::IsActive();
        }
    };

    DEBUFF_TRIGGER(UnstableAfflictionTrigger, "unstable affliction");

    INTERRUPT_TRIGGER(DeathCoilInterruptTrigger, "death coil");
    INTERRUPT_HEALER_TRIGGER(DeathCoilInterruptTHealerTrigger, "death coil");

    // twow-repo#568 (D23): death coil is learned at 42; before that the snare
    // node (ACTION_INTERRUPT + 3) ended IMPOSSIBLE (spell id 0, no alternative).
    class DeathCoilSnareTrigger : public SnareTargetTrigger
    {
    public:
        DeathCoilSnareTrigger(PlayerbotAI* ai) : SnareTargetTrigger(ai, "death coil") {}
        virtual bool IsActive() override
        {
            if (!AI_VALUE2(uint32, "spell id", spell))
                return false;
            return SnareTargetTrigger::IsActive();
        }
    };

    // twow-repo#568 (D23): "enemy ten yards" for howl of terror (learned at 40), registered as "howl of terror"
    // and used by the warlock cc strategy.
    class HowlOfTerrorTrigger : public EnemyInRangeTrigger
    {
    public:
        HowlOfTerrorTrigger(PlayerbotAI* ai) : EnemyInRangeTrigger(ai, "howl of terror", 10.0f) {}
        virtual bool IsActive() override
        {
            return AI_VALUE2(uint32, "spell id", "howl of terror") && EnemyInRangeTrigger::IsActive();
        }
    };

    SNARE_TRIGGER(ShadowfurySnareTrigger, "shadowfury");
    INTERRUPT_TRIGGER(ShadowfuryInterruptTrigger, "shadowfury");

    class CorruptionOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        CorruptionOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "corruption") {}
        bool IsActive() override;
    };

    class SeedOfCorruptionOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        SeedOfCorruptionOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "seed of corruption") {}
        bool IsActive() override;
    };

    DEBUFF_TRIGGER(CurseOfAgonyTrigger, "curse of agony");

    class CurseOfAgonyOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        CurseOfAgonyOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "curse of agony") {}
    };

    DEBUFF_TRIGGER(CurseOfDoomTrigger, "curse of doom");

    class CurseOfDoomOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        CurseOfDoomOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "curse of doom") {}
    };

    DEBUFF_TRIGGER(CurseOfTheElementsTrigger, "curse of the elements");

    class CurseOfTheElementsOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        CurseOfTheElementsOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "curse of the elements") {}
    };

    DEBUFF_TRIGGER(CurseOfRecklessnessTrigger, "curse of recklessness");

    class CurseOfRecklessnessOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        CurseOfRecklessnessOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "curse of recklessness") {}
    };

    DEBUFF_TRIGGER(CurseOfWeaknessTrigger, "curse of weakness");

    class CurseOfWeaknessOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        CurseOfWeaknessOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "curse of weakness") {}
    };

    DEBUFF_TRIGGER(CurseOfTonguesTrigger, "curse of tongues");

    class CurseOfTonguesOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        CurseOfTonguesOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "curse of tongues") {}
    };

    DEBUFF_TRIGGER(CurseOfShadowTrigger, "curse of shadow");

    class CurseOfShadowOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        CurseOfShadowOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "curse of shadow") {}
    };

    class SiphonLifeOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        SiphonLifeOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "siphon life") {}
        // twow-repo#568 (D24): no attacker scan while siphon life is unknown.
        virtual bool IsActive() override
        {
            if (!AI_VALUE2(uint32, "spell id", spell))
                return false;
            return DebuffOnAttackerTrigger::IsActive();
        }
    };

    // twow-repo#568 (D24): "target critical health" for shadowburn, registered as "shadowburn" and used by the
    // warlock strategy.
    class ShadowburnTrigger : public TargetCriticalHealthTrigger
    {
    public:
        ShadowburnTrigger(PlayerbotAI* ai) : TargetCriticalHealthTrigger(ai) {}
        virtual bool IsActive() override
        {
            return AI_VALUE2(uint32, "spell id", "shadowburn") && TargetCriticalHealthTrigger::IsActive();
        }
    };

    // twow-repo#568 (D24): "very often" (every 5 s) for the pvp shadowburn, registered as "shadowburn pvp".
    class ShadowburnPvpTrigger : public TimeTrigger
    {
    public:
        ShadowburnPvpTrigger(PlayerbotAI* ai) : TimeTrigger(ai, "shadowburn pvp", 5) {}
        virtual bool IsActive() override
        {
            return AI_VALUE2(uint32, "spell id", "shadowburn") != 0;
        }
    };

    // twow-repo#568 (D24): "low mana" for dark pact, registered as "dark pact".
    class DarkPactTrigger : public LowManaTrigger
    {
    public:
        DarkPactTrigger(PlayerbotAI* ai) : LowManaTrigger(ai) {}
        virtual bool IsActive() override
        {
            return AI_VALUE2(uint32, "spell id", "dark pact") && LowManaTrigger::IsActive();
        }
    };

    class UnstableAfflictionOnAttackerTrigger : public DebuffOnAttackerTrigger
    {
    public:
        UnstableAfflictionOnAttackerTrigger(PlayerbotAI* ai) : DebuffOnAttackerTrigger(ai, "unstable affliction") {}
    };

    DEBUFF_TRIGGER(ImmolateTrigger, "immolate");

    class ShadowTranceTrigger : public HasAuraTrigger
    {
    public:
        ShadowTranceTrigger(PlayerbotAI* ai) : HasAuraTrigger(ai, "shadow trance") {}
    };

    class BacklashTrigger : public HasAuraTrigger
    {
    public:
        BacklashTrigger(PlayerbotAI* ai) : HasAuraTrigger(ai, "backlash", 1, SPELL_AURA_ADD_PCT_MODIFIER) {}
    };

    class BanishTrigger : public HasCcTargetTrigger
    {
    public:
        BanishTrigger(PlayerbotAI* ai) : HasCcTargetTrigger(ai, "banish") {}
    };

    class WarlockConjuredItemTrigger : public ItemCountTrigger
    {
    public:
        WarlockConjuredItemTrigger(PlayerbotAI* ai, std::string item) : ItemCountTrigger(ai, item, 1) {}

        virtual bool IsActive() override { return ItemCountTrigger::IsActive() && (ai->HasCheat(BotCheatMask::item) || AI_VALUE2(uint32, "item count", "soul shard") > 0); }
    };

    class HasSpellstoneTrigger : public WarlockConjuredItemTrigger
    {
    public:
        HasSpellstoneTrigger(PlayerbotAI* ai) : WarlockConjuredItemTrigger(ai, "spellstone") {}
    };

    class HasFirestoneTrigger : public WarlockConjuredItemTrigger
    {
    public:
        HasFirestoneTrigger(PlayerbotAI* ai) : WarlockConjuredItemTrigger(ai, "firestone") {}
    };

    class HasHealthstoneTrigger : public WarlockConjuredItemTrigger
    {
    public:
        HasHealthstoneTrigger(PlayerbotAI* ai) : WarlockConjuredItemTrigger(ai, "healthstone") {}
    };

    class HasSoulstoneTrigger : public WarlockConjuredItemTrigger
    {
    public:
        HasSoulstoneTrigger(PlayerbotAI* ai) : WarlockConjuredItemTrigger(ai, "soulstone") {}
    };

    class FearTrigger : public HasCcTargetTrigger
    {
    public:
        FearTrigger(PlayerbotAI* ai) : HasCcTargetTrigger(ai, "fear") {}
    };

    class AmplifyCurseTrigger : public BuffTrigger
    {
    public:
        AmplifyCurseTrigger(PlayerbotAI* ai) : BuffTrigger(ai, "amplify curse") {}
    };

    class InfernoTrigger : public BuffTrigger
    {
    public:
        InfernoTrigger(PlayerbotAI* ai) : BuffTrigger(ai, "inferno", 10) {}
        virtual bool IsActive() override;
    };

    class LifeTapTrigger : public Trigger
    {
    public:
        LifeTapTrigger(PlayerbotAI* ai) : Trigger(ai, "life tap", 2) {}
        bool IsActive() override;
    };

    class DrainSoulTrigger : public Trigger
    {
    public:
        DrainSoulTrigger(PlayerbotAI* ai) : Trigger(ai, "drain soul") {}
        bool IsActive() override;
    };

    class FearPvpTrigger : public Trigger
    {
    public:
        FearPvpTrigger(PlayerbotAI* ai) : Trigger(ai, "fear pvp") {}
        bool IsActive() override;
    };

    class ConflagrateTrigger : public Trigger
    {
    public:
        ConflagrateTrigger(PlayerbotAI* ai) : Trigger(ai, "conflagrate") {}
        bool IsActive() override;
    };

    class DemonicSacrificeTrigger : public Trigger
    {
    public:
        DemonicSacrificeTrigger(PlayerbotAI* ai) : Trigger(ai, "demonic sacrifice", 5) {}
        bool IsActive() override;
    };

    class SoulLinkTrigger : public Trigger
    {
    public:
        SoulLinkTrigger(PlayerbotAI* ai) : Trigger(ai, "soul link", 5) {}
        bool IsActive() override;
    };

    class NoSpecificPetTrigger : public Trigger
    {
    public:
        NoSpecificPetTrigger(PlayerbotAI* ai, std::string name, uint32 petEntry) : Trigger(ai, name, 5), entry(petEntry) {}
        bool IsActive() override;

    private:
        uint32 entry;
    };

    class NoImpTrigger : public NoSpecificPetTrigger
    {
    public:
        NoImpTrigger(PlayerbotAI* ai) : NoSpecificPetTrigger(ai, "no imp", 416) {}
    };

    class NoVoidwalkerTrigger : public NoSpecificPetTrigger
    {
    public:
        NoVoidwalkerTrigger(PlayerbotAI* ai) : NoSpecificPetTrigger(ai, "no voidwalker", 1860) {}
    };

    class NoSuccubusTrigger : public NoSpecificPetTrigger
    {
    public:
        NoSuccubusTrigger(PlayerbotAI* ai) : NoSpecificPetTrigger(ai, "no succubus", 1863) {}
    };

    class NoFelhunterTrigger : public NoSpecificPetTrigger
    {
    public:
        NoFelhunterTrigger(PlayerbotAI* ai) : NoSpecificPetTrigger(ai, "no felhunter", 417) {}
    };

    class NoFelguardTrigger : public NoSpecificPetTrigger
    {
    public:
        NoFelguardTrigger(PlayerbotAI* ai) : NoSpecificPetTrigger(ai, "no felguard", 17252) {}
    };

    class SpellLockTrigger : public InterruptSpellTrigger
    {
    public:
        SpellLockTrigger(PlayerbotAI* ai) : InterruptSpellTrigger(ai, "spell lock") {}

        bool IsActive() override
        {
            return InterruptSpellTrigger::IsActive();
        }
    };

    class SpellLockEnemyHealerTrigger : public InterruptEnemyHealerTrigger
    {
    public:
        SpellLockEnemyHealerTrigger(PlayerbotAI* ai) : InterruptEnemyHealerTrigger(ai, "spell lock") {}
    };

    class SoulstoneTrigger : public ItemTargetTrigger
    {
    public:
        SoulstoneTrigger(PlayerbotAI* ai) : ItemTargetTrigger(ai, "revive targets", true, true) {}
        std::string GetTargetName() override { return "party member to soulstone"; }
        uint32 GetItemId() override;
    };

    // twow-repo#602 ROT-01 W2/W3 (AiPlayerbot.Rotation.SpecWarlock): demonology Health Funnel and affliction Drain Life; both are quiet
    // with the key off (SpecRotation.cpp).
    class HealthFunnelTrigger : public Trigger
    {
    public:
        HealthFunnelTrigger(PlayerbotAI* ai) : Trigger(ai, "health funnel", 2) {}
        virtual bool IsActive() override;
    };

    class AfflictionDrainLifeTrigger : public Trigger
    {
    public:
        AfflictionDrainLifeTrigger(PlayerbotAI* ai) : Trigger(ai, "affliction drain life", 2) {}
        virtual bool IsActive() override;
    };
}
