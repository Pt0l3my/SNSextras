#include "Config.h"
#include "ConsoleScripts.h"
#include "Fertility.h"
#include "Hair.h"
#include "Integration.h"
#include "Names.h"
#include "Menu.h"
#include "Page.h"

SKSEPluginInfo(
    .Version = { PLUGIN_VERSION_MAJOR, PLUGIN_VERSION_MINOR, PLUGIN_VERSION_PATCH, 0 },
    .Name = "SNSextras",
    .Author = PLUGIN_AUTHOR,
    .SupportEmail = "",
    .StructCompatibility = SKSE::StructCompatibility::Independent,
    .RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary,
    .MinimumSKSEVersion = { 2, 0, 0, 0 }
)

namespace
{
    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        switch (a_msg->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            Config::Load();
            ConsoleScripts::Load();
            Names::OnDataLoaded();
            Hair::OnDataLoaded();
            Integration::OnDataLoaded();
            Page::Init();
            Menu::Register();
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            Fertility::SetWorldReady(false);
            Names::OnPreLoadGame();
            Hair::OnPreLoadGame();
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            Fertility::SetWorldReady(true);
            Integration::OnGameLoaded();
            Names::OnGameLoaded();
            Hair::OnGameLoaded();
            break;
        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);   // logs to My Games\Skyrim Special Edition\SKSE\SNSextras.log
    logger::info("SNSextras {} loading", PLUGIN_VERSION);
    if (auto* messaging = SKSE::GetMessagingInterface()) {
        messaging->RegisterListener(OnMessage);
    }
    return true;
}
