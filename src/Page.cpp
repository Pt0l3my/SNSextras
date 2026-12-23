#include "Page.h"

#include "Config.h"
#include "ConsoleScripts.h"
#include "Hair.h"
#include "HairView.h"
#include "Integration.h"
#include "Menu.h"

#include <thread>
#include <unordered_set>

#include <windows.h>   // MapVirtualKeyW, GetKeyState (after CommonLib, as the SkyrimNet API header does)

namespace
{
    Host* g_host = nullptr;
    std::string g_hostName;
    bool g_open = false;          // game thread
    bool g_opening = false;       // game thread: asked the host, waiting for its answer
    bool g_pending = false;       // game thread: the SkyrimNet switch asked while another page held input
    std::atomic_bool g_ready{ false };   // the page has loaded and said so
    std::atomic_int g_hotkey{ 0 };
    std::chrono::steady_clock::time_point g_closedAt{};   // game thread: the hotkey that closed the page must not reopen it

    void RunOnGameThread(std::function<void()> a_fn)
    {
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(std::move(a_fn));
        }
    }

    void Push()
    {
        if (g_host && g_ready.load()) {
            auto state = Integration::PageState();
            state["open"] = g_open;
            g_host->Call("snsxState", state.dump(-1, ' ', false, json::error_handler_t::replace));
        }
    }

    // SNX:SNCHATBOX-HIDE: other SKSE plugins (SNChatbox) hear when this page opens and closes, to step out of its way:
    // an SKSE message from "SNSextras", type 'SXPG', with one bool (true = open).
    constexpr std::uint32_t kPageMessage = 0x53585047;   // 'SXPG'

    void Announce(bool a_open)
    {
        static bool open;
        open = a_open;
        if (auto* messaging = SKSE::GetMessagingInterface()) {
            messaging->Dispatch(kPageMessage, &open, sizeof(open), nullptr);
        }
    }

    // Game thread. What keeps the hotkey from opening the page, or "": any menu the player is in (one that pauses the
    // game, shows the cursor, is modal or takes menu controls: the inventory, SkyUI's, a mod's own, a message box, the
    // dialogue menu, the console), a SKSE Menu Framework window, or another mod's page that has input. Menus that are
    // part of play (the HUD, QuickLoot, TrueHUD and other HUD menus) do not count.
    std::string HotkeyBlocker()
    {
        if (auto* ui = RE::UI::GetSingleton()) {
            static const std::unordered_set<std::string_view> kPlay = { "HUD Menu", "Fader Menu", "Cursor Menu",
                "Kinect Menu", "LoadWaitSpinner", "Mist Menu" };
            for (const auto& menu : ui->menuStack) {
                if (!menu || menu->AlwaysOpen() ||
                    !(menu->PausesGame() || menu->UsesCursor() || menu->Modal() || menu->UsesMenuContext())) {
                    continue;
                }
                std::string name = "a menu";
                for (const auto& [menuName, entry] : ui->menuMap) {
                    if (entry.menu.get() == menu.get()) {
                        name = menuName.c_str();
                        break;
                    }
                }
                if (!kPlay.contains(name)) {
                    return name;
                }
            }
        }
        if (Menu::WindowOpen()) {
            return "a SKSE Menu Framework window";
        }
        if (g_host && g_host->OtherUIActive()) {
            return "another mod's page";
        }
        return {};
    }

    // SNX:SN-PLUGIN-SETTINGS: SkyrimNet's hotkey fields hold Windows virtual-key codes (its dashboard records them, and
    // its own hotkeys test them with GetAsyncKeyState). The game's input events carry DirectInput scan codes for keys
    // and button numbers for the mouse, so the key is matched through the keyboard layout, as Windows would.
    bool HotkeyMatches(int a_vk, RE::INPUT_DEVICE a_device, std::uint32_t a_id)
    {
        if (a_device == RE::INPUT_DEVICE::kMouse) {
            switch (a_vk) {
            case 0x01: return a_id == 0;   // left
            case 0x02: return a_id == 1;   // right
            case 0x04: return a_id == 2;   // middle
            case 0x05: return a_id == 3;   // X1
            case 0x06: return a_id == 4;   // X2
            default: return false;
            }
        }
        if (a_device != RE::INPUT_DEVICE::kKeyboard) {
            return false;
        }
        switch (a_vk) {
        case 0x10: return a_id == 0x2A || a_id == 0x36;   // Shift, either
        case 0x11: return a_id == 0x1D || a_id == 0x9D;   // Ctrl, either
        case 0x12: return a_id == 0x38 || a_id == 0xB8;   // Alt, either
        case 0x13: return a_id == 0xC5;                   // Pause
        case 0x90: return a_id == 0x45;                   // Num Lock
        default: break;
        }
        // 4 = MAPVK_VK_TO_VSC_EX: extended keys come back with an E0 prefix, which DirectInput writes as 0x80 + code.
        const auto sc = ::MapVirtualKeyW(static_cast<UINT>(a_vk), 4);
        if (sc) {
            const std::uint32_t dik = (sc & 0xFF00u) == 0xE000u ? (0x80u | (sc & 0x7Fu)) : (sc & 0xFFu);
            if (dik == a_id) {
                return true;
            }
        }
        // With Num Lock off, Windows reports the number pad's keys as the navigation keys (Num 0 is Insert), and
        // SkyrimNet's dashboard records them so; DirectInput still reports the number pad's own codes.
        if ((::GetKeyState(0x90) & 1) == 0) {
            static constexpr std::pair<int, std::uint32_t> kPad[]{ { 0x2D, 0x52 }, { 0x2E, 0x53 }, { 0x23, 0x4F }, { 0x28, 0x50 },
                { 0x22, 0x51 }, { 0x25, 0x4B }, { 0x0C, 0x4C }, { 0x27, 0x4D }, { 0x24, 0x47 }, { 0x26, 0x48 }, { 0x21, 0x49 } };
            for (const auto& [vk, dik] : kPad) {
                if (vk == a_vk && dik == a_id) {
                    return true;
                }
            }
        }
        return false;
    }

    // A key-down edge of the page hotkey (set on SkyrimNet's Settings > Plugins > SNSextras page) opens the page.
    class KeySink final : public RE::BSTEventSink<RE::InputEvent*>
    {
    public:
        static KeySink* Get()
        {
            static KeySink sink;
            return &sink;
        }

        RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
        {
            const auto key = g_hotkey.load();
            if (!a_events || key <= 0) {
                return RE::BSEventNotifyControl::kContinue;
            }
            for (auto* e = *a_events; e; e = e->next) {
                if (e->GetEventType() != RE::INPUT_EVENT_TYPE::kButton) {
                    continue;
                }
                const auto* b = e->AsButtonEvent();
                if (b && b->IsDown() && HotkeyMatches(key, b->GetDevice(), b->GetIDCode())) {
                    // Only opens; the page itself closes on the same key (unless it is typed into a text field).
                    // Never while another page (SkyrimNet's chat) is typing.
                    RunOnGameThread([]() {
                        const bool justClosed = std::chrono::steady_clock::now() - g_closedAt < 600ms;
                        if (justClosed || g_open || g_opening || !g_host) {
                            return;
                        }
                        if (const auto blocker = HotkeyBlocker(); !blocker.empty()) {
                            logger::debug("page: hotkey ignored, {} is open", blocker);
                            return;
                        }
                        Page::Open();
                    });
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void SetHotkey(int a_vk)
    {
        if (g_hotkey.exchange(a_vk) != a_vk) {
            logger::info("page: hotkey {}", a_vk > 0 ? std::format("is Windows key code {}", a_vk) : std::string("not set"));
        }
    }

    // SkyrimNet's Settings page cannot hold a button, so a switch stands in for one: any change of its value opens
    // the page, as soon as SkyrimNet's dashboard (or anything else holding input) lets go. The hotkey is re-read here
    // too, so a new one works without a restart.
    void WatchSkyrimNetSettings()
    {
        std::thread([]() {
            // SkyrimNet loads plugin settings some time after start-up: the switch's saved value is only the baseline
            // once they are there, so loading them never reads as a flip.
            std::optional<std::string> last;
            while (true) {
                std::this_thread::sleep_for(500ms);
                if (!last) {
                    if (Config::SnConfigReady()) {
                        last = Config::SnOpenSwitch();
                        SetHotkey(Config::SnHotkey());
                    }
                    continue;
                }
                SetHotkey(Config::SnHotkey());
                const auto now = Config::SnOpenSwitch();
                if (now != *last) {
                    last = now;
                    logger::info("page: opened from SkyrimNet's Settings page");
                    RunOnGameThread([]() { g_pending = true; });
                }
                RunOnGameThread([]() {
                    if (g_pending && g_host && !g_open && !g_opening && HotkeyBlocker().empty()) {
                        g_pending = false;
                        Page::Open();
                    }
                });
            }
        }).detach();
    }
}

namespace Page
{
    void Init()
    {
        g_hotkey = Config::SnHotkey();
        g_host = Hosts::CreateMagelight();
        if (!g_host) {
            g_host = Hosts::CreatePrisma();
        }
        if (g_host && !g_host->Create()) {
            logger::error("page: {} could not create the page; trying the other host", g_host->Name());
            const bool wasMagelight = std::string_view(g_host->Name()) == "Magelight UI";
            delete g_host;
            g_host = wasMagelight ? Hosts::CreatePrisma() : nullptr;
            if (g_host && !g_host->Create()) {
                delete g_host;
                g_host = nullptr;
            }
        }
        if (g_host) {
            const auto v = g_host->Version();
            g_hostName = v.empty() ? std::string(g_host->Name()) : std::string(g_host->Name()) + " " + v;
            logger::info("page: drawn by {}", g_hostName);
        } else {
            logger::warn("page: neither Magelight UI nor PrismaUI is available, so the SNSextras page cannot be shown");
        }
        if (auto* mgr = RE::BSInputDeviceManager::GetSingleton()) {
            mgr->AddEventSink(KeySink::Get());
        }
        WatchSkyrimNetSettings();
    }

    std::string HostName() { return g_hostName; }

    bool IsOpen() { return g_open; }

    void Open()
    {
        if (g_open || g_opening) {
            return;
        }
        if (!g_host) {
            RE::SendHUDMessage::ShowHUDMessage("SNSextras: the page needs Magelight UI or PrismaUI, and neither is installed.");
            return;
        }
        g_opening = true;
        Hair::CaptureTarget();   // the NPC under the crosshair, before the page takes the screen
        Push();
        g_host->Open(Config::Raw()["general"].value("pauseGame", true));
    }

    void Close()
    {
        if (g_host && (g_open || g_opening)) {
            g_host->Close();
        }
    }

    void Refresh()
    {
        RunOnGameThread([]() { Push(); });
    }

    void OnOpened()
    {
        g_opening = false;
        g_open = true;
        Announce(true);
        if (g_host) {
            g_host->Call("snsxOpened", "");
        }
        Push();
    }

    void OnClosed()
    {
        const bool wasOpen = g_open || g_opening;
        g_opening = false;
        g_open = false;
        g_closedAt = std::chrono::steady_clock::now();
        if (wasOpen) {
            Announce(false);
        }
        Hair::EndSession();   // an unsaved hair preview goes back to what is saved
        HairView::End();      // the game's camera back, the hair light gone
        if (g_host) {
            g_host->Call("snsxClosed", "");
        }
    }

    void OnRaw(const std::string& a_raw)
    {
        const auto sep = a_raw.find('\x1f');
        const auto command = a_raw.substr(0, sep);
        const auto payload = sep == std::string::npos ? std::string{} : a_raw.substr(sep + 1);
        if (command == "ready") {
            g_ready = true;
            Push();
        } else if (command == "save") {
            const auto change = json::parse(payload, nullptr, false);
            if (change.is_object()) {
                Integration::ApplySettings(change);
            }
            Push();
        } else if (command == "scriptSave" || command == "scriptDelete" || command == "scriptRun" || command == "scriptMove") {
            const auto j = json::parse(payload, nullptr, false);
            if (j.is_object()) {
                const auto id = j.value("id", "");
                if (command == "scriptSave") {
                    const auto saved = ConsoleScripts::Save(j);
                    if (g_host && !saved.empty()) {
                        g_host->Call("snsxScriptSaved", json{ { "id", saved }, { "draft", j.value("draft", "") } }.dump());
                    }
                } else if (command == "scriptDelete") {
                    ConsoleScripts::Delete(id);
                } else if (command == "scriptMove") {
                    ConsoleScripts::Move(id, j.value("by", 0));
                } else {
                    ConsoleScripts::Run(id);
                }
            }
            Push();
        } else if (command.starts_with("hair")) {
            // hairPreview is sent while dragging (throttled by the page); it changes no state the page shows, so it
            // gets no reply.
            if (command == "hairPreview") {
                Hair::Preview(json::parse(payload, nullptr, false));
                return;
            }
            if (command == "hairView") {
                HairView::Apply(Hair::Target(), json::parse(payload, nullptr, false));
                return;
            }
            logger::info("page: {}{}", command, payload.empty() ? std::string{} : " " + payload.substr(0, 300));
            if (command == "hairBegin") {
                Hair::Preview(json::parse(payload, nullptr, false));   // prepares the NPC's own copy of its hair
            } else if (command == "hairConsole") {
                Hair::UseConsoleSelection();
            } else if (command == "hairSave") {
                Hair::Save();
            } else if (command == "hairRevert") {
                Hair::Revert();
            } else if (command == "hairReset") {
                Hair::Reset();
            } else if (command == "hairHide") {
                Hair::HideMesh(json::parse(payload, nullptr, false));
            } else if (command == "hairEnd") {
                Hair::EndSession();
                HairView::End();
            } else if (command == "hairForget") {
                const auto j = json::parse(payload, nullptr, false);
                if (j.is_object()) {
                    Hair::Forget(j.value("key", ""));
                }
            }
            Push();
        } else if (command == "close") {
            Close();
        } else if (command == "log") {
            logger::warn("page: {}", payload.substr(0, 600));
        }
    }
}
