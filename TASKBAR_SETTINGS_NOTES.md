# Taskbar height / auto-hide / reveal-strip feature

This is one self-contained feature out of your 7-item list (parts of items 5 and 6):
adjustable taskbar height by dragging its top edge, an auto-hide toggle, and a
reveal-strip whose width and screen alignment (left/center/right) you can set,
all from a new "Taskbar settings..." dialog reachable by right-clicking empty
taskbar space.

**I have not compiled this.** I have no Wine build toolchain or network access
in my sandbox, so there will almost certainly be at least a small mistake
(a missing include, a typo) that only a real build will catch. Build it with
your repo's GitHub Action before trusting it, and send me the build log if it
fails — I can fix specific errors much faster than I can guess at them blind.

## Files

| File | What changed |
|---|---|
| `systray.c` | your original file, with: registry-backed settings, auto-hide/reveal-strip logic, a drag handle on the taskbar's top edge, and a right-click menu on empty taskbar space |
| `settingswnd.c` | **new** — the settings dialog itself |
| `explorer_private.h` | added 3 extern declarations connecting `systray.c` and `settingswnd.c` |
| `resource.h` | added IDs for the dialog, its controls, and the new menu command |
| `explorer.rc` | added 2 strings and the `IDD_TASKBAR_SETTINGS` dialog template |
| `Makefile.in` | added `settingswnd.c` to `SOURCES` |

`appbar.c`, `desktop.c`, `explorer.c`, `startmenu.c` are **untouched**.

## What it does

- **Drag to resize**: hover the top few pixels of the taskbar, cursor becomes
  a resize cursor, drag up/down to resize live (24–96 px), release to save.
- **Auto-hide**: toggle in the settings dialog. When on, the taskbar collapses
  to a thin "reveal strip" at the bottom edge (checked on a 150ms timer against
  the mouse position) and expands when the mouse touches that strip.
- **Reveal strip**: width (1–10 px) and alignment (left/center/right third of
  the screen) are both adjustable in the dialog.
- **Settings dialog**: right-click empty taskbar space → "Taskbar settings...".

## Where settings are stored

`HKEY_CURRENT_USER\Software\Wine\Explorer\Taskbar`
- `Height` (DWORD, pixels)
- `AutoHide` (DWORD, 0/1)
- `RevealWidth` (DWORD, pixels)
- `RevealAlign` (DWORD, 0=left/1=center/2=right)

This follows the same `Software\Wine\Explorer\...` convention your fork's
`desktop.c` already uses for desktop settings, so it should sit next to it
without conflict.

## Known limitations (so the next feature doesn't collide with these)

- Only the **bottom edge** is handled for auto-hide/reveal/drag-resize. Your
  `appbar.c` already supports all 4 edges for *other* apps docking via
  `SHAppBarMessage`, but the taskbar itself (`systray.c`) has only ever
  docked to the bottom in this codebase — extending it to other edges is a
  reasonable next step but is **not** done here.
- The reveal-strip mouse check is a polling timer (150 ms), not a hook —
  simple and safe, but there will be a small latency before it reveals.
- No animation on expand/collapse (instant, like older Windows versions).
- This doesn't touch `appbar.c`'s own `ABM_SETPOS`/work-area logic, so other
  windows won't yet reclaim the screen space while the taskbar is
  auto-hidden/collapsed — maximized windows will still leave a gap. Fixing
  that is a good candidate for the next patch once this one is confirmed to
  build and run.

## How to apply this to your `Explorer.exe-Custom` repo

1. Open `overlay/programs/explorer/` in your repo.
2. Replace `systray.c`, `explorer_private.h`, `resource.h`, `explorer.rc`,
   `Makefile.in` with the versions here; add `settingswnd.c` as a new file
   (your README's phone-browser "Add file → Create new file" flow works for
   this).
3. Commit, then run `build-explorer.yml` as usual.
4. If the build fails, paste me the compiler error — I'll fix it directly
   rather than re-guessing the whole file.

## Suggested next step

Once this builds and runs without crashing, the next incremental piece from
your list would be the **start panel skeleton** (item 3: vertical power bar +
search box + app list + pinned tiles) as its own new file
(`startpanel.c`), wired into `startmenu.c`'s existing `do_startmenu()` entry
point rather than replacing it outright. Say the word when you're ready and
I'll scope that one the same way.
