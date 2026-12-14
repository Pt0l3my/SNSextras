#include "Names.h"

#include "Integration.h"
#include "NNDInterop.h"
#include "Page.h"
#include "Versions.h"

#include <deque>
#include <filesystem>
#include <thread>
#include <unordered_set>

// SNX:NND-BLANK-CACHE: NND (Distributor.cpp) caches an empty name for an NPC it cannot name and only retries when its
// name lists change; its TESFormDeleteEvent handler does nothing but drop that NPC's cached entry; and its API's
// GetName returns nothing for such an NPC (and the name for any NPC it has named, obscured or not).
// SNX:NND-NAME-LISTS: name lists are Data/SKSE/Plugins/NPCsNamesDistributor/<Keyword>.json, used for NPCs that carry
// the keyword of the same name (Tamrielic Names hands them out through SPID).

namespace
{
    using DeleteSink = RE::BSTEventSink<RE::TESFormDeleteEvent>;

    std::mutex g_lock;
    Names::Status g_status;
    std::vector<std::string> g_lists;              // keyword editor IDs, from the name list files
    DeleteSink* g_sink = nullptr;                  // NND's form-delete handler; game thread
    NNDInterop::Interface1* g_nnd = nullptr;       // NND's API; game thread
    bool g_loading = false;                        // game thread
    std::unordered_set<RE::FormID> g_tried;        // NPCs already repaired or tried since the last load; game thread

