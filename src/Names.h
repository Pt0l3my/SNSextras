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
//
// It also untangles NND's name out of an NPC's own name. NND answers every request for an NPC's display name with its
// own name ("Hrolf [Bandit]"). A mod that reads that and writes it back with something added (Legendary Enemies:
// "Legendary " + the name) gives the NPC the own name "Legendary Hrolf [Bandit]", which NND then shows as the title:
// "Hrolf [Legendary Hrolf [Bandit]]". The NPC's own name is put back as "Legendary Bandit", and NND shows
// "Hrolf [Legendary Bandit]". Checked as NPCs load, after each save load, and every few seconds for the NPCs around the
// player (such mods rename NPCs a little after they appear).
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
        int untangledSession = 0;      // own names NND's name was taken out of, since the game started
        std::vector<std::string> recent;   // the last repairs, "Bandit -> Hrolf [Bandit]", and untangled names
    };
    Status GetStatus();
    bool Available();                  // NND with name lists and its delete handler
}
