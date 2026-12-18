#pragma once

#include "PCH.h"

// The camera and light of the page's hair mode, so the NPC can be looked at from any side while the game is paused.
//
// Camera: the game's free camera (what "tfc" turns on), placed on a sphere around a point on the NPC and aimed at it.
// The point is on the head's line at eye level, moved by panX (toward the NPC's right), panY (toward their front) and
// height (up). Orbit 0 is in front of the NPC; zoom is the distance; tilt raises the camera to look down (negative:
// up from below). The game's own camera comes back when hair mode ends.
//
// Light: a point light of SNSextras' own, attached to the NPC (it moves with them), on the same kind of circle:
// direction 0 is in front of the NPC, height relative to the head. Removed when hair mode ends.
namespace HairView
{
    // { camera: { on, orbit (deg), height, panX, panY, zoom, tilt (deg) }, light: { on, brightness, direction (deg), height, warmth (0-1) } }
    void Apply(RE::Actor* a_actor, const json& a_view);
    void End(bool a_updateCamera = true);   // the game's camera back, the light removed (no camera update while a save loads)
    void OnUnloaded(RE::FormID a_id);    // the lit NPC's 3D is going away
    void OnGameLoaded();                 // a save has loaded: never leave the player in the free camera
    json State();                        // { camera: bool, light: bool } as they are now
}
