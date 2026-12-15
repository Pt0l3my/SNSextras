SNSextras 1.5.7: the hair head part's own strands move, and every mesh on the NPC can be listed and hidden.

- **Strands that never moved now move.** Most hair head parts are of the game's "dynamic" mesh kind, yet the game draws them from their skin partition, like any other mesh, unless the partition's vertex description gives a dynamic vertex size. SNSextras wrote them into their dynamic vertex array, which the game does not draw for them, so their strands stayed where they were (on Serana with her hood: the long strands over the chest, while the hood's own hair moved). Each mesh is now written where the game draws it from, and the log says which (`drawn from its skin partition`, `a dynamic shape the game draws from its skin partition`, `drawn from its dynamic array`).
- **Every other mesh on this NPC:** a list under "Meshes to bend", closed until opened, with every other skinned mesh the NPC has (worn items in any slot, the body, the face's other parts). The log lists them once per hair session.
- **Hide / Show** next to every mesh: hides it until Show or until hair mode ends, to see which strands belong to which mesh. Tick a mesh to bend it.
- The vertex count of a dynamic mesh comes from the mesh itself (the runtime size field holds bytes on some game versions and a count on others).
- Includes 1.5.6 (bend measured in the drawn pose), 1.5.5 (hood meshes no longer stretch, ↺ per slider) and earlier 1.5.x.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
