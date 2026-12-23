#include "Integration.h"

// SNX:SN-PUBLICAPI-HEADER SNX:SN-DECORATOR-API: vendored dev-kit headers; the Public* calls this file makes.
#include "PublicAPI.h"

#include "Config.h"
#include "ConsoleScripts.h"
#include "Fertility.h"
#include "Hair.h"
#include "Names.h"
#include "Page.h"
#include "Versions.h"

#include <thread>

// What this plugin does, in short:
//  * Registers snsextras_state(uuid): the settings as the prompts use them (see Integration::Settings) and what was
//    detected. The prompts in this mod read it to switch their parts on and off.
//  * Makes the prompts safe without OStimNet or DeD. A template that calls a decorator nobody registered fails to
//    render, even inside an {% if %} that is never taken. So when OStimNet.dll is not loaded, this plugin registers
//    stand-ins for the OStimNet decorators the prompts call ("no scenes", "not in a scene", "no OCum text"); when
//    DeD's cum module cannot register its decorators (DeD_Cum.esp or DeDService.dll missing), it registers stand-ins
//    for those two ("nobody marked"). When a mod is present, its own decorators are never touched.
//  * Reads DeD's MCM toggles (DeD keeps them in PapyrusUtil StorageUtil keys) on load and whenever the Journal menu
//    (where MCM lives) closes, and shows a one-line summary of what it found on the first load of a session.
//  * Builds what the SNSextras page shows: detected mods with their versions, modules, settings.

namespace
{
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
        // Versions ("" = not found or no version information).
        std::string vSkyrimNet, vOStim, vOStimNet, vDeD, vSeverActions, vMaras;
        // Leftovers of SNSextras 1.1 and older (SNOStimDeD.dll, plugin folders community.sn-*).
        bool oldDll = false;
        bool oldLayers = false;
    };

    std::mutex g_detLock;
    Detection g_det;
    std::atomic<std::uint64_t> g_detSerial{ 1 };
    std::atomic_bool g_ready{ false };
    std::atomic_bool g_noticeShown{ false };

    Detection Snapshot()
    {
        std::scoped_lock lock(g_detLock);
        return g_det;
    }

    template <class F>
    void UpdateDetection(F&& a_fn)
    {
        {
            std::scoped_lock lock(g_detLock);
            a_fn(g_det);
        }
        ++g_detSerial;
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
        UpdateDetection([&](Detection& d) {
            d.ostimnetDecorators = ostimnet && !d.ostimnetStandIns;
            d.dedDecorators = ded && !d.dedStandIns;
        });
    }

    // What each module needs.
    bool OmniSightAvailable(const Detection& d) { return d.ostimnetDll; }
    bool DedCumAvailable(const Detection& d) { return d.dedCum && d.dedService; }
    bool PregnancyAvailable(const Detection& d) { return d.fmr; }
    bool MarasAvailable(const Detection& d) { return d.maras && d.marasDll; }

    // ------------------------------------------------------------------------------------------------ settings

    std::mutex g_setLock;
    Integration::Settings g_set;
    std::uint64_t g_setGeneration = 0;
    std::uint64_t g_setDetSerial = 0;

    Integration::Settings Compute(const json& a_raw, const Detection& a_det)
    {
        Integration::Settings s;
        const auto& m = a_raw["modules"];
        const auto& o = a_raw["omnisight"];
        const auto& c = a_raw["dedCum"];
        const auto& p = a_raw["pregnancy"];

        s.omnisightModule = m.value("omnisight", true) && OmniSightAvailable(a_det);
        s.omnisightScenes = s.omnisightModule && o.value("ostimScenes", true);
        s.omnisightDedMarks = s.omnisightModule && o.value("dedMarks", true) && DedCumAvailable(a_det);

        s.dedCumModule = m.value("dedCum", true) && DedCumAvailable(a_det);
        s.cumSight = s.dedCumModule && c.value("requireSight", true);
        s.cumBlockCommenterScene = s.dedCumModule && c.value("blockCommenterInScene", true);
        s.cumBlockMarkedScene = s.dedCumModule && c.value("blockMarkedInScene", true);
        s.cumAmbientCue = s.dedCumModule ? c.value("ambientCue", "latest"s) : "ded"s;

        s.pregnancyModule = m.value("pregnancy", true) && PregnancyAvailable(a_det);
        if (s.pregnancyModule) {
            s.pregSignsAt = p.value("signsAt", 6);
            s.pregSuspectAt = p.value("suspectAt", 15);
            s.pregKnowsAt = p.value("knowsAt", 30);
            s.pregShowsAt = p.value("showsAt", 45);
            s.pregPaternity = p.value("paternity", "suspected"s);
            s.pregPartnerLearns = p.value("partnerLearns", "shows"s);
            s.pregThoughts = p.value("thoughts", true);
            s.pregCycleNotes = p.value("cycleNotes", true);
            s.pregHoldMarasAnnouncement = p.value("holdMarasAnnouncement", true);
        } else {
            // As SeverActions and M.A.R.A.S have it: she knows from conception, the father is named, those around her
            // learn of it with her, it shows from the second trimester, and M.A.R.A.S announces it.
            s.pregSignsAt = 0;
            s.pregSuspectAt = 0;
            s.pregKnowsAt = 0;
            s.pregShowsAt = 34;
            s.pregPaternity = "named";
            s.pregPartnerLearns = "knows";
            s.pregThoughts = false;
            s.pregCycleNotes = true;
            s.pregHoldMarasAnnouncement = false;
        }
        s.namesModule = m.value("names", true) && Names::Available();
        s.namesNotice = s.namesModule && a_raw["names"].value("notice", true);
        s.loadNotice = a_raw["general"].value("loadNotice", true);
        return s;
    }
}

