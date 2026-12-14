#include "ConsoleScripts.h"

#include <filesystem>
#include <fstream>
#include <random>

namespace
{
    const std::filesystem::path kPath = "Data/SKSE/Plugins/SNSextras_ConsoleScripts.json";
    constexpr std::size_t kMaxName = 80;
    constexpr std::size_t kMaxLine = 1000;
    constexpr std::size_t kMaxLines = 5000;
    constexpr std::size_t kMaxScripts = 500;

    std::mutex g_lock;
    json g_scripts = json::array();
    json g_lastRun = json::object();
    std::uint64_t g_runSerial = 0;

    std::string Trim(std::string a_text)
    {
        const auto first = a_text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) {
            return {};
        }
        const auto last = a_text.find_last_not_of(" \t\r\n");
        return a_text.substr(first, last - first + 1);
    }

    std::string NewId()
    {
        static std::mt19937_64 rng{ std::random_device{}() };
        return std::format("{:016x}", rng());
    }

    // A script as stored: a name, an id, and its rows (rows stay as typed, empty ones included, so editing keeps them).
    json Clean(const json& a_in, const std::string& a_id)
    {
        auto name = a_in.contains("name") && a_in["name"].is_string() ? Trim(a_in["name"].get<std::string>()) : std::string{};
        if (name.size() > kMaxName) {
            name.resize(kMaxName);
        }
        json lines = json::array();
        if (a_in.contains("lines") && a_in["lines"].is_array()) {
            for (const auto& l : a_in["lines"]) {
                if (lines.size() >= kMaxLines) {
                    break;
                }
                if (l.is_string()) {
                    auto text = l.get<std::string>();
                    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
                    std::replace(text.begin(), text.end(), '\n', ' ');
                    if (text.size() > kMaxLine) {
                        text.resize(kMaxLine);
                    }
                    lines.push_back(text);
                }
            }
        }
        return { { "id", a_id }, { "name", name.empty() ? std::string("Untitled") : name }, { "lines", lines } };
    }

    void WriteLocked()
    {
        try {
            std::filesystem::create_directories(kPath.parent_path());
            std::ofstream out(kPath, std::ios::binary | std::ios::trunc);
            out << json{ { "scripts", g_scripts } }.dump(2, ' ', false, json::error_handler_t::replace);
        } catch (const std::exception& e) {
            logger::warn("console scripts: could not write {}: {}", kPath.string(), e.what());
        }
    }

    json::iterator FindLocked(const std::string& a_id)
    {
        return std::ranges::find_if(g_scripts, [&](const json& s) { return s.value("id", "") == a_id; });
    }

    void RunCommand(const std::string& a_command, RE::TESObjectREFR* a_target)
    {
        auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
        auto* script = factory ? factory->Create() : nullptr;
        if (!script) {
            logger::warn("console scripts: could not create a script form for '{}'", a_command);
            return;
        }
        script->SetCommand(a_command);
        script->CompileAndRun(a_target);
        delete script;
    }
}

namespace ConsoleScripts
{
    void Load()
    {
        json scripts = json::array();
        try {
            std::ifstream in(kPath, std::ios::binary);
            if (in) {
                const auto j = json::parse(in, nullptr, true, true);
                if (j.is_object() && j.contains("scripts") && j["scripts"].is_array()) {
                    for (const auto& s : j["scripts"]) {
                        if (s.is_object() && scripts.size() < kMaxScripts) {
                            const auto id = s.contains("id") && s["id"].is_string() && !s["id"].get<std::string>().empty() ? s["id"].get<std::string>() : NewId();
                            scripts.push_back(Clean(s, id));
                        }
                    }
                }
            }
        } catch (const std::exception& e) {
            logger::warn("console scripts: {} unreadable ({}); starting empty", kPath.string(), e.what());
        }
        logger::info("console scripts: {} loaded", scripts.size());
        std::scoped_lock lock(g_lock);
        g_scripts = std::move(scripts);
    }

    json All()
    {
        std::scoped_lock lock(g_lock);
        return g_scripts;
    }

    std::string Save(const json& a_script)
    {
        if (!a_script.is_object()) {
            return {};
        }
        std::scoped_lock lock(g_lock);
        const auto id = a_script.contains("id") && a_script["id"].is_string() ? a_script["id"].get<std::string>() : std::string{};
        if (auto it = id.empty() ? g_scripts.end() : FindLocked(id); it != g_scripts.end()) {
            *it = Clean(a_script, id);
            WriteLocked();
            return id;
        }
        if (g_scripts.size() >= kMaxScripts) {
            return {};
        }
        const auto newId = NewId();
        g_scripts.push_back(Clean(a_script, newId));
        WriteLocked();
        return newId;
    }

    void Delete(const std::string& a_id)
    {
        std::scoped_lock lock(g_lock);
        if (auto it = FindLocked(a_id); it != g_scripts.end()) {
            g_scripts.erase(it);
            WriteLocked();
        }
    }

    void Move(const std::string& a_id, int a_by)
    {
        std::scoped_lock lock(g_lock);
        const auto it = FindLocked(a_id);
        if (it == g_scripts.end()) {
            return;
        }
        const auto from = static_cast<std::ptrdiff_t>(std::distance(g_scripts.begin(), it));
        const auto to = from + (a_by < 0 ? -1 : 1);
        if (to < 0 || to >= static_cast<std::ptrdiff_t>(g_scripts.size())) {
            return;
        }
        std::swap(g_scripts[static_cast<std::size_t>(from)], g_scripts[static_cast<std::size_t>(to)]);
        WriteLocked();
    }

    json Run(const std::string& a_id)
    {
        json script;
        {
            std::scoped_lock lock(g_lock);
            const auto it = FindLocked(a_id);
            if (it == g_scripts.end()) {
                return {};
            }
            script = *it;
        }
        const auto name = script.value("name", "");
        const auto target = RE::Console::GetSelectedRef();
        auto* console = RE::ConsoleLog::GetSingleton();
        int ran = 0, skipped = 0;
        for (const auto& line : script["lines"]) {
            const auto command = Trim(line.get<std::string>());
            if (command.empty() || command.starts_with(";") || command.starts_with("#") || command.starts_with("//")) {
                ++skipped;
                continue;
            }
            if (console) {
                console->Print("%s", (std::string("[") + name + "] " + command).c_str());
            }
            RunCommand(command, target.get());
            ++ran;
        }
        logger::info("console scripts: '{}' ran {} command(s), skipped {} row(s)", name, ran, skipped);
        std::scoped_lock lock(g_lock);
        g_lastRun = { { "id", a_id }, { "name", name }, { "ran", ran }, { "skipped", skipped }, { "serial", ++g_runSerial } };
        return g_lastRun;
    }

    json LastRun()
    {
        std::scoped_lock lock(g_lock);
        return g_lastRun;
    }
}
