#include "Fertility.h"

#include "Integration.h"
#include "PublicAPI.h"
// SNX:SN-DECORATOR-API: PublicRegisterEventSchema, PublicRegisterEvent, PublicFormIDToUUID.

#include <cmath>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#undef GetObject   // windows.h maps it to GetObjectW, which hides BSScript::Variable::GetObject

// Fertility Mode Reloaded keeps its tracking data in parallel arrays on the _JSW_BB_Storage quest script
// (TrackedActors, LastConception, CurrentFather, ...) and its settings in GlobalVariables. They are read here on the game
// thread every 10 seconds while a save is loaded, through the Papyrus VM; no FMR code runs. Each tracked woman's facts
// are cached by SkyrimNet UUID for snsextras_pregnancy, which SkyrimNet calls on its render workers.
//
// Staging: progress = days since conception / FMR's PregnancyDuration. The settings place, as a share of that length,
// the first signs she cannot explain, the point she starts to wonder, the point she is sure, and the point others can
// see it. FMR compresses a pregnancy into a few in-game days, so every stage is a share of FMR's own length rather than
// a count of days.

namespace
{
    using Var = RE::BSScript::Variable;
    using ObjectPtr = RE::BSTSmartPointer<RE::BSScript::Object>;
    using ArrayPtr = RE::BSTSmartPointer<RE::BSScript::Array>;

    // SNX:FMR-STORAGE SNX:FMR-GLOBALS: FMR's plugin, script and global names read below.
    constexpr auto kPluginFile = "Fertility Mode.esm";
    constexpr auto kStorageScript = "_JSW_BB_Storage";
    constexpr auto kUtilityScript = "_JSW_BB_Utility";
    constexpr auto kConfigScript = "_JSW_BB_ConfigQuestScript";
    constexpr RE::FormID kPregnancyDurationGlobal = 0xD66;   // Fertility Mode.esm's PregnancyDuration global
    constexpr RE::FormID kVarianceEnabledGlobal = 0x2666C;   // PregnancyVarianceEnabled
    constexpr RE::FormID kVariancePercentGlobal = 0x2666D;   // PregnancyVariancePercent
    constexpr const char* kEventType = "snsextras_pregnancy";

    // SNX:MARAS-EVENT-SCHEMA SNX:MARAS-ANNOUNCE: kMarasFields must equal MARAS's field list; "ttm_pregnancy_announced" is its type.
    // MARAS's own ttm_event schema (TTM_MainController.RegisterSkyrimNetEventSchema): the same fields, so every MARAS
    // event still validates, with a format that renders its conception-time "she discovers she is expecting a child
    // with ..." announcement as nothing in scene context, event history and memories. Everything else renders as MARAS
    // renders it ({{msg}}).
    constexpr const char* kMarasEventType = "ttm_event";
    constexpr const char* kMarasFields = R"json([{"name":"type","type":0,"required":true,"description":"Type of MARAS event."},{"name":"declinedAction","type":0,"required":false,"description":"If player declined what kind of declanation it was."},{"name":"msg","type":0,"required":true,"description":"Event message to send."},{"name":"skipTrigger","type":2,"required":false,"description":"If trigger should be skipped."},{"name":"newStatus","type":0,"required":false,"description":"New marital status in case of marital status change event."},{"name":"affectionLevel","type":0,"required":false,"description":"New affection level in case of marital affection change event."},{"name":"affectionDirection","type":0,"required":false,"description":"Direction of affection change in case of marital affection change event."},{"name":"isDemoted","type":2,"required":false,"description":"Whether the spouse was demoted in case of hierarchy change event."},{"name":"child","type":0,"required":false,"description":"Child name or form ID in case of child event."},{"name":"parentA","type":0,"required":false,"description":"Parent A in case of child event."},{"name":"parentB","type":0,"required":false,"description":"Parent B in case of child event."},{"name":"reason","type":0,"required":false,"description":"Reason for child custody or parent change."},{"name":"bioFather","type":0,"required":false,"description":"Biological father name in paternity events."},{"name":"presumedFather","type":0,"required":false,"description":"Presumed father name in paternity events."},{"name":"paternityOutcome","type":0,"required":false,"description":"Outcome of paternity intrigue evaluation."},{"name":"trainingLocation","type":0,"required":false,"description":"Training location for child training events."},{"name":"gender","type":0,"required":false,"description":"Gender of the child (male/female)."},{"name":"relation","type":0,"required":false,"description":"Relationship noun of the child (son/daughter)."},{"name":"cheater","type":0,"required":false,"description":"Cheater actor name."},{"name":"victim","type":0,"required":false,"description":"Victim partner actor name."},{"name":"affairPartner","type":0,"required":false,"description":"Affair partner actor name."},{"name":"resolution","type":0,"required":false,"description":"Resolution of affair (confronted, allowed, breakup)."},{"name":"isOpen","type":2,"required":false,"description":"Whether open relationship is active."},{"name":"isWalkIn","type":2,"required":false,"description":"Whether event was a walk-in discovery."},{"name":"mother","type":0,"required":false,"description":"Mother actor name."},{"name":"partner","type":0,"required":false,"description":"Partner actor name."},{"name":"speaker","type":0,"required":false,"description":"Speaker actor name."},{"name":"initiator","type":0,"required":false,"description":"Initiator actor name."},{"name":"target","type":0,"required":false,"description":"Target actor name."}])json";
    constexpr const char* kMarasFormats =
        R"json({"recent_events":"{% if type == \"ttm_pregnancy_announced\" %}{% else %}{{msg}}{% endif %}",)json"
        R"json("raw":"{% if type == \"ttm_pregnancy_announced\" %}{% else %}{{msg}}{% endif %}",)json"
        R"json("compact":"{% if type == \"ttm_pregnancy_announced\" %}{% else %}{{msg}}{% endif %}",)json"
        R"json("verbose":"{{msg}}"})json";
    // What M.A.R.A.S registers itself, put back when the announcement is no longer held back.
    constexpr const char* kMarasOwnFormats =
        R"json({"recent_events":"{{msg}}","raw":"{{msg}}","compact":"{{msg}}","verbose":"{{msg}}"})json";

