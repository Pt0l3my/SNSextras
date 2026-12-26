SNSextras 1.6.6: OStimNet no longer tells a woman she is pregnant the hour she conceives.

- **Natural pregnancy in OStim scenes.** OStimNet reads Fertility Mode itself. From the moment FMR records a conception, its sex instructions, its pull-out action and its game-master profile say she is "already expecting a child", so she could know straight away, mid-scene, and say so. SNSextras now adds a note right after that line, while its staging says she cannot know yet: she has no way to tell whether she has conceived (or, later, her bleeding is late and she does not know why, or she has begun to wonder but is not sure). Whatever she believed about her chances before still holds, and she does not say or think she is pregnant. Once she is sure, the note goes and OStimNet's line stands. OStimNet's own files are not replaced. With the pregnancy module off she knows from conception, as before.
- A memory SkyrimNet already saved from such a line stays until you delete it in SkyrimNet's memory editor.
- Includes 1.6.5 (bigger tick boxes in the hair editor) and earlier.

SNSextras 1.6.5: bigger tick boxes in the hair editor, "hair" meshes ticked by default.

- **Bigger tick boxes** in the hair editor's mesh list, drawn by the page itself (the host's own checkbox was tiny): a gold box with a tick, a dash for a pack with only some meshes ticked.
- **Meshes with "hair" in their name are ticked by default**, in any pack (a hood's hair, a hairline in the Face pack), along with the hairstyle that shows, until you change the ticks. A fix saved without changing the ticks bends them too.
- Includes 1.6.4 (the page hotkey does nothing while a menu is open), 1.6.3 (settings in SKSE Menu Framework's menu) and earlier.

SNSextras 1.6.4: the page hotkey waits until you leave menus.

- **The page hotkey does nothing while you are in a menu**: any menu that pauses the game, shows the cursor, is modal or takes menu controls (the inventory and other vanilla menus, SkyUI's and other mods' menus, message boxes, the dialogue menu, the console), a SKSE Menu Framework window, or another mod's page that has input. HUD menus such as QuickLoot and TrueHUD do not count. The "Open the SNSextras page" switch on SkyrimNet's Settings page waits the same way.
- Includes 1.6.3 (settings in SKSE Menu Framework's menu), 1.6.2 (doubled NPC names untangled) and earlier.

SNSextras 1.6.3: settings in SKSE Menu Framework's menu.

- **SKSE Menu Framework** (optional, Nexus 120352): its in-game menu now has SNSextras > Settings, with a button that opens the SNSextras page, the page hotkey as SkyrimNet has it, and the page's settings: each module's switch (greyed out when its mod is missing) with its settings, hair, and general. Changes are saved and applied at once, exactly as on the page. Without SKSE Menu Framework nothing changes; the page keeps every setting as before.
- Includes 1.6.2 (doubled NPC names untangled), 1.6.1 (mouse camera in hair mode) and earlier.

SNSextras 1.6.2: doubled NPC names (NND with Legendary Enemies and similar mods).

- **Doubled names untangled** (NPC names module). NND answers every request for an NPC's name with its own name ("Hrolf [Bandit]"). A mod that reads that and writes it back with something added, such as Legendary Enemies' "Legendary", gave the NPC the name "Legendary Hrolf [Bandit]", and NND showed "Hrolf [Legendary Hrolf [Bandit]]". SNSextras now takes NND's name back out of such names ("Legendary Bandit"), so NND shows "Hrolf [Legendary Bandit]"; a word the mod added twice is kept once. Names without NND's name in them, and quest alias names, are never changed. Checked as NPCs load, after each save load and every 3 seconds around you; each one is logged, and the NPC names tab counts them.
- NPCs that already carry a doubled name in your save are fixed the next time they are near you.
- Includes 1.6.1 (mouse camera in hair mode, Reset to face) and earlier.

SNSextras 1.6.1: move the hair camera with the mouse.

- **Mouse camera** (Hair > Camera, "Move it with the mouse", on by default and kept for next time). Anywhere outside the panel, on any of its tabs: hold the left button and drag to turn around the NPC, sideways and over or under them (short of straight above or below); hold the right button and drag to move the view; the wheel zooms. Any of them turns the camera on.
- **Reset to face** (was Reset view): the camera straight in front of the NPC, level with the eyes, at the default distance. The camera now turns around eye level (the skeleton's eye bone) instead of the head node, and its defaults are that face-on view; Height counts from eye level.
- Wider camera ranges: Tilt -80 to 80, Height -130 to 40, Zoom 15 to 400.
- Includes 1.6.0 (hair fixes per look, Curve apart) and earlier.

SNSextras 1.6.0: hair fixes per look (with and without a hood), Curve apart.

- **A fix per look.** A look is what the NPC wears on the head. The hair under a hood and the hair without it each keep their own fix, with their own values and meshes: adjust and save with the hood on, then again with it off. When the NPC takes the hood off or puts it on, that look's fix is applied within a few seconds, or the hair goes back to its own when the look has none. The panel shows "Fix for: <look>"; the Hair tab says which looks have a fix; "Remove this look's fix" removes only the current one. A fix saved before 1.6.0 still applies to every look that has none of its own, until that look gets one.
- **No more red "Cannot change this hair" when the ticked meshes are simply not worn** (a hood taken off): the panel says "Nothing ticked is on her now" instead, and the new look starts from its own fix or the defaults, which tick the hair she has.
- **Curve apart** (was Curve out): curls the left and right strands away from each other (negative: toward each other), growing toward the ends like Curve up.
- Mesh rows saved before copies had their own rows ("worn:<mesh>") show both copies ticked; changing one turns the saved key into the copies' own.
- Includes 1.5.9 (mesh packs, Curve up, Save feedback and the "Not saved" fix), 1.5.8 (every copy of a worn item's model), 1.5.7 (every mesh on the NPC, Hide/Show), 1.5.6 and earlier 1.5.x.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
