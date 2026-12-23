#pragma once

#include "PCH.h"

// Hair: bends the lower part of an NPC's (static) hair away from where it clips, per NPC, and re-applies the saved
// bend whenever that NPC is around.
//
// The bend: vertices below a chosen height ("Bend starts", a share of the hair's length from the top) move by an
// offset (front/back, sideways, up/down, relative to the NPC; plus "spread", away from the NPC's centre line) that
// grows smoothly from nothing at that height to the full offset at the hair's lowest point, so the hairline and the
// top of the head never move. "Strands" limits it to the hair in front of the head (over the chest), behind it, or all.
//
// How: the NPC's hair head parts are found in its face node. A skinned hair mesh gets its own deep copy of its skin
// partition (the game's NiObject deep copy, as RaceMenu does for body morphs), with a dynamic vertex buffer, swapped
// onto that NPC's skin instance only; the shared mesh and every other NPC stay untouched. A dynamic
// (BSDynamicTriShape) hair mesh is bent in its own per-actor vertex array. Reset puts the original partition back.
namespace Hair
{
    struct Bend
    {
        float front = 0.0f;    // + toward the NPC's front (out from the chest), - toward its back; game units at the ends
        float side = 0.0f;     // + to the NPC's right
        float lift = 0.0f;     // + up
        float spread = 0.0f;   // + away from the NPC's centre line on both sides, - toward it
        float curveUp = 0.0f;  // + the strands curl up below the bend, - down: game units at the lowest end, growing along
        float curveOut = 0.0f; // + the strands curl away from the body's middle below the bend, - toward it (same)
        float start = 40.0f;   // where the bend starts: % of the hair's length from the top (5-95)
        float blend = 8.0f;    // how far below that the full offset is reached (game units, 1-40)
        std::string strands = "front";   // front | back | all
        std::vector<std::string> meshes;  // the meshes it goes on ("hair:<name>", "worn:<name>[@<copy>]", "more:...")
        bool meshesChosen = false;        // the user chose them (an empty choice is none); otherwise: the hair that shows
                                          // and every shown mesh with "hair" in its name
    };

    void OnDataLoaded();      // load the saved bends; watch NPCs loading
    void OnPreLoadGame();     // forget the edited meshes (their 3D goes away)
    void OnGameLoaded();      // the world is there: saved bends are applied to NPCs as they come into view

    // The page.
    void CaptureTarget();                     // the crosshair's NPC when the page opens (else keeps the last one)
    void UseConsoleSelection();               // the console's selected reference, if it is an NPC
    void Preview(const json& a_bend);         // live, while dragging; not saved
    void Save();                              // keep the current bend for this NPC (applied whenever it loads)
    void Revert();                            // back to what is saved for this NPC
    void Reset();                             // remove this NPC's bend and restore its hair
    void Forget(const std::string& a_key);    // remove a saved bend from the list (restoring that NPC if it is around)
    void EndSession();                        // leaving hair mode / closing the page: drop an unsaved preview
    void HideMesh(const json& a_req);         // {key, hide}: hide one of the NPC's meshes to see which strands it holds
    void ShowAll();                           // every mesh hidden that way is shown again
    json State();                             // what the Hair tab shows
    RE::Actor* Target();                      // the Hair tab's NPC, if it still exists
}
