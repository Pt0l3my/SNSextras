# SNSextras: SkyrimNet extras

A SkyrimNet plugin with a small SKSE DLL (`SNSextras.dll`, C++ only, no Papyrus scripts) and its own settings page.
It needs only SkyrimNet. OStimNet, Delectatio et Dominium (DeD), Fertility Mode Reloaded (FMR), SeverActions and
M.A.R.A.S are detected on their own; each module can be switched off, and a module whose mod is missing stays off.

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

  Each step is a percentage of FMR's own pregnancy length. Paternity is not stated outright unless you choose so. Other
  characters notice once it shows. This replaces SeverActions' fertility bio and M.A.R.A.S's pregnancy text, which
  state the pregnancy and the father the moment FMR records a conception. It also holds back M.A.R.A.S's
  conception-time announcement. In an OStim scene, OStimNet reads FMR too and calls her "already expecting a child"
  from the hour she conceives (in its sex instructions, its pull-out action and its game-master profile); until she
  can know, SNSextras adds a note right after that line which overrides it, so OStimNet's files stay untouched.
- **NPC names.** NPCs Names Distributor (NND) leaves an NPC with its generic name for good when anything asks for the
  name before the NPC has loaded in the world. This module gets NND to name those NPCs as they load and after each save
  load; names NPCs already have are kept. It also takes NND's name back out of an NPC's own name when another mod
  built that name from NND's (Legendary Enemies' "Legendary": "Hrolf [Legendary Hrolf [Bandit]]" becomes
  "Hrolf [Legendary Bandit]").
- **Hair fixes.** Long hair that clips into an NPC's chest (or anywhere else below the head) can be bent away on the
  spot: target the NPC, open the page, drag the hair's ends while you watch, save. The fix belongs to that NPC and is
  applied whenever they are around. Needs no other mod.

## Requirements

- SkyrimNet 1.4.2 or later (Beta 25 plugin layout), with SKSE and Address Library.
- Optional: OStimNet 2.10 or later (OStim scenes).
- Optional: Delectatio et Dominium 0.7 or later with its cum module (DeD_Cum.esp and DeDService.dll).
- Optional: Fertility Mode Reloaded 1.0.7 or later (natural pregnancy), with SeverActions and M.A.R.A.S optional.
- Optional: NPCs Names Distributor 2.6 or later with a name pack such as Tamrielic Names (NPC names).
- For the SNSextras page: Magelight UI 0.30.1 or later, or PrismaUI (SkyrimNet needs one of them anyway).
- Optional: SKSE Menu Framework (Nexus 120352), for the settings in its in-game menu as well.

## Install

Install the release zip with Mod Organizer 2 like any mod. It holds `SKSE/Plugins/SNSextras.dll`, the page
(`PrismaUI/views/SNSextras/index.html`) and one SkyrimNet plugin folder, `community.snsextras` ("SNSextras").

- **Updating from 1.1 or older:** those versions were `SNOStimDeD.dll` with two plugin folders
  (`community.sn-ostim-ded`, `community.sn-natural-pregnancy`). Install over the old mod with **Replace**, not Merge,
  or remove it first. If anything old is left, SNSextras says so when a save loads and on its page. Settings start
  from the defaults.
- SkyrimNet places a newly installed plugin at the top of its plugin order. Keep SNSextras above **DeD Cum**
  (`regalrascal.cum`), **SeverActions** and **M.A.R.A.S**: the files it replaces only apply from above.
- It replaces the earlier stand-alone "OmniSight OStim" port and "DeD Cum - Sight and Scene Patch". Remove those.

## The SNSextras page

All settings are on SNSextras' own page in the game, drawn by Magelight UI, or by PrismaUI when Magelight is not
installed. SkyrimNet's own Settings page cannot grey out settings or show live information, so its
**Settings > Plugins > SNSextras** entry only shows the version and opens the page:

- **Open the SNSextras page:** stands in for a button. Flip it either way, press Save, and the page opens as soon as
  you close SkyrimNet's dashboard.
- **Hotkey for the SNSextras page:** opens it in the game, and closes it again (unless you are typing into one of its text
  fields; in hair mode it leaves hair mode). It does nothing while you are in a menu: any menu that pauses the game,
  shows the cursor, is modal or takes menu controls (the inventory and other vanilla menus, SkyUI's and other mods'
  menus, message boxes, the dialogue menu, the console), a SKSE Menu Framework window, or another mod's page that has
  input. HUD menus such as QuickLoot and TrueHUD do not count. Unset by default. SkyrimNet's Settings page keeps
  changes until you press **Save** there.

