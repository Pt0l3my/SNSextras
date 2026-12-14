# SNSextras: SkyrimNet OStim and DeD Integration

A SkyrimNet plugin with a small SKSE DLL (`SNOStimDeD.dll`). It adds two things and needs only SkyrimNet: OStimNet and
Delectatio et Dominium (DeD) are detected on their own, and a part whose mod is missing stays off.

- **OmniSight OStim scenes.** While OStimNet reports an OStim scene the player is in, can see, or is near (about
  20 m), OmniSight scene captures describe the scene and its participants explicitly instead of the place alone.
  When DeD's cum module is installed, each participant's cum locations are added. Based on Severause's
  Omnisight_Ostim prompt, ported to SkyrimNet 1.4.2's plugin layout and OStimNet 2.10's scene data.
- **DeD cum comments that respect sight and scenes.** DeD tells every NPC in the same cell about a cum-marked
  person. This plugin replaces three files of DeD's cum module so the facts, and the comments, only reach NPCs who
  can see the marked person, and not while either of them is in an OStim scene.

## Requirements

- SkyrimNet 1.4.2 or later (Beta 25 plugin layout), with SKSE and Address Library.
- Optional: OStimNet 2.10 or later (OStim scenes).
- Optional: Delectatio et Dominium 0.7 or later with its cum module (DeD_Cum.esp and DeDService.dll).

## Install

Install the release zip with Mod Organizer 2 like any mod. It holds `SKSE/Plugins/SNOStimDeD.dll` and the SkyrimNet
plugin folder `SKSE/Plugins/SkyrimNet/external/community.sn-ostim-ded/`.

- SkyrimNet places a newly installed plugin at the top of its plugin order. Keep it above **DeD Cum**
  (`regalrascal.cum`): its three DeD files only apply from above it.
- It replaces the earlier stand-alone "OmniSight OStim" port and "DeD Cum - Sight and Scene Patch". Remove those.

## Settings

SkyrimNet dashboard, **Settings > Plugins > SNOStimDeD**:

| Setting | Default | What it does |
|---|---|---|
| Describe OStim scenes in scene captures | on | The OmniSight part. Needs OStimNet. |
| Add DeD cum marks to those descriptions | on | Lists each participant's cum locations. Needs DeD's cum module. |
| Only NPCs who can see the marked person | on | Line of sight between the NPC and the marked person. |
| Not while the commenting NPC is in a scene | on | An NPC in an OStim scene gets no cum facts about others. |
| Not while the marked person is in a scene | on | Nobody comments on someone mid-scene. |
| Show what was detected when a save loads | on | One notification per session. |

With all three DeD settings off, DeD's own behaviour and wording are used unchanged.

## Detection

At start-up the DLL checks for `OStim.esp`, `TT_OStimNet.esp`, `OStimNet.dll`, `DeD_Framework.esp`, `DeD_Cum.esp`,
`DeD_FHU.esp`, `DeD_SlaveTats.esp` and `DeDService.dll`. After a save loads, and whenever the Journal menu (MCM)
closes, it reads DeD's own toggles: the master switch, cum detection, and Follow-up Prompt (the narration that makes
NPCs comment only runs while Follow-up Prompt is on).

- **Notification:** once per session, for example `SN OStim+DeD: OStimNet found. DeD cum found (Follow-up Prompt off).`
- **Log:** `My Games/Skyrim Special Edition/SKSE/SNOStimDeD.log`.
- **Decorator:** `snod_state(player.UUID)` returns the settings and everything detected, as JSON.

### Why a DLL

A SkyrimNet template that calls a decorator nobody registered fails to render, even inside an `{% if %}` that is
never taken. The prompts here call OStimNet's `ostimnet_active_scenes` and `ostimnet_actor_scene` and DeD's
`get_ded_cum` and `get_ded_cum_any`. When OStimNet.dll is not loaded, or DeD's cum module cannot register its
decorators (DeD_Cum.esp or DeDService.dll missing), the DLL registers stand-ins under those names that answer
"no scene" and "nobody marked". When a mod is present, its own decorators are left alone.

## What the DeD part changes

The plugin replaces these files of DeD's cum module (`regalrascal.cum`):

- `triggers/sdb_cum_ambient_narr.yaml`, the Follow-up Prompt narration. It names only the NPCs who qualify. When
  nobody does, the narration is empty, so no cum line reaches anyone.
- `prompts/submodules/user_final_instructions/0520_ded_cum_disposition.prompt`, the witness reaction instruction.
- `prompts/submodules/character_bio/0175_ded_cum.prompt`. Only its Who Is Nearby part changes; a character's own
  Your Body facts are kept as DeD wrote them.

Limits: DeD also sends a plain "Nearby characters notice ..." event every minute to everyone nearby; that one is not
covered. The bio check looks at the marked person DeD picks (the nearest one in the cell).

## Building

GitHub Actions builds the DLL on Windows (MSVC, CommonLibSSE-NG from the pinned overlay port in `ports/`, vcpkg) and
stages the MO2 folder. Main-branch builds push the zip to the `build-output` branch. To publish a release, run the
workflow with a version such as `v1.0.0`, or push a `v*` tag.

## Credits and licenses

- This project: MIT, see `LICENSE`.
- SkyrimNet plugin API headers (`include/skyrimnet/`): MIT, Fateless.Ai, see `include/skyrimnet/LICENSE-SkyrimNet-API.txt`.
- Delectatio et Dominium: the three replaced DeD files are modified copies of DeD's, MIT, see `THIRD-PARTY-NOTICES.md`.
- OmniSight OStim scene prompt: based on Severause's Omnisight_Ostim prompt.
