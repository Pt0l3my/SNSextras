SNSextras 1.5.1: the page hotkey works; hair mode gets a camera and a light, and moves every strand.

- **Hotkey fixed.** SkyrimNet stores hotkeys as Windows key codes and SNSextras compared them with the game's DirectInput codes, so the key never matched. It now matches keyboard keys (through your keyboard layout, number pad included) and mouse buttons. A change works at once after pressing Save in SkyrimNet's Settings page.
- **Hair mode:**
  - **Every strand moves.** The bend used to be scaled by how far each part sat between the bend start and the very lowest point of the hair, so strands ending at the chest moved only a little. Now everything a set distance (**Blend**, new slider, 8 units by default) below the bend start moves the full amount.
  - **All meshes of a hairstyle** are found (every extra part, and parts made of several meshes) and bent together, measured in the NPC's own space.
  - **Camera tab:** Orbit, Height, Zoom and Tilt around the NPC (the game's free camera; the game's camera comes back when you leave hair mode).
  - **Light tab:** a light on the NPC while you work: Brightness, Direction, Height, Warmth.
  - **The Hair tab picks the NPC you aimed at last**, also when the page opens from the hotkey or SkyrimNet's dashboard.
- SkyrimNet's plugin pages cannot show buttons, so opening the page stays a switch; its description now says to press Save.
- Includes 1.5.0 (hair fixes), 1.4.x (Console Script Editor), 1.3.0 (NPC names), 1.2.0 (the SNSextras page) and 1.1.1.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
