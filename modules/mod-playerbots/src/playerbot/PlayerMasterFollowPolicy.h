#pragma once

namespace ai { namespace follow
{
// A live real-player master is a moving unit target, not a travel destination.
// Keeping this decision independent from game objects makes the boundary easy
// to test and prevents distant same-map follow from caching stale coordinates.
inline bool UseDynamicMasterFollow(bool hasRealPlayerMaster, bool targetIsMaster,
    bool botInWorld, bool targetInWorld, bool sameMap, bool targetTaxiFlying,
    bool targetFlying, bool botFreeFlying)
{
    return hasRealPlayerMaster && targetIsMaster && botInWorld && targetInWorld &&
        sameMap && !targetTaxiFlying && (!targetFlying || botFreeFlying);
}
}} // namespace ai::follow
