# Custom explorer.exe for Winlator — build and install guide

## 0. Read this first

**None of this code has been compiled or run.** The sandbox I work in has no mingw-w64 and no Wine
headers, so the most I could do was a stub-header check that catches typos, undeclared variables and
wrong struct-member names in the new files (it passed). Real compiler errors against Wine's headers
are still possible. The workflow below uploads the full build log, so if anything fails, paste me
`build.log` and I can fix the exact line instead of guessing.

## 1. What is in this bundle

```
.github/workflows/build.yml        <- replaces your current workflow (same pipeline + safety checks)
install_custom_explorer.bat        <- run inside Wine's cmd to install (or restore) explorer.exe
overlay/programs/explorer/
    appbar.c            unchanged (your original)
    desktop.c           unchanged (your original)
    explorer.c          unchanged (your original) - the file manager window
    explorer.manifest   unchanged
    explorer.rc         changed   - removed the old settings dialog, added a search-box string
    explorer_private.h  changed   - shared declarations + the settings structure
    resource.h          changed   - menu command IDs, string IDs
    Makefile.in         changed   - SOURCES now lists the new files
    systray.c           changed   - tray-icon code kept; taskbar buttons now live in taskbar.c
    startmenu.c         changed   - opens the Start panel; classic menu kept as a fallback
    settings.c          NEW       - settings, registry, pins/tiles lists, window-colour theme
    uiutil.c            NEW       - DIB canvas, blur, icons, image loading, glyphs, dialogs
    taskbar.c           NEW       - the whole taskbar (layout, drawing, mouse, auto-hide, clock...)
    startpanel.c        NEW       - Windows 10 style Start panel
    settingswnd.c       REWRITTEN - tabbed settings window (live preview)
```

Documentation: `TASKBAR_SETTINGS_NOTES.md` (every option + registry keys), `TASKBAR_WIN10_LOOK_NOTES.md`
(how the taskbar is drawn), `START_PANEL_NOTES.md`, `FILE_MANAGER_NOTES.md`.

## 2. Files I still do NOT need

Your upload of the `programs/explorer` sources was complete: `Makefile.in` lists exactly
appbar, desktop, explorer, startmenu, systray (+ rc and manifest) and all of them are here. No other
files are required to build explorer.exe.

## 3. Build it on GitHub (phone-friendly)

1. In your repo, replace `overlay/programs/explorer/` with the folder from this bundle (every file,
   including the 5 new `.c` files — the workflow's first step fails early if a file listed in
   `Makefile.in` is missing).
2. Replace `.github/workflows/build.yml` with the one in this bundle.
   If you prefer to keep your own workflow, you only need its clone/overlay/configure/make steps to
   stay as they are: nothing new is required from the build environment (no extra apt packages, no
   new configure flags, no new import libraries).
3. Commit. The workflow runs on pushes touching `overlay/**`, or start it from **Actions → Build
   custom explorer.exe → Run workflow**.
4. When it finishes:
   * **Success** → download the artifact **explorer-exe** (`explorer_i386.exe`,
     `explorer_x86_64.exe`).
   * **Failure** → download **build-logs**, open `build.log`, and send me the red `error:` lines.

Notes on the workflow: the build runs in parallel and, if it fails, is re-run serially so the first
real error is at the end of `build.log`. It also warns (does not fail) if a built file lacks the
"Wine builtin DLL" marker.

## 4. Install on Winlator

1. Copy `explorer_i386.exe`, `explorer_x86_64.exe` and `install_custom_explorer.bat` into one folder
   on the container's drive (for example `C:\explorer-install\`).
2. Open Winlator's **cmd / Run command** and run:
   ```
   cd C:\explorer-install
   install_custom_explorer.bat
   ```
3. **Restart the container** (stop it and start it again). The script deliberately does *not* kill
   the running explorer, because that would close the window the script is running in.
4. To go back to the original files at any time:
   ```
   install_custom_explorer.bat restore
   ```

The script patches `C:\windows\explorer.exe`, `system32`, `syswow64` and every `explorer.exe` it
finds under `Z:\opt\wine\lib` (and a few other Wine library roots), choosing the 32- or 64-bit build
by the folder name, and backs each original up once as `explorer.exe.orig`.

## 5. First-launch checklist

* Taskbar appears at the bottom, dark, with a 9-square Start button and a File Explorer shortcut.
* Click Start → the Start panel opens (power bar, search box, app list, tiles).
* Right-click empty taskbar space → quick toggles, position submenu, **Taskbar settings...**
* Drag the taskbar's inner edge to resize it; drag a taskbar button to reorder it.

## 6. If something goes wrong

* **Taskbar looks wrong after changing settings** — reset the settings:
  `reg delete "HKCU\Software\Wine\Explorer\Taskbar" /f` (in Wine's cmd), then restart the container.
* **Explorer crashes at startup** — run `install_custom_explorer.bat restore`, then send me the
  Wine log (`WINEDEBUG=err+all,warn+explorer` if you can set it in Winlator) together with what you
  were doing.
* **Start panel never opens** — tick *Use the classic Start menu* in Settings → Start (or set
  `ClassicStart` = 1 in the registry key above) while we investigate.