    struct Facts
    {
        RE::FormID formId = 0;
        std::string name;
        bool isPlayer = false;
        bool pregnant = false;
        double progress = 0.0;        // share of FMR's pregnancy length, 0..1+
        bool recovery = false;        // gave birth less than FMR's recovery time ago
        std::string cycle;            // menstruating | pms | ovulating | fertile (not pregnant, not recovering)
        int cycleDay = 0;
        std::string father;
        bool fatherIsPlayer = false;
        double conception = 0.0;      // FMR's game-day stamp, to tell one pregnancy from the next
    };

    std::atomic_bool g_detected{ false };
    std::atomic_bool g_reading{ false };
    std::atomic_bool g_worldReady{ false };
    std::atomic_bool g_primed{ false };       // first read after a load seeds the stages without events
    std::atomic_bool g_eventsReady{ false };
    std::atomic_bool g_maras{ false };          // TT_MARAS.esp loaded
    std::atomic_bool g_marasHidden{ false };    // our ttm_event format is the one registered
    std::atomic_uint g_loadSerial{ 0 };
    std::atomic<float> g_pregnancyDays{ 0.0f };   // as last read while a save was loaded

    std::vector<RE::TESQuest*> g_candidates;
    RE::TESQuest* g_storageQuest = nullptr;
    RE::TESQuest* g_utilityQuest = nullptr;
    RE::TESQuest* g_configQuest = nullptr;
    bool g_scannedAll = false;
    bool g_loggedMissing = false;
    bool g_loggedFirst = false;

    std::mutex g_lock;
    std::unordered_map<std::uint64_t, Facts> g_byUuid;

    // Last stage seen per woman (game thread only): 0 none, 1 signs, 2 suspects, 3 knows.
    struct Seen
    {
        double conception = 0.0;
        int stage = 0;
    };
    std::unordered_map<RE::FormID, Seen> g_seen;

    // ---------------------------------------------------------------------------------------------- Papyrus reads

