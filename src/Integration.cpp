#include "Integration.h"

// SNX:SN-PUBLICAPI-HEADER SNX:SN-DECORATOR-API: vendored dev-kit headers; the Public* calls this file makes.
#include "PublicAPI.h"

#include "Fertility.h"

#include <thread>

// What this plugin does, in short:
//  * Registers snod_state(uuid): this mod's settings (SkyrimNet's Settings > Plugins > SNOStimDeD page) and what it
//    detected. The prompts in this mod read it to switch their features on and off.
//  * Makes the prompts safe without OStimNet or DeD. A template that calls a decorator nobody registered fails to
//    render, even inside an {% if %} that is never taken. So when OStimNet.dll is not loaded, this plugin registers
//    stand-ins for the two OStimNet decorators the prompts call ("no scenes", "not in a scene"); when DeD's cum module
//    cannot register its decorators (DeD_Cum.esp or DeDService.dll missing), it registers stand-ins for those two
//    ("nobody marked"). When a mod is present, its own decorators are never touched.
//  * Reads DeD's MCM toggles (DeD keeps them in PapyrusUtil StorageUtil keys) on load and whenever the Journal menu
//    (where MCM lives) closes, and shows a one-line summary of what it found on the first load of a session.

namespace
{
    // SNX:SN-PLUGIN-SETTINGS: settings/SNOStimDeD.yaml, read with PublicGetPluginConfigValue.
    constexpr const char* kConfig = "SNOStimDeD";   // settings/SNOStimDeD.yaml in the plugin folder

    // ------------------------------------------------------------------------------------------------ detection

    struct Detection
    {
        int snApi = 0;
        bool ostim = false;             // OStim.esp
        bool ostimnetPlugin = false;    // TT_OStimNet.esp
        bool ostimnetDll = false;       // OStimNet.dll
        bool ostimnetDecorators = false;
        bool ostimnetStandIns = false;
        bool dedFramework = false;      // DeD_Framework.esp
        bool dedCum = false;            // DeD_Cum.esp
        bool dedFhu = false;            // DeD_FHU.esp
        bool dedSlaveTats = false;      // DeD_SlaveTats.esp
        bool dedService = false;        // DeDService.dll
        bool dedDecorators = false;
        bool dedStandIns = false;
        std::optional<bool> dedEnabled;        // DeD.fw.enabled    (master switch, default on)
        std::optional<bool> dedCumDetection;   // DeD.Cum.Detection (default on)
        std::optional<bool> dedFollowUp;       // DeD.Cum.FollowUp  (Follow-up Prompt, default off)
        bool fmr = false;               // Fertility Mode.esm
        bool severActions = false;      // SeverActions.esp
        bool maras = false;             // TT_MARAS.esp
        bool marasDll = false;          // MARAS.dll
    };

    std::mutex g_detLock;
    Detection g_det;
    std::atomic_bool g_ready{ false };
    std::atomic_bool g_noticeShown{ false };

    Detection Snapshot()
    {
        std::scoped_lock lock(g_detLock);
        return g_det;
    }

    bool PluginLoaded(std::string_view a_name)
    {
        auto* dh = RE::TESDataHandler::GetSingleton();
        return dh && (dh->LookupLoadedModByName(a_name) || dh->LookupLoadedLightModByName(a_name));
    }

    bool DllLoaded(const char* a_name) { return GetModuleHandleA(a_name) != nullptr; }

    bool HasDecorator(const char* a_name) { return PublicHasDecorator && PublicHasDecorator(a_name); }

    void UpdateDecoratorFlags()
    {
        const bool ostimnet = HasDecorator("ostimnet_active_scenes") && HasDecorator("ostimnet_actor_scene");
        const bool ded = HasDecorator("get_ded_cum") && HasDecorator("get_ded_cum_any");
        std::scoped_lock lock(g_detLock);
        g_det.ostimnetDecorators = ostimnet && !g_det.ostimnetStandIns;
        g_det.dedDecorators = ded && !g_det.dedStandIns;
    }

    // ------------------------------------------------------------------------------------------------ settings

    std::mutex g_setLock;
    Integration::Settings g_set;
    std::chrono::steady_clock::time_point g_setAt{};
    bool g_setRead = false;

