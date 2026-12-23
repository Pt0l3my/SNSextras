#include "Hair.h"

#include "Config.h"
#include "HairView.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <thread>

// SNX:GAME-HAIR-MESH: relies on the game's NiObject deep copy for NiSkinPartition, the SE/AE layout of
// NiSkinPartition / BSGraphics::TriShape / NiSkinInstance (lock at 0x60), BSDynamicTriShape's dynamic data, and head
// parts being named after their editor IDs inside the face node (CommonLib's Actor::GetHeadPartObject does the same).
// The drawn pose is skinned on the CPU as the game does it: per-vertex bone weights (four halves) and indices (four
// bytes) at the descriptor's VA_SKINNING offset, indices through the partition's bone list, each bone's world transform
// times NiSkinData's skin-to-bone transform. A BSDynamicTriShape is drawn from its dynamic array only when its
// partition's vertex description has a dynamic vertex size (bits 4-7); otherwise from the partition, like a static mesh.

namespace
{
    namespace W = REX::W32;

    const std::filesystem::path kPath = "Data/SKSE/Plugins/SNSextras_Hair.json";

    // ------------------------------------------------------------------------------------------- half floats

    float HalfToFloat(std::uint16_t a_h)
    {
        const std::uint32_t sign = (a_h & 0x8000u) << 16;
        std::uint32_t exp = (a_h >> 10) & 0x1Fu;
        std::uint32_t mant = a_h & 0x3FFu;
        std::uint32_t bits;
        if (exp == 0) {
            if (mant == 0) {
                bits = sign;
            } else {
                exp = 127 - 15 + 1;
                while ((mant & 0x400u) == 0) {
                    mant <<= 1;
                    --exp;
                }
                mant &= 0x3FFu;
                bits = sign | (exp << 23) | (mant << 13);
            }
        } else if (exp == 31) {
            bits = sign | 0x7F800000u | (mant << 13);
        } else {
            bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
        }
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    }

    std::uint16_t FloatToHalf(float a_f)
    {
        std::uint32_t bits;
        std::memcpy(&bits, &a_f, sizeof(bits));
        const std::uint32_t sign = (bits >> 16) & 0x8000u;
        const std::int32_t exp = static_cast<std::int32_t>((bits >> 23) & 0xFFu) - 127 + 15;
        std::uint32_t mant = bits & 0x7FFFFFu;
        if (exp <= 0) {
            if (exp < -10) {
                return static_cast<std::uint16_t>(sign);
            }
            mant |= 0x800000u;
            const auto shift = static_cast<std::uint32_t>(14 - exp);
            std::uint32_t half = mant >> shift;
            if ((mant >> (shift - 1)) & 1u) {
                ++half;
            }
            return static_cast<std::uint16_t>(sign | half);
        }
        if (exp >= 31) {
            return static_cast<std::uint16_t>(sign | 0x7C00u);
        }
        std::uint32_t half = sign | (static_cast<std::uint32_t>(exp) << 10) | (mant >> 13);
        if (mant & 0x1000u) {
            ++half;   // round to nearest
        }
        return static_cast<std::uint16_t>(half);
    }

    // ------------------------------------------------------------------------------------------- saved bends

    std::mutex g_lock;
    // NPC key -> { name, looks: { <look key> -> { bend..., look: <name> } } }. A look is what the NPC wears on the head
    // ("" = nothing, her own hair), so the hair under a hood and the hair without it each keep their own fix. An entry
    // saved before looks (the bend's values at its top level) counts as look "*": any look that has none of its own.
    json g_saved = json::object();

    float Num(const json& a_j, const char* a_key, float a_def, float a_lo, float a_hi)
    {
        const auto it = a_j.find(a_key);
        if (it == a_j.end() || !it->is_number()) {
            return a_def;
        }
        const float v = it->get<float>();
        return std::isfinite(v) ? std::clamp(v, a_lo, a_hi) : a_def;
    }

    Hair::Bend FromJson(const json& a_j)
    {
        Hair::Bend b;
        if (!a_j.is_object()) {
            return b;
        }
        b.front = Num(a_j, "front", 0.0f, -30.0f, 30.0f);
        b.side = Num(a_j, "side", 0.0f, -30.0f, 30.0f);
        b.lift = Num(a_j, "lift", 0.0f, -20.0f, 20.0f);
        b.spread = Num(a_j, "spread", 0.0f, -20.0f, 20.0f);
        b.curveUp = Num(a_j, "curveUp", 0.0f, -20.0f, 20.0f);
        b.curveOut = Num(a_j, "curveOut", 0.0f, -20.0f, 20.0f);
        b.start = Num(a_j, "start", 40.0f, 5.0f, 95.0f);
        b.blend = Num(a_j, "blend", 8.0f, 1.0f, 40.0f);
        const auto strands = a_j.value("strands", std::string("front"));
        b.strands = (strands == "back" || strands == "all") ? strands : "front";
        b.meshesChosen = a_j.value("meshesChosen", false);
        if (const auto it = a_j.find("meshes"); it != a_j.end() && it->is_array()) {
            for (const auto& m : *it) {
                if (m.is_string() && b.meshes.size() < 64) {
                    b.meshes.push_back(m.get<std::string>());
                }
            }
            std::sort(b.meshes.begin(), b.meshes.end());
            b.meshes.erase(std::unique(b.meshes.begin(), b.meshes.end()), b.meshes.end());
        }
        return b;
    }

    json ToJson(const Hair::Bend& a_b)
    {
        // Two decimals, as the page has them: a float such as 0.9 would otherwise come back as 0.8999999761581421, and the
        // page would never see its own values as saved.
        const auto r = [](float a_v) { return std::round(static_cast<double>(a_v) * 100.0) / 100.0; };
        return { { "front", r(a_b.front) }, { "side", r(a_b.side) }, { "lift", r(a_b.lift) }, { "spread", r(a_b.spread) },
            { "curveUp", r(a_b.curveUp) }, { "curveOut", r(a_b.curveOut) }, { "start", r(a_b.start) }, { "blend", r(a_b.blend) },
            { "strands", a_b.strands }, { "meshes", a_b.meshes }, { "meshesChosen", a_b.meshesChosen } };
    }

    bool IsZero(const Hair::Bend& a_b)
    {
        return a_b.front == 0.0f && a_b.side == 0.0f && a_b.lift == 0.0f && a_b.spread == 0.0f && a_b.curveUp == 0.0f && a_b.curveOut == 0.0f;
    }

    void WriteSaved()
    {
        try {
            std::ofstream out(kPath, std::ios::binary | std::ios::trunc);
            std::scoped_lock lock(g_lock);
            out << json{ { "npcs", g_saved } }.dump(2, ' ', false, json::error_handler_t::replace);
        } catch (const std::exception& e) {
            logger::warn("hair: could not write {}: {}", kPath.string(), e.what());
        }
    }

    // A placed NPC's key: its plugin and local form ID (stable across load orders); a runtime-created one (FF) only
    // by its form ID, which lasts as long as the game keeps that reference.
    std::string KeyOf(RE::Actor* a_actor)
    {
        const auto id = a_actor->GetFormID();
        if ((id >> 24) == 0xFF) {
            return std::format("FF|{:08X}", id);
        }
        if (const auto* file = a_actor->GetFile(0)) {
            const auto local = file->IsLight() ? (id & 0xFFFu) : (id & 0xFFFFFFu);
            return std::format("{}|{:06X}", file->GetFilename(), local);
        }
        return std::format("?|{:08X}", id);
    }

    std::string FormKey(RE::TESForm* a_form)
    {
        const auto id = a_form->GetFormID();
        if ((id >> 24) == 0xFF) {
            return std::format("FF|{:08X}", id);
        }
        if (const auto* file = a_form->GetFile(0)) {
            const auto local = file->IsLight() ? (id & 0xFFFu) : (id & 0xFFFFFFu);
            return std::format("{}|{:06X}", file->GetFilename(), local);
        }
        return std::format("?|{:08X}", id);
    }

    // What the NPC wears on the head (head, hair, long hair, circlet and ears slots).
    std::vector<RE::TESObjectARMO*> HeadGear(RE::Actor* a_actor)
    {
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        static constexpr Slot kSlots[]{ Slot::kHead, Slot::kHair, Slot::kLongHair, Slot::kCirclet, Slot::kEars };
        std::vector<RE::TESObjectARMO*> armors;
        for (const auto slot : kSlots) {
            if (auto* armor = a_actor->GetWornArmor(slot, true); armor && std::find(armors.begin(), armors.end(), armor) == armors.end()) {
                armors.push_back(armor);
            }
        }
        return armors;
    }

    struct Look
    {
        std::string key;    // the head gear's form keys, sorted and joined with "+"; "" for nothing on the head
        std::string name;   // for the page and the log
    };

    Look LookOf(RE::Actor* a_actor)
    {
        std::vector<std::pair<std::string, std::string>> items;
        for (auto* armor : HeadGear(a_actor)) {
            const char* n = armor->GetName();
            items.emplace_back(FormKey(armor), n && *n ? n : std::format("{:08X}", armor->GetFormID()));
        }
        std::sort(items.begin(), items.end());
        Look look;
        for (const auto& [key, name] : items) {
            look.key += (look.key.empty() ? "" : "+") + key;
            look.name += (look.name.empty() ? "" : ", ") + name;
        }
        if (look.name.empty()) {
            look.name = "own hair (nothing on the head)";
        }
        return look;
    }

    // The bend saved for one look of an entry: its own, else the entry's pre-look bend (if any). g_lock held.
    const json* LookBend(const json& a_entry, const std::string& a_look, bool a_fallback = true)
    {
        if (const auto looks = a_entry.find("looks"); looks != a_entry.end() && looks->is_object()) {
            if (const auto it = looks->find(a_look); it != looks->end() && it->is_object()) {
                return &*it;
            }
            if (const auto any = looks->find("*"); a_fallback && any != looks->end() && any->is_object()) {
                return &*any;
            }
            return nullptr;
        }
        return a_fallback && a_entry.contains("front") ? &a_entry : nullptr;   // saved before looks
    }

    RE::Actor* ActorOfKey(const std::string& a_key)
    {
        const auto bar = a_key.find('|');
        if (bar == std::string::npos) {
            return nullptr;
        }
        const auto plugin = a_key.substr(0, bar);
        std::uint32_t id = 0;
        try {
            id = static_cast<std::uint32_t>(std::stoul(a_key.substr(bar + 1), nullptr, 16));
        } catch (...) {
            return nullptr;
        }
        if (plugin == "FF") {
            return RE::TESForm::LookupByID<RE::Actor>(id);
        }
        auto* dh = RE::TESDataHandler::GetSingleton();
        return dh ? dh->LookupForm<RE::Actor>(id, plugin) : nullptr;
    }

    // ------------------------------------------------------------------------------------------- the meshes

    // A face-morphed mesh (BSDynamicTriShape) carries its base shape as "FOD" extra data; the face node rebuilds the
    // vertex array from it plus the morphs (expressions, chargen), so a bend that is to stay goes into both. RaceMenu's
    // sculpting edits the same data. Each loaded NPC has its own copy.
    class FaceGenBase : public RE::NiExtraData
    {
    public:
        RE::NiPoint3* vertexData;         // 18
        std::uint32_t modelVertexCount;   // 20
        std::uint32_t vertexCount;        // 24
    };

    FaceGenBase* FindFaceGenBase(RE::BSGeometry* a_geo)
    {
        static const RE::BSFixedString kFOD{ "FOD" };
        auto* extra = a_geo ? a_geo->GetExtraData(kFOD) : nullptr;
        if (!extra) {
            return nullptr;
        }
        static REL::Relocation<const RE::NiRTTI*> rtti{ RE::NiRTTI_BSFaceGenBaseMorphExtraData };
        return extra->GetRTTI() == rtti.get() ? static_cast<FaceGenBase*>(extra) : nullptr;
    }

