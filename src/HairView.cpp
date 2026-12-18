#include "HairView.h"

// SNX:GAME-HAIR-VIEW: relies on PlayerCamera::ToggleFreeCameraMode / Update and FreeCameraState's translation and
// rotation (x pitch, positive looks down; y yaw, 0 = +Y), and on ShadowSceneNode::AddLight / RemoveLight for a
// NiPointLight attached to the NPC's 3D (as Light Placer creates its lights).

namespace
{
    constexpr float kDegToRad = 0.01745329252f;
    constexpr float kLightDistance = 70.0f;
    constexpr float kLightRadius = 320.0f;

    // game thread
    bool g_ownCamera = false;                     // we turned the free camera on, so we turn it off
    std::optional<bool> g_autoVanity;             // the game's own idle camera switch, while hair mode holds it off

    // The game's auto-vanity camera (it starts circling the player after a while without input) runs off the camera
    // update this mode calls while the game is paused. It is held off while the hair camera is on and put back after.
    void HoldAutoVanity(RE::PlayerCamera* a_cam, bool a_hold)
    {
        auto& d = a_cam->GetRuntimeData2();
        if (a_hold) {
            if (!g_autoVanity) {
                g_autoVanity = d.allowAutoVanityMode;
            }
            d.allowAutoVanityMode = false;
            d.idleTimer = std::max(d.idleTimer, 60.0f);
        } else if (g_autoVanity) {
            d.allowAutoVanityMode = *g_autoVanity;
            g_autoVanity.reset();
        }
    }

    bool InAutoVanity(RE::PlayerCamera* a_cam)
    {
        return a_cam && a_cam->currentState && a_cam->currentState->id == RE::CameraState::kAutoVanity;
    }
    RE::NiPointer<RE::NiPointLight> g_light;
    RE::ActorHandle g_lightActor;
    RE::FormID g_lightActorId = 0;

    float Num(const json& a_j, const char* a_key, float a_def, float a_lo, float a_hi)
    {
        const auto it = a_j.find(a_key);
        if (it == a_j.end() || !it->is_number()) {
            return a_def;
        }
        const float v = it->get<float>();
        return std::isfinite(v) ? std::clamp(v, a_lo, a_hi) : a_def;
    }

    // The NPC's head in world space (falls back to a standing human's head height).
    RE::NiPoint3 HeadWorld(RE::Actor* a_actor)
    {
        static const RE::BSFixedString kHead{ "NPC Head [Head]" };
        if (auto* head = a_actor->GetNodeByName(kHead)) {
            return head->world.translate;
        }
        auto p = a_actor->GetPosition();
        p.z += 120.0f * a_actor->GetScale();
        return p;
    }

    // What the camera turns around before it is moved: on the head's line (the head node is on the NPC's middle), at
    // the height of the eyes (the skeleton's eye bone, or a little above the head node without one).
    RE::NiPoint3 FaceWorld(RE::Actor* a_actor, bool& a_fromEyes)
    {
        static const RE::BSFixedString kEyes{ "NPCEyeBone" };
        auto p = HeadWorld(a_actor);
        auto* eyes = a_actor->GetNodeByName(kEyes);
        a_fromEyes = eyes != nullptr;
        p.z = eyes ? eyes->world.translate.z : p.z + 8.0f * a_actor->GetScale();
        return p;
    }

    void CameraOff(bool a_update = true)
    {
        if (!g_ownCamera) {
            return;
        }
        g_ownCamera = false;
        auto* cam = RE::PlayerCamera::GetSingleton();
        if (cam && cam->IsInFreeCameraMode()) {
            cam->ToggleFreeCameraMode(false);
        }
        if (cam && InAutoVanity(cam)) {
            cam->ForceThirdPerson();   // the idle camera got in anyway: back behind the player
            logger::info("hair: the game's idle camera had taken over; back to the third-person camera");
        }
        if (cam) {
            HoldAutoVanity(cam, false);
            if (a_update) {
                cam->Update();
            }
        }
        logger::info("hair: camera back to the game's");
    }

