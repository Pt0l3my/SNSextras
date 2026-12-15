#include "Hair.h"

#include "Config.h"
#include "HairView.h"

#include <filesystem>
#include <fstream>
#include <thread>

// SNX:GAME-HAIR-MESH: relies on the game's NiObject deep copy for NiSkinPartition, the SE/AE layout of
// NiSkinPartition / BSGraphics::TriShape / NiSkinInstance (lock at 0x60), BSDynamicTriShape's dynamic data, and head
// parts being named after their editor IDs inside the face node (CommonLib's Actor::GetHeadPartObject does the same).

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
    json g_saved = json::object();   // key -> { name, front, side, lift, start }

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
        b.start = Num(a_j, "start", 40.0f, 5.0f, 95.0f);
        b.blend = Num(a_j, "blend", 8.0f, 1.0f, 40.0f);
        const auto strands = a_j.value("strands", std::string("front"));
        b.strands = (strands == "back" || strands == "all") ? strands : "front";
        return b;
    }

    json ToJson(const Hair::Bend& a_b)
    {
        return { { "front", a_b.front }, { "side", a_b.side }, { "lift", a_b.lift }, { "spread", a_b.spread }, { "start", a_b.start },
            { "blend", a_b.blend }, { "strands", a_b.strands } };
    }

    bool IsZero(const Hair::Bend& a_b) { return a_b.front == 0.0f && a_b.side == 0.0f && a_b.lift == 0.0f && a_b.spread == 0.0f; }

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
    };

    std::unordered_map<RE::FormID, Edited> g_edited;   // game thread
    std::unordered_map<RE::FormID, std::vector<const void*>> g_failed;   // game thread: hair that could not be prepared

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
    bool UpdateTransform(Shape& a_s, RE::Actor* a_actor)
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

    RE::NiPoint3 ReadActor(const Shape& a_s, const std::uint8_t* a_vertex);

    // Height range of all the hair, and the head's centre from the scalp (the top 15% of the hair), in the NPC's space.
    void MeasureAll(Edited& a_e)
    {
        a_e.hMin = std::numeric_limits<float>::max();
        a_e.hMax = std::numeric_limits<float>::lowest();
        float fMin = std::numeric_limits<float>::max(), fMax = std::numeric_limits<float>::lowest();
        for (const auto& s : a_e.shapes) {
            for (std::uint32_t i = 0; i < s.count; ++i) {
                const auto v = ReadActor(s, s.origBytes.data() + static_cast<std::size_t>(i) * s.stride);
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
                const auto v = ReadActor(s, s.origBytes.data() + static_cast<std::size_t>(i) * s.stride);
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
        a_s.stride = desc.GetSize();
        a_s.posOffset = desc.GetAttributeOffset(RE::BSGraphics::Vertex::Attribute::VA_POSITION);
        a_s.full = desc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_FULLPREC);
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
        UpdateTransform(a_s, a_actor);
        return true;
    }

    // A dynamic hair mesh keeps its positions in a per-actor float4 array the game uploads every frame.
    bool PrepareDynamic(Shape& a_s, RE::Actor* a_actor, RE::BSDynamicTriShape* a_dyn)
    {
        auto& d = a_dyn->GetDynamicTrishapeRuntimeData();
        if (!d.dynamicData || d.dataSize < 16) {
            return false;
        }
        a_s.dynamic = true;
        a_s.skin.reset(a_dyn->GetGeometryRuntimeData().skinInstance.get());
        a_s.full = true;
        a_s.stride = 16;
        a_s.posOffset = 0;
        a_s.count = d.dataSize / 16;
        {
            RE::BSSpinLockGuard guard(d.lock);
            const auto* src = static_cast<const std::uint8_t*>(d.dynamicData);
            a_s.origBytes.assign(src, src + static_cast<std::size_t>(a_s.count) * 16);
        }
        UpdateTransform(a_s, a_actor);
        return true;
    }

    // Writes the bent vertices. A vertex moves by the full offset once it is "Blend" units below the height where the
    // bend starts, and by a smoothly growing share of it in between, so every strand that reaches below that band (a
    // strand over the chest as much as the longest one) moves by the same amount and the hair above never moves.
    // "Strands" weighs in a soft edge at the head's centre. Vertices that share a position (UV seams) get the same
    // weight, so the mesh never tears. Worked out in the NPC's own space, the offset turned back into the mesh's.
    void Write(Shape& a_s, const Edited& a_e, const Hair::Bend& a_b)
    {
        std::vector<std::uint8_t> bytes = a_s.origBytes;
        const float h0 = a_e.hMax - (a_e.hMax - a_e.hMin) * (a_b.start / 100.0f);
        const float blend = std::max(a_b.blend, 0.5f);
        const int part = a_b.strands == "back" ? -1 : (a_b.strands == "all" ? 0 : 1);
        const RE::NiMatrix3 back = a_s.fromActor.rotate;
        const float backScale = a_s.fromActor.scale;
        if (!IsZero(a_b)) {
            for (std::uint32_t i = 0; i < a_s.count; ++i) {
                auto* vertex = bytes.data() + static_cast<std::size_t>(i) * a_s.stride;
                const auto v = ReadPos(a_s, vertex);
                const auto va = a_s.toActor * v;
                float w = Smooth((h0 - va.z) / blend);
                if (w <= 0.0f) {
                    continue;
                }
                if (part != 0) {
                    const float inFront = Smooth((va.y - a_e.fCenter + a_e.fBand) / (2.0f * a_e.fBand));
                    w *= part > 0 ? inFront : 1.0f - inFront;
                    if (w <= 0.0f) {
                        continue;
                    }
                }
                float sideways = a_b.side;
                if (a_b.spread != 0.0f) {
                    sideways += a_b.spread * std::clamp((va.x - a_e.sCenter) / 1.5f, -1.0f, 1.0f);
                }
                const RE::NiPoint3 d = (back * RE::NiPoint3{ sideways, a_b.front, a_b.lift }) * (backScale * w);
                WritePos(a_s, vertex, { v.x + d.x, v.y + d.y, v.z + d.z });
            }
        }

        if (a_s.dynamic) {
            auto* dyn = a_s.geometry ? a_s.geometry->AsDynamicTriShape() : nullptr;
            if (!dyn) {
                return;
            }
            auto& d = dyn->GetDynamicTrishapeRuntimeData();
            RE::BSSpinLockGuard guard(d.lock);
            if (d.dynamicData && d.dataSize >= bytes.size()) {
                std::memcpy(d.dynamicData, bytes.data(), bytes.size());
            }
            return;
        }

        if (!a_s.copy || !a_s.buffer) {
            return;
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
        }
        renderer->Unlock();
    }

    void Restore(Shape& a_s)
    {
        if (a_s.dynamic) {
            if (auto* dyn = a_s.geometry ? a_s.geometry->AsDynamicTriShape() : nullptr; dyn) {
                auto& d = dyn->GetDynamicTrishapeRuntimeData();
                RE::BSSpinLockGuard guard(d.lock);
                if (d.dynamicData && d.dataSize >= a_s.origBytes.size()) {
                    std::memcpy(d.dynamicData, a_s.origBytes.data(), a_s.origBytes.size());
                }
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

    // This NPC's edited hair meshes, prepared on first use (or again when its 3D was rebuilt).
    Edited* EditedFor(RE::Actor* a_actor)
    {
        const auto id = a_actor->GetFormID();
        const auto geos = HairGeometries(a_actor);
        if (geos.empty()) {
            return nullptr;
        }
        if (auto it = g_edited.find(id); it != g_edited.end()) {
            bool same = it->second.shapes.size() == geos.size();
            for (std::size_t i = 0; same && i < geos.size(); ++i) {
                same = it->second.shapes[i].geometry.get() == geos[i];
            }
            if (same) {
                return &it->second;
            }
            g_edited.erase(it);   // rebuilt 3D: the old meshes are gone
        }
        const std::vector<const void*> key(geos.begin(), geos.end());
        if (const auto it = g_failed.find(id); it != g_failed.end() && it->second == key) {
            return nullptr;   // tried these meshes already
        }
        Edited e;
        e.actor = a_actor->GetHandle();
        for (auto* geo : geos) {
            Shape s;
            s.name = geo->name.c_str();
            s.geometry.reset(geo);
            const bool ok = geo->AsDynamicTriShape() ? PrepareDynamic(s, a_actor, geo->AsDynamicTriShape()) : PrepareStatic(s, a_actor, geo);
            logger::info("hair: [{:08X}] '{}': {} {} vertices ({}, {} precision){}", id, s.name, ok ? "prepared" : "could not prepare",
                s.count, s.dynamic ? "dynamic" : "static", s.full ? "full" : "half", ok ? "" : ": left as it is");
            if (ok) {
                e.shapes.push_back(std::move(s));
            }
        }
        if (e.shapes.empty()) {
            g_failed[id] = key;
            return nullptr;
        }
        g_failed.erase(id);
        MeasureAll(e);
        logger::info("hair: [{:08X}] {} mesh(es) of {}: height {:.1f} to {:.1f} in the NPC's space, head centre {:.1f} front, {:.1f} side", id,
            e.shapes.size(), geos.size(), e.hMin, e.hMax, e.fCenter, e.sCenter);
        return &(g_edited[id] = std::move(e));
    }

    bool ApplyTo(RE::Actor* a_actor, const Hair::Bend& a_b)
    {
        auto* e = EditedFor(a_actor);
        if (!e) {
            return false;
        }
        bool moved = false;
        for (auto& s : e->shapes) {
            moved = UpdateTransform(s, a_actor) || moved;
        }
        if (moved) {
            MeasureAll(*e);   // the first look may have been before the NPC's 3D had its place in the world
        }
        for (auto& s : e->shapes) {
            Write(s, *e, a_b);
        }
        return true;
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

    std::optional<Hair::Bend> SavedFor(RE::Actor* a_actor)
    {
        std::scoped_lock lock(g_lock);
        const auto key = KeyOf(a_actor);
        if (g_saved.contains(key)) {
            return FromJson(g_saved[key]);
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
            return;
        }
        if (a_onlyIfNew) {
            const auto it = g_edited.find(a_actor->GetFormID());
            if (it != g_edited.end()) {
                const auto geos = HairGeometries(a_actor);
                bool same = it->second.shapes.size() == geos.size();
                for (std::size_t i = 0; same && i < geos.size(); ++i) {
                    same = it->second.shapes[i].geometry.get() == geos[i];
                }
                if (same) {
                    return;
                }
            }
        }
        if (ApplyTo(a_actor, *bend)) {
            logger::info("hair: [{:08X}] {}: saved bend applied", a_actor->GetFormID(), KeyOf(a_actor));
        }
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
        HairView::End();
        std::vector<RE::FormID> ids;
        for (const auto& [id, e] : g_edited) {
            ids.push_back(id);
        }
        for (const auto id : ids) {
            RestoreActor(id);   // the old world's 3D still exists here; leave it as the game made it
        }
        g_failed.clear();
        g_target = {};
    }

    void OnGameLoaded()
    {
        g_worldReady = true;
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
        }
        g_target.previewing = true;
        ApplyTo(actor, g_target.current);
    }

    void Save()
    {
        auto* actor = TargetActor();
        if (!actor) {
            return;
        }
        const auto key = KeyOf(actor);
        const auto& b = g_target.current;
        if (IsZero(b)) {
            Reset();   // nothing to keep
            return;
        }
        auto entry = ToJson(b);
        const char* name = actor->GetDisplayFullName();
        entry["name"] = name ? name : "";
        {
            std::scoped_lock lock(g_lock);
            g_saved[key] = entry;
        }
        WriteSaved();
        g_target.previewing = false;
        ApplyTo(actor, b);
        logger::info("hair: saved {}: front {:.1f}, side {:.1f}, lift {:.1f}, spread {:.1f}, from {:.0f}%, {} strands", key, b.front,
            b.side, b.lift, b.spread, b.start, b.strands);
    }

    void Revert()
    {
        g_target.previewing = true;   // so EndSession restores
        EndSession();
    }

    void Reset()
    {
        auto* actor = TargetActor();
        if (!actor) {
            return;
        }
        const auto key = KeyOf(actor);
        {
            std::scoped_lock lock(g_lock);
            g_saved.erase(key);
        }
        WriteSaved();
        RestoreActor(actor->GetFormID());
        g_target.current = {};
        g_target.previewing = false;
        logger::info("hair: reset {}", key);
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

    void EndSession()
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

    RE::Actor* Target() { return TargetActor(); }

    json State()
    {
        json j;
        {
            std::scoped_lock lock(g_lock);
            j["savedCount"] = g_saved.size();
            json list = json::array();
            for (auto it = g_saved.begin(); it != g_saved.end(); ++it) {
                list.push_back({ { "key", it.key() }, { "name", it.value().value("name", "") } });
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
        std::size_t shapes = loaded ? HairGeometries(actor).size() : 0;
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
            { "editable", edited },
            { "saved", saved ? ToJson(*saved) : json(nullptr) },
            { "current", ToJson(g_target.current) },
            { "previewing", g_target.previewing },
        };
        return j;
    }
}
