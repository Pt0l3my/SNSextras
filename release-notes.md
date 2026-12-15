SNSextras 1.5.8: every copy of a worn item's hair is bent with one tick.

- **The strands that stayed put were a second copy of the hood.** The game can build a worn item's model once per slot it covers; a hood in the head and hair slots is drawn twice, one copy over the other. SNSextras found only the first copy (the game's own lookup stops at the first), so the second copy's strands never moved. Every copy is now found by the item's and the addon's form IDs in the model's node name and gets the same row: ticking "Serana Hood: Snow_040" bends both copies, Hide hides both, and the row shows "×2". The log lists the copies.
- **Correction to 1.5.7:** its notes blamed Serana's own hair being written where the game does not draw it. Her hair is in fact drawn from where SNSextras writes it (the log says "drawn from its dynamic array"), so that was not the cause. The check stays, as a safeguard for hair that is drawn the other way.
- In "Every other mesh on this NPC", copies of worn items' models are named after their item instead of the raw node name.
- Includes 1.5.7 (every mesh on the NPC, Hide/Show), 1.5.6 (bend measured in the drawn pose), 1.5.5 (hood meshes no longer stretch, ↺ per slider) and earlier 1.5.x.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