    void CameraOn(RE::Actor* a_actor, const json& a_c)
    {
        auto* cam = RE::PlayerCamera::GetSingleton();
        if (!cam) {
            return;
        }
        HoldAutoVanity(cam, true);
        if (InAutoVanity(cam)) {
            cam->ForceThirdPerson();   // leave the idle camera before taking the free one
        }
        if (!cam->IsInFreeCameraMode()) {
            cam->ToggleFreeCameraMode(false);
            if (!cam->IsInFreeCameraMode()) {
                logger::warn("hair: the free camera did not turn on");
                return;
            }
            g_ownCamera = true;
            bool fromEyes = false;
            FaceWorld(a_actor, fromEyes);
            logger::info("hair: camera on the NPC (free camera), aimed at eye level ({})", fromEyes ? "the eye bone" : "no eye bone: a little above the head");
        }
        auto* state = cam->currentState ? static_cast<RE::FreeCameraState*>(cam->currentState.get()) : nullptr;
        if (!state || state->id != RE::CameraState::kFree) {
            return;
        }
        const float orbit = Num(a_c, "orbit", 0.0f, -180.0f, 180.0f) * kDegToRad;
        const float tilt = Num(a_c, "tilt", 0.0f, -85.0f, 85.0f) * kDegToRad;
        const float zoom = Num(a_c, "zoom", 80.0f, 10.0f, 500.0f) * std::max(a_actor->GetScale(), 0.1f);
        const float height = Num(a_c, "height", 0.0f, -140.0f, 50.0f);
        const float panX = Num(a_c, "panX", 0.0f, -100.0f, 100.0f);   // toward the NPC's right
        const float panY = Num(a_c, "panY", 0.0f, -100.0f, 100.0f);   // toward the NPC's front

        bool fromEyes = false;
        auto focus = FaceWorld(a_actor, fromEyes);
        const float facing = a_actor->GetAngleZ();   // the NPC's front is (sin, cos), their right (cos, -sin)
        focus.x += panX * std::cos(facing) + panY * std::sin(facing);
        focus.y += -panX * std::sin(facing) + panY * std::cos(facing);
        focus.z += height;
        const float a = facing + orbit;   // 0: on the NPC's front, looking at them
        const RE::NiPoint3 out{ std::sin(a) * std::cos(tilt), std::cos(a) * std::cos(tilt), std::sin(tilt) };
        const RE::NiPoint3 pos = focus + out * zoom;
        const RE::NiPoint3 look = out * -1.0f;   // unit length
        state->translation = pos;
        state->rotation.x = std::asin(std::clamp(-look.z, -1.0f, 1.0f));   // pitch: positive looks down
        state->rotation.y = std::atan2(look.x, look.y);                     // yaw: 0 looks along +Y
        cam->Update();   // also while the game is paused, when the game itself does not update the camera
    }