namespace Integration
{
    Settings CurrentSettings()
    {
        const auto generation = Config::Generation();
        const auto serial = g_detSerial.load();
        std::scoped_lock lock(g_setLock);
        if (generation != g_setGeneration || serial != g_setDetSerial) {
            g_set = Compute(Config::Raw(), Snapshot());
            g_setGeneration = generation;
            g_setDetSerial = serial;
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
            { "omnisightModule", s.omnisightModule },
            { "omnisightScenes", s.omnisightScenes },
            { "omnisightDedMarks", s.omnisightDedMarks },
            { "dedCumModule", s.dedCumModule },
            { "cumSight", s.cumSight },
            { "cumBlockCommenterScene", s.cumBlockCommenterScene },
            { "cumBlockMarkedScene", s.cumBlockMarkedScene },
            { "cumAmbientCue", s.cumAmbientCue },
            { "loadNotice", s.loadNotice },
            { "namesModule", s.namesModule },
            { "pregnancyModule", s.pregnancyModule },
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
            { "maras", MarasAvailable(d) },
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
            "Stand-in from SNSextras while OStimNet is not installed: no active scenes", R"({"scenes":[]})");
        const bool b = RegisterStandIn("ostimnet_actor_scene",
            "Stand-in from SNSextras while OStimNet is not installed: never in a scene", R"({"scene":null})");
        // SNX:OSTIMNET-OCUM-BIO: our 0175 asks ocum_description whether OStimNet already lists the cum.
        const bool c = RegisterStandIn("ocum_description",
            "Stand-in from SNSextras while OStimNet is not installed: no OCum description", "");
        return a || b || c;
    }

    // ------------------------------------------------------------------------------------------------ DeD's MCM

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
            UpdateDetection([&](Detection& d) { d.*a_field = a_value ? std::optional<bool>(*a_value != 0) : std::nullopt; });
            logger::info("DeD toggle {} = {}", key, a_value ? std::to_string(*a_value) : "unknown"s);
            Page::Refresh();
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

    // SNX:DED-FILES: DeD's release version is what its MCM script's DeDVersionText() returns (DeD_Framework.esp).
    void ReadDedVersion()
    {
        if (!Snapshot().dedFramework || !Snapshot().vDeD.empty()) {
            return;
        }
        Versions::QuestScriptString({ "DeD_Framework.esp" }, "DeD_MCM", "DeDVersionText", [](std::string a_version) {
            if (!a_version.empty()) {
                UpdateDetection([&](Detection& d) { d.vDeD = a_version; });
                logger::info("DeD version {}", a_version);
                Page::Refresh();
            }
        });
    }

