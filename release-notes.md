SNSextras 1.5.5: hood meshes no longer stretch, a reset button on every slider.

- **Hood and armour meshes no longer stretch sideways.** 1.5.4 read their vertex positions as half precision, which was wrong: the copy of a mesh the game makes for skinning always keeps positions at full precision, whatever the mesh file says (RaceMenu reads them the same way). The heights came out as nonsense (tens of thousands of units), so any bend threw the whole mesh sideways. Positions are now read and written at full precision. If a mesh still measures as nonsense, it is left untouched and the log says so, instead of being bent.
- **With a hood on, tick the hood's hair mesh.** A hood that comes with its own hair (Serana's hood mods do) covers the NPC's own hairstyle, so bending the hair slot's meshes changes hair you can't see. The log line for each mesh now also says whether it is static or dynamic and how many bytes each vertex has.
- **↺ next to every slider** (hair, camera and light, and the pad's readout) puts that one value back to its default. **Revert** still goes back to what is saved for the NPC.
- Includes 1.5.4 (no-mesh choice, idle camera guard, SNChatbox hides while the page is open), 1.5.3 (worn head gear meshes, full Revert, slider arrow keys, hotkey closes the page) and 1.5.0 to 1.5.2.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