    void LightOff()
    {
        if (!g_light) {
            return;
        }
        if (auto* ssn = RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0]) {
            ssn->RemoveLight(g_light.get());
        }
        if (auto* parent = g_light->parent) {
            parent->DetachChild(g_light.get());
        }
        g_light.reset();
        g_lightActor = {};
        g_lightActorId = 0;
        logger::info("hair: light removed");
    }

    void LightOn(RE::Actor* a_actor, const json& a_l)
    {
        auto* root = a_actor->Get3D() ? a_actor->Get3D()->AsNode() : nullptr;
        auto* ssn = RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
        if (!root || !ssn) {
            return;
        }
        if (g_light && g_lightActorId != a_actor->GetFormID()) {
            LightOff();
        }
        const float brightness = Num(a_l, "brightness", 1.5f, 0.1f, 6.0f);
        const float warmth = Num(a_l, "warmth", 0.3f, 0.0f, 1.0f);
        const float direction = Num(a_l, "direction", 35.0f, -180.0f, 180.0f) * kDegToRad;
        const float height = Num(a_l, "height", 10.0f, -80.0f, 60.0f);

        auto& ld = [&]() -> RE::NiLight::LIGHT_RUNTIME_DATA& {
            if (!g_light) {
                g_light.reset(RE::NiPointLight::Create());
                g_light->name = "SNSextras hair light";
                root->AttachChild(g_light.get(), true);
                auto& d = g_light->GetLightRuntimeData();
                d.ambient = RE::NiColor{ 0.0f, 0.0f, 0.0f };
                d.radius = RE::NiPoint3{ kLightRadius, kLightRadius, kLightRadius };
                g_light->SetLightAttenuation(kLightRadius);
                RE::ShadowSceneNode::LIGHT_CREATE_PARAMS params{};
                params.dynamic = true;
                params.shadowLight = false;
                params.portalStrict = false;
                params.affectLand = true;
                params.affectWater = false;
                params.neverFades = true;
                params.fov = 1.0f;
                params.falloff = 1.0f;
                params.nearDistance = 5.0f;
                params.depthBias = 0.0f;
                params.sceneGraphIndex = 0;
                params.restrictedNode = nullptr;
                params.lensFlareData = nullptr;
                ssn->AddLight(g_light.get(), params);
                g_lightActor = a_actor->GetHandle();
                g_lightActorId = a_actor->GetFormID();
                logger::info("hair: light on [{:08X}]", g_lightActorId);
            }
            return g_light->GetLightRuntimeData();
        }();
        // White at 0 warmth, candle-warm at 1.
        ld.diffuse = RE::NiColor{ 1.0f, 1.0f - 0.18f * warmth, 1.0f - 0.40f * warmth };
        ld.fade = brightness;

        // Placed in the NPC's own space (the light is the root's child): direction 0 is in front of them.
        const float scale = std::max(root->world.scale, 0.01f);
        const auto headLocal = root->world.Invert() * HeadWorld(a_actor);
        g_light->local.translate = RE::NiPoint3{ std::sin(direction) * kLightDistance / scale, std::cos(direction) * kLightDistance / scale,
            headLocal.z + height / scale };
        RE::NiUpdateData update{};
        g_light->Update(update);
    }
}

namespace HairView
{
    void Apply(RE::Actor* a_actor, const json& a_view)
    {
        if (!a_actor || !a_actor->Is3DLoaded() || !a_view.is_object()) {
            return;
        }
        const auto camera = a_view.value("camera", json::object());
        const auto light = a_view.value("light", json::object());
        if (camera.is_object() && camera.value("on", false)) {
            CameraOn(a_actor, camera);
        } else {
            CameraOff();
        }
        if (light.is_object() && light.value("on", false)) {
            LightOn(a_actor, light);
        } else {
            LightOff();
        }
    }

    void End(bool a_updateCamera)
    {
        CameraOff(a_updateCamera);
        LightOff();
    }

    void OnUnloaded(RE::FormID a_id)
    {
        if (g_light && g_lightActorId == a_id) {
            LightOff();
        }
    }

    void OnGameLoaded()
    {
        // A save is never meant to load into the free camera. If it does (a save made while the hair camera was on,
        // or one left over from an older version), the game's camera comes back.
        g_ownCamera = false;
        auto* cam = RE::PlayerCamera::GetSingleton();
        if (cam) {
            HoldAutoVanity(cam, false);
        }
        if (cam && cam->IsInFreeCameraMode()) {
            cam->ToggleFreeCameraMode(false);
            logger::info("hair: the free camera was on after the save loaded; the game's camera is back");
        }
        if (cam && InAutoVanity(cam)) {
            cam->ForceThirdPerson();
            logger::info("hair: the idle (auto-vanity) camera was on after the save loaded; back to the third-person camera");
        }
    }

    json State() { return { { "camera", g_ownCamera }, { "light", static_cast<bool>(g_light) } }; }
}
