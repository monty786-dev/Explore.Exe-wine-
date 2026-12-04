# Start panel

Opened by the Start button. If the panel cannot be created, or *Use the classic Start menu* is ticked
(Settings → Start), the old popup menu is used instead — it is still in `startmenu.c`.

* **Power bar** (left; right when the taskbar is on the right): ☰ expands it with labels; user folder,
  Documents, Pictures (open in the file manager), Settings (opens the settings window), Power
  (Shut down = exit the desktop, with the usual confirmation).
* **Search box**: type to filter the app list by name. ↑/↓ choose, Enter launches. If nothing matches,
  Enter runs what you typed (like a Run box). Esc closes.
* **App list**: alphabetical with letter headers, built from the user + common Start Menu folders
  (all `.lnk` files, subfolders flattened, "uninstall" entries hidden) plus built-ins (File Explorer,
  Control Panel, Notepad, Command Prompt, Registry Editor, Task Manager, Wine Configuration...). Every
  entry shows its own icon (`.lnk` icons are resolved from the shortcut or its target). Right-click →
  Pin to Start / Pin to taskbar. Mouse wheel and a draggable scrollbar scroll it.
* **Tiles**: right-click → Unpin, Medium/Wide, Move earlier/later, Pin to taskbar. Tile colour comes from
  the app icon. On narrow screens the tile area shrinks to 2 columns, then disappears.
* Closes when it loses focus, when you click outside it, or after launching something.

Not implemented: live tiles, tile groups/folders, drag-to-reorder tiles (use Move earlier/later),
file/web search, recently-added/most-used lists.