SkyrimNet's plugin pages can only show switches, sliders, lists, hotkeys and text boxes (its dashboard has no button
for plugins), which is why opening the page is a switch.

The page has eight tabs:

- **Overview:** each module with its switch, the mods SNSextras found with their versions (Fertility Mode gives no
  version information), and warnings (an old SNSextras left installed, DeDService.dll missing, DeD's Follow-up Prompt
  off).
- **OmniSight scenes**, **DeD cum comments**, **Natural pregnancy:** the module's switch at the top, then its
  settings, greyed out while the module is off or its mod is missing. A setting that needs a further mod (DeD's cum
  marks, M.A.R.A.S's announcement) is greyed out on its own when that mod is missing.
- **NPC names:** the module's switch, its notification setting, how many NPCs it got NND to name, and the latest ones.
- **Hair:** the NPC you targeted, Adjust hair, and the list of saved hair fixes (see below).
- **Console Script Editor:** your own console scripts, each a button that runs it (see below).
- **General:** the load notice and whether the game pauses while the page is open.

Every change is saved at once, to `Data/SKSE/Plugins/SNSextras.json` (MO2 keeps it in Overwrite), and takes effect
at once.

**SKSE Menu Framework:** with that mod installed, its in-game menu (its own hotkey) has **SNSextras > Settings**: a
button that opens the SNSextras page, the page hotkey as SkyrimNet has it, and the same settings as the page's tabs
(each module's switch, greyed out when its mod is missing, with its settings below it; hair; general), with the
page's wording in the tooltips. A change there is saved and applied exactly like one on the page.

### Modules

| Module | Needs | Off means |
|---|---|---|
| OmniSight scenes | OStimNet | Scene captures stay as SkyrimNet makes them. |
| DeD cum comments | DeD's cum module (DeD_Cum.esp and DeDService.dll) | DeD's own behaviour and wording, unchanged. |
| NPC names | NPCs Names Distributor with a name pack (such as Tamrielic Names) | NND as it is: an NPC it once left nameless stays nameless. |
| Natural pregnancy | Fertility Mode Reloaded | She knows from conception and the father is named, as SeverActions and M.A.R.A.S have it, and M.A.R.A.S's announcement fires. The texts stay SNSextras' own wording: SeverActions and M.A.R.A.S publish no license, so their text is not copied. |

### Settings

| Setting | Default | What it does |
|---|---|---|
| Describe OStim scenes in scene captures | on | The OmniSight part. |
| Add DeD cum marks to those descriptions | on | Lists each participant's cum locations. Needs DeD's cum module. |
| Only NPCs who can see the marked person | on | Line of sight between the NPC and the marked person. |
| Not while the commenting NPC is in a scene | on | An NPC in an OStim scene gets no cum facts about others. |
| Not while the marked person is in a scene | on | Nobody comments on someone mid-scene. |
| DeD's ambient cue in prompts | latest only | DeD repeats its "nearby characters notice..." cue every minute. `Latest only` keeps only the newest one in the scene context; `Hidden` drops it; `As DeD` stores every copy. |
| First signs | 6% | Before it, nothing at all. |
| She wonders | 15% | A private suspicion. |
| She knows | 30% | She is sure; paternity as set below. |
| It shows | 45% | Others notice; she feels the child move from halfway on. |
| What she knows about the father | she counts back | `She counts back`: the man she lay with around then, without certainty. `She can only guess`: no name. `She knows`: the father is named. |
| Her partner and the father learn of it | when it shows | `When it shows`: she keeps it to herself and they notice once it shows. `When she knows`: she tells them once she is sure. Either way, if M.A.R.A.S keeps it secret from her partner, he learns once it shows. Everyone else learns once it shows. |
| Private thoughts at "She wonders" and "She knows" | on | A thought only she has. |
| Cycle and recovery notes | on | Her own bio mentions her cycle, and her recovery after a birth. |
| Hold back M.A.R.A.S's conception announcement | on | The announcement shows as nothing anywhere and draws no reaction. Needs M.A.R.A.S. |
| Notify when a save load names NPCs | on | After a save loads, how many NPCs around you were named. |
| Apply saved hair fixes | on | Off gives every NPC its own hair back within a few seconds; the fixes stay saved. |
| Load notice | on | One notification per session. |
| Pause the game while the page is open | on | |

The four pregnancy points are percentages of Fertility Mode's pregnancy length (its "Pregnancy duration" setting,
10 days by default), counted from conception, so they follow that setting. The page shows each point in days and
hours for the current length, on a timeline with the fixed points (the child moves from 50%, heavy from 75%, due
from 92%). With FMR's per-pregnancy variance on, the actual times shift with it.

## Detection

At start-up the DLL checks for `OStim.esp`, `TT_OStimNet.esp`, `OStimNet.dll`, `DeD_Framework.esp`, `DeD_Cum.esp`,
`DeD_FHU.esp`, `DeD_SlaveTats.esp`, `DeDService.dll`, `Fertility Mode.esm`, `SeverActions.esp`, `TT_MARAS.esp` and
`MARAS.dll`. After a save loads, and whenever the Journal menu (MCM)
closes, it reads DeD's own toggles: the master switch, cum detection, and Follow-up Prompt (the narration that makes
NPCs comment only runs while Follow-up Prompt is on).