    bool ParseBool(std::string a_value, bool a_default)
    {
        std::string v;
        for (const unsigned char c : a_value) {
            if (!std::isspace(c) && c != '"' && c != '\'') {
                v.push_back(static_cast<char>(std::tolower(c)));
            }
        }
        if (v == "true" || v == "1" || v == "yes" || v == "on") {
            return true;
        }
        if (v == "false" || v == "0" || v == "no" || v == "off") {
            return false;
        }
        return a_default;
    }

    bool ConfigBool(const char* a_path, bool a_default)
    {
        if (!PublicGetPluginConfigValue) {
            return a_default;
        }
        try {
            return ParseBool(PublicGetPluginConfigValue(kConfig, a_path, a_default ? "true" : "false"), a_default);
        } catch (...) {
            return a_default;
        }
    }

    int ConfigInt(const char* a_path, int a_default, int a_min, int a_max)
    {
        if (!PublicGetPluginConfigValue) {
            return a_default;
        }
        try {
            const auto text = PublicGetPluginConfigValue(kConfig, a_path, std::to_string(a_default).c_str());
            std::size_t used = 0;
            const double v = std::stod(text, &used);
            return used ? std::clamp(static_cast<int>(std::lround(v)), a_min, a_max) : a_default;
        } catch (...) {
            return a_default;
        }
    }

    // Lower-cased, with spaces, quotes and separators dropped: "When it shows" -> "whenitshows".
    std::string ConfigWord(const char* a_path, const char* a_default)
    {
        std::string raw = a_default;
        if (PublicGetPluginConfigValue) {
            try {
                raw = PublicGetPluginConfigValue(kConfig, a_path, a_default);
            } catch (...) {
            }
        }
        std::string v;
        for (const unsigned char c : raw) {
            if (std::isalnum(c)) {
                v.push_back(static_cast<char>(std::tolower(c)));
            }
        }
        return v;
    }
}

namespace Integration
{
    // Read at most once a second: snod_state and snod_pregnancy are called on SkyrimNet's render workers.
    Settings CurrentSettings()
    {
        std::scoped_lock lock(g_setLock);
        const auto now = std::chrono::steady_clock::now();
        if (!g_setRead || now - g_setAt > 1s) {
            Settings s;
            s.omnisightScenes = ConfigBool("omnisight.ostimScenes", true);
            s.omnisightDedMarks = ConfigBool("omnisight.dedMarks", true);
            s.cumSight = ConfigBool("dedCum.requireSight", true);
            s.cumBlockCommenterScene = ConfigBool("dedCum.blockCommenterInScene", true);
            s.cumBlockMarkedScene = ConfigBool("dedCum.blockMarkedInScene", true);
            const auto cue = ConfigWord("dedCum.ambientCue", "latest only");
            s.cumAmbientCue = cue.find("hidden") != std::string::npos ? "hidden" : cue.find("ded") != std::string::npos ? "ded" : "latest";
            s.loadNotice = ConfigBool("general.loadNotice", true);
            s.pregSignsAt = ConfigInt("pregnancy.signsAt", 6, 0, 100);
            s.pregSuspectAt = std::max(s.pregSignsAt, ConfigInt("pregnancy.suspectAt", 15, 0, 100));
            s.pregKnowsAt = std::max(s.pregSuspectAt, ConfigInt("pregnancy.knowsAt", 30, 0, 100));
            s.pregShowsAt = ConfigInt("pregnancy.showsAt", 45, 0, 100);
            const auto paternity = ConfigWord("pregnancy.paternity", "suspected");
            s.pregPaternity = (paternity.find("unnamed") != std::string::npos) ? "unnamed" :
                              (paternity.find("named") != std::string::npos && paternity.find("suspect") == std::string::npos) ? "named" :
                                                                                                                                 "suspected";
            s.pregPartnerLearns = (ConfigWord("pregnancy.partnerLearns", "when it shows").find("knows") != std::string::npos) ? "knows" : "shows";
            s.pregThoughts = ConfigBool("pregnancy.thoughts", true);
            s.pregCycleNotes = ConfigBool("pregnancy.cycleNotes", true);
            s.pregHoldMarasAnnouncement = ConfigBool("pregnancy.holdMarasAnnouncement", true);
            g_set = s;
            g_setAt = now;
            g_setRead = true;
        }
        return g_set;
    }
}

