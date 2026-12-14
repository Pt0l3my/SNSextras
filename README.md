# SNSextras: SkyrimNet extras

SkyrimNet plugins with a small SKSE DLL (`SNOStimDeD.dll`, C++ only, no Papyrus scripts). It needs only SkyrimNet.
OStimNet, Delectatio et Dominium (DeD), Fertility Mode Reloaded (FMR), SeverActions and M.A.R.A.S are detected on
their own, and a part whose mod is missing stays off.

- **OmniSight OStim scenes.** While OStimNet reports an OStim scene the player is in, can see, or is near (about
  20 m), OmniSight scene captures describe the scene and its participants explicitly instead of the place alone.
  When DeD's cum module is installed, each participant's cum locations are added. Based on Severause's
  Omnisight_Ostim prompt, ported to SkyrimNet 1.4.2's plugin layout and OStimNet 2.10's scene data.
- **DeD cum comments that respect sight and scenes.** DeD tells every NPC in the same cell about a cum-marked
  person. This plugin replaces three files of DeD's cum module so the facts, and the comments, only reach NPCs who
  can see the marked person, and not while either of them is in an OStim scene.
- **Natural pregnancy awareness.** With Fertility Mode Reloaded, a pregnant NPC finds out the way people do:
  - at first, nothing;
  - then signs she cannot explain (late bleeding, tiredness, tender breasts, queasiness);
  - then a private suspicion, then certainty;
  - later a rounding belly, the child moving, and late pregnancy.

  Each step is a share of FMR's own pregnancy length. Paternity is not stated outright unless you choose so. Other
  characters notice once it shows. This replaces SeverActions' fertility bio and M.A.R.A.S's pregnancy text, which
  state the pregnancy and the father the moment FMR records a conception. It also holds back M.A.R.A.S's
  conception-time announcement.

## Requirements

- SkyrimNet 1.4.2 or later (Beta 25 plugin layout), with SKSE and Address Library.
- Optional: OStimNet 2.10 or later (OStim scenes).
- Optional: Delectatio et Dominium 0.7 or later with its cum module (DeD_Cum.esp and DeDService.dll).
- Optional: Fertility Mode Reloaded 1.0.7 or later (natural pregnancy), with SeverActions and M.A.R.A.S optional.

## Install

Install the release zip with Mod Organizer 2 like any mod. It holds `SKSE/Plugins/SNOStimDeD.dll` and two SkyrimNet
plugin folders:
- `community.sn-ostim-ded` ("SNSextras": OmniSight, DeD cum comments, and the settings page);
- `community.sn-natural-pregnancy` ("SNSextras Natural Pregnancy").

- SkyrimNet places a newly installed plugin at the top of its plugin order. Keep SNSextras above **DeD Cum**
  (`regalrascal.cum`), and SNSextras Natural Pregnancy above **SeverActions** and **M.A.R.A.S**: the files they
  replace only apply from above.
- To turn natural pregnancy off, turn the SNSextras Natural Pregnancy plugin off on SkyrimNet's Installed Plugins
  page. SeverActions' and M.A.R.A.S's own pregnancy text then applies again.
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
| DeD's ambient cue in prompts | latest only | DeD repeats its "nearby characters notice..." cue every minute. `latest only` keeps only the newest one in the scene context; `hidden` drops it; `as DeD` stores every copy. |
| First signs she cannot explain | 6% | Share of FMR's pregnancy length. Before it, nothing at all. |
| She starts to wonder | 15% | A private suspicion. |
| She is sure | 30% | Paternity is shown as set below. |
| Others can see it | 45% | Others notice; her partner learns it if he has not been told. |
| Paternity once she is sure | suspected | `unnamed`: she works it out herself. `suspected`: the man she lay with around then, without certainty. `named`: the father is stated. |
| Her partner and the father learn of it | when it shows | Or `when she knows`. |
| Private thoughts when she wonders and when she is sure | on | A thought only she has. |
| Cycle notes | on | A private background note on her cycle when she is not pregnant. |
| Hold back M.A.R.A.S's announcement at conception | on | The announcement shows as nothing anywhere and draws no reaction. |
| Show what was detected when a save loads | on | One notification per session. |

With all three DeD settings off, DeD's own behaviour and wording are used unchanged.

## Detection