    struct Shape
    {
        std::string name;
        bool dynamic = false;
        RE::NiPointer<RE::BSGeometry> geometry;
        RE::NiPointer<RE::NiSkinInstance> skin;
        RE::NiPointer<RE::NiSkinPartition> original;   // the shared partition, put back on reset
        RE::NiPointer<RE::NiSkinPartition> copy;       // this NPC's own partition
        W::ID3D11Buffer* buffer = nullptr;             // the copy's dynamic vertex buffer (owned by its partitions)
        std::vector<std::uint8_t> origBytes;           // original vertices (static: raw vertex data; dynamic: float4s)
        std::uint32_t count = 0, stride = 0, posOffset = 0;
        bool full = true;
        RE::NiTransform toActor;                       // this mesh's skin space -> the NPC's own space (+Y front, +Z up)
        RE::NiTransform fromActor;                     // the inverse, for the offsets
        std::vector<std::uint8_t> lastWritten;         // what the last logged write put there, for the check after it
        RE::NiPointer<RE::NiExtraData> fod;            // dynamic: its morph base, when it has one of the same size
        std::vector<RE::NiPoint3> fodOrig;             // the morph base as it was
        // Where the game draws each vertex now, in the NPC's own space (not turned round), and the matrix that turns an
        // offset there into the mesh's own space through the bones that carry the vertex (see CapturePose).
        std::vector<RE::NiPoint3> posed;
        std::vector<RE::NiMatrix3> posedBack;
        bool posedOk = false;
    };

    struct WriteStats
    {
        std::uint32_t moved = 0;
        float maxMove = 0.0f;
        std::string result;
    };

    // Measured over all of a hairstyle's meshes together, in the NPC's own space, so a hairstyle split into several
    // meshes (main hair, front strands, extra parts) bends as one.
    struct Edited
    {
        RE::ActorHandle actor;
        std::vector<Shape> shapes;
        float hMin = 0.0f, hMax = 0.0f;     // height range of all the hair
        float fCenter = 0.0f, sCenter = 0.0f;   // the head's centre (front/back, sideways), from the scalp
        float fBand = 1.0f;                 // width of the soft edge between front and back strands
        bool flip = false;                  // the NPC's 3D turned out to face -Y: its space is turned round
        bool poseStale = false;             // read the drawn pose again before the next write (a new editing session)
    };

    std::unordered_map<RE::FormID, Edited> g_edited;   // game thread
    std::unordered_map<RE::FormID, std::vector<const void*>> g_failed;   // game thread: meshes that could not be prepared
    std::unordered_map<RE::FormID, std::string> g_listed;                // game thread: the mesh list last logged, per NPC
    std::unordered_map<RE::FormID, std::string> g_listedMore;            // game thread: the same for the rest of the NPC

    struct Target
    {
        RE::ActorHandle handle;
        Hair::Bend current;
        bool previewing = false;
    };
    Target g_target;   // game thread

    void CollectGeometry(RE::NiAVObject* a_obj, std::vector<RE::BSGeometry*>& a_out)
    {
        if (!a_obj) {
            return;
        }
        if (auto* geo = a_obj->AsGeometry()) {
            if (std::find(a_out.begin(), a_out.end(), geo) == a_out.end()) {
                a_out.push_back(geo);
            }
            return;
        }
        if (auto* node = a_obj->AsNode()) {
            for (auto& child : node->GetChildren()) {
                CollectGeometry(child.get(), a_out);
            }
        }
    }

