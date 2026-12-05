# WinShell inside explorer.exe (Stage 1)

WinShell 0.9 (taskbar, Start panel, title bars, desktop, settings) built into the
Wine `explorer.exe /desktop` shell, for the brunodev85 Wine 10.10 custom tree used by Winlator.

## How it works
- explorer.exe `/desktop` runs `manage_desktop()` (desktop.c). WinShell starts there
  (`winshell_start()` in winshell_glue.c) and replaces the stock appbar, tray and launchers.
- If WinShell fails to start, or crashes early, the original explorer desktop runs instead.
- The WinShell sources are the `ws_*.c` files (renamed from WinShell 0.9 so they cannot
  overwrite the stock explorer files).

## Crash guard
Registry key `HKCU\Software\Wine\Explorer\WinShell`:
- `Starting` (DWORD) = 1 while WinShell is starting; cleared 6 s after the bar is up.
- `Disabled` (DWORD) = 1 means WinShell is off and the stock desktop is used.
  It is set automatically if the previous start died before the 6 s mark.
  Delete the `Disabled` value to try WinShell again.

## Build
1. Upload this folder to a GitHub repository (keep `.github/workflows/build.yml`).
2. Actions > Build custom explorer.exe > Run workflow.
3. Download the `explorer-exe` artifact (`explorer_i386.exe`, `explorer_x86_64.exe`)
   or `build-logs` on failure.

## Known limits
- Not compiled against Wine headers yet. The first CI run is the real compile test;
  the build-logs artifact is what to send back if it fails.
- The "hide Wine's own taskbar" feature of WinShell is not in this stage (on hold).
  It is not needed here because the stock tray is not created in WinShell mode.
- "Set as default taskbar" / "Restore the original taskbar" are disabled inside explorer.exe
  (they would overwrite explorer.exe itself).
- BUILD_GUIDE.md and the .bat in this folder belong to the earlier stock overlay.
