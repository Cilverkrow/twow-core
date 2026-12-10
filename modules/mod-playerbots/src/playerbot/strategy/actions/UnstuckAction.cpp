#include "playerbot/playerbot.h"
#include "UnstuckAction.h"
#include "playerbot/Telemetry.h"   // twow-repo#640 (TELE-01) T3

bool UnstuckAction::Execute(Event& event)
{
    std::string source = event.getSource();
    Player* bot = ai->GetBot();
    Player* master = ai->GetMaster();
    // twow-repo#640 (telemetry v1, T3): which check of the upstream chain fired and what was done to the bot
    ai::telemetry::UnstuckSource const telemetrySource = ai::telemetry::SourceFromUnstuckText(source);

    // Default action if no specific source is matched
    if (source.empty())
    {
        ai->TellDebug(master, "Unstuck: No specific source, resetting.", "debug unstuck");
        ai::telemetry::OnUnstuck(bot, telemetrySource, ai::telemetry::UnstuckAction::Reset);
        return ai->DoSpecificAction("reset", event, true);
    }

    // Handle move stuck scenarios
    if (source.find("move stuck") != std::string::npos)
    {
        ai->TellDebug(master, "Unstuck: Move stuck detected, resetting.", "debug unstuck");
        ai::telemetry::OnUnstuck(bot, telemetrySource, ai::telemetry::UnstuckAction::Reset);
        return ai->DoSpecificAction("reset", event, true);
    }

    // Handle long move stuck scenarios
    if (source.find("move long stuck") != std::string::npos)
    {
        ai->TellDebug(master, "Unstuck: Long move stuck detected, attempting hearthstone or repop.", "debug unstuck");
        if (AI_VALUE2(bool, "action useful", "hearthstone") && bot->IsAlive())
        {
            ai::telemetry::OnUnstuck(bot, telemetrySource, ai::telemetry::UnstuckAction::Hearth);
            return ai->DoSpecificAction("hearthstone", event, true);
        }
        else
        {
            ai::telemetry::OnUnstuck(bot, telemetrySource, ai::telemetry::UnstuckAction::Repop);
            return ai->DoSpecificAction("repop", event, true);
        }
    }

    // Handle combat stuck scenarios
    if (source.find("combat stuck") != std::string::npos)
    {
        ai->TellDebug(master, "Unstuck: Combat stuck detected, resetting position.", "debug unstuck");
        ai::telemetry::OnUnstuck(bot, telemetrySource, ai::telemetry::UnstuckAction::Reset);
        return ai->DoSpecificAction("reset", event, true);
    }

    // Handle long combat stuck scenarios
    if (source.find("combat long stuck") != std::string::npos)
    {
        ai->TellDebug(master, "Unstuck: Long combat stuck detected, attempting hearthstone or repop.", "debug unstuck");
        if (AI_VALUE2(bool, "action useful", "hearthstone") && bot->IsAlive())
        {
            ai::telemetry::OnUnstuck(bot, telemetrySource, ai::telemetry::UnstuckAction::Hearth);
            return ai->DoSpecificAction("hearthstone", event, true);
        }
        else
        {
            ai::telemetry::OnUnstuck(bot, telemetrySource, ai::telemetry::UnstuckAction::Repop);
            return ai->DoSpecificAction("repop", event, true);
        }
    }

    // Fallback to reset if no specific condition is met
    ai->TellDebug(master, "Unstuck: Fallback to reset action.", "debug unstuck");
    ai::telemetry::OnUnstuck(bot, telemetrySource, ai::telemetry::UnstuckAction::Reset);
    return ai->DoSpecificAction("reset", event, true);
}
