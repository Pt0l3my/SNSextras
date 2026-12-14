#pragma once

#include "PCH.h"

// The SNSextras page: one interactive view, drawn by Magelight UI when it is installed, else by PrismaUI (the same
// two hosts SkyrimNet itself uses). Opened by the hotkey or the switch on SkyrimNet's Settings > Plugins > SNSextras
// page; closed by Escape or its close button.
//
//   page -> window.snsx("<command>\x1f<payload>")   ready | save | close | log |
//                                                    scriptSave | scriptDelete | scriptMove | scriptRun (Console Script Editor)
//   plugin -> window.snsxState(json)                  everything the page shows (see Integration::PageState)
//             window.snsxPing()                       asks a page that has just loaded to say "ready"

class Host
{
public:
    virtual ~Host() = default;
    virtual const char* Name() const = 0;
    virtual std::string Version() const = 0;
    virtual bool Create() = 0;
    virtual void Call(const char* a_fn, const std::string& a_arg) = 0;   // window.<fn>(arg); game thread
    virtual void Open(bool a_pauseGame) = 0;                           // show and take input; game thread
    virtual void Close() = 0;                                          // give input back and hide; game thread
    virtual bool OtherUIActive() = 0;                                  // another page (SkyrimNet's dashboard, its chat) holds input
};

namespace Hosts
{
    Host* CreateMagelight();   // nullptr when Magelight UI is absent or too old
    Host* CreatePrisma();      // nullptr when PrismaUI is absent
    inline constexpr auto kPageRelative = "SNSextras/index.html";   // PrismaUI resolves it under Data/PrismaUI/views
    std::string PagePathAbsolute();                                  // UTF-8, for Magelight
}

namespace Page
{
    inline constexpr auto kChannel = "snsx";

    void Init();                    // kDataLoaded: pick the host, create the view, hotkey and SkyrimNet switch watch
    std::string HostName();         // "Magelight UI 1.11.0", "PrismaUI 1.2.0" or "" (none)
    bool IsOpen();
    void Open();                    // game thread
    void Close();                   // game thread
    void Refresh();                 // send the state again if the page is open; any thread

    // From the hosts, on the game thread.
    void OnOpened();
    void OnClosed();
    void OnRaw(const std::string& a_raw);
}
