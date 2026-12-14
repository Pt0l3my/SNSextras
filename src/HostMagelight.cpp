#include "Page.h"

// SNX:MAGELIGHT-API: vendored Magelight UI API header (as in SNChatbox).
#include "MagelightUI_API.h"

// One panel view, hidden until the page is opened. Magelight keeps a carrier menu open while an interactive view is
// shown, so the view is only on screen while the player is on the page: opening asks for UI mode, and the view is
// hidden again as soon as UI mode ends (Escape, the close button, a load).

namespace
{
    using namespace MAGELIGHT_API;

    constexpr std::uint32_t kMinHost = PackVersion(0, 30, 1);   // PostGameTask

    class MagelightHost final : public Host
    {
    public:
        explicit MagelightHost(const MagelightApi4* a_api) :
            _api(a_api)
        {}

        const char* Name() const override { return "Magelight UI"; }

        std::string Version() const override { return _api->hostVersion ? _api->hostVersion : ""; }

        bool Create() override
        {
            ModDesc desc{};
            desc.size = sizeof(desc);
            desc.modId = "SNSextras";
            desc.displayName = "SNSextras";
            desc.modVersion = PackVersion(PLUGIN_VERSION_MAJOR, PLUGIN_VERSION_MINOR, PLUGIN_VERSION_PATCH);
            desc.minHostVersion = kMinHost;
            desc.callbackThread = CallbackThread::GameThread;
            desc.onEvent = &MagelightHost::OnEvent;
            desc.user = this;
            if (const auto r = _api->RegisterMod(&desc, &_mod); r != Result::Ok) {
                logger::error("Magelight: RegisterMod failed ({})", static_cast<int>(r));
                return false;
            }
            const auto page = Hosts::PagePathAbsolute();
            ViewDesc vd{};
            vd.size = sizeof(vd);
            vd.name = "page";
            vd.htmlPath = page.c_str();
            vd.anchor = Anchor::TopLeft;
            vd.fullscreen = true;
            vd.clickThrough = false;
            vd.startVisible = false;
            vd.layer = Layer::Panel;
            vd.uiScale = 0.0f;
            if (const auto r = _api->CreateViewEx(_mod, &vd, &_view); r != Result::Ok || !_view) {
                logger::error("Magelight: CreateViewEx({}) failed: {}", page, _api->GetLastErrorMessage(_mod));
                return false;
            }
            // Painted while hidden, so the first frame after opening is never blank.
            if (_api->hostVersionNumber >= PackVersion(0, 31, 11) && _api->QueryCapability("prepaint") == 1) {
                _api->SetViewPrepaint(_view, true);
            }
            if (_api->RegisterJSListenerEx(_view, Page::kChannel, &MagelightHost::OnListener, this) != Result::Ok) {
                logger::error("Magelight: listener refused: {}", _api->GetLastErrorMessage(_mod));
                return false;
            }
            logger::info("Magelight {}: page view {} on {}", Version(), _view, page);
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
            _api->ShowView(_view, true);   // UI mode is granted to a visible view only
            const auto r = _api->RequestUIMode(_view, a_pauseGame ? kUIModeFlagPause : kUIModeFlagNone);
            if (r != Result::Ok) {
                logger::info("Magelight: UI mode not granted ({})", static_cast<int>(r));
                _api->ShowView(_view, false);
                Page::OnClosed();
            }
        }

        void Close() override
        {
            // A request still queued is withdrawn; otherwise UI mode is released and UIModeExited hides the view.
            if (_api->hostVersionNumber >= PackVersion(1, 1, 0) && _api->QueryCapability("uiModeCancel") == 1 &&
                _api->CancelUIModeRequest(_mod) == Result::Ok) {
                _api->ShowView(_view, false);
                Page::OnClosed();
                return;
            }
            if (_api->ReleaseUIMode(_mod) != Result::Ok) {
                _api->ShowView(_view, false);
                Page::OnClosed();
            }
        }

        bool OtherUIActive() override { return _api->IsUIModeActive() && _api->GetUIModeOwner() != _mod; }

    private:
        // Game thread (CallbackThread::GameThread).
        static void OnEvent(const EventData* a_ev, void* a_user)
        {
            auto* self = static_cast<MagelightHost*>(a_user);
            if (!a_ev || !self || (a_ev->view && a_ev->view != self->_view)) {
                return;
            }
            switch (a_ev->type) {
            case Event::UIModeEntered:
                Page::OnOpened();
                break;
            case Event::UIModeExited:
            case Event::UIModeRefused:
                self->_api->ShowView(self->_view, false);
                Page::OnClosed();
                break;
            case Event::ViewDomReady:
            case Event::ViewReloaded:
                self->_api->InteropCall(self->_view, "snsxPing", "");
                break;
            case Event::ViewLoadFailed:
                logger::error("Magelight: the page failed to load: {}", a_ev->detail ? a_ev->detail : "");
                break;
            case Event::ConsoleMessage:
                if (a_ev->x >= 2) {
                    logger::error("page console: {}", a_ev->detail ? a_ev->detail : "");
                } else if (a_ev->x == 1) {
                    logger::warn("page console: {}", a_ev->detail ? a_ev->detail : "");
                }
                break;
            case Event::RenderDead:
                logger::error("Magelight: renderer disabled for this session");
                break;
            default:
                break;
            }
        }

        // Render thread: copy the argument and hand it to the game thread through Magelight's poster (never SKSE's
        // task queue from inside a frame).
        static void OnListener(ViewId, const char* a_argument, void* a_user)
        {
            auto* self = static_cast<MagelightHost*>(a_user);
            if (!self) {
                return;
            }
            auto* text = new std::string(a_argument ? a_argument : "");
            auto run = [](void* a_p) {
                std::unique_ptr<std::string> t(static_cast<std::string*>(a_p));
                Page::OnRaw(*t);
            };
            if (self->_api->PostGameTask(run, text) != Result::Ok) {
                delete text;
            }
        }

        const MagelightApi4* _api;
        ModId _mod = 0;
        ViewId _view = 0;
    };
}

namespace Hosts
{
    Host* CreateMagelight()
    {
        const auto* api = RequestApi4();
        if (!api) {
            logger::info("Magelight UI not found");
            return nullptr;
        }
        if (api->hostVersionNumber < kMinHost) {
            logger::warn("Magelight UI {} is older than 0.30.1; not using it", api->hostVersion ? api->hostVersion : "?");
            return nullptr;
        }
        return new MagelightHost(api);
    }
}
