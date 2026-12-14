#pragma once

#include "PCH.h"

// SNX:NND-API: the part of NPCs Names Distributor's plugin interface SNSextras calls, declared here for interop: the
// exported RequestPluginAPI(version) returns an object with this virtual-function layout (interface version 1).
// Only GetName is called. The declarations must keep NND's order and overloads so the vtable matches.
namespace NNDInterop
{
    enum class Version : std::uint8_t
    {
        k1 = 0
    };

    enum class Context : std::uint8_t
    {
        kCrosshair = 1,
        kCrosshairMinion,
        kSubtitles,
        kDialogue,
        kInventory,
        kBarter,
        kEnemyHUD,
        kOther,
        kDialogueHistory
    };

    class Interface1
    {
    public:
        virtual std::string_view GetName(RE::ActorHandle a_actor, Context a_context) noexcept = 0;
        virtual std::string_view GetName(RE::Actor* a_actor, Context a_context) noexcept = 0;
        virtual void RevealName(RE::ActorHandle a_actor) noexcept = 0;
        virtual void RevealName(RE::Actor* a_actor) noexcept = 0;
    };

    inline Interface1* Request()
    {
        using RequestFn = void* (*)(Version);
        const auto module = GetModuleHandleW(L"NPCsNamesDistributor.dll");
        const auto request = module ? reinterpret_cast<RequestFn>(GetProcAddress(module, "RequestPluginAPI")) : nullptr;
        return request ? static_cast<Interface1*>(request(Version::k1)) : nullptr;
    }
}
