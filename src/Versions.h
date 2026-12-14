#pragma once

#include "PCH.h"

// Versions of the mods SNSextras works with, for the SNSextras page. Each lookup gives "" when it finds nothing.
namespace Versions
{
    // A loaded DLL: its file version, else the version in its SKSE plugin declaration. "2.10.3" (a .0 build dropped).
    std::string Dll(const wchar_t* a_name);
    // A SkyrimNet plugin folder's manifest.json "version" (Data/SKSE/Plugins/SkyrimNet/external/<id>/).
    std::string Layer(std::string_view a_id);
    // Whether that plugin folder exists (an old SNSextras install left behind, for example).
    bool LayerExists(std::string_view a_id);
    // A Papyrus function returning a string, on the quest script it is bound to (looked for among the quests of the
    // given plugin files). Asynchronous; a_done gets "" if nothing answers. Game thread.
    void QuestScriptString(std::vector<std::string> a_files, const char* a_script, const char* a_function,
        std::function<void(std::string)> a_done);
}
