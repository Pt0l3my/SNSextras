#pragma once

#include "PCH.h"

// SNSextras' own settings, in Data/SKSE/Plugins/SNSextras.json (MO2 puts the file in Overwrite). The SNSextras page
// edits them. SkyrimNet's Settings > Plugins > SNSextras page only holds what opens that page (a switch and a hotkey).
namespace Config
{
    // The defaults, also the shape: every key the page and the plugin know.
    json Defaults();

    void Load();                    // kDataLoaded
    json Raw();                     // the current settings (defaults where the file has nothing); any thread
    // Merges a change from the page (same shape, any subset), clamps it, writes the file. Returns the new settings.
    json Apply(const json& a_change);
    std::uint64_t Generation();     // bumps on every change; any thread

    // SNX:SN-PLUGIN-SETTINGS: settings/SNSextras.yaml in the plugin folder, read with PublicGetPluginConfigValue.
    inline constexpr auto kSnConfig = "SNSextras";
    bool SnConfigReady();           // SkyrimNet has loaded this plugin's settings (it does so after start-up)
    int SnHotkey();                 // Windows virtual-key code of the page hotkey (as SkyrimNet stores it), 0 = none
    std::string SnOpenSwitch();     // the "Open the SNSextras page" switch's raw value; any change opens the page
}
