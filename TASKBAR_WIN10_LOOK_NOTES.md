# Taskbar Windows-10 visual redesign — what changed

Only `systray.c` changed for this. Nothing else was touched.

## What was already there
The running-app buttons were already owner-drawn (`BS_OWNERDRAW` +
`WM_DRAWITEM`) and already showed **icon + title** via `DrawCaptionTempW` —
that part of your request was already implemented before this change.

## What this change actually does
Replaced the classic 3D push-button look (`DrawFrameControl` raised/sunken
frame, light `COLOR_WINDOW` background) with a flat Windows-10-style render:

- **Taskbar background**: solid dark (`RGB(32,32,32)`) instead of the
  default light window color.
- **Running-app buttons**: flat fill, no 3D border. The **active/foreground**
  window's button gets a lighter flat highlight plus a thin accent-blue
  (`RGB(0,120,215)`) underline along its bottom edge — the same "this one's
  running and focused" indicator Windows 10 uses. A pressed/clicking button
  gets a slightly lighter fill than that, for click feedback.
- **Icon + title text**: now drawn manually (icon via `WM_GETICON` /
  `GetClassLongPtrW` fallback, title via `GetWindowTextW`) in white, with
  ellipsis truncation (`DT_END_ELLIPSIS`) when a button is narrow. This
  replaced `DrawCaptionTempW`'s automatic text color, which assumes a light
  3D button-face background and would have drawn dark, unreadable text on
  the new dark background — this was a real correctness fix, not just a
  style swap.
- **Start button**: now icon-only, centered (no "Start" text), matching
  the Windows 10 Start button. The taskbar-settings height/auto-hide
  feature from earlier is unaffected by this.

## Known limitations
- No hover highlight on mouse-over (Windows 10 lightens a button slightly
  under the cursor). Doing that correctly needs per-button
  `TrackMouseEvent`/mouse-enter-leave tracking, which doesn't exist yet in
  this codebase — left out to keep this patch to one file, one concern.
- No window grouping/jump lists/thumbnail previews — those are much larger
  features in their own right, not attempted here.
- Colors are fixed (Windows 10's default dark theme values), not tied to
  system accent color or light/dark theme — a real accent-color setting
  would be a reasonable follow-up once this is confirmed working.