At start-up the DLL checks for `OStim.esp`, `TT_OStimNet.esp`, `OStimNet.dll`, `DeD_Framework.esp`, `DeD_Cum.esp`,
`DeD_FHU.esp`, `DeD_SlaveTats.esp`, `DeDService.dll`, `Fertility Mode.esm`, `SeverActions.esp`, `TT_MARAS.esp` and
`MARAS.dll`. After a save loads, and whenever the Journal menu (MCM)
closes, it reads DeD's own toggles: the master switch, cum detection, and Follow-up Prompt (the narration that makes
NPCs comment only runs while Follow-up Prompt is on).

- **Notification:** once per session, for example `SN OStim+DeD: OStimNet found. DeD cum found (Follow-up Prompt off).`
- **Log:** `My Games/Skyrim Special Edition/SKSE/SNOStimDeD.log`.
- **Decorators:** `snod_state(player.UUID)` returns the settings and everything detected, as JSON.
  `snod_pregnancy(uuid)` returns a woman's staged pregnancy: stage, whether it shows, the child moving, late
  pregnancy, recovery and cycle.

### How natural pregnancy works

The DLL reads FMR's tracking data (`_JSW_BB_Storage`) and settings globals straight from the Papyrus VM's memory every
10 seconds. No Papyrus code runs. Progress is the time since conception divided by FMR's `PregnancyDuration`, and the
settings place the stages on that scale.

When a woman who is nearby reaches "she wonders" or "she is sure", the DLL registers a private `snod_pregnancy` event,
perceived by her alone. Two triggers turn it into a thought only she has.

For a pregnancy FMR tracks, the woman's condition and paternity are stated once, in the character bio (the SeverActions
path); the M.A.R.A.S relations text then adds only who knows of it. M.A.R.A.S's "sections below supersede..." note
(its `0602_maras_relations.prompt`, also replaced) is printed only when a relations section follows: M.A.R.A.S prints it
whenever it has any data on a character, which left orphaned notes in prompts.

M.A.R.A.S re-registers its `ttm_event` event format on every load. Shortly after each load the DLL registers it again,
with the same fields and a format that renders the conception announcement as nothing, in scene context, event
history and memories.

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
- `prompts/submodules/character_bio/0175_ded_cum.prompt`. Its Who Is Nearby part follows the sight and scene
  settings; a character's own Your Body facts are kept as DeD wrote them, minus the locations OStimNet already lists.

DeD also posts a plain "nearby characters notice ..." cue every minute while anyone is marked, without an event
schema, so every copy used to stay in the event history. The DLL owns that cue's schema: by default only the newest
cue is shown, in the scene context, and never stored (setting `DeD's ambient cue in prompts`). Where OStimNet's own
OCum section ("### Cum covering") already lists where the cum is, the replaced 0175 no longer lists it a second time.

Limits: the ambient cue, when shown, still reaches everyone nearby, sight or not; set it to `hidden` to rely on the
sight-gated bio facts alone. The bio check looks at the marked person DeD picks (the nearest one in the cell).

## Maintenance

`compat/` tracks every point where SNSextras depends on another mod, with labels (`SNX:...`) in the code. When
SkyrimNet, OStimNet, DeD, FMR, SeverActions or M.A.R.A.S update, `compat/check.py` reports what changed and which files
to revisit; see `compat/README.md`. `tests/prompts/` renders every prompt in many situations; see its README.

## Building

GitHub Actions builds the DLL on Windows (MSVC, CommonLibSSE-NG from the pinned overlay port in `ports/`, vcpkg) and
stages the MO2 folder. Main-branch builds push the zip to the `build-output` branch. To publish a release, run the
workflow with a version such as `v1.0.0`, or push a `v*` tag.

## Credits and licenses

- This project: MIT, see `LICENSE`.
- SkyrimNet plugin API headers (`include/skyrimnet/`): MIT, Fateless.Ai, see `include/skyrimnet/LICENSE-SkyrimNet-API.txt`.
- Delectatio et Dominium: the three replaced DeD files are modified copies of DeD's, MIT, see `THIRD-PARTY-NOTICES.md`.
- OmniSight OStim scene prompt: based on Severause's Omnisight_Ostim prompt.
- SeverActions and M.A.R.A.S: the natural-pregnancy files that replace theirs are written from scratch. They use
  only these mods' data (decorators, PapyrusUtil keys, event fields) and contain none of their text.