    RE::BSTSmartPointer<RE::BSScript::Object> BoundScript(RE::TESForm* a_form, const char* a_script)
    {
        RE::BSTSmartPointer<RE::BSScript::Object> out;
        if (!a_form) {
            return out;
        }
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!policy) {
            return out;
        }
        const auto handle = policy->GetHandleForObject(a_form->GetFormType(), a_form);
        if (handle == policy->EmptyHandle()) {
            return out;
        }
        vm->FindBoundObject(handle, a_script, out);
        return out;
    }

    const Var* Prop(const ObjectPtr& a_obj, std::string_view a_name)
    {
        if (!a_obj) {
            return nullptr;
        }
        // Auto properties keep their value in a hidden variable named ::<Name>_var.
        if (auto* v = a_obj->GetVariable(RE::BSFixedString(fmt::format("::{}_var", a_name)))) {
            return v;
        }
        return a_obj->GetProperty(RE::BSFixedString(a_name));
    }

    // A Papyrus object variable holding a form: its VM handle carries the form ID in the low 32 bits.
    RE::TESForm* FormOf(const Var& a_v)
    {
        if (!a_v.IsObject()) {
            return nullptr;
        }
        const auto obj = a_v.GetObject();
        if (!obj) {
            return nullptr;
        }
        const auto id = static_cast<RE::FormID>(obj->GetHandle() & 0xFFFFFFFFull);
        return id ? RE::TESForm::LookupByID(id) : nullptr;
    }

    ArrayPtr ArrayOf(const ObjectPtr& a_obj, std::string_view a_name)
    {
        const auto* v = Prop(a_obj, a_name);
        if (!v || !(v->IsArray() || v->IsObjectArray())) {
            return nullptr;
        }
        return v->GetArray();
    }

    double FloatAt(const ArrayPtr& a, std::size_t i)
    {
        if (!a || i >= a->size()) {
            return 0.0;
        }
        const auto& v = (*a)[static_cast<std::uint32_t>(i)];
        if (v.IsFloat()) {
            return v.GetFloat();
        }
        if (v.IsInt()) {
            return static_cast<double>(v.GetSInt());
        }
        return 0.0;
    }

    int IntAt(const ArrayPtr& a, std::size_t i)
    {
        if (!a || i >= a->size()) {
            return 0;
        }
        const auto& v = (*a)[static_cast<std::uint32_t>(i)];
        if (v.IsInt()) {
            return v.GetSInt();
        }
        if (v.IsFloat()) {
            return static_cast<int>(v.GetFloat());
        }
        return 0;
    }

    bool BoolAt(const ArrayPtr& a, std::size_t i)
    {
        if (!a || i >= a->size()) {
            return false;
        }
        const auto& v = (*a)[static_cast<std::uint32_t>(i)];
        return v.IsBool() && v.GetBool();
    }

    std::string StringAt(const ArrayPtr& a, std::size_t i)
    {
        if (!a || i >= a->size()) {
            return {};
        }
        const auto& v = (*a)[static_cast<std::uint32_t>(i)];
        return v.IsString() ? std::string(v.GetString()) : std::string();
    }

    RE::TESForm* FormAt(const ArrayPtr& a, std::size_t i)
    {
        if (!a || i >= a->size()) {
            return nullptr;
        }
        return FormOf((*a)[static_cast<std::uint32_t>(i)]);
    }

    std::optional<float> GlobalOf(const ObjectPtr& a_obj, std::string_view a_name)
    {
        const auto* v = Prop(a_obj, a_name);
        auto* form = v ? FormOf(*v) : nullptr;
        auto* global = form ? form->As<RE::TESGlobal>() : nullptr;
        return global ? std::optional<float>(global->value) : std::nullopt;
    }

    float GlobalOr(std::initializer_list<const ObjectPtr*> a_objs, std::string_view a_name, float a_default)
    {
        for (const auto* o : a_objs) {
            if (o && *o) {
                if (const auto v = GlobalOf(*o, a_name)) {
                    return *v;
                }
            }
        }
        return a_default;
    }

    void Locate()
    {
        const auto search = [](const std::vector<RE::TESQuest*>& a_quests) {
            for (auto* q : a_quests) {
                if (!g_storageQuest && BoundScript(q, kStorageScript)) {
                    g_storageQuest = q;
                }
                if (!g_utilityQuest && BoundScript(q, kUtilityScript)) {
                    g_utilityQuest = q;
                }
                if (!g_configQuest && BoundScript(q, kConfigScript)) {
                    g_configQuest = q;
                }
            }
        };
        if (!g_storageQuest) {
            search(g_candidates);
        }
        if (g_storageQuest || g_scannedAll) {
            return;
        }
        g_scannedAll = true;   // FMR's scripts on another file's quest: look through every quest once
        std::vector<RE::TESQuest*> all;
        if (auto* dh = RE::TESDataHandler::GetSingleton()) {
            for (auto* q : dh->GetFormArray<RE::TESQuest>()) {
                if (q) {
                    all.push_back(q);
                }
            }
        }
        search(all);
    }

    std::string ActorName(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return {};
        }
        const char* name = a_actor->GetDisplayFullName();
        return name ? std::string(name) : std::string();
    }

    // ---------------------------------------------------------------------------------------------- staging

    int StageOf(const Facts& a_f, const Integration::Settings& a_s)
    {
        if (!a_f.pregnant) {
            return 0;
        }
        const double pct = a_f.progress * 100.0;
        if (pct >= a_s.pregKnowsAt) {
            return 3;
        }
        if (pct >= a_s.pregSuspectAt) {
            return 2;
        }
        if (pct >= a_s.pregSignsAt) {
            return 1;
        }
        return 0;
    }

    const char* StageName(int a_stage)
    {
        switch (a_stage) {
        case 1:
            return "signs";
        case 2:
            return "suspects";
        case 3:
            return "knows";
        default:
            return "none";
        }
    }

    // The woman's private "she wonders" / "she is sure" moment: an snsextras_pregnancy event only she perceives.
    void Announce(const Facts& a_f, int a_stage)
    {
        if (!g_eventsReady.load() || !PublicRegisterEvent) {
            return;
        }
        const std::string msg = a_stage >= 3 ? fmt::format("{} is now sure she is with child.", a_f.name) :
                                               fmt::format("{} begins to wonder whether she might be with child.", a_f.name);
        const json content = { { "stage", StageName(a_stage) }, { "msg", msg } };
        const std::uint32_t audience[] = { a_f.formId };
        const int id = PublicRegisterEvent(kEventType, content.dump().c_str(), a_f.formId, 0, audience, 1);
        logger::info("pregnancy: {} reached '{}' ({:.0f}%), private event {}", a_f.name, StageName(a_stage), a_f.progress * 100.0,
            id ? std::to_string(id) : "not stored"s);
    }

    void Poll()
    {
        if (!g_detected.load() || !g_worldReady.load()) {
            return;
        }
        Locate();
        const auto storage = BoundScript(g_storageQuest, kStorageScript);
        if (!storage) {
            if (!g_loggedMissing) {
                g_loggedMissing = true;
                logger::warn("FMR: {} is loaded but its storage script ({}) was not found", kPluginFile, kStorageScript);
            }
            return;
        }
        const auto utility = BoundScript(g_utilityQuest, kUtilityScript);
        const auto config = BoundScript(g_configQuest, kConfigScript);

        const auto actors = ArrayOf(storage, "TrackedActors");
        const auto dead = ArrayOf(storage, "ActorDead");
        const auto lastHours = ArrayOf(storage, "LastGameHours");
        const auto hoursDelta = ArrayOf(storage, "LastGameHoursDelta");
        const auto ovulation = ArrayOf(storage, "LastOvulation");
        const auto conception = ArrayOf(storage, "LastConception");
        const auto birth = ArrayOf(storage, "LastBirth");
        const auto father = ArrayOf(storage, "CurrentFather");
        const auto fatherRef = ArrayOf(storage, "CurrentFatherRef");

        float pregnancyDays = GlobalOr({ &utility, &config, &storage }, "PregnancyDuration", -1.0f);
        if (pregnancyDays <= 0.0f) {
            auto* dh = RE::TESDataHandler::GetSingleton();
            auto* global = dh ? dh->LookupForm<RE::TESGlobal>(kPregnancyDurationGlobal, kPluginFile) : nullptr;
            pregnancyDays = global ? global->value : 10.0f;
        }
        pregnancyDays = std::max(pregnancyDays, 0.1f);
        g_pregnancyDays = pregnancyDays;
        const float recoveryDays = GlobalOr({ &utility, &config, &storage }, "RecoveryDuration", 10.0f);
        const int cycleLen = static_cast<int>(GlobalOr({ &storage, &utility, &config }, "CycleDuration", 28.0f));
        const int mensBegin = static_cast<int>(GlobalOr({ &utility, &config }, "MenstruationBegin", 0.0f));
        const int mensEnd = static_cast<int>(GlobalOr({ &utility, &config }, "MenstruationEnd", 6.0f));
        const int ovBegin = static_cast<int>(GlobalOr({ &utility, &config }, "OvulationBegin", 7.0f));
        const int ovEnd = static_cast<int>(GlobalOr({ &utility, &config }, "OvulationEnd", 13.0f));

        const auto* calendar = RE::Calendar::GetSingleton();
        const double now = calendar ? calendar->GetCurrentGameTime() : 0.0;

        std::unordered_map<std::uint64_t, Facts> fresh;
        std::vector<Facts> loadedNpcs;
        const std::size_t count = actors ? actors->size() : 0;
        for (std::size_t i = 0; i < count; ++i) {
            auto* form = FormAt(actors, i);
            auto* actor = form ? form->As<RE::Actor>() : nullptr;
            if (!actor || BoolAt(dead, i) || actor->IsChild()) {
                continue;
            }
            Facts f;
            f.formId = actor->GetFormID();
            f.isPlayer = actor->IsPlayerRef();
            f.name = ActorName(actor);
            f.conception = FloatAt(conception, i);
            f.pregnant = f.conception > 0.0;
            if (f.pregnant) {
                f.progress = std::max(0.0, (now - f.conception) / pregnancyDays);
            } else {
                const double born = FloatAt(birth, i);
                f.recovery = born > 0.0 && now - born < recoveryDays;
            }
            if (!f.pregnant && !f.recovery) {
                // FMR: cycleDay = Ceiling(LastGameHours + LastGameHoursDelta) % (CycleDuration + 1)
                const double pos = FloatAt(lastHours, i) + static_cast<double>(IntAt(hoursDelta, i));
                f.cycleDay = cycleLen + 1 > 0 ? static_cast<int>(std::ceil(pos)) % (cycleLen + 1) : 0;
                const bool egg = FloatAt(ovulation, i) > 0.0;
                if (f.cycleDay >= mensBegin && f.cycleDay <= mensEnd) {
                    f.cycle = "menstruating";
                } else if (egg || (f.cycleDay >= ovBegin && f.cycleDay <= ovEnd)) {
                    f.cycle = "ovulating";
                } else if (f.cycleDay > ovEnd) {
                    f.cycle = "pms";
                } else {
                    f.cycle = "fertile";
                }
            }
            f.father = StringAt(father, i);
            if (auto* fa = FormAt(fatherRef, i); fa && fa->As<RE::Actor>()) {
                auto* fatherActor = fa->As<RE::Actor>();
                f.fatherIsPlayer = fatherActor->IsPlayerRef();
                if (auto n = ActorName(fatherActor); !n.empty()) {
                    f.father = n;   // the current name (name mods rename people)
                }
            }
            const std::uint64_t uuid = PublicFormIDToUUID ? PublicFormIDToUUID(f.formId) : 0;
            if (uuid) {
                fresh[uuid] = f;
            }
            if (!f.isPlayer && actor->Is3DLoaded()) {
                loadedNpcs.push_back(f);
            }
        }
        {
            std::scoped_lock lock(g_lock);
            g_byUuid = std::move(fresh);
        }
        if (!g_reading.exchange(true) || !g_loggedFirst) {
            g_loggedFirst = true;
            logger::info("FMR: read {} tracked actor(s); pregnancy length {} day(s)", count, pregnancyDays);
        }

        // Private moments: when a loaded woman passes "suspects" or "knows". The first read after a load only seeds.
        const auto settings = Integration::CurrentSettings();
        const bool seeding = !g_primed.exchange(true);
        std::unordered_set<RE::FormID> pregnantNow;
        for (const auto& f : loadedNpcs) {
            if (!f.pregnant) {
                continue;
            }
            pregnantNow.insert(f.formId);
            const int stage = StageOf(f, settings);
            auto& seen = g_seen[f.formId];
            if (seen.conception != f.conception) {
                seen = { f.conception, seeding ? stage : 0 };
            }
            if (seeding || stage <= seen.stage) {
                seen.stage = std::max(seen.stage, stage);
                continue;
            }
            if (settings.pregThoughts && stage >= 2) {
                Announce(f, stage);
            }
            seen.stage = stage;
        }
        // Forget women who are no longer pregnant (birth, loss), so a later pregnancy starts over.
        for (auto it = g_seen.begin(); it != g_seen.end();) {
            bool stillPregnant = pregnantNow.contains(it->first);
            if (!stillPregnant) {
                std::scoped_lock lock(g_lock);
                for (const auto& [uuid, f] : g_byUuid) {
                    if (f.formId == it->first && f.pregnant) {
                        stillPregnant = true;   // pregnant but not loaded right now: keep her last stage
                        break;
                    }
                }
            }
            it = stillPregnant ? std::next(it) : g_seen.erase(it);
        }
    }
}

