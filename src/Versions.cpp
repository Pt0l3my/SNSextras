#include "Versions.h"

#include <filesystem>
#include <fstream>

#include <winver.h>

namespace
{
    std::string Format(unsigned a_major, unsigned a_minor, unsigned a_patch, unsigned a_build)
    {
        auto s = std::to_string(a_major) + "." + std::to_string(a_minor) + "." + std::to_string(a_patch);
        if (a_build) {
            s += "." + std::to_string(a_build);
        }
        return s;
    }

    std::string FileVersion(HMODULE a_module)
    {
        wchar_t path[MAX_PATH]{};
        if (!GetModuleFileNameW(a_module, path, MAX_PATH)) {
            return {};
        }
        DWORD ignored = 0;
        const DWORD size = GetFileVersionInfoSizeW(path, &ignored);
        if (!size) {
            return {};
        }
        std::vector<std::byte> data(size);
        if (!GetFileVersionInfoW(path, 0, size, data.data())) {
            return {};
        }
        VS_FIXEDFILEINFO* info = nullptr;
        UINT len = 0;
        if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &len) || !info || !len) {
            return {};
        }
        if (!info->dwFileVersionMS && !info->dwFileVersionLS) {
            return {};
        }
        return Format(HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS), HIWORD(info->dwFileVersionLS),
            LOWORD(info->dwFileVersionLS));
    }

    // CommonLibSSE-NG plugins export SKSEPlugin_Version: { uint32 dataVersion; uint32 pluginVersion; char name[256]; ... }
    // with pluginVersion packed as major << 24 | minor << 16 | patch << 4 | build.
    std::string DeclaredVersion(HMODULE a_module)
    {
        const auto* decl = reinterpret_cast<const std::uint32_t*>(GetProcAddress(a_module, "SKSEPlugin_Version"));
        if (!decl || !decl[1]) {
            return {};
        }
        const auto v = decl[1];
        return Format(v >> 24, (v >> 16) & 0xFF, (v >> 4) & 0xFFF, v & 0xF);
    }

    std::filesystem::path LayerFolder(std::string_view a_id)
    {
        return std::filesystem::path("Data/SKSE/Plugins/SkyrimNet/external") / std::string(a_id);
    }

    class StringResult final : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        explicit StringResult(std::function<void(std::string)> a_fn) :
            fn_(std::move(a_fn))
        {}

        void operator()(RE::BSScript::Variable a_result) override
        {
            fn_(a_result.IsString() ? std::string(a_result.GetString()) : std::string{});
        }

        bool CanSave() const override { return false; }
        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

    private:
        std::function<void(std::string)> fn_;
    };
}

namespace Versions
{
    std::string Dll(const wchar_t* a_name)
    {
        const auto module = GetModuleHandleW(a_name);
        if (!module) {
            return {};
        }
        auto v = FileVersion(module);
        return v.empty() ? DeclaredVersion(module) : v;
    }

    std::string Layer(std::string_view a_id)
    {
        try {
            std::ifstream in(LayerFolder(a_id) / "manifest.json", std::ios::binary);
            if (!in) {
                return {};
            }
            const auto j = json::parse(in, nullptr, false);
            return j.is_object() && j.contains("version") && j["version"].is_string() ? j["version"].get<std::string>() : std::string{};
        } catch (...) {
            return {};
        }
    }

    bool LayerExists(std::string_view a_id)
    {
        std::error_code ec;
        return std::filesystem::exists(LayerFolder(a_id) / "manifest.json", ec);
    }

    void QuestScriptString(std::vector<std::string> a_files, const char* a_script, const char* a_function,
        std::function<void(std::string)> a_done)
    {
        auto* dh = RE::TESDataHandler::GetSingleton();
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!dh || !policy) {
            a_done({});
            return;
        }
        for (const auto& name : a_files) {
            const auto* file = dh->LookupModByName(name);
            if (!file) {
                continue;
            }
            for (auto* q : dh->GetFormArray<RE::TESQuest>()) {
                if (!q || q->GetFile(0) != file) {
                    continue;
                }
                const auto handle = policy->GetHandleForObject(q->GetFormType(), q);
                RE::BSTSmartPointer<RE::BSScript::Object> obj;
                if (handle == policy->EmptyHandle() || !vm->FindBoundObject(handle, a_script, obj) || !obj) {
                    continue;
                }
                auto* args = RE::MakeFunctionArguments();
                RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback(new StringResult(a_done));
                const bool sent = vm->DispatchMethodCall(handle, a_script, a_function, args, callback);
                delete args;
                if (!sent) {
                    a_done({});
                }
                return;
            }
        }
        a_done({});
    }
}