    // Every mesh of the NPC's hairstyle: the hair head part and all its extra parts (whatever type the hairstyle
    // gives them), found by editor ID in the face node, as the game names them. A part that came in as a node with
    // several meshes contributes all of them, and so does every object of that name.
    std::vector<RE::BSGeometry*> HairGeometries(RE::Actor* a_actor)
    {
        std::vector<RE::BSGeometry*> out;
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        auto* face = a_actor ? a_actor->GetFaceNodeSkinned() : nullptr;
        auto* hair = npc ? npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kHair) : nullptr;
        if (!face || !hair) {
            return out;
        }
        std::vector<std::string> names;
        std::function<void(RE::BGSHeadPart*)> addPart = [&](RE::BGSHeadPart* a_part) {
            if (!a_part || a_part->formEditorID.empty()) {
                return;
            }
            const std::string name = a_part->formEditorID.c_str();
            if (std::find(names.begin(), names.end(), name) != names.end()) {
                return;
            }
            names.push_back(name);
            for (auto* extra : a_part->extraParts) {
                addPart(extra);
            }
        };
        addPart(hair);
        std::function<void(RE::NiAVObject*)> walk = [&](RE::NiAVObject* a_obj) {
            if (!a_obj) {
                return;
            }
            const std::string_view name = a_obj->name.c_str();
            if (std::find(names.begin(), names.end(), name) != names.end()) {
                CollectGeometry(a_obj, out);
                return;
            }
            if (auto* node = a_obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    walk(child.get());
                }
            }
        };
        for (auto& child : face->GetChildren()) {
            walk(child.get());
        }
        return out;
    }

    bool IsHidden(RE::NiAVObject* a_obj)
    {
        for (auto* o = a_obj; o; o = o->parent) {
            if (o->GetAppCulled()) {
                return true;
            }
        }
        return false;
    }

    // A mesh the bend can go on: the hair head part's meshes, and the meshes of what the NPC wears on the head (a hood
    // or wig that takes the hair slot hides the hair head part, and the hair seen is then part of that item).
    struct Candidate
    {
        std::string key;     // "hair:<mesh>", "worn:<mesh>" or "more:<owner>: <mesh>", as saved
        std::string label;
        RE::BSGeometry* geo = nullptr;
        bool hairPart = false;
        bool hidden = false;
        bool more = false;   // found by the scan of the whole NPC, not as hair or head gear
        std::string group;   // its pack on the page: the hairstyle, the worn item, a part of the NPC
    };

    // Meshes hidden from the page to find out which strands belong to which mesh; shown again when hair mode ends.
    struct TestHidden
    {
        RE::NiPointer<RE::NiAVObject> obj;
        bool wasCulled = false;
    };
    std::vector<TestHidden> g_testHidden;   // game thread

    bool TestHiddenNow(RE::NiAVObject* a_obj)
    {
        return std::any_of(g_testHidden.begin(), g_testHidden.end(), [&](const TestHidden& t) { return t.obj.get() == a_obj; });
    }

    // The game draws a mesh's positions from its dynamic array only when its skin partition's vertex description gives
    // a dynamic vertex size (bits 4-7). A BSDynamicTriShape without one (most hair head parts) is drawn from its
    // partition like any other skinned mesh: writing its dynamic array changes nothing on screen.
    std::uint32_t DynamicNibble(RE::BSGeometry* a_geo)
    {
        auto* skin = a_geo ? a_geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
        auto* part = skin ? skin->skinPartition.get() : nullptr;
        if (!part || part->numPartitions == 0) {
            return 0;
        }
        std::uint64_t bits = 0;
        std::memcpy(&bits, &part->partitions[0].vertexDesc, sizeof(bits));
        return static_cast<std::uint32_t>((bits >> 4) & 0xF);
    }

    bool DrawnFromDynamic(RE::BSGeometry* a_geo)
    {
        auto* dyn = a_geo ? a_geo->AsDynamicTriShape() : nullptr;
        return dyn && dyn->GetDynamicTrishapeRuntimeData().dynamicData && DynamicNibble(a_geo) != 0;
    }

    // A dynamic shape's vertex count: the shape's own, else its partition's. The runtime field CommonLib calls
    // "dataSize" holds bytes on some game versions and the count on others, so it only has to fit either.
    std::uint32_t DynamicCount(RE::BSDynamicTriShape* a_dyn)
    {
        std::uint32_t n = a_dyn->GetTrishapeRuntimeData().vertexCount;
        if (n == 0) {
            auto* skin = a_dyn->GetGeometryRuntimeData().skinInstance.get();
            auto* part = skin ? skin->skinPartition.get() : nullptr;
            n = part ? part->vertexCount : 0;
        }
        if (n == 0) {
            n = a_dyn->GetDynamicTrishapeRuntimeData().dataSize / 16;
        }
        const auto size = a_dyn->GetDynamicTrishapeRuntimeData().dataSize;
        if (size != 0 && size != n && size < n * 16) {
            return 0;   // neither a count nor enough bytes for it
        }
        return n;
    }

    // The game names the node of a worn item's model "<item> (<item form ID>)[<n>]/<addon> (<addon form ID>) [<weight>%]",
    // and can build one model per slot the item covers ([0], [1], ...): a hood in the head and hair slots is there
    // twice, both drawn. Actor::VisitArmorAddon finds only the first, so every copy is looked up by its form IDs.
    void CollectAddonCopies(RE::NiAVObject* a_root, RE::TESObjectARMO* a_armor, RE::TESObjectARMA* a_addon, std::vector<RE::BSGeometry*>& a_out)
    {
        const auto item = std::format("({:08X})[", a_armor->GetFormID());
        const auto addon = std::format("({:08X})", a_addon->GetFormID());
        std::function<void(RE::NiAVObject*)> walk = [&](RE::NiAVObject* a_obj) {
            if (!a_obj) {
                return;
            }
            const std::string_view name = a_obj->name.c_str() ? a_obj->name.c_str() : "";
            if (const auto at = name.find(item); at != std::string_view::npos && name.find(addon, at + item.size()) != std::string_view::npos) {
                CollectGeometry(a_obj, a_out);
                return;
            }
            if (auto* node = a_obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    walk(child.get());
                }
            }
        };
        walk(a_root);
    }

    // The worn item a node of that kind belongs to, by the form ID in its name (empty when it is not such a node).
    std::string ItemOfNode(std::string_view a_name)
    {
        for (auto at = a_name.find('('); at != std::string_view::npos; at = a_name.find('(', at + 1)) {
            if (at + 11 > a_name.size() || a_name[at + 9] != ')' || a_name[at + 10] != '[') {
                continue;
            }
            std::uint32_t id = 0;
            const auto hex = a_name.substr(at + 1, 8);
            if (std::from_chars(hex.data(), hex.data() + hex.size(), id, 16).ec != std::errc{}) {
                continue;
            }
            if (auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(id)) {
                const char* n = armor->GetName();
                return n && *n ? n : std::format("{:08X}", id);
            }
        }
        return {};
    }

    // Whether a bend names a mesh from the scan of the whole NPC (only then is that scan needed to apply it).
    bool NamesMore(const Hair::Bend& a_b)
    {
        if (!a_b.meshesChosen && a_b.meshes.empty()) {
            return true;   // the default ticks meshes named "hair" anywhere on the NPC
        }
        return std::any_of(a_b.meshes.begin(), a_b.meshes.end(), [](const std::string& k) { return k.starts_with("more:"); });
    }

    // A mesh with "hair" in its name (any case): ticked by default with the hairstyle ("HoodHair", a hairline).
    bool NamedHair(const std::string& a_label)
    {
        std::string lower = a_label;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return lower.find("hair") != std::string::npos;
    }

    // The copy index of a worn item's model a mesh sits in ("[<n>]" after the item's form ID in a node above it), or -1.
    int CopyOf(RE::NiAVObject* a_obj)
    {
        for (auto* p = a_obj; p; p = p->parent) {
            const std::string_view name = p->name.c_str() ? p->name.c_str() : "";
            for (auto at = name.find(")["); at != std::string_view::npos; at = name.find(")[", at + 1)) {
                int n = -1;
                const auto* first = name.data() + at + 2;
                const auto* last = name.data() + name.size();
                if (std::from_chars(first, last, n).ec == std::errc{} && at >= 9 && name[at - 9] == '(') {
                    return n;
                }
            }
        }
        return -1;
    }

    // One pack of meshes (the hairstyle, a worn item, a part of the NPC). A name that is there more than once (the
    // copies of a model the game builds once per slot) gets a row per copy: "<name>@<copy>". An older saved key
    // without the copy still means every copy (see Selected).
    void AddPack(std::vector<Candidate>& a_out, const std::string& a_prefix, const std::string& a_group,
        const std::vector<RE::BSGeometry*>& a_geos, bool a_hair, bool a_more)
    {
        std::vector<std::pair<RE::BSGeometry*, int>> geos;
        for (auto* geo : a_geos) {
            if (std::none_of(a_out.begin(), a_out.end(), [&](const Candidate& c) { return c.geo == geo; }) &&
                std::none_of(geos.begin(), geos.end(), [&](const auto& g) { return g.first == geo; })) {
                geos.emplace_back(geo, CopyOf(geo));
            }
        }
        std::stable_sort(geos.begin(), geos.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
        std::vector<Candidate> pack;
        for (std::size_t i = 0; i < geos.size(); ++i) {
            auto* geo = geos[i].first;
            const std::string name = geo->name.c_str() ? geo->name.c_str() : "";
            const std::string base = a_prefix + name;
            std::size_t copies = 0, nth = 0;
            for (std::size_t j = 0; j < geos.size(); ++j) {
                if (name == (geos[j].first->name.c_str() ? geos[j].first->name.c_str() : "")) {
                    ++copies;
                    nth += j < i ? 1 : 0;
                }
            }
            Candidate c;
            c.geo = geo;
            c.hairPart = a_hair;
            c.more = a_more;
            c.hidden = IsHidden(geo);
            c.group = a_group;
            if (copies > 1) {
                const int copy = geos[i].second >= 0 ? geos[i].second : static_cast<int>(nth);
                c.key = std::format("{}@{}", base, copy);
                c.label = std::format("{} (copy {})", name, nth + 1);
            } else {
                c.key = base;
                c.label = name;
            }
            for (int n = 2; std::any_of(a_out.begin(), a_out.end(), [&](const Candidate& x) { return x.key == c.key; }) ||
                            std::any_of(pack.begin(), pack.end(), [&](const Candidate& x) { return x.key == c.key; });
                 ++n) {
                c.key = std::format("{} #{}", base, n);   // the same name in two packs, or twice without copy indices
            }
            pack.push_back(std::move(c));
        }
        a_out.insert(a_out.end(), pack.begin(), pack.end());
    }

    std::string ItemName(RE::TESObjectARMO* a_armor)
    {
        const char* n = a_armor->GetName();
        return n && *n ? n : std::format("{:08X}", a_armor->GetFormID());
    }

    // Every mesh of one worn item: each addon's model as the game's lookup finds it, and every other copy of it.
    std::vector<RE::BSGeometry*> ItemGeometry(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
    {
        std::vector<RE::BSGeometry*> geos;
        for (auto* addon : a_armor->armorAddons) {
            if (!addon) {
                continue;
            }
            a_actor->VisitArmorAddon(a_armor, addon, [&](bool a_firstPerson, RE::NiAVObject& a_obj) {
                if (!a_firstPerson) {
                    CollectGeometry(&a_obj, geos);
                }
            });
            CollectAddonCopies(a_actor->Get3D(false), a_armor, addon, geos);
        }
        return geos;
    }

    // The meshes the page lists, in packs: the hairstyle, each item worn on the head, and (a_all) every other skinned
    // mesh on the NPC, packed by the worn item it belongs to (any slot) or the part of the NPC it hangs under.
    std::vector<Candidate> Candidates(RE::Actor* a_actor, bool a_all)
    {
        std::vector<Candidate> out;
        AddPack(out, "hair:", "Hairstyle", HairGeometries(a_actor), true, false);
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        static constexpr Slot kSlots[]{ Slot::kHead, Slot::kHair, Slot::kLongHair, Slot::kCirclet, Slot::kEars };
        std::vector<RE::TESObjectARMO*> armors;
        for (const auto slot : kSlots) {
            if (auto* armor = a_actor->GetWornArmor(slot, true); armor && std::find(armors.begin(), armors.end(), armor) == armors.end()) {
                armors.push_back(armor);
            }
        }
        for (auto* armor : armors) {
            AddPack(out, "worn:", ItemName(armor), ItemGeometry(a_actor, armor), false, false);
        }
        if (!a_all) {
            return out;
        }

        // Everything else that is skinned.
        std::vector<RE::TESObjectARMO*> allWorn;
        for (std::uint32_t bit = 0; bit < 32; ++bit) {
            const auto slot = static_cast<Slot>(1u << bit);
            if (auto* armor = a_actor->GetWornArmor(slot, true);
                armor && std::find(armors.begin(), armors.end(), armor) == armors.end() && std::find(allWorn.begin(), allWorn.end(), armor) == allWorn.end()) {
                allWorn.push_back(armor);
            }
        }
        std::vector<std::pair<std::string, std::vector<RE::BSGeometry*>>> packs;
        auto packOf = [&](const std::string& a_name) -> std::vector<RE::BSGeometry*>& {
            for (auto& [name, geos] : packs) {
                if (name == a_name) {
                    return geos;
                }
            }
            return packs.emplace_back(a_name, std::vector<RE::BSGeometry*>{}).second;
        };
        std::vector<RE::BSGeometry*> claimed;
        for (auto* armor : allWorn) {
            for (auto* geo : ItemGeometry(a_actor, armor)) {
                if (geo->GetGeometryRuntimeData().skinInstance) {
                    packOf(ItemName(armor)).push_back(geo);
                    claimed.push_back(geo);
                }
            }
        }
        std::vector<RE::BSGeometry*> everything;
        std::function<void(RE::NiAVObject*)> walk = [&](RE::NiAVObject* a_obj) {
            if (!a_obj || everything.size() >= 400) {
                return;
            }
            if (auto* geo = a_obj->AsGeometry()) {
                everything.push_back(geo);
                return;
            }
            if (auto* node = a_obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    walk(child.get());
                }
            }
        };
        walk(a_actor->Get3D(false));
        for (auto* geo : everything) {
            if (!geo->GetGeometryRuntimeData().skinInstance || std::find(claimed.begin(), claimed.end(), geo) != claimed.end() ||
                std::any_of(out.begin(), out.end(), [&](const Candidate& c) { return c.geo == geo; })) {
                continue;   // not skinned (nothing to bend), or already in a pack
            }
            std::string from;
            for (auto* p = geo->parent; p && from.empty(); p = p->parent) {
                from = ItemOfNode(p->name.c_str() ? p->name.c_str() : "");   // a copy of a worn item's model
            }
            for (auto* p = geo->parent; p && from.empty(); p = p->parent) {
                const std::string_view n = p->name.c_str() ? p->name.c_str() : "";
                if (n.starts_with("BSFaceGenNiNode")) {
                    from = "Face";
                } else if (n.starts_with("NPC Root") || n == "NPC") {
                    from = "Body";
                } else if (!n.empty()) {
                    from = n;
                }
            }
            packOf(from.empty() ? std::string("NPC") : from).push_back(geo);
        }
        std::sort(packs.begin(), packs.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [name, geos] : packs) {
            AddPack(out, "more:" + name + ": ", name, geos, false, true);
        }
        return out;
    }

    // The meshes a bend goes on: the ones the user chose (possibly none), or, with no choice made, the hair head part's
    // meshes that show (all of them when none shows).
    std::vector<RE::BSGeometry*> Selected(const std::vector<Candidate>& a_cands, const Hair::Bend& a_b)
    {
        std::vector<RE::BSGeometry*> out;
        if (a_b.meshesChosen || !a_b.meshes.empty()) {   // the user's own choice, which may be none at all
            for (const auto& c : a_cands) {
                const auto at = c.key.rfind('@');   // "<key>@<copy>": a key saved before copies had rows means every copy
                if (std::binary_search(a_b.meshes.begin(), a_b.meshes.end(), c.key) ||
                    (at != std::string::npos && std::binary_search(a_b.meshes.begin(), a_b.meshes.end(), c.key.substr(0, at)))) {
                    out.push_back(c.geo);
                }
            }
            return out;
        }
        // Nothing chosen: the hairstyle that shows, and every shown mesh with "hair" in its name.
        for (const auto& c : a_cands) {
            if ((c.hairPart || NamedHair(c.label)) && !c.hidden) {
                out.push_back(c.geo);
            }
        }
        if (out.empty()) {
            for (const auto& c : a_cands) {
                if (c.hairPart) {
                    out.push_back(c.geo);
                }
            }
        }
        return out;
    }

    void LogCandidates(RE::Actor* a_actor, const std::vector<Candidate>& a_cands)
    {
        std::string line, others;
        for (const auto& c : a_cands) {
            auto& to = c.more ? others : line;
            to += std::format("{}'{}: {}'{}", to.empty() ? "" : ", ", c.group, c.label,
                c.more ? (c.hidden ? " (hidden)" : "") : std::format(" ({}{})", c.hairPart ? "hair" : "worn", c.hidden ? ", hidden" : ""));
        }
        auto& last = g_listed[a_actor->GetFormID()];
        if (line != last) {
            last = line;
            logger::info("hair: [{:08X}] meshes: {}", a_actor->GetFormID(), line.empty() ? "none" : line);
        }
        if (!others.empty()) {   // only when the whole NPC was scanned
            auto& lastMore = g_listedMore[a_actor->GetFormID()];
            if (others != lastMore) {
                lastMore = others;
                logger::info("hair: [{:08X}] every other skinned mesh on the NPC: {}", a_actor->GetFormID(), others);
            }
        }
    }

    // CommonLib only forward-declares the buffer type the partitions hold; it is the Direct3D 11 buffer.
    W::ID3D11Buffer* AsD3D(RE::ID3D11Buffer* a_buffer) { return reinterpret_cast<W::ID3D11Buffer*>(a_buffer); }
    RE::ID3D11Buffer* AsRE(W::ID3D11Buffer* a_buffer) { return reinterpret_cast<RE::ID3D11Buffer*>(a_buffer); }

    W::CRITICAL_SECTION* SkinLock(RE::NiSkinInstance* a_skin)
    {
        // The skin instance's lock (SE/AE only; there is none in VR, which SNSextras does not target).
        return REL::Module::IsVR() ? nullptr : reinterpret_cast<W::CRITICAL_SECTION*>(reinterpret_cast<std::uintptr_t>(a_skin) + 0x60);
    }

    RE::NiPoint3 Normalized(const RE::NiPoint3& a_v)
    {
        const float len = std::sqrt(a_v.x * a_v.x + a_v.y * a_v.y + a_v.z * a_v.z);
        return len > 1e-6f ? RE::NiPoint3{ a_v.x / len, a_v.y / len, a_v.z / len } : a_v;
    }

    float Dot(const RE::NiPoint3& a, const RE::NiPoint3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    // Skin space -> the NPC's own space: skin -> the skin's root parent (inverse bind) -> world -> the NPC's root.
    // Both world transforms come from the same update, so this holds even when the NPC was moved or turned since.
    // Every actor faces +Y in its own space (heading 0 is north), +X is its right, +Z up.
    RE::NiTransform BindToActor(const Shape& a_s, RE::Actor* a_actor)
    {
        RE::NiTransform m;   // identity
        auto* skin = a_s.skin.get();
        if (auto* data = skin ? skin->skinData.get() : nullptr; data) {
            m = data->rootParentToSkin.Invert();
        }
        auto* root = a_actor ? a_actor->Get3D() : nullptr;
        auto* parent = skin ? skin->rootParent : nullptr;
        if (root && parent) {
            m = root->world.Invert() * (parent->world * m);
        }
        return m;
    }

    bool UpdateTransform(Shape& a_s, RE::Actor* a_actor, bool a_flip)
    {
        RE::NiTransform m = BindToActor(a_s, a_actor);
        if (a_flip) {
            RE::NiTransform half;   // half a turn about the vertical: front <-> back, left <-> right
            half.rotate.entry[0][0] = -1.0f;
            half.rotate.entry[1][1] = -1.0f;
            m = half * m;
        }
        const auto& o = a_s.toActor;
        bool changed = false;
        for (int r = 0; r < 3 && !changed; ++r) {
            for (int c = 0; c < 3 && !changed; ++c) {
                changed = std::abs(o.rotate.entry[r][c] - m.rotate.entry[r][c]) > 0.001f;
            }
        }
        changed = changed || std::abs(o.scale - m.scale) > 0.001f || (o.translate - m.translate).Length() > 0.05f;
        a_s.toActor = m;
        a_s.fromActor = m.Invert();
        return changed;
    }

    RE::NiPoint3 ReadPos(const Shape& a_s, const std::uint8_t* a_vertex)
    {
        const auto* p = a_vertex + a_s.posOffset;
        if (a_s.full) {
            RE::NiPoint3 v;
            std::memcpy(&v.x, p, sizeof(float) * 3);
            return v;
        }
        std::uint16_t h[3];
        std::memcpy(h, p, sizeof(h));
        return { HalfToFloat(h[0]), HalfToFloat(h[1]), HalfToFloat(h[2]) };
    }

    void WritePos(const Shape& a_s, std::uint8_t* a_vertex, const RE::NiPoint3& a_v)
    {
        auto* p = a_vertex + a_s.posOffset;
        if (a_s.full) {
            std::memcpy(p, &a_v.x, sizeof(float) * 3);
            return;
        }
        const std::uint16_t h[3]{ FloatToHalf(a_v.x), FloatToHalf(a_v.y), FloatToHalf(a_v.z) };
        std::memcpy(p, h, sizeof(h));
    }

    RE::NiPoint3 ReadActor(const Shape& a_s, const std::uint8_t* a_vertex) { return a_s.toActor * ReadPos(a_s, a_vertex); }

    // Where vertex i is drawn, in the NPC's space (turned round when a_flip): from the drawn pose when it could be read,
    // else from the mesh's bind pose.
    RE::NiPoint3 SeenAt(const Shape& a_s, std::uint32_t a_i, bool a_flip)
    {
        if (a_s.posedOk) {
            auto p = a_s.posed[a_i];
            if (a_flip) {
                p.x = -p.x;
                p.y = -p.y;
            }
            return p;
        }
        return ReadActor(a_s, a_s.origBytes.data() + static_cast<std::size_t>(a_i) * a_s.stride);   // toActor holds the flip
    }

    // An offset in the NPC's space (turned round when a_flip) as the offset in the mesh's own space that moves vertex i
    // by it where it is drawn.
    RE::NiPoint3 ToSkin(const Shape& a_s, std::uint32_t a_i, RE::NiPoint3 a_d, bool a_flip)
    {
        if (a_s.posedOk) {
            if (a_flip) {
                a_d.x = -a_d.x;
                a_d.y = -a_d.y;
            }
            return a_s.posedBack[a_i] * a_d;
        }
        return (a_s.fromActor.rotate * a_d) * a_s.fromActor.scale;
    }

    bool Inverse3(const RE::NiMatrix3& a_m, RE::NiMatrix3& a_out)
    {
        const auto& m = a_m.entry;
        const float c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
        const float c01 = m[1][2] * m[2][0] - m[1][0] * m[2][2];
        const float c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
        const float det = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
        if (!std::isfinite(det) || std::abs(det) < 1e-6f) {
            return false;
        }
        const float inv = 1.0f / det;
        auto& o = a_out.entry;
        o[0][0] = c00 * inv;
        o[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * inv;
        o[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * inv;
        o[1][0] = c01 * inv;
        o[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * inv;
        o[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * inv;
        o[2][0] = c02 * inv;
        o[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * inv;
        o[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * inv;
        return true;
    }

    // The pose the hair is drawn in. A skinned mesh holds its vertices in its bind pose; the game draws each one carried
    // by up to four bones (bone's world transform times the skin's skin-to-bone transform, blended by the vertex's
    // weights), so with the skeleton's pose, bones that hair meshes add, and physics, a strand can be drawn far from
    // where the mesh has it: draped over the chest, swung back. The bend is measured and aimed in the drawn pose: each
    // vertex's drawn position in the NPC's space, and the inverse of its blended bone matrix, which turns an offset seen
    // on screen into the offset in the mesh. Read once per editing session (and when a mesh is prepared), so the
    // weights do not shift while dragging. A vertex without usable bone data keeps the bind pose; a pose that looks
    // wrong as a whole (bones not placed yet) is not used.
    bool CapturePose(Shape& a_s, RE::Actor* a_actor, bool a_log)
    {
        a_s.posed.clear();
        a_s.posedBack.clear();
        a_s.posedOk = false;
        const auto id = a_actor ? a_actor->GetFormID() : 0;
        auto fail = [&](std::string_view a_why) {
            if (a_log) {
                logger::info("hair: [{:08X}] '{}': its drawn pose could not be read ({}); its bind pose is used", id, a_s.name, a_why);
            }
            return false;
        };
        auto* skin = a_s.skin.get();
        auto* data = skin ? skin->skinData.get() : nullptr;
        auto* root = a_actor ? a_actor->Get3D() : nullptr;
        auto* part = a_s.copy ? a_s.copy.get() : (skin ? skin->skinPartition.get() : nullptr);
        if (!skin || !data || !skin->bones || !root) {
            return fail("no skin");
        }
        if (!part || part->numPartitions == 0 || !part->partitions[0].buffData) {
            return fail("no partition");
        }
        auto desc = part->partitions[0].buffData->vertexDesc;
        if (!desc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_SKINNED)) {
            return fail("no bone weights");
        }
        const std::uint8_t* raw = nullptr;
        std::uint32_t stride = 0;
        if (a_s.dynamic) {   // positions in the dynamic array, the rest (bone weights among it) in the partition
            raw = part->partitions[0].buffData->rawVertexData;
            std::uint64_t bits = 0;
            std::memcpy(&bits, &desc, sizeof(bits));
            stride = static_cast<std::uint32_t>(bits & 0xF) * 4;
            if (stride == 0) {
                stride = desc.GetSize();
            }
        } else {
            raw = a_s.origBytes.data();
            stride = a_s.stride;
        }
        const std::uint32_t skinAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::Attribute::VA_SKINNING);
        if (!raw || stride == 0 || skinAt + 12 > stride) {
            return fail("unknown vertex layout");
        }
        const std::uint32_t count = a_s.count;
        if (part->vertexCount != count) {
            return fail(std::format("{} vertices in its partition, {} positions", part->vertexCount, count));
        }

        // Each vertex's partition: its bone indices point into that partition's bone list.
        std::vector<std::int32_t> partOf(count, part->numPartitions == 1 ? 0 : -1);
        if (part->numPartitions > 1) {
            for (std::uint32_t p = 0; p < part->numPartitions; ++p) {
                const auto& pp = part->partitions[p];
                if (pp.vertexMap) {
                    for (std::uint32_t k = 0; k < pp.vertices; ++k) {
                        if (pp.vertexMap[k] < count) {
                            partOf[pp.vertexMap[k]] = static_cast<std::int32_t>(p);
                        }
                    }
                } else if (pp.triList) {
                    for (std::uint32_t t = 0; t < static_cast<std::uint32_t>(pp.triangles) * 3; ++t) {
                        if (pp.triList[t] < count) {
                            partOf[pp.triList[t]] = static_cast<std::int32_t>(p);
                        }
                    }
                }
            }
        }

        const std::uint32_t nb = data->GetBoneCount();
        std::vector<RE::NiTransform> bone(nb);
        std::vector<char> have(nb, 0);
        for (std::uint32_t b = 0; b < nb; ++b) {
            if (auto* obj = skin->bones[b]) {
                bone[b] = obj->world * data->GetBoneDataSkinToBone(b);
                have[b] = 1;
            }
        }
        // Bone index -> the skin's bone: through the partition's bone list (as the game draws a partition), or, should
        // that list be missing, directly. Whichever fits every weighted vertex; the partition's list first.
        auto boneOf = [&](std::uint32_t a_i, std::uint8_t a_idx, bool a_local) -> std::int64_t {
            std::uint32_t gb = a_idx;
            if (a_local) {
                const auto p = partOf[a_i];
                if (p < 0) {
                    return -1;
                }
                const auto& pp = part->partitions[p];
                if (!pp.bones || a_idx >= pp.numBones) {
                    return -1;
                }
                gb = pp.bones[a_idx];
            }
            return gb < nb && have[gb] ? static_cast<std::int64_t>(gb) : -1;
        };
        auto misses = [&](bool a_local) {
            std::uint32_t n = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto* sk = raw + static_cast<std::size_t>(i) * stride + skinAt;
                std::uint16_t hw[4];
                std::memcpy(hw, sk, sizeof(hw));
                for (int j = 0; j < 4; ++j) {
                    if (HalfToFloat(hw[j]) > 0.0001f && boneOf(i, sk[8 + j], a_local) < 0) {
                        ++n;
                        break;
                    }
                }
            }
            return n;
        };
        const auto localMisses = misses(true);
        const bool local = localMisses == 0 || misses(false) >= localMisses;

        const auto bind = BindToActor(a_s, a_actor);
        const auto bindInv = bind.Invert();
        const RE::NiMatrix3 bindBack = bindInv.rotate * bindInv.scale;
        const auto rootInv = root->world.Invert();
        const RE::NiMatrix3 rootRS = root->world.rotate * root->world.scale;
        a_s.posed.resize(count);
        a_s.posedBack.resize(count);
        std::uint32_t carried = 0;
        std::vector<float> drift(count, 0.0f);
        float pMin = std::numeric_limits<float>::max(), pMax = std::numeric_limits<float>::lowest();
        float bMin = pMin, bMax = pMax;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto v = ReadPos(a_s, a_s.origBytes.data() + static_cast<std::size_t>(i) * a_s.stride);
            const auto vb = bind * v;
            const auto* sk = raw + static_cast<std::size_t>(i) * stride + skinAt;
            std::uint16_t hw[4];
            std::memcpy(hw, sk, sizeof(hw));
            RE::NiPoint3 pw{};
            RE::NiMatrix3 a;
            for (auto& row : a.entry) {
                row[0] = row[1] = row[2] = 0.0f;
            }
            float wsum = 0.0f;
            bool ok = true;
            for (int j = 0; j < 4 && ok; ++j) {
                const float w = HalfToFloat(hw[j]);
                if (!(w > 0.0001f)) {
                    continue;
                }
                const auto gb = boneOf(i, sk[8 + j], local);
                if (gb < 0) {
                    ok = false;
                    break;
                }
                const auto& m = bone[static_cast<std::size_t>(gb)];
                pw += (m * v) * w;
                a = a + m.rotate * (m.scale * w);
                wsum += w;
            }
            RE::NiMatrix3 inv;
            if (ok && wsum > 0.01f && Inverse3(a * (1.0f / wsum), inv)) {
                a_s.posed[i] = rootInv * (pw / wsum);
                a_s.posedBack[i] = inv * rootRS;
                ++carried;
            } else {
                a_s.posed[i] = vb;
                a_s.posedBack[i] = bindBack;
            }
            const auto& pz = a_s.posed[i];
            if (!std::isfinite(pz.x) || !std::isfinite(pz.y) || !std::isfinite(pz.z)) {
                a_s.posed.clear();
                a_s.posedBack.clear();
                return fail("its bones give no position");
            }
            drift[i] = (pz - vb).Length();
            pMin = std::min(pMin, pz.z);
            pMax = std::max(pMax, pz.z);
            bMin = std::min(bMin, vb.z);
            bMax = std::max(bMax, vb.z);
        }
        if (carried == 0) {
            a_s.posed.clear();
            a_s.posedBack.clear();
            return fail("no vertex has usable bone weights");
        }
        auto sorted = drift;
        std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
        const float median = sorted[sorted.size() / 2];
        const float maxDrift = *std::max_element(drift.begin(), drift.end());
        if (median > 25.0f) {
            a_s.posed.clear();
            a_s.posedBack.clear();
            return fail(std::format("half its vertices would be drawn over {:.0f} units from the mesh's own pose; bones not placed yet?", median));
        }
        a_s.posedOk = true;
        if (a_log) {
            logger::info("hair: [{:08X}] '{}': drawn pose: {} of {} vertices carried by its bones ({} bones, indices {}); drawn up to {:.1f} units "
                         "from where the mesh has them (half within {:.1f}); height drawn {:.1f} to {:.1f}, in the mesh {:.1f} to {:.1f}",
                id, a_s.name, carried, count, nb, local ? "by partition" : "direct", maxDrift, median, pMin, pMax, bMin, bMax);
        }
        return true;
    }

    // Height range of all the hair, and the head's centre from the scalp (the top 15% of the hair), in the NPC's space.
    void MeasureAll(Edited& a_e)
    {
        a_e.hMin = std::numeric_limits<float>::max();
        a_e.hMax = std::numeric_limits<float>::lowest();
        float fMin = std::numeric_limits<float>::max(), fMax = std::numeric_limits<float>::lowest();
        for (const auto& s : a_e.shapes) {
            for (std::uint32_t i = 0; i < s.count; ++i) {
                const auto v = SeenAt(s, i, a_e.flip);
                a_e.hMin = std::min(a_e.hMin, v.z);
                a_e.hMax = std::max(a_e.hMax, v.z);
                fMin = std::min(fMin, v.y);
                fMax = std::max(fMax, v.y);
            }
        }
        const float top = a_e.hMax - (a_e.hMax - a_e.hMin) * 0.15f;
        double fSum = 0.0, sSum = 0.0;
        std::uint64_t n = 0;
        for (const auto& s : a_e.shapes) {
            for (std::uint32_t i = 0; i < s.count; ++i) {
                const auto v = SeenAt(s, i, a_e.flip);
                if (v.z >= top) {
                    fSum += v.y;
                    sSum += v.x;
                    ++n;
                }
            }
        }
        a_e.fCenter = n ? static_cast<float>(fSum / static_cast<double>(n)) : (fMin + fMax) * 0.5f;
        a_e.sCenter = n ? static_cast<float>(sSum / static_cast<double>(n)) : 0.0f;
        a_e.fBand = std::max(1.0f, (fMax - fMin) * 0.12f);
    }

    float Smooth(float a_t)
    {
        a_t = std::clamp(a_t, 0.0f, 1.0f);
        return a_t * a_t * (3.0f - 2.0f * a_t);
    }

    // A skin partition's vertex: the position always comes first as four 32-bit floats, whatever the mesh's precision
    // flag says (the game widens skinned positions when it builds the partition; RaceMenu's body morphs read them the
    // same way). The size is the descriptor's own (its lowest four bits, in 4-byte units), checked against the sum of
    // the attributes, as RaceMenu counts them.
    std::uint32_t VertexSize(RE::BSGraphics::VertexDesc a_desc, const char* a_name)
    {
        std::uint64_t raw = 0;
        std::memcpy(&raw, &a_desc, sizeof(raw));
        const auto fromDesc = static_cast<std::uint32_t>(raw & 0xF) * 4;
        const auto counted = a_desc.GetSize();
        if (fromDesc && fromDesc != counted) {
            logger::info("hair: '{}': vertex size {} by its descriptor, {} by its attributes; using {}", a_name, fromDesc, counted, counted);
        }
        return counted;
    }

    // Gives a skinned static hair mesh its own partition with a dynamic vertex buffer, on this NPC only.
    bool PrepareStatic(Shape& a_s, RE::Actor* a_actor, RE::BSGeometry* a_geo)
    {
        auto& gdata = a_geo->GetGeometryRuntimeData();
        auto* skin = gdata.skinInstance.get();
        auto* partition = skin ? skin->skinPartition.get() : nullptr;
        if (!skin || !partition || partition->numPartitions == 0 || !partition->partitions[0].buffData ||
            !partition->partitions[0].buffData->rawVertexData) {
            return false;
        }
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        auto& rdata = renderer->GetRuntimeData();
        if (!rdata.forwarder || !rdata.context) {
            return false;
        }
        auto desc = partition->partitions[0].buffData->vertexDesc;
        if (!desc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_VERTEX)) {
            return false;   // positions live elsewhere (a dynamic shape)
        }
        a_s.stride = VertexSize(desc, a_geo->name.c_str());
        a_s.posOffset = 0;    // the position leads the vertex ...
        a_s.full = true;      // ... as four floats (see VertexSize)
        a_s.count = partition->vertexCount;
        if (a_s.stride == 0 || a_s.count == 0) {
            return false;
        }
        const std::size_t bytes = static_cast<std::size_t>(a_s.count) * a_s.stride;

        renderer->Lock();
        RE::NiPointer<RE::NiObject> copied;
        partition->CreateDeepCopy(copied);
        auto* copy = copied ? netimmerse_cast<RE::NiSkinPartition*>(copied.get()) : nullptr;
        bool ok = copy && copy->numPartitions > 0 && copy->partitions[0].buffData && copy->partitions[0].buffData->rawVertexData &&
                  copy->vertexCount == a_s.count;
        W::ID3D11Buffer* buffer = nullptr;
        if (ok) {
            a_s.origBytes.assign(copy->partitions[0].buffData->rawVertexData, copy->partitions[0].buffData->rawVertexData + bytes);
            W::D3D11_BUFFER_DESC bd{};
            if (auto* old = AsD3D(copy->partitions[0].buffData->vertexBuffer)) {
                old->GetDesc(&bd);   // keep the original's flags (as RaceMenu does); usage, access and size set below
            }
            bd.byteWidth = static_cast<std::uint32_t>(bytes);
            bd.usage = W::D3D11_USAGE_DYNAMIC;
            bd.bindFlags |= W::D3D11_BIND_VERTEX_BUFFER;
            bd.cpuAccessFlags |= W::D3D11_CPU_ACCESS_WRITE;
            W::D3D11_SUBRESOURCE_DATA init{};
            init.sysMem = a_s.origBytes.data();
            init.sysMemPitch = bd.byteWidth;
            ok = rdata.forwarder->CreateBuffer(&bd, &init, &buffer) >= 0 && buffer;
        }
        if (ok) {
            // Every partition draws from the new buffer (as RaceMenu's body morphs do); each holds a reference.
            for (std::uint32_t p = 0; p < copy->numPartitions; ++p) {
                auto* shape = copy->partitions[p].buffData;
                if (!shape) {
                    continue;
                }
                if (auto* old = AsD3D(shape->vertexBuffer)) {
                    old->Release();
                }
                shape->vertexBuffer = AsRE(buffer);
                buffer->AddRef();
            }
            buffer->Release();   // the partitions own it now
            auto* lock = SkinLock(skin);
            if (lock) {
                W::EnterCriticalSection(lock);
            }
            a_s.original.reset(partition);
            skin->skinPartition.reset(copy);
            if (lock) {
                W::LeaveCriticalSection(lock);
            }
            a_s.copy.reset(copy);
            a_s.buffer = buffer;
            a_s.skin.reset(skin);
        }
        renderer->Unlock();
        if (!ok) {
            a_s.origBytes.clear();
            return false;
        }
        UpdateTransform(a_s, a_actor, false);
        return true;
    }

    // A dynamic hair mesh keeps its positions in a per-actor float4 array the game uploads every frame.
    bool PrepareDynamic(Shape& a_s, RE::Actor* a_actor, RE::BSDynamicTriShape* a_dyn)
    {
        auto& d = a_dyn->GetDynamicTrishapeRuntimeData();
        const auto count = DynamicCount(a_dyn);
        if (!d.dynamicData || count == 0) {
            return false;
        }
        a_s.dynamic = true;
        a_s.skin.reset(a_dyn->GetGeometryRuntimeData().skinInstance.get());
        a_s.full = true;
        a_s.stride = 16;
        a_s.posOffset = 0;
        a_s.count = count;
        {
            RE::BSSpinLockGuard guard(d.lock);
            const auto* src = static_cast<const std::uint8_t*>(d.dynamicData);
            a_s.origBytes.assign(src, src + static_cast<std::size_t>(a_s.count) * 16);
        }
        if (auto* base = FindFaceGenBase(a_dyn); base && base->vertexData && base->vertexCount == a_s.count) {
            a_s.fod.reset(base);
            a_s.fodOrig.assign(base->vertexData, base->vertexData + base->vertexCount);
        }
        UpdateTransform(a_s, a_actor, false);
        return true;
    }

    // Writes the bent vertices. A vertex moves by the full offset once it is "Blend" units below the height where the
    // bend starts, and by a smoothly growing share of it in between, so every strand that reaches below that band (a
    // strand over the chest as much as the longest one) moves by the same amount and the hair above never moves.
    // "Strands" weighs in a soft edge at the head's centre. Vertices that share a position (UV seams) get the same
    // weight, so the mesh never tears. Worked out in the NPC's own space, the offset turned back into the mesh's.
    // The two curves come on top: they grow with the square of how far below the bend start a vertex is (0 there, the
    // full value at the lowest point of all the hair), so a strand curls instead of shifting: up or down, and the left
    // and right strands away from each other or toward each other.
    void Write(Shape& a_s, const Edited& a_e, const Hair::Bend& a_b, WriteStats& a_st, bool a_keep)
    {
        std::vector<std::uint8_t> bytes = a_s.origBytes;
        const float h0 = a_e.hMax - (a_e.hMax - a_e.hMin) * (a_b.start / 100.0f);
        const float blend = std::max(a_b.blend, 0.5f);
        const float depth = std::max(h0 - a_e.hMin, 1.0f);   // the longest strand's length below the bend start
        const int part = a_b.strands == "back" ? -1 : (a_b.strands == "all" ? 0 : 1);
        if (!IsZero(a_b)) {
            for (std::uint32_t i = 0; i < a_s.count; ++i) {
                auto* vertex = bytes.data() + static_cast<std::size_t>(i) * a_s.stride;
                const auto v = ReadPos(a_s, vertex);
                const auto va = SeenAt(a_s, i, a_e.flip);
                if (va.z >= h0) {
                    continue;   // above the bend: never moves
                }
                float pick = 1.0f;   // which strands
                if (part != 0) {
                    const float inFront = Smooth((va.y - a_e.fCenter + a_e.fBand) / (2.0f * a_e.fBand));
                    pick = part > 0 ? inFront : 1.0f - inFront;
                    if (pick <= 0.0f) {
                        continue;
                    }
                }
                const float w = Smooth((h0 - va.z) / blend) * pick;
                const float t = std::clamp((h0 - va.z) / depth, 0.0f, 1.0f);
                const float c = t * t * pick;
                float sideways = a_b.side;
                if (a_b.spread != 0.0f) {
                    sideways += a_b.spread * std::clamp((va.x - a_e.sCenter) / 1.5f, -1.0f, 1.0f);
                }
                RE::NiPoint3 seen{ sideways * w, a_b.front * w, a_b.lift * w + a_b.curveUp * c };
                if (a_b.curveOut != 0.0f) {   // left strands to the left, right ones to the right (or both toward the middle)
                    seen.x += a_b.curveOut * c * std::clamp((va.x - a_e.sCenter) / 1.5f, -1.0f, 1.0f);
                }
                const RE::NiPoint3 d = ToSkin(a_s, i, seen, a_e.flip);
                WritePos(a_s, vertex, { v.x + d.x, v.y + d.y, v.z + d.z });
                ++a_st.moved;
                a_st.maxMove = std::max(a_st.maxMove, seen.Length());
            }
        }
        if (a_keep) {
            a_s.lastWritten = bytes;
        }

        if (a_s.dynamic) {
            auto* dyn = a_s.geometry ? a_s.geometry->AsDynamicTriShape() : nullptr;
            if (!dyn) {
                a_st.result = "not written: no longer a dynamic shape";
                return;
            }
            auto& d = dyn->GetDynamicTrishapeRuntimeData();
            RE::BSSpinLockGuard guard(d.lock);
            if (!d.dynamicData) {
                a_st.result = "not written: the shape has no vertex array now";
            } else if (DynamicCount(dyn) != a_s.count) {
                a_st.result = std::format("not written: its vertex array now has {} vertices, {} expected", DynamicCount(dyn), a_s.count);
            } else {
                std::memcpy(d.dynamicData, bytes.data(), bytes.size());
                a_st.result = "written to its vertex array";
            }
            // The same offsets on the morph base, so the face node's next rebuild keeps them.
            if (auto* base = static_cast<FaceGenBase*>(a_s.fod.get()); base && base->vertexData && base->vertexCount == a_s.count) {
                for (std::uint32_t i = 0; i < a_s.count; ++i) {
                    const std::size_t at = static_cast<std::size_t>(i) * a_s.stride;
                    const auto now = ReadPos(a_s, bytes.data() + at);
                    const auto was = ReadPos(a_s, a_s.origBytes.data() + at);
                    base->vertexData[i] = a_s.fodOrig[i] + (now - was);
                }
                a_st.result += " and its morph base";
            } else if (a_s.fod) {
                a_st.result += "; its morph base changed size, left alone";
            }
            return;
        }

        if (!a_s.copy || !a_s.buffer) {
            a_st.result = "not written: no copy of its partition";
            return;
        }
        if (a_s.skin && a_s.skin->skinPartition.get() != a_s.copy.get()) {
            a_st.result = "written, but the NPC no longer draws SNSextras' copy (something swapped its partition)";
        }
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        auto& rdata = renderer->GetRuntimeData();
        renderer->Lock();
        // The copy's own raw vertex data (kept in step with what is drawn) ...
        std::uint8_t* lastRaw = nullptr;
        for (std::uint32_t p = 0; p < a_s.copy->numPartitions; ++p) {
            auto* shape = a_s.copy->partitions[p].buffData;
            if (shape && shape->rawVertexData && shape->rawVertexData != lastRaw) {
                std::memcpy(shape->rawVertexData, bytes.data(), bytes.size());
                lastRaw = shape->rawVertexData;
            }
        }
        // ... and the buffer the GPU draws from.
        W::D3D11_MAPPED_SUBRESOURCE mapped{};
        if (rdata.context->Map(a_s.buffer, 0, W::D3D11_MAP_WRITE_DISCARD, 0, &mapped) >= 0 && mapped.data) {
            std::memcpy(mapped.data, bytes.data(), bytes.size());
            rdata.context->Unmap(a_s.buffer, 0);
            if (a_st.result.empty()) {
                a_st.result = "written to its vertex buffer";
            }
        } else {
            a_st.result = "not written: its vertex buffer could not be mapped";
        }
        renderer->Unlock();
    }

    void Restore(Shape& a_s)
    {
        if (a_s.dynamic) {
            if (auto* dyn = a_s.geometry ? a_s.geometry->AsDynamicTriShape() : nullptr; dyn) {
                auto& d = dyn->GetDynamicTrishapeRuntimeData();
                RE::BSSpinLockGuard guard(d.lock);
                if (d.dynamicData && DynamicCount(dyn) == a_s.count) {
                    std::memcpy(d.dynamicData, a_s.origBytes.data(), a_s.origBytes.size());
                }
            }
            if (auto* base = static_cast<FaceGenBase*>(a_s.fod.get()); base && base->vertexData && base->vertexCount == a_s.fodOrig.size()) {
                std::copy(a_s.fodOrig.begin(), a_s.fodOrig.end(), base->vertexData);
            }
            return;
        }
        // Only while the skin still draws our copy: if something else has swapped in a partition since, it stays.
        if (a_s.skin && a_s.original && a_s.skin->skinPartition.get() == a_s.copy.get()) {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            renderer->Lock();
            auto* lock = SkinLock(a_s.skin.get());
            if (lock) {
                W::EnterCriticalSection(lock);
            }
            a_s.skin->skinPartition = a_s.original;
            if (lock) {
                W::LeaveCriticalSection(lock);
            }
            renderer->Unlock();
        }
    }

    // The centre of a mesh (the eyes) in the NPC's space, read the same way as the hair.
    std::optional<RE::NiPoint3> CentreInActor(RE::Actor* a_actor, RE::BSGeometry* a_geo)
    {
        Shape s;
        s.geometry.reset(a_geo);
        s.skin.reset(a_geo->GetGeometryRuntimeData().skinInstance.get());
        if (auto* dyn = DrawnFromDynamic(a_geo) ? a_geo->AsDynamicTriShape() : nullptr) {
            auto& d = dyn->GetDynamicTrishapeRuntimeData();
            const auto count = DynamicCount(dyn);
            if (!d.dynamicData || count == 0) {
                return std::nullopt;
            }
            s.dynamic = true;
            s.stride = 16;
            s.count = count;
            RE::BSSpinLockGuard guard(d.lock);
            const auto* src = static_cast<const std::uint8_t*>(d.dynamicData);
            s.origBytes.assign(src, src + static_cast<std::size_t>(s.count) * 16);
        } else {
            auto* part = s.skin ? s.skin->skinPartition.get() : nullptr;
            if (!part || part->numPartitions == 0 || !part->partitions[0].buffData || !part->partitions[0].buffData->rawVertexData) {
                return std::nullopt;
            }
            auto desc = part->partitions[0].buffData->vertexDesc;
            if (!desc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_VERTEX)) {
                return std::nullopt;
            }
            s.stride = VertexSize(desc, a_geo->name.c_str());
            s.posOffset = 0;
            s.full = true;
            s.count = part->vertexCount;
            const auto* src = part->partitions[0].buffData->rawVertexData;
            s.origBytes.assign(src, src + static_cast<std::size_t>(s.count) * s.stride);
        }
        if (!s.count || !s.stride) {
            return std::nullopt;
        }
        UpdateTransform(s, a_actor, false);
        CapturePose(s, a_actor, false);   // where the eyes are drawn, as the hair is measured
        RE::NiPoint3 sum{};
        for (std::uint32_t i = 0; i < s.count; ++i) {
            sum += SeenAt(s, i, false);
        }
        return sum / static_cast<float>(s.count);
    }

    // The NPC's space is its 3D root's own, where every actor faces +Y. Checked against the NPC itself: the eyes (or
    // brows) must be in front of the middle of the scalp. If they are behind it, the space is turned round, so the
    // "front" strands are the ones over the chest whatever the skeleton does.
    void CheckFront(Edited& a_e, RE::Actor* a_actor)
    {
        const auto id = a_actor->GetFormID();
        auto* root = a_actor->Get3D();
        if (root) {
            const float a = a_actor->GetAngleZ();
            const auto rootFront = root->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            const float angle = std::acos(std::clamp(rootFront.x * std::sin(a) + rootFront.y * std::cos(a), -1.0f, 1.0f)) / 0.01745329252f;
            logger::info("hair: [{:08X}] the NPC's 3D faces {:.0f} degrees from its heading", id, angle);
        }
        auto* npc = a_actor->GetActorBase();
        auto* face = a_actor->GetFaceNodeSkinned();
        std::optional<RE::NiPoint3> eyes;
        const char* what = "";
        for (const auto type : { RE::BGSHeadPart::HeadPartType::kEyes, RE::BGSHeadPart::HeadPartType::kEyebrows }) {
            auto* part = npc && face ? npc->GetCurrentHeadPartByType(type) : nullptr;
            auto* obj = part ? face->GetObjectByName(part->formEditorID) : nullptr;
            if (auto* geo = obj ? obj->AsGeometry() : nullptr) {
                eyes = CentreInActor(a_actor, geo);
                what = type == RE::BGSHeadPart::HeadPartType::kEyes ? "eyes" : "brows";
                if (eyes) {
                    break;
                }
            }
        }
        if (!eyes) {
            logger::info("hair: [{:08X}] front check: no eyes or brows found; the 3D's own front is used", id);
            return;
        }
        const float ahead = (a_e.flip ? -eyes->y : eyes->y) - a_e.fCenter;
        if (ahead < -1.0f) {
            a_e.flip = !a_e.flip;
            logger::info("hair: [{:08X}] front check: the {} are {:.1f} units behind the scalp's middle, so the NPC's space is turned round", id,
                what, -ahead);
        } else {
            logger::info("hair: [{:08X}] front check: the {} are {:.1f} units in front of the scalp's middle", id, what, ahead);
        }
    }

    // A safety net: a mesh whose positions do not land on the NPC (NaN, or farther than 500 units from its root) was
    // read in a layout SNSextras does not know, and writing it back would smear it. It is left as it is.
    bool Sane(const Shape& a_s)
    {
        float reach = 0.0f;
        for (std::uint32_t i = 0; i < a_s.count; ++i) {
            const auto v = ReadActor(a_s, a_s.origBytes.data() + static_cast<std::size_t>(i) * a_s.stride);
            if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) {
                reach = std::numeric_limits<float>::infinity();
                break;
            }
            reach = std::max({ reach, std::abs(v.x), std::abs(v.y), std::abs(v.z) });
        }
        if (reach > 500.0f) {
            logger::warn("hair: '{}': its positions do not land on the NPC (up to {:.0f} units away); left as it is", a_s.name, reach);
            return false;
        }
        return true;
    }

    // This NPC's prepared meshes, matched to the meshes the bend goes on: meshes no longer chosen get their original
    // back, newly chosen ones are prepared, and meshes that are gone (rebuilt 3D, an item taken off) are dropped.
    Edited* EditedFor(RE::Actor* a_actor, const std::vector<RE::BSGeometry*>& a_geos)
    {
        const auto id = a_actor->GetFormID();
        auto it = g_edited.find(id);
        if (a_geos.empty()) {
            if (it != g_edited.end()) {
                for (auto& sh : it->second.shapes) {
                    Restore(sh);
                }
                g_edited.erase(it);
            }
            return nullptr;
        }
        if (it == g_edited.end()) {
            it = g_edited.emplace(id, Edited{}).first;
            it->second.actor = a_actor->GetHandle();
        }
        auto& e = it->second;
        bool changed = false;
        for (auto sh = e.shapes.begin(); sh != e.shapes.end();) {
            if (std::find(a_geos.begin(), a_geos.end(), sh->geometry.get()) == a_geos.end()) {
                Restore(*sh);   // no longer chosen (or gone, where putting the original back is harmless)
                sh = e.shapes.erase(sh);
                changed = true;
            } else {
                ++sh;
            }
        }
        auto& failed = g_failed[id];
        for (auto* geo : a_geos) {
            const bool have = std::any_of(e.shapes.begin(), e.shapes.end(), [&](const Shape& x) { return x.geometry.get() == geo; });
            if (have || std::find(failed.begin(), failed.end(), geo) != failed.end()) {
                continue;
            }
            Shape sh;
            sh.name = geo->name.c_str();
            sh.geometry.reset(geo);
            const bool fromDynamic = DrawnFromDynamic(geo);
            bool ok = fromDynamic ? PrepareDynamic(sh, a_actor, geo->AsDynamicTriShape()) : PrepareStatic(sh, a_actor, geo);
            if (ok && !Sane(sh)) {
                Restore(sh);   // positions that cannot be on this NPC: never write them back
                ok = false;
            }
            const char* how = fromDynamic ? "drawn from its dynamic array"
                              : geo->AsDynamicTriShape() ? "a dynamic shape the game draws from its skin partition"
                                                         : "drawn from its skin partition";
            logger::info("hair: [{:08X}] '{}': {} {} vertices ({}, {} bytes each{}){}", id, sh.name, ok ? "prepared" : "could not prepare",
                sh.count, how, sh.stride, sh.dynamic ? (sh.fod ? ", with a morph base" : ", no morph base") : "",
                ok ? "" : ": left as it is");
            if (ok) {
                CapturePose(sh, a_actor, true);
                e.shapes.push_back(std::move(sh));
                changed = true;
            } else {
                failed.push_back(geo);
            }
        }
        if (e.shapes.empty()) {
            g_edited.erase(it);
            return nullptr;
        }
        if (changed) {
            e.flip = false;
            for (auto& sh : e.shapes) {
                UpdateTransform(sh, a_actor, false);
            }
            MeasureAll(e);
            CheckFront(e, a_actor);
            if (e.flip) {
                for (auto& sh : e.shapes) {
                    UpdateTransform(sh, a_actor, true);
                }
                MeasureAll(e);
            }
            logger::info("hair: [{:08X}] bending {} mesh(es): height {:.1f} to {:.1f} in the NPC's space, head centre {:.1f} front, {:.1f} side", id,
                e.shapes.size(), e.hMin, e.hMax, e.fCenter, e.sCenter);
        }
        return &e;
    }

    void ScheduleCheck(RE::FormID a_id);

    // a_log: write what came in and what each mesh got, then look again shortly after (see ScheduleCheck).
    bool ApplyTo(RE::Actor* a_actor, const Hair::Bend& a_b, bool a_log = false)
    {
        const auto cands = Candidates(a_actor, NamesMore(a_b));
        LogCandidates(a_actor, cands);
        auto* e = EditedFor(a_actor, Selected(cands, a_b));
        if (!e) {
            if (a_log) {
                logger::info("hair: [{:08X}] nothing to bend: no chosen mesh could be prepared", a_actor->GetFormID());
            }
            return false;
        }
        bool moved = false;
        for (auto& s : e->shapes) {
            moved = UpdateTransform(s, a_actor, e->flip) || moved;
        }
        if (moved || e->poseStale) {
            // The first look may have been before the NPC's 3D had its place in the world, and a new editing session
            // reads the pose the NPC stands in now.
            for (auto& s : e->shapes) {
                CapturePose(s, a_actor, a_log);
            }
            e->poseStale = false;
            MeasureAll(*e);
            if (a_log) {
                logger::info("hair: [{:08X}] {}; measured again: height {:.1f} to {:.1f}", a_actor->GetFormID(),
                    moved ? "the NPC moved since the hair was measured" : "drawn pose read again for this session", e->hMin, e->hMax);
            }
        }
        const auto id = a_actor->GetFormID();
        if (a_log) {
            const float h0 = e->hMax - (e->hMax - e->hMin) * (a_b.start / 100.0f);
            logger::info("hair: [{:08X}] bend: front {:.1f}, side {:.1f}, lift {:.1f}, spread {:.1f}, curve up {:.1f}, curve out {:.1f}; starts at "
                         "{:.0f}% ({:.1f} high), full from {:.1f}; {} strands",
                id, a_b.front, a_b.side, a_b.lift, a_b.spread, a_b.curveUp, a_b.curveOut, a_b.start, h0, h0 - a_b.blend, a_b.strands);
        }
        for (auto& s : e->shapes) {
            WriteStats st;
            Write(s, *e, a_b, st, true);   // keeps what it wrote, so the check compares with the newest write
            if (a_log) {
                logger::info("hair: [{:08X}] '{}': {} of {} vertices moved (up to {:.1f} units), {}", id, s.name, st.moved, s.count, st.maxMove,
                    st.result.empty() ? "nothing to write" : st.result);
            }
        }
        if (a_log) {
            ScheduleCheck(id);
        }
        return true;
    }

    // Half a second after a logged write: are the vertices still as written? If the game has rebuilt them (its face
    // morphs) or swapped the partition back, the log says so.
    std::atomic_bool g_checkPending{ false };

    void CheckWritten(RE::FormID a_id)
    {
        const auto it = g_edited.find(a_id);
        if (it == g_edited.end()) {
            return;
        }
        for (auto& s : it->second.shapes) {
            if (s.lastWritten.empty()) {
                continue;
            }
            std::uint32_t differ = 0, compared = 0;
            std::string where;
            auto compare = [&](const std::uint8_t* a_now) {
                for (std::uint32_t i = 0; i < s.count; ++i) {
                    const std::size_t at = static_cast<std::size_t>(i) * s.stride;
                    const auto now = ReadPos(s, a_now + at);
                    const auto want = ReadPos(s, s.lastWritten.data() + at);
                    const auto was = ReadPos(s, s.origBytes.data() + at);
                    if ((want - was).Length() < 0.01f) {
                        continue;   // a vertex the bend does not move tells nothing
                    }
                    ++compared;
                    if ((now - want).Length() > 0.01f) {
                        ++differ;
                    }
                }
            };
            if (s.dynamic) {
                where = "vertex array";
                if (auto* dyn = s.geometry ? s.geometry->AsDynamicTriShape() : nullptr) {
                    auto& d = dyn->GetDynamicTrishapeRuntimeData();
                    RE::BSSpinLockGuard guard(d.lock);
                    if (d.dynamicData && DynamicCount(dyn) == s.count) {
                        compare(static_cast<const std::uint8_t*>(d.dynamicData));
                    }
                }
            } else {
                if (s.skin && s.skin->skinPartition.get() != s.copy.get()) {
                    logger::info("hair: [{:08X}] '{}': half a second later the NPC no longer draws SNSextras' copy of the mesh", a_id, s.name);
                    s.lastWritten.clear();
                    continue;
                }
                if (s.copy && s.copy->numPartitions && s.copy->partitions[0].buffData && s.copy->partitions[0].buffData->rawVertexData) {
                    compare(s.copy->partitions[0].buffData->rawVertexData);
                }
                where = "copy";
            }
            if (!compared) {
                logger::info("hair: [{:08X}] '{}': half a second later: no moved vertex to compare", a_id, s.name);
            } else if (!differ) {
                logger::info("hair: [{:08X}] '{}': half a second later all {} moved vertices are still as written ({})", a_id, s.name, compared, where);
            } else {
                logger::info("hair: [{:08X}] '{}': half a second later {} of {} moved vertices are no longer as written: the game rebuilt its {}",
                    a_id, s.name, differ, compared, where);
            }
            s.lastWritten.clear();
        }
    }

    void ScheduleCheck(RE::FormID a_id)
    {
        if (g_checkPending.exchange(true)) {
            return;
        }
        std::thread([a_id]() {
            std::this_thread::sleep_for(500ms);
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([a_id]() {
                    g_checkPending = false;
                    CheckWritten(a_id);
                });
            } else {
                g_checkPending = false;
            }
        }).detach();
    }

    void RestoreActor(RE::FormID a_id)
    {
        if (auto it = g_edited.find(a_id); it != g_edited.end()) {
            for (auto& s : it->second.shapes) {
                Restore(s);
            }
            g_edited.erase(it);
        }
    }

    // The bend saved for this NPC in the look it has now.
    std::optional<Hair::Bend> SavedFor(RE::Actor* a_actor)
    {
        const auto look = LookOf(a_actor);
        std::scoped_lock lock(g_lock);
        const auto key = KeyOf(a_actor);
        if (const auto it = g_saved.find(key); it != g_saved.end()) {
            if (const auto* bend = LookBend(*it, look.key)) {
                return FromJson(*bend);
            }
        }
        return std::nullopt;
    }

    bool ApplyEnabled() { return Config::Raw()["hair"].value("apply", true); }

    RE::Actor* TargetActor()
    {
        auto ptr = g_target.handle.get();
        return ptr ? ptr.get() : nullptr;
    }

    // A saved NPC that is around gets its bend, once per set of hair meshes (so again after its 3D was rebuilt).
    void ApplySaved(RE::Actor* a_actor, bool a_onlyIfNew)
    {
        if (!a_actor || !a_actor->Is3DLoaded() || !ApplyEnabled() || a_actor->IsPlayerRef()) {
            return;
        }
        if (g_target.previewing && a_actor == TargetActor()) {
            return;   // the page is editing it
        }
        const auto bend = SavedFor(a_actor);
        if (!bend) {
            // No fix for the look it has now (a hood taken off or put on): whatever was bent for the other look goes.
            if (g_edited.contains(a_actor->GetFormID())) {
                logger::info("hair: [{:08X}] {}: nothing saved for '{}'; its own meshes back", a_actor->GetFormID(), KeyOf(a_actor),
                    LookOf(a_actor).name);
                RestoreActor(a_actor->GetFormID());
            }
            return;
        }
        if (a_onlyIfNew) {
            const auto it = g_edited.find(a_actor->GetFormID());
            if (it != g_edited.end()) {
                const auto geos = Selected(Candidates(a_actor, NamesMore(*bend)), *bend);
                bool same = it->second.shapes.size() == geos.size();
                for (const auto& sh : it->second.shapes) {
                    same = same && std::find(geos.begin(), geos.end(), sh.geometry.get()) != geos.end();
                }
                if (same) {
                    return;
                }
            }
        }
        logger::info("hair: [{:08X}] {}: applying its saved bend for '{}'", a_actor->GetFormID(), KeyOf(a_actor), LookOf(a_actor).name);
        ApplyTo(a_actor, *bend, true);
    }

    void RunOnGameThread(std::function<void()> a_fn)
    {
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(std::move(a_fn));
        }
    }

    std::atomic_bool g_worldReady{ false };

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
            if (!a_event) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto id = a_event->formID;
            const bool loaded = a_event->loaded;
            RunOnGameThread([id, loaded]() {
                if (!loaded) {
                    // Its 3D is going away. The original partition goes back first: should the game keep this 3D and
                    // attach it again, it must not come back with our copy, which would then be taken for the original.
                    RestoreActor(id);
                    HairView::OnUnloaded(id);
                    g_failed.erase(id);
                    g_listed.erase(id);
                    return;
                }
                // One more hop, so the new 3D has had a frame to take its place in the world.
                RunOnGameThread([id]() {
                    if (g_worldReady.load()) {
                        ApplySaved(RE::TESForm::LookupByID<RE::Actor>(id), true);
                    }
                });
            });
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // Every few seconds: saved NPCs that are around and whose hair is not bent yet (loaded during a load screen, or
    // their 3D was rebuilt) get their bend. A handful of lookups; nothing when nothing is saved.
    void Reconcile()
    {
        if (!g_worldReady.load()) {
            return;
        }
        if (!ApplyEnabled()) {
            // Switched off: every bent NPC gets its own hair back (the one being edited on the page excepted).
            std::vector<RE::FormID> ids;
            for (const auto& [id, e] : g_edited) {
                if (!(g_target.previewing && TargetActor() && TargetActor()->GetFormID() == id)) {
                    ids.push_back(id);
                }
            }
            for (const auto id : ids) {
                RestoreActor(id);
            }
            if (!ids.empty()) {
                logger::info("hair: fixes switched off; {} NPC(s) back to their own hair", ids.size());
            }
            return;
        }
        std::vector<std::string> keys;
        {
            std::scoped_lock lock(g_lock);
            for (auto it = g_saved.begin(); it != g_saved.end(); ++it) {
                keys.push_back(it.key());
            }
        }
        for (const auto& key : keys) {
            if (auto* actor = ActorOfKey(key); actor && actor->Is3DLoaded()) {
                ApplySaved(actor, true);
            }
        }
    }

    void SetTarget(RE::Actor* a_actor)
    {
        if (TargetActor() == a_actor) {
            return;
        }
        Hair::EndSession();
        g_target = {};
        if (a_actor) {
            g_target.handle = a_actor->GetHandle();
            g_target.current = SavedFor(a_actor).value_or(Hair::Bend{});
        }
    }

    // The last NPC the crosshair rested on becomes the Hair tab's NPC (also when the page is opened later, from the
    // hotkey or SkyrimNet's dashboard, with nothing under the crosshair any more). Never while the page is editing hair.
    class CrosshairSink final : public RE::BSTEventSink<SKSE::CrosshairRefEvent>
    {
    public:
        static CrosshairSink* Get()
        {
            static CrosshairSink sink;
            return &sink;
        }

        RE::BSEventNotifyControl ProcessEvent(const SKSE::CrosshairRefEvent* a_event, RE::BSTEventSource<SKSE::CrosshairRefEvent>*) override
        {
            auto* ref = a_event ? a_event->crosshairRef.get() : nullptr;
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (!actor || actor->IsPlayerRef()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto handle = actor->GetHandle();
            RunOnGameThread([handle]() {
                auto ptr = handle.get();
                if (ptr && !g_target.previewing && g_worldReady.load()) {
                    SetTarget(ptr.get());
                }
            });
            return RE::BSEventNotifyControl::kContinue;
        }
    };
}

