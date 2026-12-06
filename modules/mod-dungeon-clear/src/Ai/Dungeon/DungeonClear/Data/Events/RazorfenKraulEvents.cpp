/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// Razorfen Kraul (map 47) - Agathelos' Ward (twow-repo#752 step 1, OB-15 06.12.2026).
//
// Agathelos the Raging (4422) stands behind Agathelos' Ward (GO 21099, lock 85: an empty Lock.dbc entry, so no key and
// no lockpicking - script only). The instance script (src/scripts/dungeons/razorfen_kraul/instance_razorfen_kraul.cpp,
// NPC_WARD_KEEPER) opens the ward once both Death's Head Ward Keepers (4625) beside it are dead. Neither keeper is a
// route boss, so a pure bot group used to walk to the shut ward and stall. Positions: OB-50 dungeon-gates-752.tsv
// (DB pin 3b f4d0ef98): ward 2060.4 2015.7 62.4, keepers 2069.2 2015.3 64.0 and 2063.8 2008.8 64.2, Agathelos
// 1994.4 1976.4 63.3 (the far side of the ward).

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"

#include "GameObject.h"
#include "Player.h"
#include "SharedDefines.h"

#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"

namespace
{
    bool RfkAgathelosWard(Player* bot, AiObjectContext* context);

    constexpr uint32 RFK_MAP = 47;
    constexpr uint32 RFK_AGATHELOS = 4422;
    constexpr uint32 RFK_WARD = 21099;
    constexpr uint32 RFK_WARD_KEEPER = 4625;

    // Between the two keepers, on the near (east) side of the ward.
    constexpr float RFK_KEEPERS_X = 2066.5f;
    constexpr float RFK_KEEPERS_Y = 2012.0f;
    constexpr float RFK_KEEPERS_Z = 64.1f;

    // The keepers stand within ~10 yd of the ward; 60 yd finds the ward before the party reaches it.
    constexpr float RFK_WARD_SCAN = 60.0f;
    constexpr float RFK_KEEPER_SCAN = 40.0f;
    constexpr uint32 RFK_KEEPER_FIGHT_TIMEOUT = 180000;
    constexpr uint32 RFK_WARD_TIMEOUT = 30000;
}

void RegisterRazorfenKraulEvents(std::vector<DungeonEvent>& out)
{
    out.push_back(EventBuilder(RFK_MAP, 1, "Death's Head Ward Keepers (Agathelos' Ward)")
                      .Conditional(&RfkAgathelosWard)
                      .Persistent()
                      .PanelBeforeBoss(RFK_AGATHELOS)
                      .MoveTo(RFK_KEEPERS_X, RFK_KEEPERS_Y, RFK_KEEPERS_Z, /*radius*/ 8.0f)
                      // Both keepers: the ward opens only when neither is left alive.
                      .KillCreatureEngage(RFK_WARD_KEEPER, /*count*/ 2, RFK_KEEPER_SCAN)
                          .Timeout(RFK_KEEPER_FIGHT_TIMEOUT)
                      // Confirm the ward swung before walking on (GO_STATE_ACTIVE = 0).
                      .WaitForGOState(RFK_WARD, /*GO_STATE_ACTIVE*/ 0, RFK_WARD_TIMEOUT)
                      .Build());
}

namespace
{
    // DUE while the ward is in range and still shut, a keeper is alive and Agathelos is not dead yet. A shut ward with
    // both keepers already dead is not this event's case (nothing to kill; the door-blocked pause takes it).
    bool RfkAgathelosWard(Player* bot, AiObjectContext* /*context*/)
    {
        GameObject* ward = bot->FindNearestGameObject(RFK_WARD, RFK_WARD_SCAN);
        if (!ward || ward->GetGoState() != GO_STATE_READY)
            return false;  // not at the ward yet, or it is already open
        if (!DcTargeting::FindLiveCreatureOnMap(bot, RFK_WARD_KEEPER))
            return false;
        return DcTargeting::FindLiveCreatureOnMap(bot, RFK_AGATHELOS) != nullptr;
    }
}
