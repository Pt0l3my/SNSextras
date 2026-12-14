SNSextras 1.2.0: its own settings page, module switches, and one plugin under one name.

- **SNSextras page.** All settings now live on SNSextras' own in-game page, drawn by Magelight UI (PrismaUI when Magelight is not installed):
  - **Overview:** every module with its switch, the mods SNSextras found with their versions, and warnings.
  - One tab per module, with the module's switch at the top. Its settings grey out while it is off or its mod is missing.
  - **General:** load notice, pause while open.

  Changes save and apply at once (Data/SKSE/Plugins/SNSextras.json).
- **SkyrimNet's Settings > Plugins > SNSextras** shows the version and opens the page: flip "Open the SNSextras page" (it opens once the dashboard is closed), or set a hotkey there.
- **Module switches.** OmniSight scenes, DeD cum comments, Natural pregnancy:
  - Off leaves that mod's behaviour as it is.
  - For pregnancy, off means she knows at once and the father is named, as SeverActions and M.A.R.A.S have it, and M.A.R.A.S's announcement fires.
- **Clearer pregnancy settings.**
  - The four points are shown as percentages of Fertility Mode's pregnancy length, in days and hours for your FMR setting, on a timeline with the fixed points (moves, heavy, due).
  - Paternity and "who else learns of it" explain what each choice does.
- **One name everywhere.**
  - SNSextras.dll and one SkyrimNet plugin, community.snsextras ("SNSextras"), instead of SNOStimDeD.dll and two plugins.
  - Decorators are snsextras_state and snsextras_pregnancy.
  - Log: SKSE/SNSextras.log.
- Includes 1.1.1's fixes (no duplicated or orphaned prompt lines).

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first; SNSextras warns if SNOStimDeD.dll or the old plugin folders are still there. Settings start from the defaults.