    // ------------------------------------------------------------------------------------------------ reporting

    const char* YesNo(bool a_value) { return a_value ? "yes" : "no"; }

    std::string TriText(const std::optional<bool>& a_value) { return a_value ? (*a_value ? "on" : "off") : "unknown"; }

    void LogDetection(const Detection& d)
    {
        logger::info("SkyrimNet {} (API v{})", d.vSkyrimNet.empty() ? "?"s : d.vSkyrimNet, d.snApi);
        logger::info("OStim.esp {} {}, TT_OStimNet.esp {}, OStimNet.dll {} {}, OStimNet decorators {}, stand-ins {}",
            YesNo(d.ostim), d.vOStim, YesNo(d.ostimnetPlugin), YesNo(d.ostimnetDll), d.vOStimNet, YesNo(d.ostimnetDecorators),
            YesNo(d.ostimnetStandIns));
        logger::info("DeD {}: DeD_Framework.esp {}, DeD_Cum.esp {}, DeD_FHU.esp {}, DeD_SlaveTats.esp {}, DeDService.dll {}",
            d.vDeD.empty() ? "?"s : d.vDeD, YesNo(d.dedFramework), YesNo(d.dedCum), YesNo(d.dedFhu), YesNo(d.dedSlaveTats),
            YesNo(d.dedService));
        logger::info("DeD cum decorators {}, stand-ins {}; DeD master {}, cum detection {}, Follow-up Prompt {}",
            YesNo(d.dedDecorators), YesNo(d.dedStandIns), TriText(d.dedEnabled), TriText(d.dedCumDetection), TriText(d.dedFollowUp));
        logger::info("Fertility Mode.esm {} (data read {}), SeverActions.esp {} {}, TT_MARAS.esp {}, MARAS.dll {} {}, MARAS announcement hidden {}",
            YesNo(d.fmr), YesNo(Fertility::Reading()), YesNo(d.severActions), d.vSeverActions, YesNo(d.maras), YesNo(d.marasDll),
            d.vMaras, YesNo(Fertility::MarasAnnouncementHidden()));
        if (d.oldDll || d.oldLayers) {
            logger::warn("an older SNSextras is still installed (SNOStimDeD.dll {}, old plugin folders {}): remove it",
                YesNo(d.oldDll), YesNo(d.oldLayers));
        }
    }

    std::vector<std::string> Warnings(const Detection& d)
    {
        std::vector<std::string> w;
        if (d.oldDll || d.oldLayers) {
            w.push_back("An older SNSextras (SNOStimDeD.dll, plugin folders community.sn-ostim-ded and community.sn-natural-pregnancy) "
                        "is still installed next to this one. Remove it, or install this version with Replace instead of Merge in MO2.");
        }
        if (d.dedCum && !d.dedService) {
            w.push_back("DeD's cum module is installed but DeDService.dll is not loaded, so DeD has no cum data to give.");
        }
        if (d.ostimnetDll && d.ostimnetStandIns) {
            w.push_back("OStimNet.dll is loaded but never registered its scene data with this SkyrimNet, so scenes stay off.");
        }
        if (const auto n = Names::GetStatus(); n.nnd && n.lists > 0 && !n.handler) {
            w.push_back("SNSextras could not reach NPCs Names Distributor's API or delete handler (a newer NND?), so NPC names cannot repair anyone.");
        }
        if (d.dedCum && d.dedFollowUp && !*d.dedFollowUp) {
            w.push_back("DeD's Follow-up Prompt is off in its MCM, so NPCs are not asked to comment on cum marks at all.");
        }
        return w;
    }

