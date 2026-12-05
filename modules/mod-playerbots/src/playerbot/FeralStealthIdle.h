#pragma once

class PlayerbotAI;

// Feral stealth idle (AiPlayerbot.Rotation.FeralStealthIdleDrop; policy in FeralStealthIdlePolicy.h, trigger in
// strategy/druid/DruidTriggers.cpp).
namespace ai::feral_stealth
{
// A feral cast Prowl (CastProwlAction, on the bot's map thread): counted per cohort, and as a drop -> recast pair when it came
// within RecastWindowSeconds of the bot's last idle drop. Nothing is read with the switch off.
void NoteProwlCast(PlayerbotAI* ai);

// "[FeralStealthDrop] summary mode= checks=A/B idle=A/B drops=A/B prowls=A/B recast10=A/B" once a minute while the switch is on
// (world thread).
void Report();
}