namespace
{
    using Integration::CurrentSettings;

    // ------------------------------------------------------------------------------------------------ decorators

    json Tri(const std::optional<bool>& a_value) { return a_value ? json(*a_value) : json(nullptr); }

    std::string StateJson()
    {
        const auto s = CurrentSettings();
        const auto d = Snapshot();
        json j = json::object();
        j["version"] = PLUGIN_VERSION;
        j["settings"] = {
            { "omnisightScenes", s.omnisightScenes },
            { "omnisightDedMarks", s.omnisightDedMarks },
            { "cumSight", s.cumSight },
            { "cumBlockCommenterScene", s.cumBlockCommenterScene },
            { "cumBlockMarkedScene", s.cumBlockMarkedScene },
            { "cumAmbientCue", s.cumAmbientCue },
            { "loadNotice", s.loadNotice },
            { "pregSignsAt", s.pregSignsAt },
            { "pregSuspectAt", s.pregSuspectAt },
            { "pregKnowsAt", s.pregKnowsAt },
            { "pregShowsAt", s.pregShowsAt },
            { "pregPaternity", s.pregPaternity },
            { "pregPartnerLearns", s.pregPartnerLearns },
            { "pregThoughts", s.pregThoughts },
            { "pregCycleNotes", s.pregCycleNotes },
            { "pregHoldMarasAnnouncement", s.pregHoldMarasAnnouncement },
        };
        j["ostimnet"] = {
            { "ostim", d.ostim },
            { "plugin", d.ostimnetPlugin },
            { "dll", d.ostimnetDll },
            { "decorators", d.ostimnetDecorators },
            { "standIns", d.ostimnetStandIns },
        };
        j["ded"] = {
            { "framework", d.dedFramework },
            { "cum", d.dedCum },
            { "fhu", d.dedFhu },
            { "slaveTats", d.dedSlaveTats },
            { "service", d.dedService },
            { "decorators", d.dedDecorators },
            { "standIns", d.dedStandIns },
            { "enabled", Tri(d.dedEnabled) },
            { "cumDetection", Tri(d.dedCumDetection) },
            { "followUp", Tri(d.dedFollowUp) },
        };
        j["pregnancy"] = {
            { "fmr", d.fmr },
            { "fmrReading", Fertility::Reading() },
            { "severActions", d.severActions },
            { "maras", d.maras && d.marasDll },
            { "marasAnnouncementHidden", Fertility::MarasAnnouncementHidden() },
        };
        return j.dump();
    }

    bool RegisterValue(const char* a_name, const char* a_description, std::function<std::string()> a_value)
    {
        if (PublicRegisterUuidDecorator) {
            return PublicRegisterUuidDecorator(a_name, a_description, [a_value](uint64_t) -> std::string { return a_value(); });
        }
        if (PublicRegisterDecorator) {
            return PublicRegisterDecorator(a_name, a_description, [a_value](RE::Actor*) -> std::string { return a_value(); });
        }
        return false;
    }

    // A stand-in returns a fixed answer meaning "nothing there" and is only registered while the name is free.
    bool RegisterStandIn(const char* a_name, const char* a_description, std::string a_value)
    {
        if (HasDecorator(a_name)) {
            logger::info("{} is already registered: no stand-in", a_name);
            return false;
        }
        const bool ok = RegisterValue(a_name, a_description, [a_value]() { return a_value; });
        logger::info("stand-in {} -> {} ({})", a_name, a_value, ok ? "registered" : "refused");
        return ok;
    }

    // SNX:OSTIMNET-SCENES: stand-ins answer with the shapes OStimNet's own decorators return.
    bool RegisterOStimNetStandIns()
    {
        const bool a = RegisterStandIn("ostimnet_active_scenes",
            "Stand-in from SNOStimDeD while OStimNet is not installed: no active scenes", R"({"scenes":[]})");
        const bool b = RegisterStandIn("ostimnet_actor_scene",
            "Stand-in from SNOStimDeD while OStimNet is not installed: never in a scene", R"({"scene":null})");
        // SNX:OSTIMNET-OCUM-BIO: our 0175 asks ocum_description whether OStimNet already lists the cum.
        const bool c = RegisterStandIn("ocum_description",
            "Stand-in from SNOStimDeD while OStimNet is not installed: no OCum description", "");
        return a || b || c;
    }

