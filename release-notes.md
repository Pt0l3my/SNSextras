SNSextras 1.5.9: mesh packs, two curve sliders, Save shows that it saved.

- **Meshes come in packs:** the hairstyle, each worn item, and in "Every other mesh on this NPC" each other item and part of the NPC (Body, Face). The pack's box ticks all of it (a dash when only some are ticked); **▸** opens it to tick its meshes one by one. Copies of a model the game draws twice now have a row each ("(copy 1)", "(copy 2)"), so they can be bent separately. A fix saved with 1.5.8 still covers every copy. **Hide** works on a whole pack too.
- **"Every other mesh on this NPC" closes again** from its header, also with meshes in it ticked; the header counts them.
- **Curve up** and **Curve out:** curl the strands below the bend instead of shifting them. Nothing at the bend start, growing with the square of the distance below it, the full value at the lowest ends. Up/down, and away from the body's middle/toward it.
- **Save:** it did save, but the panel kept showing "Not saved": the plugin sent values such as 0.9 back as 0.8999999761581421, which the page did not take for its own. Values now go both ways with two decimals. Pressing Save shows "✓ Saved" on the button and "✓ Saved for <name>" at the top.
- Includes 1.5.8 (every copy of a worn item's model found), 1.5.7 (every mesh on the NPC, Hide/Show), 1.5.6 (bend measured in the drawn pose) and earlier 1.5.x.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
