#pragma once

#include "PCH.h"

// NPC names: repairs NPCs that NPCs Names Distributor (NND) has left without a generated name.
//
// NND names an NPC the first time anything asks for its name, from the name list (Tamrielic Names, ...) whose keyword
// the NPC carries. SPID hands out those keywords only when the NPC loads in the world. When NND is asked earlier (a mod
// looking NPCs up by name, an NPC in another cell, NPCs met before the name lists were installed), it finds no keyword,
// stores an empty name in the save, and never tries again: that NPC keeps its generic name for good.
//
// This module checks each NPC as it loads, and every NPC around the player after each save load. When NND's own API
// says it has no name for an NPC that now carries a name-list keyword, it makes NND forget that NPC (NND's own
// form-delete handler, called for NND alone) and asks for the name again, so NND names them on the spot. An NPC NND
// has a name for is never touched. NND itself keeps the names in the save, as it always does.
namespace Names
{
    void OnDataLoaded();               // find NND, its name lists and its delete handler; watch NPCs loading
    void OnPreLoadGame();              // pause per-NPC checks while a save loads
    void OnGameLoaded();               // a few seconds after a load: check every NPC around the player

    struct Status
    {
        bool nnd = false;              // NPCsNamesDistributor.dll loaded
        std::string version;           // its version
        int lists = 0;                 // name lists (Data/SKSE/Plugins/NPCsNamesDistributor/*.json)
        bool handler = false;          // NND's API and delete handler found (needed to ask it, and to make it forget a blank)
        int repairedLastLoad = 0;      // at the last save load
        int repairedSession = 0;       // since the game started
        std::vector<std::string> recent;   // the last repairs, "Bandit -> Hrolf [Bandit]"
    };
    Status GetStatus();
    bool Available();                  // NND with name lists and its delete handler
}
