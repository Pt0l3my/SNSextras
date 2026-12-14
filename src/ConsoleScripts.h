#pragma once

#include "PCH.h"

// Console scripts: named lists of console commands, made on the SNSextras page's Console Script Editor tab. Each script
// is a button there; pressing it runs its rows in order, as if typed into the console (at the console's selected
// reference, if any). Empty rows and comment rows (starting with ";", "#" or "//") are skipped. Kept in Data/SKSE/Plugins/SNSextras_ConsoleScripts.json.
namespace ConsoleScripts
{
    void Load();                                   // kDataLoaded
    json All();                                    // [{ id, name, lines: [...] }], in the order shown; any thread
    // Creates (no or unknown id) or replaces a script; returns its id ("" if the change was refused). Game thread.
    std::string Save(const json& a_script);
    void Delete(const std::string& a_id);          // game thread
    void Move(const std::string& a_id, int a_by);  // -1 earlier, +1 later; game thread
    // Runs a script's rows; returns { name, ran, skipped }. Game thread.
    json Run(const std::string& a_id);
    json LastRun();                                // the last Run's result, with a serial; any thread
}