Versions come from each mod's SkyrimNet plugin manifest, its DLL, or (DeD) its MCM script's `DeDVersionText()`.

- **Notification:** once per session, for example `SNSextras: OStimNet found, DeD cum found, Fertility Mode found.`
- **Log:** `My Games/Skyrim Special Edition/SKSE/SNSextras.log`.
- **Decorators:** `snsextras_state(player.UUID)` returns the settings as the prompts use them (a module that is off
  appears as its mod's own behaviour) and everything detected, as JSON. `snsextras_pregnancy(uuid)` returns a woman's staged pregnancy: stage, whether it shows, the child moving, late
  pregnancy, recovery and cycle.

### How natural pregnancy works

The DLL reads FMR's tracking data (`_JSW_BB_Storage`) and settings globals straight from the Papyrus VM's memory every
10 seconds. No Papyrus code runs. Progress is the time since conception divided by FMR's `PregnancyDuration`, and the
settings place the stages on that scale.

When a woman who is nearby reaches "she wonders" or "she is sure", the DLL registers a private `snsextras_pregnancy` event,
perceived by her alone. Two triggers turn it into a thought only she has.

For a pregnancy FMR tracks, the woman's condition and paternity are stated once, in the character bio (the SeverActions
path); the M.A.R.A.S relations text then adds only who knows of it. M.A.R.A.S's "sections below supersede..." note
(its `0602_maras_relations.prompt`, also replaced) is printed only when a relations section follows: M.A.R.A.S prints it
whenever it has any data on a character, which left orphaned notes in prompts.

OStimNet reads FMR's `ImmersiveEffectsFaction` rank on its own, and ranks 1 to 100 make its cycle-state line say she is
"already expecting a child": in its sex instructions (`0502_sex.prompt`), its pull-out action and its game-master
profile (`9999_tton_gm.prompt`). Those files are not replaced. Until she is sure, two SNSextras parts override that line:
`user_final_instructions/0503_snsextras_conception.prompt`, rendered right after OStimNet's 0502 while she is in a
scene, and `character_bio/9999_tton_gm_snsextras.prompt`, beside OStimNet's game-master profile. Both say what she can
know at her stage and that she does not say or think she is pregnant.

M.A.R.A.S re-registers its `ttm_event` event format on every load. Shortly after each load the DLL registers it again,
with the same fields and a format that renders the conception announcement as nothing, in scene context, event
history and memories.

### Why a DLL

A SkyrimNet template that calls a decorator nobody registered fails to render, even inside an `{% if %}` that is
never taken. The prompts here call OStimNet's `ostimnet_active_scenes` and `ostimnet_actor_scene` and DeD's
`get_ded_cum` and `get_ded_cum_any`, and OStimNet's `ocum_description`. When OStimNet.dll is not loaded, or DeD's cum module cannot register its
decorators (DeD_Cum.esp or DeDService.dll missing), the DLL registers stand-ins under those names that answer
"no scene" and "nobody marked". When a mod is present, its own decorators are left alone.

### Console Script Editor