    std::string NoticeText(const Detection& d)
    {
        std::string s = "SNSextras: ";
        s += d.ostimnetDll ? "OStimNet found" : "no OStimNet";
        s += DedCumAvailable(d) ? ", DeD cum found" : ", no DeD cum";
        s += d.fmr ? ", Fertility Mode found" : ", no Fertility Mode";
        s += Names::Available() ? ", NND found" : "";
        s += ".";
        if (const auto key = Config::SnHotkey(); key > 0) {
            s += " Settings: the SNSextras page (its hotkey).";
        } else {
            s += " Settings: SkyrimNet > Settings > Plugins > SNSextras.";
        }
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
            "Nearby characters notice that someone is covered in cum (Delectatio et Dominium; kept as set in SNSextras)",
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
                    if (a_notice && !g_noticeShown.exchange(true)) {
                        if (d.oldDll || d.oldLayers) {
                            RE::SendHUDMessage::ShowHUDMessage("SNSextras: an older SNSextras is still installed next to this one. Remove it.");
                        }
                        if (CurrentSettings().loadNotice) {
                            RE::SendHUDMessage::ShowHUDMessage(NoticeText(d).c_str());
                        }
                    }
                    Page::Refresh();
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

    // ------------------------------------------------------------------------------------------------ the page

    json Mod(const char* a_name, bool a_found, const std::string& a_version, std::vector<std::string> a_notes, bool a_required = false)
    {
        return { { "name", a_name }, { "found", a_found }, { "version", a_version }, { "notes", a_notes }, { "required", a_required } };
    }

    std::string OnOff(const std::optional<bool>& a_value) { return a_value ? (*a_value ? "on" : "off") : "not read yet"; }

    json ModList(const Detection& d)
    {
        json mods = json::array();
        mods.push_back(Mod("SkyrimNet", true, d.vSkyrimNet, { "Plugin API v" + std::to_string(d.snApi) }, true));
        const auto host = Page::HostName();
        mods.push_back(Mod("Page host", !host.empty(), "",
            { host.empty() ? "Neither Magelight UI nor PrismaUI: this page cannot be drawn" : "This page is drawn by " + host }));
        mods.push_back(Mod("OStim Standalone", d.ostim, d.vOStim, { "Needed by OStimNet" }));
        mods.push_back(Mod("OStimNet", d.ostimnetDll, d.vOStimNet,
            { !d.ostimnetDll        ? "Not installed: OStim scenes in OmniSight stay off" :
              d.ostimnetDecorators  ? "Scene data comes from OStimNet" :
              d.ostimnetStandIns    ? "Loaded, but registered no scene data with SkyrimNet" :
                                      "Loaded; its scene data registers when a save loads" }));
        std::vector<std::string> ded;
        if (d.dedFramework || d.dedCum) {
            ded.push_back(std::string("Cum module (DeD_Cum.esp): ") + (d.dedCum ? "installed" : "not installed"));
            ded.push_back(std::string("DeDService.dll: ") + (d.dedService ? "loaded" : "not loaded"));
            if (d.dedCum) {
                ded.push_back("MCM: DeD " + OnOff(d.dedEnabled) + ", cum detection " + OnOff(d.dedCumDetection) +
                              ", Follow-up Prompt " + OnOff(d.dedFollowUp));
            }
        } else {
            ded.push_back("Not installed: DeD cum comments stay off");
        }
        mods.push_back(Mod("Delectatio et Dominium", d.dedFramework || d.dedCum, d.vDeD, ded));
        std::vector<std::string> fmr;
        if (d.fmr) {
            if (const auto days = Fertility::PregnancyDays(); days > 0.0f) {
                std::string line = "Pregnancy length: " + std::format("{:g}", days) + " days";
                if (const auto variance = Fertility::VariancePercent(); variance > 0) {
                    line += ", varied by up to " + std::to_string(variance) + "% per pregnancy";
                }
                fmr.push_back(line);
            }
            fmr.push_back(Fertility::Reading() ? "Tracking data: read" : "Tracking data: read once a save is loaded");
            fmr.push_back("Gives no version information");
        } else {
            fmr.push_back("Not installed: natural pregnancy stays off");
        }
        mods.push_back(Mod("Fertility Mode Reloaded", d.fmr, "", fmr));
        mods.push_back(Mod("SeverActions", d.severActions, d.vSeverActions,
            { d.severActions ? "Its pregnancy bio text is replaced by SNSextras' version" : "Not installed" }));
        std::vector<std::string> maras;
        if (MarasAvailable(d)) {
            maras.push_back("Its pregnancy relations text and the note above it are replaced by SNSextras' versions");
            maras.push_back(std::string("Conception announcement: ") + (Fertility::MarasAnnouncementHidden() ? "held back" : "as M.A.R.A.S has it"));
        } else if (d.maras) {
            maras.push_back("TT_MARAS.esp is loaded but MARAS.dll is not");
        } else {
            maras.push_back("Not installed");
        }
        mods.push_back(Mod("M.A.R.A.S", MarasAvailable(d), d.vMaras, maras));
        const auto n = Names::GetStatus();
        std::vector<std::string> names;
        if (n.nnd) {
            names.push_back("Name lists: " + std::to_string(n.lists) + (n.lists ? "" : " (install a name pack such as Tamrielic Names)"));
            names.push_back("NPCs SNSextras got it to name: " + std::to_string(n.repairedSession) + " this session, " +
                            std::to_string(n.repairedLastLoad) + " at the last load");
            names.push_back("Own names NND's name was taken out of: " + std::to_string(n.untangledSession) + " this session");
        } else {
            names.push_back("Not installed: NPC names stays off");
        }
        mods.push_back(Mod("NPCs Names Distributor", n.nnd, n.version, names));
        return mods;
    }
}

namespace Integration
{
    json Modules()
    {
        const auto d = Snapshot();
        return {
            { "omnisight", { { "available", OmniSightAvailable(d) }, { "needs", "OStimNet" } } },
            { "dedCum", { { "available", DedCumAvailable(d) }, { "needs", "DeD's cum module (DeD_Cum.esp with DeDService.dll)" } } },
            { "pregnancy", { { "available", PregnancyAvailable(d) }, { "needs", "Fertility Mode Reloaded" } } },
            { "names", { { "available", Names::Available() }, { "needs", "NPCs Names Distributor with a name pack (such as Tamrielic Names)" } } },
        };
    }

