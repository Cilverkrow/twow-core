#pragma once

namespace ai::flee_ring
{
// twow-repo#784 (AiPlayerbot.Flee.RingDistance, OB-10 27.11.2026; default 0 until its acceptance, then 1): the flee search
// walks rings from the maximum flee distance down to the "too close" distance, but placed every candidate at the maximum,
// so all rings tested the same far points (only the angle step differed). ringDistance = false keeps that exactly; true
// places the candidate on its ring.
inline float PointDistance(bool ringDistance, float maxDistance, float ring)
{
    return ringDistance ? ring : maxDistance;
}
}
