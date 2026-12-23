#pragma once

#include "PCH.h"

namespace Integration
{
    // The settings as the prompts and the plugin use them: SNSextras.json (edited on the SNSextras page) with every
    // module that is switched off, or whose mod is missing, reduced to "leave that mod's behaviour as it is".
    struct Settings
    {
        // OmniSight (needs OStimNet)
        bool omnisightModule = true;
        bool omnisightScenes = true;          // omnisight.ostimScenes
        bool omnisightDedMarks = true;        // omnisight.dedMarks (also needs DeD's cum module)
        // DeD cum comments (needs DeD's cum module). Off: DeD's own behaviour.
        bool dedCumModule = true;
        bool cumSight = true;                 // dedCum.requireSight
        bool cumBlockCommenterScene = true;   // dedCum.blockCommenterInScene
        bool cumBlockMarkedScene = true;      // dedCum.blockMarkedInScene
        std::string cumAmbientCue = "latest"; // dedCum.ambientCue: latest | hidden | ded
        // Natural pregnancy (needs Fertility Mode Reloaded). Off: she knows at once and the father is named, as
        // SeverActions and M.A.R.A.S have it. Thresholds are % of FMR's pregnancy length.
        bool pregnancyModule = true;
        int pregSignsAt = 6;                  // pregnancy.signsAt: first signs she cannot explain
        int pregSuspectAt = 15;               // pregnancy.suspectAt: she wonders
        int pregKnowsAt = 30;                 // pregnancy.knowsAt: she is sure
        int pregShowsAt = 45;                 // pregnancy.showsAt: others can see it
        std::string pregPaternity = "suspected";   // pregnancy.paternity: unnamed | suspected | named
        std::string pregPartnerLearns = "shows";   // pregnancy.partnerLearns: shows | knows
        bool pregThoughts = true;             // pregnancy.thoughts
        bool pregCycleNotes = true;           // pregnancy.cycleNotes
        bool pregHoldMarasAnnouncement = true;     // pregnancy.holdMarasAnnouncement
        // NPC names (needs NPCs Names Distributor with name lists). Off: NND as it is.
        bool namesModule = true;
        bool namesNotice = true;              // names.notice: a notification when a save load repaired NPCs
        // General
        bool loadNotice = true;               // general.loadNotice
    };

    // Safe on any thread (SkyrimNet calls the decorators on its render workers).
    Settings CurrentSettings();

    // Everything the SNSextras page shows: settings, modules, detected mods and their versions, warnings.
    json PageState();
    // Each module: { available, needs }. Any thread.
    json Modules();
    // A change from the page: saved, then applied (DeD's ambient cue, M.A.R.A.S's announcement). Game thread.
    void ApplySettings(const json& a_change);

    // kDataLoaded: find SkyrimNet, detect the other mods, register the decorators.
    void OnDataLoaded();
    // kPostLoadGame / kNewGame: late checks, DeD's MCM toggles and version, the load notice.
    void OnGameLoaded();
    // Something another module detected has changed: recompute the settings and refresh the page.
    void DetectionChanged();
}