Write console commands, one per row, in the **New script** editor at the bottom, give the script a name and press
**Save as button**: the script becomes a button in the list above, and the editor clears for the next one. Pressing a
script's button runs its rows in order, each as if typed into the console, at the console's selected reference if there
is one (otherwise write `player.` and the like). Empty rows and rows starting with `;`, `#` or `//` are skipped, and
each command is echoed to the console as `[script name] command`.

- Next to each button: **Rename** (renames it in place; Enter saves, Escape cancels) and **Edit** (opens that script's
  editor right under it: Save, Run, Close, move up or down, and Delete, which asks for a second click).
- The editors are code views with numbered rows, a current-line highlight and VS Code colours (comments, references,
  commands, keywords, form IDs and numbers, strings). Tab inserts four spaces; Ctrl+S saves; Run saves first.
- Scripts are kept in `Data/SKSE/Plugins/SNSextras_ConsoleScripts.json` (MO2 keeps it in Overwrite).
- While the page is open, its hotkey does not close it, so the key can be typed into an editor; close with Escape or
  the close button.

### Hair fixes

1. Aim at the NPC: the last NPC the crosshair rested on is the Hair tab's NPC, also when the page is opened later from
   the hotkey or SkyrimNet's dashboard. Or click the NPC with the console open, close the console, open the page and
   press **Use console selection**.
2. Press **Adjust hair**. The window steps aside and a small panel appears with three tabs, Hair, Camera and Light
   (⇆ moves the panel to the other side).
