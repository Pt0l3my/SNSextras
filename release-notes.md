SNSextras 1.4.0: Console Script Editor.

- **Console Script Editor (new tab on the SNSextras page).** Save console commands as named scripts. Each script becomes a button, and pressing it runs every row in order, as if typed into the console (at the console's selected reference if there is one).
  - Scripts can have any number of rows, and can be renamed, edited, reordered and deleted.
  - The editor is a code view with numbered rows, a current-line highlight and VS Code colours for comments, references, commands, keywords, form IDs/numbers and strings.
  - Rows starting with `;`, `#` or `//` are comments, and empty rows are skipped. Each command is echoed to the console.
  - Tab inserts spaces, Ctrl+S saves, and Run saves first.
  - Kept in Data/SKSE/Plugins/SNSextras_ConsoleScripts.json.
- The page hotkey no longer closes the page while it is open, so it can be typed into the editor. Close the page with Escape or the close button.
- Includes 1.3.0 (NPC names), 1.2.0 (the SNSextras page, module switches, one name everywhere) and 1.1.1.

**Updating from 1.1.x:** install with Replace, not Merge, or remove the old mod first. From 1.2.0 or later: install over it.
