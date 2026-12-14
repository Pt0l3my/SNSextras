SNSextras 1.4.1: script buttons with Rename and Edit; NPC names asks NND directly.

- **Console Script Editor:**
  - Write a script in the "New script" editor and press "Save as button". It becomes a button in the list, and the editor clears for the next script.
  - Each button has small **Rename** and **Edit** buttons. Rename works in place; Edit opens that script's own editor right under it (Save, Run, Close, move up/down, Delete).
  - Typing in an open editor is no longer interrupted when the page refreshes.
- **NPC names:** whether NND already has a name for an NPC is now asked of NND itself, through its API, instead of being inferred from the name the game shows. An NPC NND has a name for is never touched.
- Includes 1.4.0 (Console Script Editor), 1.3.0 (NPC names), 1.2.0 (the SNSextras page, module switches, one name everywhere) and 1.1.1.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
