#include "Page.h"

#include "Versions.h"

// SNX:PRISMAUI-API: vendored PrismaUI API header (as in SNChatbox).
#include "PrismaUI_API.h"

#include <filesystem>

// Fallback when Magelight UI is not installed. The view is created hidden and only shown, and focused, while the page
// is open; the page closes itself on Escape or its close button.

namespace
{
    class PrismaHost final : public Host
    {
    public:
        explicit PrismaHost(PRISMA_UI_API::IVPrismaUI1* a_api) :
            _api(a_api)
        {}

        const char* Name() const override { return "PrismaUI"; }

        std::string Version() const override { return Versions::Dll(L"PrismaUI.dll"); }

        bool Create() override
        {
            _view = _api->CreateView(Hosts::kPageRelative, &PrismaHost::OnDomReady);
            if (!_view || !_api->IsValid(_view)) {
                logger::error("PrismaUI: CreateView({}) failed", Hosts::kPageRelative);
                return false;
            }
            _api->Hide(_view);
            _api->RegisterJSListener(_view, Page::kChannel, &PrismaHost::OnListener);
            logger::info("PrismaUI: page view {} on Data/PrismaUI/views/{}", _view, Hosts::kPageRelative);
            return true;
        }

        void Call(const char* a_fn, const std::string& a_arg) override
        {
            if (_view) {
                _api->InteropCall(_view, a_fn, a_arg.c_str());
            }
        }

        void Open(bool a_pauseGame) override
        {
            _api->Show(_view);
            if (_api->Focus(_view, a_pauseGame, false)) {
                Page::OnOpened();
            } else {
                logger::info("PrismaUI: focus refused");
                _api->Hide(_view);
                Page::OnClosed();
            }
        }

        void Close() override
        {
            if (_api->HasFocus(_view)) {
                _api->Unfocus(_view);
            }
            _api->Hide(_view);
            Page::OnClosed();
        }

        bool OtherUIActive() override
        {
            if (_api->HasAnyActiveFocus() && !_api->HasFocus(_view)) {
                return true;
            }
            // SkyrimNet may draw through Magelight while this page uses PrismaUI: its dashboard is then a UI-mode page.
            if (GetModuleHandleW(L"Magelight.dll")) {
                if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen("MagelightFocus")) {
                    return true;
                }
            }
            return false;
        }

    private:
        static void OnDomReady(PrismaView)
        {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([]() { Page::Refresh(); });
            }
        }

        // Called by PrismaUI inside its frame: copy and defer, never re-enter PrismaUI from here.
        static void OnListener(const char* a_argument)
        {
            std::string text(a_argument ? a_argument : "");
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([text = std::move(text)]() { Page::OnRaw(text); });
            }
        }

        PRISMA_UI_API::IVPrismaUI1* _api;
        PrismaView _view = 0;
    };
}

namespace Hosts
{
    Host* CreatePrisma()
    {
        auto* api = static_cast<PRISMA_UI_API::IVPrismaUI1*>(PRISMA_UI_API::RequestPluginAPI(PRISMA_UI_API::InterfaceVersion::V1));
        if (!api) {
            logger::info("PrismaUI not found");
            return nullptr;
        }
        return new PrismaHost(api);
    }

    std::string PagePathAbsolute()
    {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        const auto p = std::filesystem::path(buf).parent_path() / L"Data" / L"PrismaUI" / L"views" / L"SNSextras" / L"index.html";
        const auto u8 = p.u8string();
        return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    }
}
