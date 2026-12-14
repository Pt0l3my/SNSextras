#pragma once

#include "PCH.h"

// Fertility Mode Reloaded reader: what the natural-pregnancy prompts need, read straight from FMR's own Papyrus data
// (no SeverActions or MARAS needed), and the private "she wonders" / "she realises" events.
namespace Fertility
{
    // kDataLoaded: find Fertility Mode.esm and its quests, register the snod_pregnancy event type, start polling.
    void OnDataLoaded();
    // A save finished loading (true) or is about to load (false).
    void SetWorldReady(bool a_ready);

    bool Detected();       // Fertility Mode.esm is loaded
    bool Reading();        // its storage script was found and read at least once
    bool MarasAnnouncementHidden();   // our ttm_event format (MARAS's conception announcement hidden) is registered

    // What snod_pregnancy(uuid) returns, staged with the current settings. {"tracked": false} for anyone FMR does not
    // track (or without FMR).
    std::string StateJson(std::uint64_t a_uuid);
}
