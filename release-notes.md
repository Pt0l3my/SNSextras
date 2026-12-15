SNSextras 1.5.4: hood and armour meshes bend properly, no-mesh choice, idle camera guard, SNChatbox hides.

- **Hood and other armour meshes no longer smear.** Most armour (hoods included) stores vertex positions at half precision; their vertex size was taken from a CommonLib helper that counts every position as full precision, so each vertex after the first was read and written at the wrong place, which stretched the mesh sideways. The size now comes from the game's own vertex description. Bending a hood's hair mesh works like bending hair.
- **Meshes to bend:** unticking every box now really means none (it used to fall back to the defaults). Only items worn on the head are listed (head, hair, long hair, circlet, ears slots), not belt books and the like.
- **Idle camera:** the game's auto-vanity camera (it circles the player after a while without input) could take over while the hair camera was on, and a save made then loaded back into it. It is now held off while the hair camera is on; if it takes over anyway, or a save loads into it or into the free camera, the third-person camera comes back.
- **SNChatbox hides while the page is open:** the page announces opening and closing (an SKSE message other mods can listen to); SNChatbox 1.2.2 hides its box meanwhile.
- Includes 1.5.3 (worn head gear meshes, full Revert, slider arrow keys, hotkey closes the page) and 1.5.0 to 1.5.2.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
