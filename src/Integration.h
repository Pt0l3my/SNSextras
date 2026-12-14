#pragma once

#include "PCH.h"

namespace Integration
{
    // Settings > Plugins > SNOStimDeD (settings/SNOStimDeD.yaml in the community.sn-ostim-ded plugin folder).
    struct Settings
    {
        // OmniSight
        bool omnisightScenes = true;          // omnisight.ostimScenes
        bool omnisightDedMarks = true;        // omnisight.dedMarks
        // DeD cum comments
        bool cumSight = true;                 // dedCum.requireSight
        bool cumBlockCommenterScene = true;   // dedCum.blockCommenterInScene
        bool cumBlockMarkedScene = true;      // dedCum.blockMarkedInScene
        std::string cumAmbientCue = "latest";      // dedCum.ambientCue: latest | ded | hidden
        // Natural pregnancy (thresholds are % of FMR's pregnancy length)
        int pregSignsAt = 6;                  // pregnancy.signsAt: first signs she cannot explain
        int pregSuspectAt = 15;               // pregnancy.suspectAt: she wonders
        int pregKnowsAt = 30;                 // pregnancy.knowsAt: she is sure
        int pregShowsAt = 45;                 // pregnancy.showsAt: others can see it
        std::string pregPaternity = "suspected";   // pregnancy.paternity: unnamed | suspected | named
        std::string pregPartnerLearns = "shows";   // pregnancy.partnerLearns: shows | knows
        bool pregThoughts = true;             // pregnancy.thoughts
        bool pregCycleNotes = true;           // pregnancy.cycleNotes
        bool pregHoldMarasAnnouncement = true;     // pregnancy.holdMarasAnnouncement
        // General
        bool loadNotice = true;               // general.loadNotice
    };

    // Read from SkyrimNet at most once a second; safe on any thread.
    Settings CurrentSettings();

    // kDataLoaded: find SkyrimNet, detect OStimNet, DeD, FMR, SeverActions and MARAS, register the decorators.
    void OnDataLoaded();
    // kPostLoadGame / kNewGame: late OStimNet check, read DeD's MCM toggles, show the load notice.
    void OnGameLoaded();
}
