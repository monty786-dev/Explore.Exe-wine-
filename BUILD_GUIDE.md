# Custom explorer.exe — full picture

## 1. What I found analysing your uploaded files

Your `Makefile.in` says `explorer.exe` is built from exactly these sources:
`appbar.c`, `desktop.c`, `explorer.c`, `explorer.rc`, `startmenu.c`, `systray.c`
(plus the shared header `explorer_private.h`, `resource.h`, and `explorer.manifest`).
You uploaded all of them. **Nothing from the `programs/explorer` directory is
missing** for a standard build.

What that source actually implements, today: a minimal but functional
Win32 taskbar + systray + appbar-docking protocol + a bare-bones Start menu.
It does **not** implement: a Windows-10-style Start panel, pinned tiles,
search, drag-reorder taskbar buttons, a settings UI, or a file manager.
Those are new features, not configuration toggles — which is why I've been
building them one at a time rather than all at once.

## 2. What I've added so far (one feature, fully scoped)

Taskbar height (drag to resize), auto-hide, and an adjustable reveal strip
(width + left/center/right alignment), plus a right-click "Taskbar
settings..." dialog to control them. Details, registry keys used, and known
limitations are in `TASKBAR_SETTINGS_NOTES.md` from earlier in this
conversation — still accurate, included again here for completeness.

**I have not been able to compile or run any of this.** My environment has
no network access and no Wine build toolchain, so I cannot verify it builds
clean. Treat it as a well-reasoned draft that needs a real build to confirm.

## 3. The complete file set for `overlay/programs/explorer/`

```
overlay/programs/explorer/
├── appbar.c              (unchanged — your original)
├── desktop.c             (unchanged — your original)
├── explorer.c            (unchanged — your original)
├── explorer.manifest     (unchanged — your original)
├── explorer.rc           (changed — new dialog + strings added)
├── explorer_private.h    (changed — 3 new extern declarations)
├── Makefile.in           (changed — added settingswnd.c)
├── resource.h            (changed — new IDs added)
├── settingswnd.c         (new — the settings dialog)
└── startmenu.c           (unchanged — your original)
```

All 10 files are in this bundle, already in that folder structure — copy the
whole `overlay/` folder into your repo root as-is.

## 4. The build pipeline — and an important caveat

Your own repo's README (from `Explorer.exe-Custom`) describes a GitHub
Actions workflow that already does this successfully: clones Wine, overlays
your files, cross-builds 32+64-bit PE binaries, verifies the Wine builtin
signature, and gives you `explorer_x86_64.exe` / `explorer_i386.exe` as a
downloadable artifact.

**I cannot read that workflow file** — GitHub blocks automated crawling of
repo contents for me, so I've never actually seen its contents, only your
description of what it does.

Because of that, `.github/workflows/build-explorer.yml` in this bundle is a
**best-effort workflow I wrote from general Wine build knowledge, not a copy
of your working one.** If you already have a working workflow:

- **Keep it.** Don't overwrite it with this one.
- Just add this to the end of its build job, so failures are always easy to
  retrieve:
  ```yaml
  - name: Upload build log
    if: always()
    uses: actions/upload-artifact@v4
    with:
      name: build-log
      path: build.log
  ```
  (adjust `build.log` to whatever file your build step already writes to,
  or add `2>&1 | tee build.log` to that step if it doesn't write one yet).

If you **don't** have a working workflow yet, use the one in this bundle as
a starting point — but expect to iterate on it against a real error log.

## 5. Step by step

1. Copy this bundle's `overlay/` folder into your repo root (replacing
   whatever's currently in `overlay/programs/explorer/`).
2. Either keep your existing workflow (preferred) or add
   `.github/workflows/build-explorer.yml` from this bundle if you don't
   have one.
3. Commit, then check the **Actions** tab (trigger manually if it doesn't
   run automatically — this one triggers on push to `overlay/**` or on
   manual "Run workflow").
4. **If it fails**: open the failed job, download the `build-logs` artifact
   (or the `build-log` one if you used your existing workflow + the
   snippet above), and paste the actual error text back here. That's the
   one thing that turns guessing into fixing.
5. **If it succeeds**: download the `explorer-exe` artifact, install it
   into Winlator's `C:\windows`, `system32`, and `syswow64` (keeping
   `.orig` backups), and test: does it launch without crashing, does
   drag-resizing the taskbar's top edge work, does right-click → "Taskbar
   settings..." open the dialog, does auto-hide collapse/reveal correctly.

I'm not able to guarantee a first-try clean build for something this size —
real compiler/linker feedback is what the next round of fixes will be based
on. Send it my way as soon as you have it.
