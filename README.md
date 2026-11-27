# CD Shell

CD Shell is a native Windows autorun shell for CD/DVD or folder based game
collections. A single `autorun.exe` scans a `Content` folder, lists the RAR
archives and programs it finds in a themeable two-pane browser, and installs the
selected games: it unpacks archives (multi-volume sets included), applies `.reg`
payloads, runs per-game post-install steps, creates shortcuts, writes a
"Programs and Features" entry and drops an `unins000.exe` pair so every game can
be uninstalled later.

The program is written in C11 for x64 Windows and has no external runtime
dependencies. The UnRAR engine travels inside the executable as a resource and is
extracted to `%TEMP%` only while an archive is unpacked.

## Features

- **Collection browser** - folder tree for `Content`, item list with Title, Type,
  Size and Status columns, GDI+ cover art and a splitter between the tree and the
  list that can be dragged or double-clicked to reset.
- **Per-item metadata** - a sibling `.ini` file supplies the display title,
  unpacked size, publisher, post-install commands and up to 64 shortcuts.
- **Install queue** - check any number of rows (or press `Insert` on the focused
  row) and the action button turns into "Install N"; it doubles as Cancel while
  the queue runs. A batch forces per-game folders so the games cannot mix.
- **Multi-volume RAR** - `Name.rar` and `Name.part1.rar` sets are opened through
  `UnRAR64.dll`; secondary volumes are hidden. A missing volume offers "insert the
  next disc", a folder browser to point at the right drive, or cancel.
- **Registry payloads** - `.reg` files are parsed and merged by a bundled C11
  engine: `HKCU` and `HKCR` in-process, `HKLM`, `HKU` and `HKCC` through an
  elevated copy of the executable. Declining the UAC prompt is reported but does
  not abort the installation. Applied files are copied to `<install>\.cdshell\`
  and replayed in reverse during uninstall.
- **Shortcuts** - Desktop and `Start Menu\Programs\<title>`, per game and per
  icon, with optional arguments, icon file and working directory.
- **Programs and Features entry** - display name, publisher, version, icon,
  install location, estimated size, uninstall and quiet-uninstall commands.
- **Bilingual UI** - English and Russian, selected by `Language=` (`auto`
  follows the Windows UI language).
- **Two themes** - dark (`DarkMode=1`, the default) and light, applied with
  owner-drawn controls and the DWM dark title bar where available.
- **Splash and music** - an optional borderless splash picture at start-up and
  looping background music with a mute button; failures of the MCI device are
  ignored.
- **Read-only media safe** - nothing is written next to the executable except the
  `autorun.ini` template on first run, and a failure to create even that is
  ignored.

## Requirements and build

- Windows 7 or later, x64.
- MinGW-w64 with `gcc.exe` and `windres.exe` (C11, C99-compatible headers).

```bat
cmd /c build.bat
```

The script compiles every module, links `build\autorun.exe`, then copies
`samples\autorun.ini` into `build\` so a manual run has a settings file. Set
`MINGW_BIN` to the folder containing `gcc.exe` if MinGW-w64 is not on `PATH`;
otherwise the script falls back to `C:\VSS\mingw64\bin` and
`E:\Apps\Dev\VSS\mingw64\bin`.

The top-level script builds only the shell; it runs no tests. The registry engine
has its own self-test runner (56 cases against a sandbox key under
`HKCU\Software\__win_reg_core_selftest__`), built and run by a separate script:

```bat
cd c_registry_module
build.bat            rem compile, link and run the self-tests
build.bat --no-run   rem compile and link only
```

`c_registry_module\Makefile` offers the same targets (`make`, `make test`,
`make clean`).

Compiler flags are strict - the tree builds warning-free with:

```
-std=c11 -Wall -Wextra -Werror -pedantic -O2 -DUNICODE -D_UNICODE
-D_WIN32_WINNT=0x0601 -DWIN32_LEAN_AND_MEAN
```

Libraries: `gdiplus comctl32 shell32 ole32 uuid winmm dwmapi uxtheme user32
gdi32 advapi32`. `third_party\winrar\UnRAR64.dll` is embedded by `app.rc`, so the
DLL must be present at build time (it is not needed at run time).

## Repository layout

| Path | Purpose |
| --- | --- |
| `app.rc`, `resource.h`, `app.manifest`, `icon.ico` | resources: icon, version info, embedded `UnRAR64.dll`, Common Controls v6 and PerMonitorV2 manifest |
| `common.h` | shared Win32/C11 includes used by every translation unit |
| `build.bat` | MinGW-w64 build driver described above |
| `.gitignore` | ignores `build/`, object files, libraries, executables, logs and the runtime `Content/` folder |
| `shell_config/` | `autorun.ini` reader, `Content` tree, item scanner, metadata/cover lookup, installed detection |
| `archive_engine/` | RAR extraction: orchestration (`archive_engine.c`), UnRAR DLL bindings (`ae_rar.c`), embedded DLL payload (`ae_embedded.c`), helpers (`ae_util.c`) |
| `c_registry_module/` | C11 `.reg` parser, merger, uninstaller and elevation helper (`--apply-reg`), plus a standalone self-test runner with its own `build.bat`/`Makefile` and `MODULE_CONTEXT.md` |
| `shell_ui/` | `main.c` entry point and command line, `main_wnd.c` window/theme/list, `worker.c` install queue, `installer.c` + `installer_reg.c` install primitives, `uninstall.c`, `i18n.c`, `media.c`, `ui_image.c` |
| `samples/` | example `autorun.ini` and a `Content` tree with an annotated game `.ini` |
| `third_party/winrar/` | `UnRAR64.dll` and `unrar.h` used by the archive engine |
| `CDSHELL_CONTEXT.md` | architecture notes and invariants for maintainers |

## Deploying a collection

Put the executable and its optional media next to each other; `Content` is the only
folder the shell reads:

```
MyDisc\
  autorun.exe
  autorun.ini                 settings (optional on first run, see below)
  Autorun.png                 splash picture / fallback cover (optional)
  Autorun.mp3                 background music (optional)
  Content\
    Games\
      Example Game\
        Example Game.rar      the archive (or Example Game.part1.rar + ...)
        Example Game.ini      metadata (optional)
        Example Game.jpg      cover (optional, jpg/jpeg/png/bmp)
        Example Game.reg      registry payload (optional)
    Utilities\
      Tool\
        Tool.exe              a program row: launched straight from the disc
        Tool.ini              metadata (optional)