    void RunOnGameThread(std::function<void()> a_fn)
    {
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(std::move(a_fn));
        }
    }

    std::vector<std::string> ReadNameLists()
    {
        std::vector<std::string> lists;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator("Data/SKSE/Plugins/NPCsNamesDistributor", ec)) {
            const auto& path = entry.path();
            auto ext = path.extension().string();
            std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext == ".json") {
                lists.push_back(path.stem().string());
            }
        }
        return lists;
    }

    // NND registers one handler for TESFormDeleteEvent: the sink whose vtable lies inside NND's DLL.
    DeleteSink* FindNndSink()
    {
        const auto module = GetModuleHandleW(L"NPCsNamesDistributor.dll");
        auto* holder = RE::ScriptEventSourceHolder::GetSingleton();
        if (!module || !holder) {
            return nullptr;
        }
        const auto base = reinterpret_cast<std::uintptr_t>(module);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        const auto end = base + nt->OptionalHeader.SizeOfImage;
        auto* source = holder->GetEventSource<RE::TESFormDeleteEvent>();
        if (!source) {
            return nullptr;
        }
        RE::BSSpinLockGuard guard(source->lock);
        for (auto* sink : source->sinks) {
            if (!sink) {
                continue;
            }
            const auto vtable = *reinterpret_cast<const std::uintptr_t*>(sink);
            if (vtable >= base && vtable < end) {
                return sink;
            }
        }
        return nullptr;
    }

    // What the game itself would call this NPC: a script- or quest-given name, else its base record's.
    std::string GameName(RE::Actor* a_actor)
    {
        if (auto* text = a_actor->extraList.GetByType<RE::ExtraTextDisplayData>()) {
            if (const char* n = text->GetDisplayName(a_actor->GetActorBase(), 0.0f); n && *n) {
                return n;
            }
        }
        const auto* base = a_actor->GetActorBase();
        return base && base->GetName() ? base->GetName() : "";
    }

    // What NND itself has for this NPC: its name as NND would show it anywhere else ("Other"), or "" when it has none.
    // Asked through NND's API, so a name NND has is never mistaken for a missing one.
    std::string NndName(RE::Actor* a_actor)
    {
        if (!g_nnd) {
            return {};
        }
        const auto view = g_nnd->GetName(a_actor, NNDInterop::Context::kOther);
        return std::string(view);
    }

    bool HasNameList(RE::Actor* a_actor)
    {
        for (const auto& kw : g_lists) {
            if (a_actor->HasKeywordString(kw)) {
                return true;
            }
        }
        return false;
    }

    void Record(const std::string& a_line, bool a_atLoad)
    {
        std::scoped_lock lock(g_lock);
        ++g_status.repairedSession;
        if (a_atLoad) {
            ++g_status.repairedLastLoad;
        }
        g_status.recent.insert(g_status.recent.begin(), a_line);
        if (g_status.recent.size() > 12) {
            g_status.recent.resize(12);
        }
    }

    // Game thread. True when this NPC was repaired.
    bool Check(RE::Actor* a_actor, bool a_atLoad)
    {
        if (!a_actor || a_actor->IsPlayerRef() || !g_sink || !g_nnd || g_lists.empty()) {
            return false;
        }
        const auto* base = a_actor->GetActorBase();
        if (!base || base->IsUnique() || a_actor->HasKeywordString("NNDUnique") || !HasNameList(a_actor)) {
            return false;   // NND leaves unique NPCs and NPCs without a name list alone, by design
        }
        if (!g_tried.insert(a_actor->GetFormID()).second) {
            return false;
        }
        if (!NndName(a_actor).empty()) {
            return false;   // NND has a name for this NPC: never touched
        }
        const auto gameName = GameName(a_actor);
        RE::TESFormDeleteEvent forget{};
        forget.formID = a_actor->GetFormID();
        g_sink->ProcessEvent(&forget, RE::ScriptEventSourceHolder::GetSingleton()->GetEventSource<RE::TESFormDeleteEvent>());
        const auto now = NndName(a_actor);
        if (now.empty()) {
            logger::info("names: NND still has no name for [{:08X}] '{}'", a_actor->GetFormID(), gameName);
            return false;
        }
        logger::info("names: [{:08X}] '{}' -> '{}'", a_actor->GetFormID(), gameName, now);
        Record(gameName + " -> " + now, a_atLoad);
        if (!a_atLoad) {
            Page::Refresh();
        }
        return true;
    }

    bool ModuleOn() { return Integration::CurrentSettings().namesModule; }

    void SweepAroundPlayer()
    {
        g_loading = false;
        g_tried.clear();
        {
            std::scoped_lock lock(g_lock);
            g_status.repairedLastLoad = 0;
        }
        if (!g_sink && GetModuleHandleW(L"NPCsNamesDistributor.dll")) {
            g_sink = FindNndSink();   // registered before kDataLoaded; looked for again in case it came later
            if (g_sink && g_nnd) {
                {
                    std::scoped_lock lock(g_lock);
                    g_status.handler = true;
                }
                Integration::DetectionChanged();
            }
        }
        if (!ModuleOn() || !g_sink || !g_nnd) {
            return;
        }
        int checked = 0, repaired = 0;
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles, &lists->middleLowActorHandles, &lists->lowActorHandles }) {
                for (auto& handle : *handles) {
                    if (auto actor = handle.get(); actor) {
                        ++checked;
                        repaired += Check(actor.get(), true) ? 1 : 0;
                    }
                }
            }
        }
        logger::info("names: after the load, {} NPC(s) checked, {} repaired", checked, repaired);
        Integration::DetectionChanged();
        if (repaired > 0 && Integration::CurrentSettings().namesNotice) {
            const auto text = std::format("SNSextras: named {} NPC{} that NPCs Names Distributor had left without a name.", repaired, repaired == 1 ? "" : "s");
            RE::SendHUDMessage::ShowHUDMessage(text.c_str());
        }
    }

    // An NPC whose 3D has loaded: SPID has given it its keywords by then.
    class LoadedSink final : public RE::BSTEventSink<RE::TESObjectLoadedEvent>
    {
    public:
        static LoadedSink* Get()
        {
            static LoadedSink sink;
            return &sink;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
        {
            if (a_event && a_event->loaded) {
                const auto id = a_event->formID;
                RunOnGameThread([id]() {
                    if (g_loading || !ModuleOn()) {
                        return;
                    }
                    if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                        Check(actor, false);
                    }
                });
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };
}

namespace Names
{
    void OnDataLoaded()
    {
        const bool nnd = GetModuleHandleW(L"NPCsNamesDistributor.dll") != nullptr;
        if (nnd) {
            g_lists = ReadNameLists();
            g_sink = FindNndSink();
            g_nnd = NNDInterop::Request();
        }
        {
            std::scoped_lock lock(g_lock);
            g_status.nnd = nnd;
            g_status.version = nnd ? Versions::Dll(L"NPCsNamesDistributor.dll") : "";
            g_status.lists = static_cast<int>(g_lists.size());
            g_status.handler = g_sink != nullptr && g_nnd != nullptr;
        }
        logger::info("names: NND {} {}, {} name list(s), delete handler {}, API {}", nnd ? "found" : "not found", g_status.version,
            g_lists.size(), g_sink ? "found" : "not found", g_nnd ? "found" : "not found");
        if (nnd && !g_lists.empty()) {
            if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
                holder->AddEventSink<RE::TESObjectLoadedEvent>(LoadedSink::Get());
            }
        }
    }

    void OnPreLoadGame() { g_loading = true; }

    void OnGameLoaded()
    {
        g_loading = true;
        if (!GetStatus().nnd) {
            return;
        }
        // NND keeps answering "not yet" while it finishes loading its names; check once everything has settled.
        std::thread([]() {
            std::this_thread::sleep_for(3s);
            RunOnGameThread([]() { SweepAroundPlayer(); });
        }).detach();
    }

    Status GetStatus()
    {
        std::scoped_lock lock(g_lock);
        return g_status;
    }

    bool Available()
    {
        const auto s = GetStatus();
        return s.nnd && s.lists > 0 && s.handler;
    }
}
