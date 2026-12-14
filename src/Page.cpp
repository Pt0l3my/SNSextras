#include "Page.h"

#include "Config.h"
#include "ConsoleScripts.h"
#include "Hair.h"
#include "Integration.h"

#include <thread>

namespace
{
    Host* g_host = nullptr;
    std::string g_hostName;
    bool g_open = false;          // game thread
    bool g_opening = false;       // game thread: asked the host, waiting for its answer
    bool g_pending = false;       // game thread: the SkyrimNet switch asked while another page held input
    std::atomic_bool g_ready{ false };   // the page has loaded and said so
    std::atomic_int g_hotkey{ 0 };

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

    bool ConsoleOpen()
    {
        auto* ui = RE::UI::GetSingleton();
        return ui && ui->IsMenuOpen(RE::Console::MENU_NAME);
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
                if (b && b->GetDevice() == RE::INPUT_DEVICE::kKeyboard && b->IsDown() && static_cast<int>(b->GetIDCode()) == key) {
                    // Only opens: while the page is open, the key may be typed into one of its text fields
                    // (Escape or the close button close it). Never while another page (SkyrimNet's chat) is typing.
                    RunOnGameThread([]() {
                        if (!g_open && !g_opening && !ConsoleOpen() && g_host && !g_host->OtherUIActive()) {
                            Page::Open();
                        }
                    });
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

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
                        g_hotkey = Config::SnHotkey();
                    }
                    continue;
                }
                g_hotkey = Config::SnHotkey();
                const auto now = Config::SnOpenSwitch();
                if (now != *last) {
                    last = now;
                    logger::info("page: opened from SkyrimNet's Settings page");
                    RunOnGameThread([]() { g_pending = true; });
                }
                RunOnGameThread([]() {
                    if (g_pending && g_host && !g_open && !g_opening && !g_host->OtherUIActive() && !ConsoleOpen()) {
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
        if (g_host) {
            g_host->Call("snsxOpened", "");
        }
        Push();
    }

    void OnClosed()
    {
        g_opening = false;
        g_open = false;
        Hair::EndSession();   // an unsaved hair preview goes back to what is saved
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
            } else if (command == "hairEnd") {
                Hair::EndSession();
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