```

- Every folder below `Content` becomes a node of the tree, sorted by name; dot
  folders and reparse points are skipped. Selecting a node scans the files
  **directly inside it** - subfolders are navigation, not content.
- `Content` (or a single item) may be missing; the window then shows a short
  message instead of a list.
- The layout can live on a CD/DVD, a USB stick or a plain hard drive folder; all
  paths are resolved relative to the directory of the executable.

### `autorun.ini`

The reader tries `<ExeStem>.ini` (for `autorun.exe` that is `autorun.ini`), then
`<ExeName>.ini` (for example `autorun.exe.ini`), then `autorun.ini`. If none of
them exists, the program writes the commented template shown in
`samples\autorun.ini` and applies it. UTF-8, UTF-8 with BOM, UTF-16 LE and UTF-16 BE
are accepted; section and key names are case-insensitive, `;` starts a comment.

`[Shell]` keys:

| Key | Default | Meaning |
| --- | --- | --- |
| `WindowTitle` | `Best Games Collection` | caption of the main window |
| `DefaultInstallDir` | `C:\Games` | initial target folder; environment variables are expanded and trailing slashes removed |
| `CreateFoldersAuto` | `1` | `1` - unpack `<BaseName>.rar` into `<DefaultInstallDir>\<BaseName>`; `0` - install into the chosen folder itself (the checkbox in the window) |
| `PlayMusic` | `1` | start `Autorun.mp3` / `Autorun.wav` in a loop |
| `DarkMode` | `1` | `1` - dark theme, `0` - light theme |
| `Language` | `auto` | `auto` - Windows UI language, `en` - English, `ru` - Russian; any other value means `auto` |
| `Publisher` | *(empty)* | publisher written to every "Programs and Features" entry; a game `.ini` overrides it with `[System] Publisher=` |

Boolean keys accept `1/0`, `true/false`, `yes/no`, `on/off` and the Russian
`да/нет`; an unrecognised value keeps the default. There is no language or theme
switch in the UI - both come from this file.

### Item metadata (`<BaseName>.ini`)

The scanner lists `*.rar` and `*.exe` files; secondary volumes
(`Name.part2.rar`, `Name.part3.rar`, ...) are hidden. For each item it looks for
`<BaseName>.ini` in the same folder (for a single-volume archive the full file
stem is accepted as well). Both sections are optional, unknown keys are ignored,
and `[Icons]` may hold up to 64 shortcuts:

| `[System]` key | Meaning |
| --- | --- |
| `Title` | display name; without it the base name is used with `_` replaced by spaces (`My_Game.part1.rar` -> `My Game`) |
| `SizeMB` | unpacked size in megabytes (decimal point allowed); without it the on-disk size of the listed file is shown, i.e. the first volume of a set |
| `Args` | command line for an `.exe` row; for archives only shown in the info pane |
| `WrkDir` | working folder for an `.exe` row (relative to the item folder or absolute) |
| `RunAfter` | program started after unpacking, relative to the installation folder first and to the item folder second; a value ending in `.reg` is applied as a registry payload instead |
| `RunAfterPar` | arguments for `RunAfter` |
| `RunAfterDir` | working folder for `RunAfter` |
| `RegFile` | `.reg` file applied after unpacking (same resolution as `RunAfter`) |
| `Publisher` | overrides `[Shell] Publisher=` for this item |
| `Desktop` | `1`/`0`, default `1`: create the shortcuts on the Desktop |
| `StartMenu` | `1`/`0`, default `1`: create the shortcuts in `Start Menu\Programs\<Title>` |

Registry payloads are applied once each, in this order: `<BaseName>.reg` next to
the archive, `[System] RegFile=`, `[System] RunAfter=<file>.reg`, then every
`.reg` at the root of the archive. `%CD%` in a payload is replaced with the
installation folder. `HKCU` and `HKCR` are written in-process; a payload that
also touches `HKLM`, `HKU` or `HKCC` is handed to an elevated copy of the
executable (`autorun.exe --apply-reg`).

| `[Icons]` key | Meaning |
| --- | --- |
| `nameN` | shortcut name (defaults to the executable file name) |
| `exefileN` | executable, relative to the installation folder |
| `iconN` | icon file (relative to the installation folder, or absolute) |
| `ArgsN` | shortcut arguments |
| `WrkDirN` | shortcut working folder (defaults to the folder of the executable) |
| `DesktopN`, `StartMenuN` | per-shortcut override of the `[System]` defaults |

Indexes start at `0`; scanning stops at the first index for which `nameN`,
`exefileN`, `iconN`, `ArgsN` and `WrkDirN` are all missing. A defined index whose
`nameN` and `exefileN` are both empty is skipped. See
`samples\Content\Games\Example Game\Example Game.ini` for an annotated example.

### Media assets

| File next to `autorun.exe` | Purpose |
| --- | --- |
| `<ExeStem>.png`, `Autorun.png`, `<ExeStem>.jpg`, `Autorun.jpg` | first match is shown as a borderless, centred splash for 1.5 s; it is also the fallback cover of the main window |
| `Autorun.mp3`, `Autorun.wav` | first match is played in a loop through MCI; the toolbar button stops and restarts it |

Item covers are `<BaseName>.jpg`, `.jpeg`, `.png` or `.bmp` in the item folder.
All pictures are loaded through GDI+.

## Using the shell

The window has three panes and a status bar:

- **Toolbar** - install folder (editable, with a Browse button), the
  "Create folders automatically" checkbox, the action button (`Install` /
  `Install (N)` / `Cancel`), the music button and the progress bar.
- **Left** - the `Content` tree.
- **Middle** - the item list: checkbox, `Game / Program`, `Type` (`RAR` or
  `EXE`), `Size`, `Status`. Columns can be resized through the header.
- **Right** - cover of the selected item, or the splash picture when the item has
  none, plus type, size, status, install target, arguments, working folder,
  `RunAfter` step and the shortcuts that would be created.
- **Status bar** - number of items found, number selected, and free space on the
  target drive.

Selecting a row fills the right pane. Checking rows queues them; `Insert` toggles
the checkbox of the focused row, and double-clicking a row starts the action.
More than one checked row forces "Create folders automatically" on and locks the
checkbox, because a batch has to unpack each archive into its own folder. With a
single game and folder creation off, the action asks for a folder first. While
the queue runs, the action button is `Cancel`, the current item is reported in
the `Status` column and the progress bar tracks it.

The splitter between the tree and the list can be dragged; double-click it to
restore the default width. The manifest opts into PerMonitorV2 DPI awareness and
the layout metrics are scaled from the DPI of the primary monitor at start-up; a
window dragged to a monitor with a different DPI is scaled by Windows, the custom
layout is not recomputed (there is no `WM_DPICHANGED` handler).

## Scanning rules

- Only files directly inside the selected folder are listed: `*.rar` and `*.exe`
  (case-insensitive). Secondary `*.partN.rar` volumes with `N > 1` are hidden;
  `*.part1.rar` and plain `*.rar` rows are installed from their volume set.
- Rows are sorted by title, then by file name.
- The title comes from `[System] Title`, otherwise from the base name with `_`
  turned into spaces; a `.partN` suffix is stripped (`My_Game.part1.rar` ->
  `My Game`).
- `Size` is `[System] SizeMB` when present. Otherwise the directory entry size of
  the listed file is used (the first volume of a set) - no archive is opened
  while scanning, so a folder with hundreds of archives still lists instantly.
- `Status` is `Installed` when `<install>\<BaseName>\uninstall.dat` or
  `<install>\uninstall.dat` exists, `—` for a not installed archive and `Ready`
  for an `.exe` row.
- Covers are looked up as `<BaseName>.jpg|.jpeg|.png|.bmp` in the item folder.

## What an installation does

For every `.rar` row of the queue (`worker.c`):

1. The target folder is `<InstallDir>\<BaseName>` when folder creation is on,
   otherwise `<InstallDir>` itself.
2. The archive is unpacked into it (0-90 %). Multi-volume sets are opened from
   the first volume; a volume that cannot be found asks for the disc, allows
   browsing to the folder that holds the remaining volumes, or cancels.
3. Registry payloads are applied once each (90-94 %), see above. A payload that
   needs a machine hive is retried in an elevated copy of the executable; if the
   UAC prompt is declined, the machine-hive part stays unapplied but the item is
   not marked as failed.
4. `[System] RunAfter` is started and awaited (94-97 %), with `RunAfterPar` and
   `RunAfterDir`.
5. Shortcuts are created (97-100 %): each `[Icons]` entry on the Desktop and/or in
   `Start Menu\Programs\<Title>`, plus a localized "Uninstall" shortcut in the
   Start Menu folder that runs `unins000.exe --uninstall`.
6. The executable is copied to `<target>\unins000.exe`, `uninstall.dat` (UTF-8
   with BOM, `key=value` lines) is written next to it and the "Programs and
   Features" entry is created.

Cancelling stops the queue before the next item and inside the archive callbacks;
files already unpacked are left in place.

An `.exe` row is not installed: the program is started from the disc with
`[System] Args` in `[System] WrkDir`, and the queue waits until it exits. No
shortcuts, record or uninstall entry are produced for it.

## Installed state and "Programs and Features"

A game counts as installed when `uninstall.dat` exists in its target folder (or in
the installation root when folder creation is off). The record is a UTF-8 text
file with `key=value` lines and lists the application name, the sanitized ARP
subkey, install folder, language, publisher, and every file, folder, shortcut and
registry payload to remove later.

The visible entry is created in
`HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\<sanitized name>`:

| Value | Content |
| --- | --- |
| `DisplayName` | item title |
| `Publisher` | `[System] Publisher=` or `[Shell] Publisher=` (may be blank) |
| `DisplayVersion` | `1.0` |
| `DisplayIcon` | `<install>\unins000.exe` |
| `InstallLocation` | target folder |
| `UninstallString` | `"<install>\unins000.exe" --uninstall` |
| `QuietUninstallString` | `"<install>\unins000.exe" --uninstall --quiet` |
| `Language` | `en` or `ru`, the language used by the shell at install time |
| `EstimatedSize` | size from the list, in KiB |
| `NoModify`, `NoRepair` | `1` |

Reinstalling over an existing game overwrites the files and rewrites the record;
shortcuts that are no longer described by the `.ini` are not pruned until the
game is uninstalled.

## Uninstalling

Uninstall from "Programs and Features", from the uninstall shortcut in the Start
Menu folder, or by running `unins000.exe --uninstall` (`--quiet` suppresses every
dialog). With dialogs enabled the user is asked once, and a result box follows.

The steps, in order:

1. Values and keys created by the recorded `.reg` payloads are removed (newest
   payload first). This runs in-process, without elevation, so values under
   `HKLM`, `HKU` or `HKCC` are only removed when the uninstaller already has the
   necessary rights.
2. Shortcuts are deleted.
3. Recorded files are deleted, then recorded folders (children first).
4. `<install>\.cdshell` (the payload copies) is removed.
5. The "Programs and Features" key is deleted from `HKCU` and `HKLM`.
6. `uninstall.dat` is deleted. Because a running image cannot delete itself, a
   detached, windowless `cmd.exe` waits two seconds and then deletes
   `unins000.exe` and removes folders only if they are empty (`rd` without `/s`),
   so data the user added to the installation folder survives.

Files that cannot be removed (locked, read-only media, missing rights) are
reported; the first failing path is named in the result box. Exit code is `0` on
success and `1` on failure.

## Command line

Argument names are case-insensitive.

| Command line | Purpose |
| --- | --- |
| `autorun.exe` | the shell window |
| `autorun.exe --uninstall [--quiet] [--manifest <path>]` | remove the installation described by `<exe folder>\uninstall.dat`, or by `<path>` |
| `autorun.exe --apply-reg <file> [--apply-base <dir>]` | helper used by the elevated copy: merge one `.reg`, with `%CD%` replaced by `<dir>` |

Exit code `0` means success, `1` means an error (a message box explains it unless
`--quiet` was given).

## Notes and limitations

- Only `.rar` archives are unpacked (through UnRAR). ZIP, 7z, ISO and CAB are not
  supported, and there is no built-in archiver UI beyond the install queue.
- Only the files of the selected folder are listed - there is no search, filter
  or recursive listing. Every `.exe` in a content folder becomes a row, including
  helper programs such as `setup.exe`.
- The window has no language or theme switch; both are read once from
  `autorun.ini` at start-up.
- With folder creation off, several checked games cannot share one folder, so
  the checkbox is forced on for a batch.
- A cancelled or crashed installation can leave a partially unpacked folder
  without `uninstall.dat`; such a folder has to be removed by hand.
- The size column of a multi-volume set reflects the first volume unless
  `[System] SizeMB=` is set.
- The elevated `.reg` pass is best effort: a declined prompt leaves `HKLM`,
  `HKU` and `HKCC` changes unapplied, and the entry in "Programs and Features" is
  still written.
- `unins000.exe` is a copy of the shell itself. It needs `uninstall.dat` next to
  it; without the record it reports an error and removes nothing.
- On read-only media the first-run `autorun.ini` cannot be created; the program
  continues with the built-in defaults.

## Third-party components

`third_party/winrar/UnRAR64.dll` and its `unrar.h` header come from RARLAB's
UnRAR distribution. The DLL is linked into `autorun.exe` as an `RT_RCDATA`
resource (`IDR_DLL_UNRAR`) and written to `%TEMP%\InstallerSetup_<pid>_<n>` while
an archive is unpacked; the copy and its folder are deleted when the install queue
finishes (a crash can leave it in `%TEMP%`). Review the UnRAR license terms
before redistributing the executable.

Everything else in this repository is plain C11 on top of the Windows SDK; no
other third-party libraries are required. The repository does not include a
`LICENSE` file yet - add one before publishing if the code is meant to be reused.
