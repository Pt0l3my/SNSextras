SNSextras 1.6.0: hair fixes per look (with and without a hood), Curve apart.

- **A fix per look.** A look is what the NPC wears on the head. The hair under a hood and the hair without it each keep their own fix, with their own values and meshes: adjust and save with the hood on, then again with it off. When the NPC takes the hood off or puts it on, that look's fix is applied within a few seconds, or the hair goes back to its own when the look has none. The panel shows "Fix for: <look>"; the Hair tab says which looks have a fix; "Remove this look's fix" removes only the current one. A fix saved before 1.6.0 still applies to every look that has none of its own, until that look gets one.
- **No more red "Cannot change this hair" when the ticked meshes are simply not worn** (a hood taken off): the panel says "Nothing ticked is on her now" instead, and the new look starts from its own fix or the defaults, which tick the hair she has.
- **Curve apart** (was Curve out): curls the left and right strands away from each other (negative: toward each other), growing toward the ends like Curve up.
- Mesh rows saved before copies had their own rows ("worn:<mesh>") show both copies ticked; changing one turns the saved key into the copies' own.
- Includes 1.5.9 (mesh packs, Curve up, Save feedback and the "Not saved" fix), 1.5.8 (every copy of a worn item's model), 1.5.7 (every mesh on the NPC, Hide/Show), 1.5.6 and earlier 1.5.x.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