    // ------------------------------------------------------------------------------------------------ DeD's MCM toggles

    class IntResult final : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        explicit IntResult(std::function<void(std::optional<std::int32_t>)> a_fn) :
            fn_(std::move(a_fn))
        {}

        void operator()(RE::BSScript::Variable a_result) override
        {
            if (a_result.IsInt()) {
                fn_(a_result.GetSInt());
            } else {
                fn_(std::nullopt);
            }
        }

        bool CanSave() const override { return false; }
        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

    private:
        std::function<void(std::optional<std::int32_t>)> fn_;
    };

    // SNX:DED-SETTINGS: DeD keeps its MCM toggles in these global StorageUtil keys.
    // StorageUtil.GetIntValue(None, key, default), asynchronously on the Papyrus VM.
    void ReadStorageInt(const char* a_key, std::int32_t a_default, std::optional<bool> Detection::* a_field)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) {
            return;
        }
        const std::string key = a_key;
        auto* args = RE::MakeFunctionArguments(static_cast<RE::TESForm*>(nullptr), RE::BSFixedString(a_key), std::int32_t{ a_default });
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback(new IntResult([key, a_field](std::optional<std::int32_t> a_value) {
            std::scoped_lock lock(g_detLock);
            g_det.*a_field = a_value ? std::optional<bool>(*a_value != 0) : std::nullopt;
            logger::info("DeD toggle {} = {}", key, a_value ? std::to_string(*a_value) : "unknown"s);
        }));
        if (!vm->DispatchStaticCall(RE::BSFixedString("StorageUtil"), RE::BSFixedString("GetIntValue"), args, callback)) {
            logger::warn("could not read {} (PapyrusUtil missing?)", a_key);
        }
        delete args;
    }

    void ReadDedToggles()
    {
        if (!Snapshot().dedCum) {
            return;
        }
        ReadStorageInt("DeD.fw.enabled", 1, &Detection::dedEnabled);
        ReadStorageInt("DeD.Cum.Detection", 1, &Detection::dedCumDetection);
        ReadStorageInt("DeD.Cum.FollowUp", 0, &Detection::dedFollowUp);
    }

    // ------------------------------------------------------------------------------------------------ reporting

    const char* YesNo(bool a_value) { return a_value ? "yes" : "no"; }

    std::string TriText(const std::optional<bool>& a_value) { return a_value ? (*a_value ? "on" : "off") : "unknown"; }

    void LogDetection(const Detection& d)
    {
        logger::info("SkyrimNet API v{}", d.snApi);
        logger::info("OStim.esp {}, TT_OStimNet.esp {}, OStimNet.dll {}, OStimNet decorators {}, stand-ins {}",
            YesNo(d.ostim), YesNo(d.ostimnetPlugin), YesNo(d.ostimnetDll), YesNo(d.ostimnetDecorators), YesNo(d.ostimnetStandIns));
        logger::info("DeD_Framework.esp {}, DeD_Cum.esp {}, DeD_FHU.esp {}, DeD_SlaveTats.esp {}, DeDService.dll {}",
            YesNo(d.dedFramework), YesNo(d.dedCum), YesNo(d.dedFhu), YesNo(d.dedSlaveTats), YesNo(d.dedService));
        logger::info("DeD cum decorators {}, stand-ins {}; DeD master {}, cum detection {}, Follow-up Prompt {}",
            YesNo(d.dedDecorators), YesNo(d.dedStandIns), TriText(d.dedEnabled), TriText(d.dedCumDetection), TriText(d.dedFollowUp));
        logger::info("Fertility Mode.esm {} (data read {}), SeverActions.esp {}, TT_MARAS.esp {}, MARAS.dll {}, MARAS announcement hidden {}",
            YesNo(d.fmr), YesNo(Fertility::Reading()), YesNo(d.severActions), YesNo(d.maras), YesNo(d.marasDll),
            YesNo(Fertility::MarasAnnouncementHidden()));
    }

    // Second notice line, only when FMR is there: what the natural-pregnancy plugin replaces.
    std::string PregnancyNoticeText(const Detection& d)
    {
        std::string s = "SNSextras: Fertility Mode found, pregnancy awareness is natural";
        if (d.severActions && d.maras && d.marasDll) {
            s += " (replaces SeverActions' and MARAS' pregnancy text)";
        } else if (d.severActions) {
            s += " (replaces SeverActions' pregnancy text)";
        } else if (d.maras && d.marasDll) {
            s += " (replaces MARAS' pregnancy text)";
        }
        s += ".";
        return s;
    }

    std::string NoticeText(const Detection& d)
    {
        std::string s = "SNSextras: ";
        if (!d.ostimnetDll) {
            s += "OStimNet not found, scene parts off";
        } else if (!d.ostimnetDecorators) {
            s += "OStimNet loaded but its scene data is missing";
        } else {
            s += "OStimNet found";
        }
        s += ". ";
        if (!d.dedCum) {
            s += "DeD cum not found, DeD parts off";
        } else if (!d.dedService) {
            s += "DeD cum found but DeDService.dll is missing";
        } else {
            s += "DeD cum found";
            if (d.dedEnabled && !*d.dedEnabled) {
                s += " (DeD is switched off)";
            } else if (d.dedCumDetection && !*d.dedCumDetection) {
                s += " (cum detection off)";
            } else if (d.dedFollowUp && !*d.dedFollowUp) {
                s += " (Follow-up Prompt off)";
            }
        }
        s += ".";
        return s;
    }

    // SNX:DED-AMBIENT-CUE: DeD registers its sdb_cum_ambient cue with RegisterEvent and no schema, every minute while
    // anyone is marked, so it piles up in event history. Owning the type's schema decides how it is kept:
    // latest = not stored, shown in the scene context for 55 s (just under DeD's 60 s cadence), so only the newest cue
    // is ever in a prompt; hidden = not stored and not shown (the sight-gated bio facts carry it); ded = stored, as DeD.
    std::string g_ambientApplied;   // game thread

    void ApplyDedAmbientCue()
    {
        if (!Snapshot().dedCum || !PublicRegisterEventSchema) {
            return;
        }
        const auto mode = CurrentSettings().cumAmbientCue;
        if (mode == g_ambientApplied || (mode == "ded" && g_ambientApplied.empty())) {
            return;   // already in place, or DeD's own default was never replaced
        }
        const char* flags = mode == "hidden" ? R"json({"ephemeral":true,"shortLived":false})json" :
                            mode == "latest" ? R"json({"ephemeral":true,"shortLived":true,"ttlMs":55000})json" :
                                               R"json({"ephemeral":false,"shortLived":true})json";
        const bool ok = PublicRegisterEventSchema("sdb_cum_ambient", "DeD: ambient cum cue",
            "Nearby characters notice that someone is covered in cum (Delectatio et Dominium; kept as set in SNOStimDeD)",
            R"json([{"name":"data","type":0,"required":true,"description":"What nearby characters notice"}])json",
            R"json({"recent_events":"{{data}}","raw":"{{data}}","compact":"{{data}}","verbose":"{{data}}"})json", flags);
        logger::info("DeD ambient cue: {} ({})", mode, ok ? "applied" : "refused by SkyrimNet");
        if (ok) {
            g_ambientApplied = mode;
        }
    }

    // Papyrus answers the toggle reads and DeD registers its decorators a little after the load; report after that.
    void ReportSoon(bool a_notice)
    {
        std::thread([a_notice]() {
            std::this_thread::sleep_for(8s);
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([a_notice]() {
                    UpdateDecoratorFlags();
                    const auto d = Snapshot();
                    LogDetection(d);
                    if (a_notice && CurrentSettings().loadNotice && !g_noticeShown.exchange(true)) {
                        RE::SendHUDMessage::ShowHUDMessage(NoticeText(d).c_str());
                        if (d.fmr) {
                            RE::SendHUDMessage::ShowHUDMessage(PregnancyNoticeText(d).c_str());
                        }
                    }
                });
            }
        }).detach();
    }

    // The MCM lives in the Journal menu: re-read DeD's toggles whenever it closes.
    class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        static MenuSink* Get()
        {
            static MenuSink sink;
            return &sink;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (a_event && !a_event->opening && a_event->menuName == RE::JournalMenu::MENU_NAME) {
                ReadDedToggles();
                ReportSoon(false);
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };
}

