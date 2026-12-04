#pragma once

// Feral stealth idle (AiPlayerbot.Rotation.FeralStealthIdleDrop; policy in FeralStealthIdlePolicy.h, trigger in
// strategy/druid/DruidTriggers.cpp).
namespace ai::feral_stealth
{
// "[FeralStealthDrop] summary mode= checks=A/B idle=A/B drops=A/B" once a minute while the switch is on (world thread).
void Report();
}