namespace
{
    // Registers ttm_event's schema: ours (the conception announcement renders as nothing) or, to undo that, M.A.R.A.S's
    // own. Any thread.
    bool RegisterMarasFormat(bool a_hide)
    {
        if (!PublicRegisterEventSchema) {
            return false;
        }
        const bool ok = a_hide ?
            PublicRegisterEventSchema(kMarasEventType, "MARAS Event",
                "Happens on different occasions, related to marriage life (pregnancy announcements held back by SNSextras)",
                kMarasFields, kMarasFormats, R"json({"ephemeral":false,"shortLived":true,"interrupt":false})json") :
            PublicRegisterEventSchema(kMarasEventType, "MARAS Event", "Happens on different occasions, related to marriage life",
                kMarasFields, kMarasOwnFormats, R"json({"ephemeral":false})json");
        const bool was = g_marasHidden.exchange(ok && a_hide);
        if (!ok || was != (ok && a_hide)) {
            logger::info("MARAS announcement: ttm_event format {}", !ok ? "refused by SkyrimNet" : a_hide ? "replaced (conception announcements render as nothing)" : "back to M.A.R.A.S's own");
        }
        return ok;
    }

    // MARAS registers ttm_event's schema from Papyrus during its maintenance pass on every load, a few seconds in.
    // Registering ours a few times after that leaves ours in place. A later load starts over.
    void HoldMarasAnnouncement()
    {
        if (!g_maras.load() || !PublicRegisterEventSchema) {
            return;
        }
        const unsigned serial = ++g_loadSerial;
        std::thread([serial]() {
            for (const auto wait : { 15s, 30s, 75s }) {
                std::this_thread::sleep_for(wait);
                if (serial != g_loadSerial.load() || !g_worldReady.load()) {
                    return;
                }
                if (!Integration::CurrentSettings().pregHoldMarasAnnouncement) {
                    return;   // M.A.R.A.S's own registration stands
                }
                RegisterMarasFormat(true);
            }
        }).detach();
    }
}

