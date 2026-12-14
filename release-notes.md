SkyrimNet OStim and DeD Integration 1.0.0. One MO2 mod: a SkyrimNet plugin plus a small SKSE DLL. Needs only SkyrimNet 1.4.2 or later; OStimNet and Delectatio et Dominium are detected on their own.

**What it does**
- OmniSight scene captures describe an active OStim scene (via OStimNet) the player is in, can see, or is near, with DeD's cum marks when DeD's cum module is installed.
- DeD's cum facts and comments only reach NPCs who can see the marked person, and not while either is in an OStim scene.

**Settings:** SkyrimNet dashboard, Settings > Plugins > SNOStimDeD. Each part can be switched off; with the three DeD checks off, DeD behaves as it does on its own.

**Detection:** a notification once per session says what was found and flags a DeD toggle that keeps a feature idle (for example Follow-up Prompt off). Details are in SKSE/SNOStimDeD.log.

**Install:** keep this plugin above DeD Cum in SkyrimNet's plugin order. It replaces the earlier stand-alone OmniSight OStim port and DeD Cum sight patch; remove those.
