#include "Menu.h"

#include "Config.h"
#include "Integration.h"
#include "Page.h"

#include <thread>

// SNX:SMF-API: SKSE Menu Framework (Nexus 120352) draws Dear ImGui menus for SKSE plugins through its own DLL; the
// vendored header (include/smf/SKSEMenuFramework.h) finds SKSEMenuFramework.dll's exports at run time, so without that
// mod nothing here runs. The section is "SNSextras" in its menu. The settings are the page's (Config::Raw), drawn here
// with the page's wording; a change goes through Integration::ApplySettings on the game thread, as a change on the page
// does. The menu draws on the render thread, so it reads its own copy and keeps a change it has just made until the
// saved settings catch up.

#define _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
#include "SKSEMenuFramework.h"

namespace
{
    using namespace ImGuiMCP;
    using namespace std::chrono_literals;

    void OnGameThread(std::function<void()> a_fn)
    {
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(std::move(a_fn));
        }
    }

    std::mutex g_lock;
    json g_shown;                       // the settings as the menu shows them (render thread, under g_lock)
    std::uint64_t g_shownGeneration = 0;
    int g_pending = 0;                  // changes sent but not saved yet: keep g_shown as the menu changed it
    json g_modules;                     // Integration::Modules(), refreshed now and then
    std::chrono::steady_clock::time_point g_modulesAt{};

    json Shown()
    {
        std::scoped_lock lock(g_lock);
        const auto generation = Config::Generation();
        if (g_pending == 0 && (g_shown.is_null() || generation != g_shownGeneration)) {
            g_shown = Config::Raw();
            g_shownGeneration = generation;
        }
        const auto now = std::chrono::steady_clock::now();
        if (g_modules.is_null() || now - g_modulesAt > 2s) {
            g_modules = Integration::Modules();
            g_modulesAt = now;
        }
        return g_shown;
    }

    bool Available(const char* a_module)
    {
        std::scoped_lock lock(g_lock);
        return g_modules.is_object() && g_modules.contains(a_module) && g_modules[a_module].value("available", false);
    }

    std::string Needs(const char* a_module)
    {
        std::scoped_lock lock(g_lock);
        return g_modules.is_object() && g_modules.contains(a_module) ? g_modules[a_module].value("needs", std::string{}) : std::string{};
    }

    // "a.b" -> { "a": { "b": value } }, shown at once and saved on the game thread.
    void Change(const std::string& a_path, json a_value)
    {
        const auto dot = a_path.find('.');
        const auto group = a_path.substr(0, dot);
        const auto key = a_path.substr(dot + 1);
        json change = { { group, { { key, a_value } } } };
        {
            std::scoped_lock lock(g_lock);
            if (g_shown.is_object()) {
                g_shown[group][key] = a_value;
            }
            ++g_pending;
        }
        OnGameThread([change]() {
            Integration::ApplySettings(change);
            Page::Refresh();
            std::scoped_lock lock(g_lock);
            --g_pending;
        });
    }

    json Get(const json& a_s, const std::string& a_path)
    {
        const auto dot = a_path.find('.');
        const auto group = a_path.substr(0, dot);
        const auto key = a_path.substr(dot + 1);
        if (a_s.contains(group) && a_s[group].is_object() && a_s[group].contains(key)) {
            return a_s[group][key];
        }
        return {};
    }

    void Tip(const std::string& a_text)
    {
        if (!a_text.empty() && IsItemHovered()) {
            SetTooltip("%s", a_text.c_str());
        }
    }

    void Toggle(const json& a_s, const char* a_path, const char* a_label, const char* a_tip)
    {
        const auto v = Get(a_s, a_path);
        bool on = v.is_boolean() ? v.get<bool>() : false;
        if (Checkbox(a_label, &on)) {
            Change(a_path, on);
        }
        Tip(a_tip);
    }

    // Saved when let go (or a typed value entered), not on every frame of the drag.
    std::unordered_map<std::string, int> g_dragging;

    void Percent(const json& a_s, const char* a_path, const char* a_label, const char* a_tip)
    {
        const auto it = g_dragging.find(a_path);
        const auto v = Get(a_s, a_path);
        int value = it != g_dragging.end() ? it->second : (v.is_number() ? v.get<int>() : 0);
        SetNextItemWidth(260.0f);
        SliderInt(a_label, &value, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
        Tip(a_tip);
        if (IsItemDeactivatedAfterEdit()) {
            g_dragging.erase(a_path);
            Change(a_path, value);
        } else if (IsItemActive()) {
            g_dragging[a_path] = value;
        } else {
            g_dragging.erase(a_path);
        }
    }

    struct Option
    {
        const char* value;
        const char* label;
        const char* tip;
    };

    void Choice(const json& a_s, const char* a_path, const char* a_label, std::initializer_list<Option> a_options, const char* a_tip)
    {
        const auto v = Get(a_s, a_path);
        const auto current = v.is_string() ? v.get<std::string>() : std::string{};
        const char* preview = current.c_str();
        for (const auto& o : a_options) {
            if (current == o.value) preview = o.label;
        }
        SetNextItemWidth(260.0f);
        if (BeginCombo(a_label, preview)) {
            for (const auto& o : a_options) {
                if (Selectable(o.label, current == o.value)) {
                    Change(a_path, std::string(o.value));
                }
                Tip(o.tip);
            }
            EndCombo();
        }
        Tip(a_tip);
    }

    // A module's switch (greyed out when its mod is missing); returns whether its own settings apply.
    bool Module(const json& a_s, const char* a_id, const char* a_label, const char* a_tip)
    {
        const bool available = Available(a_id);
        SeparatorText(a_label);
        BeginDisabled(!available);
        const auto path = std::string("modules.") + a_id;
        const auto v = Get(a_s, path);
        bool on = available && v.is_boolean() && v.get<bool>();
        if (Checkbox((std::string("On##") + a_id).c_str(), &on)) {
            Change(path, on);
        }
        EndDisabled();
        Tip(available ? std::string(a_tip) : "Needs " + Needs(a_id) + ", which is not installed.");
        return on;
    }

    std::string VkName(int a_vk)
    {
        if (a_vk <= 0) {
            return "not set";
        }
        const auto scan = MapVirtualKeyW(static_cast<UINT>(a_vk), MAPVK_VK_TO_VSC);
        wchar_t name[64]{};
        LONG param = static_cast<LONG>(scan << 16);
        switch (a_vk) {
        case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_RCONTROL: case VK_RMENU:
            param |= 1 << 24;   // extended keys
            break;
        default:
            break;
        }
        if (scan && GetKeyNameTextW(param, name, 64) > 0) {
            return SKSE::stl::utf16_to_utf8(name).value_or(std::format("key code {}", a_vk));
        }
        return std::format("key code {}", a_vk);
    }

    void __stdcall RenderSettings()
    {
        const auto s = Shown();

        if (Button("Open the SNSextras page")) {
            // The page takes input through Magelight UI or PrismaUI: let this menu close first.
            if (auto* main = SKSEMenuFramework::GetMainWindow()) {
                main->IsOpen = false;
            }
            std::thread([]() {
                std::this_thread::sleep_for(300ms);
                OnGameThread([]() { Page::Open(); });
            }).detach();
        }
        Tip("Hair tools, the Console Script Editor, the mods SNSextras found and their versions.");
        TextDisabled("Page hotkey: %s (set on SkyrimNet's Settings > Plugins > SNSextras).", VkName(Config::SnHotkey()).c_str());

        if (Module(s, "omnisight", "OmniSight OStim scenes", "What OmniSight's scene captures say about OStim scenes nearby.")) {
            Indent();
            Toggle(s, "omnisight.ostimScenes", "Describe OStim scenes in scene captures",
                "While OStimNet reports an OStim scene the player is in, can see, or is near (about 20 m), scene captures "
                "describe the scene and its participants instead of the place alone.");
            Toggle(s, "omnisight.dedMarks", "Add DeD cum marks to those descriptions",
                "Lists where each participant has cum on them, from DeD's cum module.");
            Unindent();
        }

        if (Module(s, "dedCum", "DeD cum comments",
                "Who learns about a cum mark from Delectatio et Dominium, and when they may comment on it. With the module "
                "off, DeD behaves as it does on its own.")) {
            Indent();
            Toggle(s, "dedCum.requireSight", "Only NPCs who can see the marked person",
                "DeD tells every NPC in the cell. With this on, an NPC only learns about it, and only comments on it, while "
                "they have line of sight to that person.");
            Toggle(s, "dedCum.blockCommenterInScene", "Not while the commenting NPC is in a scene",
                "An NPC in an OStim scene of their own does not comment on someone else.");
            Toggle(s, "dedCum.blockMarkedInScene", "Not while the marked person is in a scene", "Nobody comments on someone mid-scene.");
            Choice(s, "dedCum.ambientCue", "DeD's ambient cue in prompts",
                { { "latest", "Latest only", "Only the newest cue appears, in the scene context, for under a minute. Never stored, so it cannot pile up." },
                    { "hidden", "Hidden", "Never shown. The sight-gated facts in each character's bio carry it instead." },
                    { "ded", "As DeD", "Every cue is stored in the event history, as DeD does on its own." } },
                "DeD posts \"nearby characters notice that ... is covered in cum\" every minute while anyone is marked. Applies at once.");
            Unindent();
        }

        if (Module(s, "pregnancy", "Natural pregnancy",
                "With Fertility Mode Reloaded, a woman notices her pregnancy in stages, and others only once it shows. With "
                "the module off, she knows at once and the father is named, as SeverActions and M.A.R.A.S have it.")) {
            Indent();
            TextDisabled("When things happen (%% of the pregnancy, from conception):");
            Percent(s, "pregnancy.signsAt", "First signs",
                "Something she cannot explain yet: tiredness, queasiness, a late period that could be anything.");
            Percent(s, "pregnancy.suspectAt", "She wonders",
                "The signs add up and she starts to wonder whether she is with child. Never before First signs.");
            Percent(s, "pregnancy.knowsAt", "She knows",
                "She is sure. From here she knows she is pregnant, and what she knows of the father. Never before She wonders.");
            Percent(s, "pregnancy.showsAt", "It shows",
                "Her belly shows: others can see it, and she feels the child move from halfway on.");
            Choice(s, "pregnancy.paternity", "What she knows about the father",
                { { "suspected", "She counts back", "She thinks of the man she lay with around then, but cannot be certain if there were others." },
                    { "unnamed", "She can only guess", "No name is given; she can only work it out from whom she lay with, and when." },
                    { "named", "She knows", "The father is named outright, as SeverActions and M.A.R.A.S do." } },
                "Fertility Mode records one father per pregnancy. This decides how much of that she knows.");
            Choice(s, "pregnancy.partnerLearns", "Her partner and the father learn of it",
                { { "shows", "When it shows", "She keeps it to herself; they notice once her belly shows." },
                    { "knows", "When she knows", "She tells them as soon as she is sure." } },
                "Everyone else only notices once it shows.");
            Toggle(s, "pregnancy.thoughts", "Private thoughts at \"She wonders\" and \"She knows\"",
                "When a woman near the player reaches either point, she has a short private thought about it. Nobody else perceives it.");
            Toggle(s, "pregnancy.cycleNotes", "Cycle and recovery notes",
                "Her own bio mentions where she is in her cycle, and her recovery after a birth.");
            Toggle(s, "pregnancy.holdMarasAnnouncement", "Hold back M.A.R.A.S's conception announcement",
                "M.A.R.A.S announces a pregnancy, with the father, at the moment of conception. With this on, that "
                "announcement is not shown to anyone. Applies at once.");
            Unindent();
        }

        if (Module(s, "names", "NPC names",
                "Gets NPCs Names Distributor to name NPCs it left with their generic name, and takes NND's name back out of "
                "names other mods built from it.")) {
            Indent();
            Toggle(s, "names.notice", "Notify when a save load names NPCs",
                "After a save loads, a notification says how many NPCs around you were named.");
            Unindent();
        }

        SeparatorText("Hair");
        Toggle(s, "hair.apply", "Apply saved hair fixes", "Off leaves every NPC's hair as the game has it; the fixes stay saved. Takes effect within a few seconds.");
        Toggle(s, "hair.mouseCamera", "Move the hair camera with the mouse",
            "In hair mode, the mouse outside the panel turns (left button), moves (right button) and zooms (wheel) the camera.");

        SeparatorText("General");
        Toggle(s, "general.loadNotice", "Load notice", "Once per session, when a save loads, a notification says what SNSextras found.");
        Toggle(s, "general.pauseGame", "Pause the game while the SNSextras page is open", "Takes effect the next time the page opens.");

        Spacing();
        TextDisabled("Saved at once to SKSE/Plugins/SNSextras.json, the same settings as on the SNSextras page.");
    }
}

namespace Menu
{
    namespace
    {
        std::atomic_bool g_installed{ false };
    }

    bool WindowOpen() { return g_installed.load() && SKSEMenuFramework::IsAnyBlockingWindowOpened(); }

    void Register()
    {
        if (!SKSEMenuFramework::IsInstalled()) {
            logger::info("menu: SKSE Menu Framework is not installed; the settings are on the SNSextras page");
            return;
        }
        g_installed = true;
        SKSEMenuFramework::SetSection("SNSextras");
        SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
        logger::info("menu: settings added to SKSE Menu Framework's menu (SNSextras > Settings)");
    }
}