namespace Fertility
{
    void OnDataLoaded()
    {
        auto* dh = RE::TESDataHandler::GetSingleton();
        // SNX:MARAS-FILES
        g_maras = dh && (dh->LookupLoadedModByName("TT_MARAS.esp") || dh->LookupLoadedLightModByName("TT_MARAS.esp"));
        const auto* file = dh ? dh->LookupModByName(kPluginFile) : nullptr;
        if (!file || !(dh->LookupLoadedModByName(kPluginFile) || dh->LookupLoadedLightModByName(kPluginFile))) {
            logger::info("FMR: {} not loaded; natural pregnancy has nothing to stage", kPluginFile);
            return;
        }
        for (auto* q : dh->GetFormArray<RE::TESQuest>()) {
            if (q && q->GetFile(0) == file) {
                g_candidates.push_back(q);
            }
        }
        g_detected = true;
        logger::info("FMR: {} detected ({} quest(s))", kPluginFile, g_candidates.size());

        // The private event: stored, shown only to its audience (the woman herself), drawing no reactions.
        if (PublicRegisterEventSchema && PublicRegisterEvent) {
            const bool ok = PublicRegisterEventSchema(kEventType, "SNSextras: pregnancy awareness",
                "A woman privately starts to wonder whether she is with child, or becomes sure of it",
                R"json([{"name":"stage","type":0,"required":true,"description":"suspects or knows"},)json"
                R"json({"name":"msg","type":0,"required":true,"description":"What she realises"}])json",
                R"json({"recent_events":"{{msg}}","raw":"{{msg}}","compact":"{{msg}}","verbose":"{{msg}}"})json",
                R"json({"audienceStrict":true,"allowReaction":false})json");
            g_eventsReady = ok;
            logger::info("event type {} {}", kEventType, ok ? "registered" : "refused: no private pregnancy moments");
        } else {
            logger::info("SkyrimNet API without event schemas: no private pregnancy moments");
        }

        std::thread([]() {
            while (true) {
                std::this_thread::sleep_for(10s);
                if (g_worldReady.load()) {
                    if (auto* tasks = SKSE::GetTaskInterface()) {
                        tasks->AddTask(Poll);
                    }
                }
            }
        }).detach();
    }

