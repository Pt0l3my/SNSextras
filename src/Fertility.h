#pragma once

#include "PCH.h"

// Fertility Mode Reloaded reader: what the natural-pregnancy prompts need, read straight from FMR's own Papyrus data
// (no SeverActions or MARAS needed), and the private "she wonders" / "she realises" events.
namespace Fertility
{
    // kDataLoaded: find Fertility Mode.esm and its quests, register the snsextras_pregnancy event type, start polling.
    void OnDataLoaded();
    // A save finished loading (true) or is about to load (false).
    void SetWorldReady(bool a_ready);

    bool Detected();       // Fertility Mode.esm is loaded
    bool Reading();        // its storage script was found and read at least once
    bool MarasAnnouncementHidden();   // our ttm_event format (MARAS's conception announcement hidden) is registered
    // After a settings change: hold M.A.R.A.S's conception announcement back, or give M.A.R.A.S its own format again.
    void ApplyMarasHold();
    // FMR's pregnancy length in days (its "Pregnancy duration" setting) and its per-pregnancy variance (0 = off).
    float PregnancyDays();
    int VariancePercent();

    // What snsextras_pregnancy(uuid) returns, staged with the current settings. {"tracked": false} for anyone FMR does not
    // track (or without FMR).
    std::string StateJson(std::uint64_t a_uuid);
}
