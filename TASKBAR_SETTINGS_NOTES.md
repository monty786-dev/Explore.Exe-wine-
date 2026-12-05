# Taskbar settings — every option

Open with: right-click empty taskbar space → **Taskbar settings...**, or Start panel → gear icon.
Every control applies and saves immediately (sliders give a live preview).

## Settings window tabs

| Tab | Options |
|---|---|
| **Taskbar** | Position (bottom / top / left / right) · height (width when vertical) 24–128 px · length 30–100 % of the screen edge · bar placement on the edge (start / center / end) · icon alignment inside the bar (start / center / end) · always on top (above maximized / full-screen windows) · auto-hide · hide-again delay 0–30 s · reveal bar on/off, thickness 1–12 px, length 5–100 %, position, colour |
| **Appearance** | Style (Windows 10 dark / light / accent colour / classic) · custom taskbar colour · transparency 0–90 % · liquid glass + blur 1–12 px · accent colour · show titles (icon + title) or icon only · show clock / date / show-desktop button / tray · separator line (none / thin / medium / bold) · running-app line colour (from app icon / random per app / custom) · line thickness 1–6 px · line length 10–100 % (100 % = whole button, icon and title) |
| **Clock** | Time zone (India IST UTC+5:30 default / system / UTC / custom offset) · 24-hour · seconds · date format (5 choices) |
| **Start** | Start-button image (.ico .bmp .png .jpg .gif) or default nine squares · classic Start menu · use Wine's built-in File Explorer instead of Files |
| **Windows** | Window title bars/frames: system default / Windows 10 light / dark / accent |
| **Pinned** | Add/remove taskbar shortcuts and Start tiles |

## Things you can do on the taskbar itself

* **Resize**: hover the bar's inner edge (cursor changes), drag, release.
* **Reorder**: drag a running-app button or a pinned shortcut left/right (up/down when vertical).
* **Pin**: right-click a running app → *Pin to taskbar*. Unpin: right-click the shortcut.
* **Show desktop**: the thin strip at the far end (click again to restore the windows).
* **Clock**: click for the calendar flyout; right-click → *Adjust date/time*.
* **Shift + right-click** a running app → that application's own system menu.

## Behaviours worth knowing

* **Right edge = mirrored**: icon on the right of each button, text right-aligned, running-app line on
  the right, Start panel mirrored (power bar on the right).
* **Vertical bars** show titles only when the bar is at least ~120 px wide; the clock uses a compact
  format when the bar is narrow.
* **Auto-hide**: the bar collapses after the delay once the pointer leaves it. With the reveal bar off,
  touching the screen edge brings it back; with it on, hover the visible strip. The bar never hides
  while a menu, the Start panel, the calendar or a drag is active.
* **Work area**: when not auto-hiding, the bar asks Wine to reserve its strip (`SPI_SETWORKAREA`) so
  maximized windows stop above it.

## Registry (`HKCU\Software\Wine\Explorer\Taskbar`)

DWORD values unless noted. Delete the key to reset everything.

`Edge` 0 bottom/1 top/2 left/3 right · `Thickness` · `LengthPercent` · `Placement` 0/1/2 ·
`ItemAlign` 0/1/2 · `AlwaysOnTop` · `AutoHide` · `AutoHideDelay` · `RevealEnabled` ·
`RevealThickness` · `RevealLengthPercent` · `RevealAlign` · `RevealColor` (0x00BBGGRR) ·
`ShowTitles` · `ShowClock` · `ShowDate` · `ShowDesktopButton` · `ShowTray` · `Separator` 0–3 ·
`Style` 0 dark/1 light/2 accent/3 classic · `CustomColorOn` · `Color` · `Transparency` · `Glass` ·
`GlassBlur` · `Accent` · `IndicatorMode` 0 icon/1 random/2 custom · `IndicatorColor` ·
`IndicatorThickness` · `IndicatorLength` · `StartImage` (string) · `ClockZone` 0 India/1 system/2 UTC/
3 custom · `ClockOffsetMinutes` (signed) · `Clock24h` · `ClockSeconds` · `DateFormat` 0–4 ·
`ClassicStart` · `BuiltinFileManager` (1 = never use Files, always Wine's built-in window) ·
`FileManagerPath` (string, optional: full path of the Files exe to use instead of the installed one) ·
`WindowTheme` 0–3 · `PinsInitialized` · `TilesInitialized` · `Booting` (crash guard, managed by explorer).
Subkeys: `Pinned` (values `0`,`1`... = paths) and `Tiles` (values `0`,`1`... = `<0|1>|<path>`,
1 = wide tile).

## Known limitations

* Not compiled or tested yet (see BUILD_GUIDE.md section 0).
* No hover tooltips on icon-only buttons, no window grouping, jump lists or thumbnail previews.
* A pinned shortcut is a launcher: it is not merged with, and does not show a line for, its running window.
* If Wine's display driver ignores `SPI_SETWORKAREA`, maximized windows may still overlap the bar.
* Primary monitor only.
* Wine cannot change the host's real clock; the clock setting changes only what is displayed.
