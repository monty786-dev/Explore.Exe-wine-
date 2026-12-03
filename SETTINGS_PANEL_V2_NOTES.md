# Settings panel expansion — what's in this patch

Six files changed: `systray.c`, `settingswnd.c` (full rewrite), `explorer_private.h`,
`resource.h`, `explorer.rc`, `Makefile.in` (added `comdlg32`). Nothing else.

This is the largest single patch this session — expect it may take more
than one fix-round to get a clean build.

## New in the Settings dialog (right-click taskbar → "Taskbar settings...")

- **Always keep taskbar on top** — now actually enforced: the taskbar is
  positioned `HWND_TOPMOST` and, when this is on, a timer periodically
  re-asserts it every 150ms, so a fullscreen app grabbing topmost for
  itself gets corrected automatically.
- **Icon + title / Icon only** — radio buttons, affects every running-app
  button.
- **Taskbar color** — via the standard color-picker dialog, applied live
  (a `WM_ERASEBKGND` handler repaints the background with the current
  color, not a fixed one baked in at window-class registration).
- **Start button icon** — "Browse..." loads any `.ico` file; "Reset to
  Default" goes back to a 9-dot grid icon drawn at runtime (classic
  AND-mask + XOR-bitmap icon construction — no image asset was shipped).
- **Transparency** — a real slider (20-255), applied via `WS_EX_LAYERED` +
  `SetLayeredWindowAttributes`. Floor of 20 so the bar can't be set fully
  invisible with no way back in.
- **Running-app indicator**: thickness slider (1-6px) and 3 color modes —
  default accent blue, a fixed color you pick, or a stable color derived
  from each window's handle (same app's button is always the same color,
  without analyzing its icon's pixels — that's a separate, heavier feature,
  not attempted here).
- **Auto-hide delay** — a slider (0-5 seconds) before the taskbar actually
  collapses once the mouse leaves it; previously it hid instantly.
- **Reset All to Defaults** — repopulates the form only; still requires
  Apply/OK to take effect, same as any other change.

## Also added (asked for again this round, now real)

**Show Desktop** — the `TRAY_MINIMIZE_ALL`/`_UNDO` shell commands were a
stub before (`FIXME: not supported`). They now actually minimize every
top-level window (tracking exactly which ones, so a second click restores
only those, not anything you'd already minimized yourself), and restore
them on the second call. Reachable today by **double-clicking empty
taskbar space** — there's no dedicated corner button yet; that's a small,
separate follow-up once this is confirmed working.

## Deliberately not attempted (from your list), and why

- **Vertical taskbar (left/right) + mirroring** — the whole layout model
  (`do_show_systray`, `sync_taskbar_buttons`, the drag-resize and reveal-
  strip code) assumes a horizontal bar at the bottom. This needs
  restructuring that math, not adding a setting. Own future round.
- **Taskbar alignment (start/center/end)** — moderate complexity, and
  interacts with vertical-position work, so better done together, later.
- **Pinned taskbar shortcuts + separator line + `.lnk` icon resolution** —
  doesn't exist as a feature at all yet (pin/unpin, persistent storage,
  click-to-launch, a distinct "pinned but not running" button state).
  This is a new subsystem, not a toggle — comparable in size to the file
  manager integration from last round.
- **"Add bar styles"** — too vague for me to scope without knowing what
  you mean by it.
- **True "Liquid Glass" blur** — real background blur needs compositor
  support (DWM blur-behind/acrylic APIs) that Wine very likely doesn't
  implement; I won't fake it with a manual-blur hack that's more likely to
  corrupt the screen than to look good. Transparency (above) is the
  honest working equivalent.
- **Indicator color derived from each app's actual icon artwork** — doable,
  but needs pixel-level icon analysis (`GetIconInfo`/`GetDIBits` +
  averaging), which is enough extra, untested surface area that it
  deserves its own pass rather than riding along with everything else here.

## Known limitation on the icon loader

Only `.ico` files are supported for a custom Start button icon. `.bmp` has
no built-in transparency (would need extra mask-construction code) and
other formats (`.png`, `.jpg`) need GDI+ to decode, which isn't wired into
this module. Picking an unsupported file will just fail safely back to
asking again — it won't crash.