    json PageState()
    {
        const auto d = Snapshot();
        json j;
        j["version"] = PLUGIN_VERSION;
        j["host"] = Page::HostName();
        j["settings"] = Config::Raw();
        j["modules"] = Modules();
        {
            const auto n = Names::GetStatus();
            j["names"] = { { "nnd", n.nnd }, { "version", n.version }, { "lists", n.lists }, { "handler", n.handler },
                { "repairedLastLoad", n.repairedLastLoad }, { "repairedSession", n.repairedSession },
                { "untangledSession", n.untangledSession }, { "recent", n.recent } };
        }
        j["parts"] = {
            { "dedMarks", DedCumAvailable(d) },
            { "maras", MarasAvailable(d) },
            { "severActions", d.severActions },
        };
        j["fmr"] = { { "days", d.fmr ? Fertility::PregnancyDays() : 0.0f }, { "variance", d.fmr ? Fertility::VariancePercent() : 0 } };
        j["mods"] = ModList(d);
        j["warnings"] = Warnings(d);
        j["hotkey"] = Config::SnHotkey();
        j["hair"] = Hair::State();
        j["scripts"] = ConsoleScripts::All();
        j["scriptRun"] = ConsoleScripts::LastRun();
        return j;
    }

    void ApplySettings(const json& a_change)
    {
        Config::Apply(a_change);
        logger::info("settings saved: {}", a_change.dump(-1, ' ', false, json::error_handler_t::replace));
        if (g_ready) {
            ApplyDedAmbientCue();
            Fertility::ApplyMarasHold();
        }
    }

