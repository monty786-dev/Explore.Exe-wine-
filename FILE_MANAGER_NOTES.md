# File manager — what changed, and what didn't

## The big discovery
`explorer.c`, as you originally uploaded it, already contains a complete,
working native file-manager window: a rebar with Back/Forward/Up buttons
(using Windows' own built-in toolbar bitmaps), an address bar
(`ComboBoxEx`) with folder icons and a breadcrumb-style dropdown, and an
`IExplorerBrowser`-hosted content pane (the same COM control real Windows
uses to render folder contents). It also handles `WM_COPYDATA` for
`SHOpenFolderAndSelectItems`, and de-duplicates windows already browsing the
same path. **This already compiled successfully in your last build.**

I did not rewrite or touch any of this. Changing already-correct, delicate
COM/UI code carries more risk than leaving it alone, and your top priority
this round was "no crashes" — so `explorer.c` is untouched.

## What was actually missing, and what I changed
The file-manager window only opens when `explorer.exe` is started **without**
`/desktop` (a fresh process, acting as a file manager, per its own
command-line parsing). Your taskbar/Start Menu code runs **inside** the
`/desktop`-mode process and had no path that reliably launched a new,
plain instance of itself for folder clicks — it depended entirely on
`ShellExecuteExW` finding a correct `Folder` class registry association,
which may or may not be configured in this environment.

Changed, both in `startmenu.c` only:
1. **`exec_item()`**: when a Start Menu item is a real filesystem folder,
   it now directly relaunches `explorer.exe /root,"<path>"` (via
   `GetModuleFileNameW` + `CreateProcessW`, so it's always this exact
   binary, wherever it's installed) instead of only relying on
   `ShellExecuteExW`. Virtual folders (Control Panel, etc., which have no
   real filesystem path) still use the original `ShellExecuteExW` path —
   unchanged behavior for those.
2. **New Start Menu entry, "File Explorer"**: launches a plain new
   `explorer.exe` instance (no arguments), which opens the file manager at
   its default starting view — the same thing double-clicking "File
   Explorer" does on real Windows.

## Known limitations
- The "File Explorer" icon uses `shell32.dll` icon index `-15`, a
  commonly-correct classic "My Computer" icon — if this build's shell32
  numbers icons differently, you'll see a generic icon there instead of a
  crash; purely cosmetic.
- Virtual folders (Control Panel) still go through the old
  `ShellExecuteExW` path, which was never modified or guaranteed — if that
  was already unreliable before this change, it still is.
- The file manager's look (rebar + ComboBoxEx address bar + Back/Forward/Up
  with classic icons) is a late-2000s Explorer look, not a Windows 10/11
  reskin. Modernizing its appearance is a separate, much larger change to
  delicate working code, and wasn't attempted here on purpose.

## Taskbar Windows-10 visual redesign
This is the other piece you asked for. It's deliberately **not** in this
same patch: it touches `systray.c` (owner-drawn button rendering, Start
button, colors), a completely different subsystem from `startmenu.c`, and
bundling two unrelated subsystems into one build round is exactly what's
made every previous error easy to isolate and fix. It's next, not dropped.