    void SetWorldReady(bool a_ready)
    {
        g_worldReady = a_ready;
        if (a_ready) {
            HoldMarasAnnouncement();
        }
        if (!a_ready) {
            g_primed = false;
            g_seen.clear();   // game thread, as Poll
            return;
        }
        if (g_detected.load()) {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask(Poll);
            }
        }
    }

    bool Detected() { return g_detected.load(); }

    bool Reading() { return g_reading.load(); }

    bool MarasAnnouncementHidden() { return g_marasHidden.load(); }

    void ApplyMarasHold()
    {
        if (!g_maras.load() || !g_worldReady.load()) {
            return;
        }
        const bool hold = Integration::CurrentSettings().pregHoldMarasAnnouncement;
        if (hold != g_marasHidden.load()) {
            RegisterMarasFormat(hold);
        }
    }

    float PregnancyDays()
    {
        if (const float d = g_pregnancyDays.load(); d > 0.0f) {
            return d;
        }
        auto* dh = RE::TESDataHandler::GetSingleton();
        auto* global = dh ? dh->LookupForm<RE::TESGlobal>(kPregnancyDurationGlobal, kPluginFile) : nullptr;
        return global ? global->value : 0.0f;
    }

    int VariancePercent()
    {
        auto* dh = RE::TESDataHandler::GetSingleton();
        auto* on = dh ? dh->LookupForm<RE::TESGlobal>(kVarianceEnabledGlobal, kPluginFile) : nullptr;
        auto* pct = dh ? dh->LookupForm<RE::TESGlobal>(kVariancePercentGlobal, kPluginFile) : nullptr;
        return on && pct && on->value != 0.0f ? static_cast<int>(std::lround(pct->value)) : 0;
    }

    std::string StateJson(std::uint64_t a_uuid)
    {
        Facts f;
        bool tracked = false;
        if (a_uuid) {
            std::scoped_lock lock(g_lock);
            if (const auto it = g_byUuid.find(a_uuid); it != g_byUuid.end()) {
                f = it->second;
                tracked = true;
            }
        }
        json j = { { "fmr", g_detected.load() }, { "tracked", tracked } };
        if (!tracked) {
            j["pregnant"] = false;
            j["stage"] = "none";
            j["shows"] = false;
            j["recovery"] = false;
            j["cycle"] = "";
            return j.dump();
        }
        const auto s = Integration::CurrentSettings();
        const int stage = StageOf(f, s);
        const double pct = f.progress * 100.0;
        j["pregnant"] = f.pregnant;
        j["progress"] = std::round(f.progress * 100.0) / 100.0;
        j["stage"] = StageName(stage);
        j["shows"] = f.pregnant && pct >= s.pregShowsAt;
        j["moving"] = f.pregnant && pct >= std::max(50, s.pregShowsAt);   // she feels the child move
        j["heavy"] = f.pregnant && pct >= 75.0;
        j["due"] = f.pregnant && pct >= 92.0;
        j["recovery"] = f.recovery;
        j["cycle"] = f.cycle;
        j["cycleDay"] = f.cycleDay;
        j["father"] = f.father;
        j["fatherIsPlayer"] = f.fatherIsPlayer;
        return j.dump();
    }
}
