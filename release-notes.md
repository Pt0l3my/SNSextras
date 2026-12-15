SNSextras 1.5.2: hair bends that stay on face-morphed hair, and a detailed hair log.

- **Face-morphed hair (the "dynamic" meshes in an NPC's FaceGen, such as Serana's):** the game rebuilds these from a base shape plus morphs, which undid the bend. The bend now goes into that base shape too (the data RaceMenu's sculpting edits), and Reset or leaving without saving puts it back.
- **Front check:** the NPC's front is checked against its eyes (they must be in front of the middle of the scalp); if the NPC's space turns out the other way round, it is turned, so "Front" strands are the ones over the chest.
- **Hair log** (`SNSextras.log`, lines starting `hair:` and `page:`):
  - every command from the page, and the bend as it arrives (at most every 0.3 s while dragging; the final values on Save);
  - for each hair mesh: how many vertices moved, by up to how much, and whether the write took (and the morph base with it);
  - half a second later: whether the moved vertices are still as written, or the game rebuilt them;
  - the front check and which way the NPC's 3D faces.
- Includes 1.5.1 (hotkey fix, camera and light tabs, Blend) and 1.5.0 (hair fixes).

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