namespace Integration
{
    void OnDataLoaded()
    {
        if (!FindFunctions() || !PublicGetVersion) {
            logger::error("SkyrimNet not found: nothing registered");
            return;
        }
        {
            std::scoped_lock lock(g_detLock);
            g_det.snApi = PublicGetVersion();
            g_det.ostim = PluginLoaded("OStim.esp");
            g_det.ostimnetPlugin = PluginLoaded("TT_OStimNet.esp");
            g_det.ostimnetDll = DllLoaded("OStimNet.dll");
            // SNX:DED-FILES SNX:SA-FILES SNX:MARAS-FILES: the plugin and DLL names detected here.
            g_det.dedFramework = PluginLoaded("DeD_Framework.esp");
            g_det.dedCum = PluginLoaded("DeD_Cum.esp");
            g_det.dedFhu = PluginLoaded("DeD_FHU.esp");
            g_det.dedSlaveTats = PluginLoaded("DeD_SlaveTats.esp");
            g_det.dedService = DllLoaded("DeDService.dll");
            g_det.fmr = PluginLoaded("Fertility Mode.esm");
            g_det.severActions = PluginLoaded("SeverActions.esp");
            g_det.maras = PluginLoaded("TT_MARAS.esp");
            g_det.marasDll = DllLoaded("MARAS.dll");
        }

        if (!RegisterValue("snod_state", "SkyrimNet OStim and DeD Integration: its settings and what it detected (OStimNet, DeD)",
                []() { return StateJson(); })) {
            logger::error("snod_state was not registered (SkyrimNet API v{}): this mod's prompts cannot render", Snapshot().snApi);
        }
        // Always registered (also without FMR, answering "not tracked"), so the natural-pregnancy prompts always render.
        bool pregOk = false;
        if (PublicRegisterUuidDecorator) {
            pregOk = PublicRegisterUuidDecorator("snod_pregnancy",
                "SNSextras: how far a woman's pregnancy has gone, staged into what she and others could naturally notice (Fertility Mode Reloaded)",
                [](uint64_t a_uuid) -> std::string { return Fertility::StateJson(a_uuid); });
        }
        if (!pregOk) {
            logger::error("snod_pregnancy was not registered (needs SkyrimNet API v17+): the natural-pregnancy prompts cannot render");
        }
        Fertility::OnDataLoaded();

        const auto d = Snapshot();
        // OStimNet registers its decorators from its own DLL; without the DLL nobody will.
        if (!d.ostimnetDll && RegisterOStimNetStandIns()) {
            std::scoped_lock lock(g_detLock);
            g_det.ostimnetStandIns = true;
        }
        // SNX:DED-CUM-DATA: get_ded_cum / get_ded_cum_any stand-ins, in the shapes DeD returns.
        // DeD registers its cum decorators from Papyrus on every load, but only with DeD_Cum.esp and DeDService.dll.
        if (!d.dedCum || !d.dedService) {
            const bool a = RegisterStandIn("get_ded_cum", "Stand-in from SNOStimDeD while DeD's cum module is not available: nobody marked",
                R"({"present":false})");
            const bool b = RegisterStandIn("get_ded_cum_any", "Stand-in from SNOStimDeD while DeD's cum module is not available: nobody marked",
                R"({"any":false})");
            if (a || b) {
                std::scoped_lock lock(g_detLock);
                g_det.dedStandIns = true;
            }
        }

        UpdateDecoratorFlags();
        LogDetection(Snapshot());
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuSink::Get());
        }
        g_ready = true;
    }

    void OnGameLoaded()
    {
        if (!g_ready) {
            return;
        }
        // OStimNet.dll is loaded but never registered its decorators (for example a SkyrimNet it does not support):
        // by the first load it never will, so cover the names the prompts call.
        const auto d = Snapshot();
        if (d.ostimnetDll && !d.ostimnetStandIns &&
            (!HasDecorator("ostimnet_active_scenes") || !HasDecorator("ostimnet_actor_scene") || !HasDecorator("ocum_description"))) {
            logger::warn("OStimNet.dll is loaded but its scene decorators are missing: registering stand-ins");
            if (RegisterOStimNetStandIns()) {
                std::scoped_lock lock(g_detLock);
                g_det.ostimnetStandIns = true;
            }
        }
        ApplyDedAmbientCue();
        ReadDedToggles();
        ReportSoon(true);
    }
}
