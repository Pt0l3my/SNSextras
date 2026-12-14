SNSextras 1.1.0. One MO2 mod: SkyrimNet plugins plus a small SKSE DLL (C++ only, no Papyrus scripts). Needs only SkyrimNet 1.4.2 or later; OStimNet, Delectatio et Dominium, Fertility Mode Reloaded, SeverActions and M.A.R.A.S are detected on their own.

**New: natural pregnancy awareness (SNSextras Natural Pregnancy, needs Fertility Mode Reloaded)**
- A pregnant NPC no longer knows the moment FMR records a conception. First nothing, then signs she cannot explain, then a private suspicion, then certainty, then a rounding belly, the child moving and late pregnancy, each as a share of FMR's own pregnancy length.
- Paternity: not named, the man she lay with around then (default), or named outright.
- Others notice once it shows; her partner and the father once it shows or once she is sure (setting).
- A private thought, only hers, when she starts to wonder and when she is sure.
- Replaces SeverActions' fertility bio and M.A.R.A.S's pregnancy relations text, and holds back M.A.R.A.S's conception-time announcement (it renders as nothing in anyone's history or memories).
- Nine new settings under Settings > Plugins > SNOStimDeD. Turn the SNSextras Natural Pregnancy plugin off on SkyrimNet's Installed Plugins page to get SeverActions' and M.A.R.A.S's own text back.

**Also**
- The settings plugin is now titled SNSextras; the load notice adds a line about Fertility Mode when it is installed.
- `compat/` tracks every point where SNSextras depends on another mod, with a check script for new upstream releases; `tests/prompts/` renders every prompt in many situations.

**Install:** update over 1.0.0. Keep SNSextras above DeD Cum, and SNSextras Natural Pregnancy above SeverActions and M.A.R.A.S, in SkyrimNet's plugin order.