3. Drag on the pad: up moves the hair's ends to the NPC's front (out of the chest), down to its back, left and right
   to the NPC's own left and right. The arrow keys nudge (Shift for bigger steps). Every change shows on the NPC at
   once.
   - **Lift** raises or lowers the ends. **Spread** moves strands away from the NPC's centre line on both sides.
   - **Curve up** and **Curve apart** curl the strands instead of shifting them: nothing at the bend start, growing
     with the square of the distance below it, the full value at the lowest ends. Curve up curls them up (negative:
     down), Curve apart curls the left and right strands away from each other (negative: toward each other).
   - **Bend starts** is where the bend begins, as a share of the hair's length from the top: above it nothing
     moves. **Blend** is how far below that the hair moves the full amount (8 units by default); everything lower,
     a strand over the chest as much as the longest strand, moves by the same amount.
   - **Strands:** only the hair hanging in front of the head (over the chest; the default), only behind it, or all.
   - **Meshes to bend:** the hairstyle's meshes, and the meshes of what the NPC wears on the head. A hood or wig that
     takes the hair slot hides the NPC's own hair; the hair you then see belongs to that item, so tick its hair mesh
     (the panel says when the NPC's own hair is hidden). Until you change the ticks, the hairstyle that shows and every
     shown mesh with "hair" in its name (a hood's hair, a hairline, in any pack) are ticked. The choice is saved with the fix; with every box unticked,
     nothing is bent. Items worn in the head, hair, long hair, circlet and ears slots are listed. Meshes come in packs:
     the hairstyle, and each worn item. A pack's box ticks all of its meshes (it shows a dash when only some are
     ticked); **▸** opens the pack to tick them one by one. The game can build an item's model once per slot it
     covers (a hood in the head and hair slots is drawn twice, one copy over the other); every copy is found and has
     its own row ("HoodHair (copy 1)", "HoodHair (copy 2)"). A fix saved before copies had rows covers every copy.
   - **Every other mesh on this NPC** (under the list) opens every other skinned mesh the NPC has: worn items in any
     slot, the body, the face's other parts. If some strands do not move, they belong to a mesh that is not ticked:
     **Hide** next to a mesh (or a whole pack) hides it until you press **Show** or leave hair mode, so you can see
     which strands it holds; tick it to bend it too (only hair makes sense: a body or clothes mesh below "Bend starts"
     bends as well). These meshes are packed by the worn item they belong to, or by the part of the NPC (Body, Face).
     The list closes again with its header; what is ticked in it stays ticked and the header counts it.
   - With the mouse over any slider, the arrow keys move it one step (five with Shift). The **↺** next to a slider
     (and next to the pad's readout) puts that one value back to its default.
4. **Camera:** turn it on (or move any slider, or the mouse) to look at the NPC from anywhere: **Orbit** goes around
   them (0 is in front), **Height** moves the view up or down from eye level, **Zoom** is the distance, **Tilt** looks
   down from above (negative: up from below). With **Move it with the mouse** on (the default, kept for next time),
   the mouse anywhere outside the panel drives it too: hold the left button and drag to turn around the NPC (sideways,
   and over or under them, short of straight above or below), hold the right button and drag to move the view (the
   point the camera turns around follows), and the wheel zooms. **Reset to face** puts the camera straight in front
   of the NPC, level with the eyes (the skeleton's eye bone), at the default distance. Off, or leaving hair mode, gives the game's camera back (it is the game's free camera, as `tfc`). While it is
   on, the game's idle (auto-vanity) camera is held off; if it ever takes over anyway, or a save loads into the free or
   idle camera, the third-person camera comes back.
   **Light:** a light of SNSextras' own on the NPC while hair mode is on: **Brightness**, **Direction** (0 is in front
   of them), **Height** and **Warmth**.
5. **Save** keeps it (the button and the top of the panel confirm it). A fix is kept per **look**: what the NPC wears
   on the head (shown under the name, "Fix for: ..."). The hair under a hood and the hair without it each have their
   own fix, with their own values and meshes; when the NPC takes the hood off or puts it on, that look's fix is applied
   within a few seconds (or the hair goes back to its own when the look has none). **Revert** puts every value of the
   Hair tab back to what is saved for this look (or the defaults), **Center** back to the original hair (saving that
   removes this look's fix). **Done**, or Escape, leaves the panel; unsaved changes are dropped. "Remove this look's
   fix" on the Hair tab removes only the fix for the look the NPC has now; Remove in the saved list removes all of an
   NPC's fixes. A fix saved before 1.6.0 applies to every look that has none of its own until the look gets one.

How: the DLL finds the NPC's hair in its face node (the hair head part and all its extra parts, every mesh of them),
measures them together in the NPC's own space, gives that NPC its own
copy of the hair mesh's skin partition (the game's own deep copy, as RaceMenu does for body morphs) with a vertex
buffer it can rewrite, and moves the vertices below the bend. A mesh is written where the game draws it from: a
face-morphed mesh (the game's "dynamic" kind) is drawn from its own vertex array only when its skin partition's vertex
description gives a dynamic vertex size; most hair head parts are of the dynamic kind without one, and the game draws
them from their skin partition like any other mesh, so that is where their bend goes. A mesh that is drawn from its
vertex array is rebuilt by the game from a base shape plus morphs, so the bend goes into that base shape too, as
RaceMenu's sculpting does. Everything is measured and aimed in the pose the hair is drawn in, not the pose the mesh
file holds: each vertex is carried by up to four bones (the skeleton's, and the hair's own physics or animation bones),
so a strand the mesh has hanging down the back can be drawn over the chest. SNSextras works out where the game draws
every vertex from those bones, picks the strands by that height and side, and turns "front", "up" and "right" back
through the same bones into the mesh, so the strands you see move the way you drag. The pose is read when hair mode
starts, so the bend does not shift while you drag. Other NPCs with the same hairstyle, and the mesh on
disk, are not touched. Fixes are kept in `Data/SKSE/Plugins/SNSextras_Hair.json` by plugin and form ID, so they
survive saves and load order changes; NPCs created while playing (form IDs starting with FF) keep theirs only as long
as the game keeps that NPC. Each step is logged (`hair: ...` lines in `SNSextras.log`): which meshes were found, a check
that the NPC's front is where its eyes are, every page command, the bend as it arrives (at most every 0.3 s while
dragging), how many vertices of each mesh moved and whether the write took, and half a second later whether the
game has rebuilt them.

Limits: made for static hair. Hair moved by physics (SMP, CBPC) follows its physics: the bend is aimed in the pose
it had when hair mode started, and moves with the strands from there. The
bend moves vertices, not the hair's shading, so very large offsets can look stretched; a few units is usually enough
(one unit is about 1.4 cm). The player's own hair is not handled.

## How NPC names works

NND names an NPC the first time anything asks for its name, from the name list whose keyword the NPC carries (Tamrielic
Names hands these out through SPID). SPID only gives those keywords when the NPC loads in the world. If NND is asked
earlier (a mod looking NPCs up by name, an NPC in another cell, NPCs met before the name lists were installed), it finds
no keyword, stores an empty name in the save, and never tries again (NND 2.6.4 `Distributor.cpp`: it only retries
when its name lists change, at load time, when most NPCs have no keyword yet).

The DLL checks each NPC whose 3D loads, and every NPC around the player a few seconds after each save load. For an NPC
that is not unique, carries a name-list keyword, and for which NND's own API (`GetName`) returns nothing, it calls
NND's own form-delete handler for that NPC (only NND's, found by its address inside NPCsNamesDistributor.dll), so NND drops the empty entry,
then asks for the name again, and NND names the NPC with its keyword. Each repair is logged
(`names: [formID] 'Bandit' -> 'Hrolf [Bandit]'`). NND keeps the new names in the save as it does any other. NPCs that
already have a name are never touched, and an NPC that NND still cannot name is tried once per load.

**Doubled names.** NND answers every request for an NPC's display name (Papyrus `GetDisplayName` included) with its own
name, the NPC's name as the game has it as the title: "Hrolf [Bandit]". A mod that reads that and writes it back with
something added (Legendary Enemies: "Legendary " + the name) gives the NPC the own name "Legendary Hrolf [Bandit]", and
NND, which takes that own name as the title, shows "Hrolf [Legendary Hrolf [Bandit]]". The DLL compares the NPC's own
name (a name given with `SetDisplayName`, never a quest alias's) with what NND shows: NND's text around the own name
there ("Hrolf [" and "]") is NND's format. Wherever that text sits around something inside the own name, it is taken
out, innermost first ("Legendary Hrolf [Bandit]" becomes "Legendary Bandit"), and a run of up to three words that then
stands twice in a row is kept once ("Legendary Legendary Bandit", from a mod that adds its word again because NND's
name stood in front of it, becomes "Legendary Bandit"). NND then shows "Hrolf [Legendary Bandit]". Own names without
NND's text in them are never changed. Checked as NPCs load, after each save load, and every 3 seconds for the NPCs
around the player, since such mods rename NPCs a little after they appear; each one is logged
(`names: [formID] own name '...' had NND's name in it ...; now '...', NND shows '...'`).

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

## Other mods: the page message

When the page opens and closes, SNSextras sends an SKSE message (sender `SNSextras`, type `'SXPG'` = `0x53585047`, data:
one `bool`, true = open). SNChatbox 1.2.2 and later hide their chat box while the page is open; any SKSE plugin can listen
with `RegisterListener("SNSextras", ...)`.

## Maintenance

`compat/` tracks every point where SNSextras depends on another mod, with labels (`SNX:...`) in the code. When
SkyrimNet, OStimNet, DeD, FMR, SeverActions, M.A.R.A.S, NND, the page hosts, or the pinned CommonLibSSE-NG (whose game
layouts the hair fixes rely on) update, `compat/check.py` reports what changed and which files
to revisit; see `compat/README.md`. `tests/prompts/` renders every prompt in many situations; see its README.

## Building

GitHub Actions builds the DLL on Windows (MSVC, CommonLibSSE-NG from the pinned overlay port in `ports/`, vcpkg) and
stages the MO2 folder. Main-branch builds push the zip to the `build-output` branch. To publish a release, run the
workflow with a version such as `v1.0.0`, or push a `v*` tag.

## Credits and licenses

- This project: MIT, see `LICENSE`.
- SkyrimNet plugin API headers (`include/skyrimnet/`): MIT, Fateless.Ai, see `include/skyrimnet/LICENSE-SkyrimNet-API.txt`.
- Magelight UI and PrismaUI API headers (`include/magelight/`, `include/prismaui/`): vendored for the page host, see
  each folder's `VENDORED.md` (and `LICENSE-Magelight.txt`). Neither header is in the release zip.
- SKSE Menu Framework API header (`include/smf/`): MIT, Thiago Kaique, see `include/smf/VENDORED.md` and
  `LICENSE-SKSEMenuFramework.txt`. Not in the release zip.
- Delectatio et Dominium: the three replaced DeD files are modified copies of DeD's, MIT, see `THIRD-PARTY-NOTICES.md`.
- OmniSight OStim scene prompt: based on Severause's Omnisight_Ostim prompt.
- SeverActions and M.A.R.A.S: the natural-pregnancy files that replace theirs are written from scratch. They use
  only these mods' data (decorators, PapyrusUtil keys, event fields) and contain none of their text.
