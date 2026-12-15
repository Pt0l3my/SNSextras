SNSextras 1.5.6: hair bends where it is drawn, so every strand over the chest moves.

- **Every strand moves, the way you drag.** A hair mesh holds its strands in its own pose; bones (the skeleton's, and the hair's physics or animation bones) carry each vertex to where the game draws it. Up to 1.5.5 the bend was measured in the mesh's own pose: strands drawn over the chest but held higher up in the mesh were above "Bend starts" and never moved, and strands that bones turn round moved sideways or backwards instead of up. The bend is now measured and aimed in the drawn pose: SNSextras works out where each vertex is drawn from its bones, picks the strands by that height, and turns front, up and right back through the same bones into the mesh.
- The pose is read when hair mode starts, so nothing shifts while dragging. The log shows, per mesh, how far the drawn pose is from the mesh's own (`drawn pose: ...`); a mesh whose bones cannot be read keeps the old way and the log says why.
- The eyes for the front check are read in the drawn pose too.
- Includes 1.5.5 (hood meshes no longer stretch, ↺ per slider), 1.5.4, 1.5.3 and 1.5.0 to 1.5.2.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