namespace Hair
{
    void OnDataLoaded()
    {
        try {
            std::ifstream in(kPath, std::ios::binary);
            if (in) {
                const auto j = json::parse(in, nullptr, true, true);
                if (j.is_object() && j.contains("npcs") && j["npcs"].is_object()) {
                    std::scoped_lock lock(g_lock);
                    g_saved = j["npcs"];
                }
            }
        } catch (const std::exception& e) {
            logger::warn("hair: {} unreadable ({})", kPath.string(), e.what());
        }
        logger::info("hair: {} saved bend(s)", g_saved.size());
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESObjectLoadedEvent>(LoadedSink::Get());
        }
        if (auto* crosshair = SKSE::GetCrosshairRefEventSource()) {
            crosshair->AddEventSink(CrosshairSink::Get());
        }
        std::thread([]() {
            while (true) {
                std::this_thread::sleep_for(4s);
                bool any;
                {
                    std::scoped_lock lock(g_lock);
                    any = !g_saved.empty();
                }
                if (any && g_worldReady.load()) {
                    RunOnGameThread([]() { Reconcile(); });
                }
            }
        }).detach();
    }

    void OnPreLoadGame()
    {
        g_worldReady = false;
        ShowAll();
        HairView::End(false);
        std::vector<RE::FormID> ids;
        for (const auto& [id, e] : g_edited) {
            ids.push_back(id);
        }
        for (const auto id : ids) {
            RestoreActor(id);   // the old world's 3D still exists here; leave it as the game made it
        }
        g_failed.clear();
        g_listed.clear();
        g_listedMore.clear();
        g_target = {};
    }

    void OnGameLoaded()
    {
        g_worldReady = true;
        HairView::OnGameLoaded();
    }

    void CaptureTarget()
    {
        if (auto* pick = RE::CrosshairPickData::GetSingleton()) {
            if (auto ref = pick->GetActiveTarget().get(); ref) {
                if (auto* actor = ref->As<RE::Actor>(); actor && !actor->IsPlayerRef()) {
                    SetTarget(actor);
                }
            }
        }
        if (auto* actor = TargetActor()) {
            logger::info("hair: page opened with [{:08X}] {} as the Hair tab's NPC", actor->GetFormID(), KeyOf(actor));
        }
    }

    void UseConsoleSelection()
    {
        if (auto ref = RE::Console::GetSelectedRef(); ref) {
            if (auto* actor = ref->As<RE::Actor>(); actor && !actor->IsPlayerRef()) {
                SetTarget(actor);
                logger::info("hair: console selection [{:08X}] {} is the Hair tab's NPC", actor->GetFormID(), KeyOf(actor));
            }
        }
    }

    void Preview(const json& a_bend)
    {
        auto* actor = TargetActor();
        if (!actor || !actor->Is3DLoaded() || !a_bend.is_object()) {
            return;
        }
        g_target.current = FromJson(a_bend);
        if (!g_target.previewing) {
            logger::info("hair: [{:08X}] previewing", actor->GetFormID());
            if (auto it = g_edited.find(actor->GetFormID()); it != g_edited.end()) {
                it->second.poseStale = true;   // read the pose the NPC stands in now
            }
            LogCandidates(actor, Candidates(actor, true));   // every mesh on the NPC, once per session
        }
        // Every change is applied; the log gets one of them at most every 0.3 s (and the first), so a drag does not
        // flood it. Save logs the final values.
        static std::chrono::steady_clock::time_point last{};
        const auto now = std::chrono::steady_clock::now();
        const bool log = !g_target.previewing || now - last >= 300ms;
        if (log) {
            last = now;
        }
        g_target.previewing = true;
        ApplyTo(actor, g_target.current, log);
    }

    void Save()
    {
        auto* actor = TargetActor();
        if (!actor) {
            return;
        }
        const auto key = KeyOf(actor);
        const auto& b = g_target.current;
        if (IsZero(b) || (b.meshesChosen && b.meshes.empty())) {
            Reset();   // nothing to keep
            return;
        }
        const auto look = LookOf(actor);
        auto bend = ToJson(b);
        bend["look"] = look.name;
        const char* name = actor->GetDisplayFullName();
        {
            std::scoped_lock lock(g_lock);
            auto& entry = g_saved[key];
            if (!entry.is_object()) {
                entry = json::object();
            }
            if (!entry.contains("looks") || !entry["looks"].is_object()) {
                json looks = json::object();
                if (entry.contains("front")) {   // saved before looks: kept as the fallback for looks without their own
                    json old = json::object();
                    for (auto it = entry.begin(); it != entry.end(); ++it) {
                        if (it.key() != "name") {
                            old[it.key()] = it.value();
                        }
                    }
                    old["look"] = "any (saved before fixes were per look)";
                    looks["*"] = old;
                }
                entry = json{ { "name", entry.value("name", std::string()) }, { "looks", looks } };
            }
            entry["name"] = name ? name : "";
            entry["looks"][look.key] = bend;
        }
        WriteSaved();
        g_target.previewing = false;
        ApplyTo(actor, b, true);
        logger::info("hair: saved {} for '{}': front {:.1f}, side {:.1f}, lift {:.1f}, spread {:.1f}, curve up {:.1f}, curve out {:.1f}, from "
                     "{:.0f}%, {} strands, {} mesh(es) chosen",
            key, look.name, b.front, b.side, b.lift, b.spread, b.curveUp, b.curveOut, b.start, b.strands,
            b.meshesChosen ? std::to_string(b.meshes.size()) : "default");
    }

    void EndPreview();

    void Revert()
    {
        g_target.previewing = true;   // so EndPreview restores
        EndPreview();                 // hair mode goes on: meshes hidden for testing stay hidden
    }

    void Reset()
    {
        auto* actor = TargetActor();
        if (!actor) {
            return;
        }
        const auto key = KeyOf(actor);
        const auto look = LookOf(actor);
        std::string removed;
        {
            std::scoped_lock lock(g_lock);
            if (const auto it = g_saved.find(key); it != g_saved.end()) {
                auto& entry = *it;
                if (entry.contains("looks") && entry["looks"].is_object()) {
                    auto& looks = entry["looks"];
                    removed = looks.contains(look.key) ? look.key : (looks.contains("*") ? "*" : "");
                    if (!removed.empty()) {
                        looks.erase(removed);
                    }
                    if (looks.empty()) {
                        g_saved.erase(it);
                    }
                } else {
                    removed = "*";
                    g_saved.erase(it);
                }
            }
        }
        WriteSaved();
        RestoreActor(actor->GetFormID());
        g_target.current = SavedFor(actor).value_or(Hair::Bend{});   // another look's fix never applies here, so this is empty
        g_target.previewing = false;
        logger::info("hair: reset {} for '{}'{}", key, look.name, removed.empty() ? " (nothing was saved for it)" : "");
    }

    void Forget(const std::string& a_key)
    {
        if (auto* actor = TargetActor(); actor && KeyOf(actor) == a_key) {
            Reset();
            return;
        }
        bool had;
        {
            std::scoped_lock lock(g_lock);
            had = g_saved.erase(a_key) > 0;
        }
        if (!had) {
            return;
        }
        WriteSaved();
        if (auto* actor = ActorOfKey(a_key)) {
            RestoreActor(actor->GetFormID());
        }
        logger::info("hair: removed {}", a_key);
    }

    void ShowAll()
    {
        if (g_testHidden.empty()) {
            return;
        }
        for (auto& t : g_testHidden) {
            if (t.obj) {
                t.obj->SetAppCulled(t.wasCulled);
            }
        }
        logger::info("hair: {} mesh(es) hidden for testing shown again", g_testHidden.size());
        g_testHidden.clear();
    }

    void HideMesh(const json& a_req)
    {
        auto* actor = TargetActor();
        if (!actor || !actor->Is3DLoaded() || !a_req.is_object()) {
            return;
        }
        std::vector<std::string> keys;
        if (const auto it = a_req.find("keys"); it != a_req.end() && it->is_array()) {
            for (const auto& k : *it) {
                if (k.is_string()) {
                    keys.push_back(k.get<std::string>());
                }
            }
        }
        if (const auto k = a_req.value("key", std::string()); !k.empty()) {
            keys.push_back(k);
        }
        const auto key = keys.empty() ? std::string() : keys.front();
        const bool hide = a_req.value("hide", true);
        const auto cands = Candidates(actor, true);
        LogCandidates(actor, cands);
        int n = 0;
        std::string label;
        for (const auto& c : cands) {   // every mesh asked for (a whole pack, or one row)
            if (!c.geo || std::find(keys.begin(), keys.end(), c.key) == keys.end()) {
                continue;
            }
            const auto it = std::find_if(g_testHidden.begin(), g_testHidden.end(), [&](const TestHidden& t) { return t.obj.get() == c.geo; });
            if (hide && it == g_testHidden.end()) {
                g_testHidden.push_back({ RE::NiPointer<RE::NiAVObject>(c.geo), c.geo->GetAppCulled() });
                c.geo->SetAppCulled(true);
            } else if (!hide && it != g_testHidden.end()) {
                c.geo->SetAppCulled(it->wasCulled);
                g_testHidden.erase(it);
            }
            label = c.group + ": " + c.label;
            ++n;
        }
        if (n) {
            logger::info("hair: [{:08X}] '{}'{} {} for testing", actor->GetFormID(), label, n > 1 ? std::format(" and {} more", n - 1) : "",
                hide ? "hidden" : "shown again");
        } else {
            logger::info("hair: [{:08X}] no mesh '{}' to {}", actor->GetFormID(), key, hide ? "hide" : "show");
        }
    }

    // An unsaved preview goes back to what is saved, or to the NPC's own hair.
    void EndPreview()
    {
        if (!g_target.previewing) {
            return;
        }
        g_target.previewing = false;
        auto* actor = TargetActor();
        if (!actor) {
            return;
        }
        // Back to what is saved, or to the original hair.
        logger::info("hair: [{:08X}] left without saving: {}", actor->GetFormID(), SavedFor(actor) ? "back to the saved bend" : "back to its own hair");
        if (auto bend = SavedFor(actor)) {
            g_target.current = *bend;
            if (actor->Is3DLoaded()) {
                ApplyTo(actor, *bend);
            }
        } else {
            g_target.current = {};
            RestoreActor(actor->GetFormID());
        }
    }

    void EndSession()
    {
        ShowAll();   // meshes hidden to find out which is which come back whenever hair mode ends
        EndPreview();
    }

    RE::Actor* Target() { return TargetActor(); }

    json State()
    {
        json j;
        {
            std::scoped_lock lock(g_lock);
            j["savedCount"] = g_saved.size();
            json list = json::array();
            for (auto it = g_saved.begin(); it != g_saved.end(); ++it) {
                json looks = json::array();
                if (const auto l = it.value().find("looks"); l != it.value().end() && l->is_object()) {
                    for (auto lt = l->begin(); lt != l->end(); ++lt) {
                        looks.push_back(lt.value().value("look", lt.key()));
                    }
                }
                list.push_back({ { "key", it.key() }, { "name", it.value().value("name", "") }, { "looks", looks } });
            }
            j["saved"] = std::move(list);
        }
        j["apply"] = ApplyEnabled();
        auto* actor = TargetActor();
        if (!actor) {
            j["target"] = nullptr;
            return j;
        }
        const char* name = actor->GetDisplayFullName();
        const bool loaded = actor->Is3DLoaded();
        const auto saved = SavedFor(actor);
        const auto look = LookOf(actor);
        json savedLooks = json::array();
        bool ownLook = false;
        {
            std::scoped_lock lock(g_lock);
            if (const auto it = g_saved.find(KeyOf(actor)); it != g_saved.end()) {
                if (const auto l = it->find("looks"); l != it->end() && l->is_object()) {
                    for (auto lt = l->begin(); lt != l->end(); ++lt) {
                        savedLooks.push_back(lt.value().value("look", lt.key()));
                    }
                }
                ownLook = LookBend(*it, look.key, false) != nullptr;
            }
        }
        json meshes = json::array();
        std::size_t shapes = 0;
        if (loaded) {
            const auto cands = Candidates(actor, true);
            const auto chosen = Selected(cands, g_target.current);
            // One row per key: copies of the same mesh (a worn item's model built once per slot) bend and hide together.
            std::unordered_map<std::string, std::size_t> row;
            for (const auto& c : cands) {
                shapes += c.hairPart ? 1 : 0;
                const bool testHidden = TestHiddenNow(c.geo);
                const bool selected = std::find(chosen.begin(), chosen.end(), c.geo) != chosen.end();
                if (const auto it = row.find(c.key); it != row.end()) {
                    auto& m = meshes[it->second];
                    m["copies"] = m["copies"].get<int>() + 1;
                    m["hidden"] = m["hidden"].get<bool>() && c.hidden && !testHidden;
                    m["testHidden"] = m["testHidden"].get<bool>() || testHidden;
                    m["selected"] = m["selected"].get<bool>() || selected;
                    continue;
                }
                row.emplace(c.key, meshes.size());
                meshes.push_back({ { "key", c.key }, { "label", c.label }, { "group", c.group }, { "hair", c.hairPart }, { "more", c.more },
                    { "copies", 1 },
                    { "hidden", c.hidden && !testHidden }, { "testHidden", testHidden }, { "selected", selected } });
            }
        }
        std::size_t edited = 0;
        if (const auto it = g_edited.find(actor->GetFormID()); it != g_edited.end()) {
            edited = it->second.shapes.size();
        }
        j["target"] = {
            { "name", name ? name : "" },
            { "key", KeyOf(actor) },
            { "runtime", (actor->GetFormID() >> 24) == 0xFF },
            { "loaded", loaded },
            { "hairShapes", shapes },
            { "meshes", meshes },
            { "editable", edited },
            { "saved", saved ? ToJson(*saved) : json(nullptr) },
            { "look", look.name },
            { "lookSaved", ownLook },          // saved for this look itself (not only the fallback from before looks)
            { "savedLooks", savedLooks },
            // Out of hair mode the page starts from what is saved for the look the NPC has now (a hood may have come off).
            { "current", ToJson(g_target.previewing ? g_target.current : saved.value_or(Hair::Bend{})) },
            { "previewing", g_target.previewing },
        };
        return j;
    }
}
