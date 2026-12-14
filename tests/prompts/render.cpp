// Renders a SkyrimNet template with Inja and a mocked world (SkyrimNet, OStimNet and DeD functions).
// argv: template file, world json file, [trim]  ("trim" turns on trim_blocks + lstrip_blocks)
// World json: plugins[], player{name,UUID}, vars{} (extra top-level variables such as npc, actorUUID, render_mode),
//   actors{ "<uuid>": {name, marks[], scene} }, los[[a,b]...], nearby[uuid...], scenes[], ded_cum{uuid: obj},
//   ded_any{uuid: obj}, prompt_show{uuid: int}, register_ded (bool, default true).
#include <inja/inja.hpp>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
using json = nlohmann::json;

static std::string key(const json& v) {
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number_integer()) return std::to_string(v.get<long long>());
    if (v.is_number()) return std::to_string(static_cast<long long>(v.get<double>()));
    throw std::runtime_error("bad uuid: " + v.dump());
}

int main(int argc, char** argv) {
    std::ifstream tf(argv[1]); std::stringstream ts; ts << tf.rdbuf();
    std::ifstream wf(argv[2]); json w = json::parse(wf);
    const bool trim = argc > 3 && std::string(argv[3]) == "trim";
    inja::Environment env;
    env.set_line_statement("\x01\x01");  // SkyrimNet prompts use "## " headings, so line statements are off there
    if (trim) { env.set_trim_blocks(true); env.set_lstrip_blocks(true); }

    std::set<std::string> plugins; for (auto& p : w.value("plugins", json::array())) plugins.insert(p.get<std::string>());
    json actors = w.value("actors", json::object());
    actors[key(w["player"]["UUID"])] = json{{"name", w["player"]["name"]}, {"marks", w["player"].value("marks", json::array())},
                                           {"scene", w["player"].value("scene", false)}};
    std::set<std::pair<std::string, std::string>> los;
    for (auto& p : w.value("los", json::array())) los.insert({key(p[0]), key(p[1])});

    env.add_callback("is_plugin_loaded", 1, [&](inja::Arguments& a) -> json { return plugins.count(a.at(0)->get<std::string>()) > 0; });
    env.add_callback("to_string", 1, [](inja::Arguments& a) -> json { return key(*a.at(0)); });
    env.add_callback("contains", 2, [](inja::Arguments& a) -> json {
        for (auto& v : *a.at(0)) if (v == *a.at(1)) return true; return false; });
    env.add_callback("append", 2, [](inja::Arguments& a) -> json { json r = *a.at(0); r.push_back(*a.at(1)); return r; });
    env.add_callback("trim", 2, [](inja::Arguments& a) -> json {
        std::string s = a.at(0)->get<std::string>(), c = a.at(1)->get<std::string>();
        auto b = s.find_first_not_of(c); if (b == std::string::npos) return std::string();
        return s.substr(b, s.find_last_not_of(c) - b + 1); });
    env.add_callback("decnpc", 1, [&](inja::Arguments& a) -> json {
        auto k = key(*a.at(0)); if (!actors.contains(k)) return nullptr;
        return json{{"name", actors[k]["name"]}, {"UUID", std::stoll(k)}, {"isVirtual", false}}; });
    env.add_callback("papyrus_util", [&](inja::Arguments& a) -> json {
        const auto fn = a.at(0)->get<std::string>(); const auto k = key(*a.at(1)); const auto kk = a.at(2)->get<std::string>();
        if (fn == "GetStringList") {
            if (kk == "DeD_Cum_Locations" && actors.contains(k)) return actors[k].value("marks", json::array());
            return json::array();
        }
        if (fn == "GetIntValue") {
            if (kk == "DeD_Cum_PromptShow" && w.contains("prompt_show") && w["prompt_show"].contains(k)) return w["prompt_show"][k];
            return a.size() > 3 ? *a.at(3) : json(0);
        }
        throw std::runtime_error("papyrus_util mock: " + fn); });
    env.add_callback("get_nearby_npc_list", 1, [&](inja::Arguments& a) -> json {
        json r = json::array(); const auto src = key(*a.at(0));
        for (auto& u : w.value("nearby", json::array())) { auto k = key(u); if (k != src)
            r.push_back(json{{"UUID", std::stoll(k)}, {"name", actors[k]["name"]}, {"distance", 300}}); }
        return r; });
    env.add_callback("has_line_of_sight", 2, [&](inja::Arguments& a) -> json {
        return los.count({key(*a.at(0)), key(*a.at(1))}) > 0; });
    env.add_callback("distance_between", 2, [&](inja::Arguments& a) -> json {
        const auto t = key(*a.at(1)); return t == "104" ? 9000.0 : t == "106" ? 800.0 : 400.0; });
    env.add_callback("ostimnet_active_scenes", 1, [&](inja::Arguments&) -> json {
        return json{{"scenes", w.value("scenes", json::array())}}; });
    env.add_callback("ostimnet_actor_scene", 1, [&](inja::Arguments& a) -> json {
        auto k = key(*a.at(0));
        if (actors.contains(k) && actors[k].value("scene", false)) return json{{"scene", {{"threadID", 0}}}};
        return json{{"scene", nullptr}}; });
    env.add_callback("snsextras_state", 1, [&](inja::Arguments&) -> json {
        json st = {{"omnisightModule", true}, {"dedCumModule", true}, {"pregnancyModule", true},
                   {"omnisightScenes", true}, {"omnisightDedMarks", true}, {"cumSight", true}, {"cumAmbientCue", "latest"},
                   {"cumBlockCommenterScene", true}, {"cumBlockMarkedScene", true}, {"loadNotice", true},
                   {"pregSignsAt", 6}, {"pregSuspectAt", 15}, {"pregKnowsAt", 30}, {"pregShowsAt", 45},
                   {"pregPaternity", "suspected"}, {"pregPartnerLearns", "shows"}, {"pregThoughts", true},
                   {"pregCycleNotes", true}, {"pregHoldMarasAnnouncement", true}};
        const json overrides = w.value("settings", json::object());
        for (auto& [k, v] : overrides.items()) st[k] = v;
        return json{{"settings", st}}; });
    env.add_callback("snsextras_pregnancy", 1, [&](inja::Arguments& a) -> json {
        const auto k = key(*a.at(0));
        if (w.contains("preg") && w["preg"].contains(k)) { json r = w["preg"][k]; r["tracked"] = true; r["fmr"] = true; return r; }
        return json{{"fmr", true}, {"tracked", false}, {"pregnant", false}, {"stage", "none"}, {"shows", false}, {"recovery", false}, {"cycle", ""}}; });
    env.add_callback("ocum_description", 1, [&](inja::Arguments& a) -> json {
        const auto k = key(*a.at(0));
        return w.contains("ocum") && w["ocum"].contains(k) ? w["ocum"][k] : json(""); });
    env.add_callback("render_subcomponent", 2, [&](inja::Arguments& a) -> json {
        const auto n = a.at(0)->get<std::string>();
        return w.contains("subcomp") && w["subcomp"].contains(n) ? w["subcomp"][n] : json(""); });
    env.add_callback("ttm_is_registered", 1, [&](inja::Arguments& a) -> json {
        return w.contains("maras") && w["maras"].contains(key(*a.at(0))); });
    env.add_callback("ttm_npc_relationship_profile", 1, [&](inja::Arguments& a) -> json {
        return w["maras"][key(*a.at(0))]; });
    if (w.value("register_ded", true)) {
        env.add_callback("get_ded_cum", 1, [&](inja::Arguments& a) -> json {
            auto k = key(*a.at(0)); if (w.contains("ded_cum") && w["ded_cum"].contains(k)) return w["ded_cum"][k];
            return json{{"present", false}}; });
        env.add_callback("get_ded_cum_any", 1, [&](inja::Arguments& a) -> json {
            auto k = key(*a.at(0)); if (w.contains("ded_any") && w["ded_any"].contains(k)) return w["ded_any"][k];
            return json{{"any", false}}; });
    }
    json data = w.value("vars", json::object());
    data["player"] = json{{"name", w["player"]["name"]}, {"UUID", w["player"]["UUID"]}};
    std::string src = ts.str();  // SkyrimNet accepts {% elif %} as an alias of {% else if %}; stock Inja does not
    for (std::size_t i; (i = src.find("{% elif ")) != std::string::npos;) src.replace(i, 8, "{% else if ");
    try { std::cout << env.render(src, data); }
    catch (const std::exception& e) { std::cout << "RENDER ERROR: " << e.what(); return 2; }
}