    void OnDataLoaded()
    {
        if (!FindFunctions() || !PublicGetVersion) {
            logger::error("SkyrimNet not found: nothing registered");
            return;
        }
        UpdateDetection([](Detection& d) {
            d.snApi = PublicGetVersion();
            d.ostim = PluginLoaded("OStim.esp");
            d.ostimnetPlugin = PluginLoaded("TT_OStimNet.esp");
            d.ostimnetDll = DllLoaded("OStimNet.dll");
            // SNX:DED-FILES SNX:SA-FILES SNX:MARAS-FILES: the plugin and DLL names detected here.
            d.dedFramework = PluginLoaded("DeD_Framework.esp");
            d.dedCum = PluginLoaded("DeD_Cum.esp");
            d.dedFhu = PluginLoaded("DeD_FHU.esp");
            d.dedSlaveTats = PluginLoaded("DeD_SlaveTats.esp");
            d.dedService = DllLoaded("DeDService.dll");
            d.fmr = PluginLoaded("Fertility Mode.esm");
            d.severActions = PluginLoaded("SeverActions.esp");
            d.maras = PluginLoaded("TT_MARAS.esp");
            d.marasDll = DllLoaded("MARAS.dll");
            // Versions: the SkyrimNet plugin folder's manifest where a mod has one, else its DLL.
            d.vSkyrimNet = Versions::Dll(L"SkyrimNet.dll");
            d.vOStim = Versions::Dll(L"OStim.dll");
            d.vOStimNet = Versions::Layer("tetherball88.ostimnet");
            if (d.vOStimNet.empty()) {
                d.vOStimNet = Versions::Dll(L"OStimNet.dll");
            }
            d.vSeverActions = Versions::Layer("severause.severactions");
            if (d.vSeverActions.empty()) {
                d.vSeverActions = Versions::Dll(L"SeverActionsNative.dll");
            }
            d.vMaras = Versions::Layer("tetherball88.maras");
            if (d.vMaras.empty()) {
                d.vMaras = Versions::Dll(L"MARAS.dll");
            }
            d.oldDll = DllLoaded("SNOStimDeD.dll");
            d.oldLayers = Versions::LayerExists("community.sn-ostim-ded") || Versions::LayerExists("community.sn-natural-pregnancy");
        });

        if (!RegisterValue("snsextras_state", "SNSextras: its settings as the prompts use them, and what it detected",
                []() { return StateJson(); })) {
            logger::error("snsextras_state was not registered (SkyrimNet API v{}): this mod's prompts cannot render", Snapshot().snApi);
        }
        // Always registered (also without FMR, answering "not tracked"), so the pregnancy prompts always render.
        bool pregOk = false;
        if (PublicRegisterUuidDecorator) {
            pregOk = PublicRegisterUuidDecorator("snsextras_pregnancy",
                "SNSextras: how far a woman's pregnancy has gone, staged into what she and others could naturally notice (Fertility Mode Reloaded)",
                [](uint64_t a_uuid) -> std::string { return Fertility::StateJson(a_uuid); });
        }
        if (!pregOk) {
            logger::error("snsextras_pregnancy was not registered (needs SkyrimNet API v17+): the pregnancy prompts cannot render");
        }
        Fertility::OnDataLoaded();

        const auto d = Snapshot();
        // OStimNet registers its decorators from its own DLL; without the DLL nobody will.
        if (!d.ostimnetDll && RegisterOStimNetStandIns()) {
            UpdateDetection([](Detection& x) { x.ostimnetStandIns = true; });
        }
        // SNX:DED-CUM-DATA: get_ded_cum / get_ded_cum_any stand-ins, in the shapes DeD returns.
        // DeD registers its cum decorators from Papyrus on every load, but only with DeD_Cum.esp and DeDService.dll.
        if (!d.dedCum || !d.dedService) {
            const bool a = RegisterStandIn("get_ded_cum", "Stand-in from SNSextras while DeD's cum module is not available: nobody marked",
                R"({"present":false})");
            const bool b = RegisterStandIn("get_ded_cum_any", "Stand-in from SNSextras while DeD's cum module is not available: nobody marked",
                R"({"any":false})");
            if (a || b) {
                UpdateDetection([](Detection& x) { x.dedStandIns = true; });
            }
        }

        UpdateDecoratorFlags();
        LogDetection(Snapshot());
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuSink::Get());
        }
        g_ready = true;
    }

    void DetectionChanged()
    {
        ++g_detSerial;
        Page::Refresh();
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
                UpdateDetection([](Detection& x) { x.ostimnetStandIns = true; });
            }
        }
        ApplyDedAmbientCue();
        ReadDedToggles();
        ReadDedVersion();
        ReportSoon(true);
    }
}
