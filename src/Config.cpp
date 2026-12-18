#include "Config.h"

#include "PublicAPI.h"

#include <filesystem>
#include <fstream>

namespace
{
    const std::filesystem::path kPath = "Data/SKSE/Plugins/SNSextras.json";

    std::mutex g_lock;
    json g_raw;
    std::atomic<std::uint64_t> g_generation{ 1 };

    // Defaults first, the other on top: objects merge key by key; a value only replaces one of the same JSON kind,
    // so a hand-edited file or a stray page message cannot turn a switch into text.
    void MergeInto(json& a_base, const json& a_over)
    {
        if (!a_over.is_object()) {
            return;
        }
        for (auto it = a_over.begin(); it != a_over.end(); ++it) {
            if (!a_base.contains(it.key())) {
                continue;   // unknown keys are dropped
            }
            auto& dst = a_base[it.key()];
            const auto& src = it.value();
            if (dst.is_object()) {
                MergeInto(dst, src);
            } else if (dst.is_boolean() && src.is_boolean()) {
                dst = src;
            } else if (dst.is_number() && src.is_number()) {
                dst = src;
            } else if (dst.is_string() && src.is_string()) {
                dst = src;
            }
        }
    }

    int ClampInt(const json& a_v, int a_lo, int a_hi, int a_default)
    {
        if (!a_v.is_number()) {
            return a_default;
        }
        return std::clamp(static_cast<int>(std::lround(a_v.get<double>())), a_lo, a_hi);
    }

    std::string OneOf(const json& a_v, std::initializer_list<const char*> a_allowed)
    {
        const auto v = a_v.is_string() ? a_v.get<std::string>() : std::string{};
        for (const auto* a : a_allowed) {
            if (v == a) {
                return v;
            }
        }
        return *a_allowed.begin();
    }

    // Thresholds stay in order (signs <= suspects <= knows); choices stay within their lists.
    void Normalize(json& a_s)
    {
        auto& p = a_s["pregnancy"];
        const int signs = ClampInt(p["signsAt"], 0, 100, 6);
        const int suspect = std::max(signs, ClampInt(p["suspectAt"], 0, 100, 15));
        const int knows = std::max(suspect, ClampInt(p["knowsAt"], 0, 100, 30));
        p["signsAt"] = signs;
        p["suspectAt"] = suspect;
        p["knowsAt"] = knows;
        p["showsAt"] = ClampInt(p["showsAt"], 0, 100, 45);
        p["paternity"] = OneOf(p["paternity"], { "suspected", "unnamed", "named" });
        p["partnerLearns"] = OneOf(p["partnerLearns"], { "shows", "knows" });
        a_s["dedCum"]["ambientCue"] = OneOf(a_s["dedCum"]["ambientCue"], { "latest", "hidden", "ded" });
    }

    void WriteLocked()
    {
        try {
            std::filesystem::create_directories(kPath.parent_path());
            std::ofstream out(kPath, std::ios::binary | std::ios::trunc);
            out << g_raw.dump(2, ' ', false, json::error_handler_t::replace);
        } catch (const std::exception& e) {
            logger::warn("settings: could not write {}: {}", kPath.string(), e.what());
        }
    }

    std::string SnValue(const char* a_path, const char* a_default)
    {
        if (!PublicGetPluginConfigValue) {
            return a_default;
        }
        try {
            return PublicGetPluginConfigValue(Config::kSnConfig, a_path, a_default);
        } catch (...) {
            return a_default;
        }
    }
}

namespace Config
{
    json Defaults()
    {
        return {
            // A module that is off leaves its mod's behaviour as that mod has it.
            { "modules", { { "omnisight", true }, { "dedCum", true }, { "pregnancy", true }, { "names", true } } },
            { "omnisight", { { "ostimScenes", true }, { "dedMarks", true } } },
            { "dedCum",
                { { "requireSight", true }, { "blockCommenterInScene", true }, { "blockMarkedInScene", true },
                  { "ambientCue", "latest" } } },   // latest | hidden | ded
            // Thresholds: % of Fertility Mode's pregnancy length, counted from conception.
            { "pregnancy",
                { { "signsAt", 6 }, { "suspectAt", 15 }, { "knowsAt", 30 }, { "showsAt", 45 },
                  { "paternity", "suspected" },   // suspected | unnamed | named
                  { "partnerLearns", "shows" },   // shows | knows
                  { "thoughts", true }, { "cycleNotes", true }, { "holdMarasAnnouncement", true } } },
            { "names", { { "notice", true } } },
            // apply: saved hair fixes are applied whenever their NPC is around; mouseCamera: in hair mode the mouse
            // (outside the panel) turns, moves and zooms the camera.
            { "hair", { { "apply", true }, { "mouseCamera", true } } },
            { "general", { { "loadNotice", true }, { "pauseGame", true } } },
        };
    }

    void Load()
    {
        json raw = Defaults();
        try {
            std::ifstream in(kPath, std::ios::binary);
            if (in) {
                MergeInto(raw, json::parse(in, nullptr, true, true));
                logger::info("settings: read {}", kPath.string());
            } else {
                logger::info("settings: no {} yet, using the defaults", kPath.string());
            }
        } catch (const std::exception& e) {
            logger::warn("settings: {} unreadable ({}), using the defaults", kPath.string(), e.what());
        }
        Normalize(raw);
        std::scoped_lock lock(g_lock);
        g_raw = std::move(raw);
        ++g_generation;
    }

    json Raw()
    {
        std::scoped_lock lock(g_lock);
        return g_raw.is_null() ? Defaults() : g_raw;
    }

    json Apply(const json& a_change)
    {
        std::scoped_lock lock(g_lock);
        if (g_raw.is_null()) {
            g_raw = Defaults();
        }
        MergeInto(g_raw, a_change);
        Normalize(g_raw);
        WriteLocked();
        ++g_generation;
        return g_raw;
    }

    std::uint64_t Generation() { return g_generation.load(); }

    bool SnConfigReady()
    {
        if (!PublicGetPluginConfig) {
            return false;
        }
        try {
            const auto j = json::parse(PublicGetPluginConfig(kSnConfig), nullptr, false);
            return j.is_object() && !j.empty();
        } catch (...) {
            return false;
        }
    }

    int SnHotkey()
    {
        try {
            const auto v = SnValue("page.hotkey", "0");
            std::size_t used = 0;
            const int key = static_cast<int>(std::stod(v, &used));
            return used && key > 0 && key < 512 ? key : 0;
        } catch (...) {
            return 0;
        }
    }

    std::string SnOpenSwitch() { return SnValue("page.open", "false"); }
}
