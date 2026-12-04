# File manager — status

`explorer.c` is **unchanged** in this round. It already contains a complete native file-manager window
(rebar with Back/Forward/Up, address bar with folder icons, an `IExplorerBrowser` content pane,
`SHOpenFolderAndSelectItems` support, de-duplication of windows showing the same path) and it compiled
in your earlier build.

What changed around it:

* `startmenu.c` (kept from the earlier round): folders open by relaunching `explorer.exe /root,"<path>"`
  through `GetModuleFileNameW` + `CreateProcessW`, so it is always this binary; there is a *File Explorer*
  entry that starts a plain new window.
* `open_file_manager()` in `startmenu.c` is now shared, so the Start panel's power-bar folders and the
  taskbar's *File Explorer* shortcut/menu entries reach the same window.
* The default pinned taskbar shortcut and the first Start tile are this explorer.exe itself, which
  opens the file manager when started without arguments.

**Not done: the Windows 10 look of the file-manager window.** It is still the classic rebar/ComboBoxEx
look. Restyling it means touching delicate COM and common-control code in `explorer.c`; I held that back
so a problem in it cannot take the taskbar and Start panel down with it. Once the new build is
confirmed working, the file manager restyle is the natural next step (flat toolbar, ribbon-less
address bar, navigation pane, Segoe-style fonts).
