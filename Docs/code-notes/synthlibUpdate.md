# synthlibUpdate.c, synthlibUpdate.h, synthlibUpdateMac.m, synthlibUpdateWin.c

The update check: does a newer release of this product exist on GitHub? Added 2026-12-08.

## 1. How a product uses it
Two calls. `SYNTHLIB_UPDATE_TICK("<Product>", "<owner>/<repo>")` every frame, just before
`synthlib_popups_tick()`; it is a macro so the product's own `SYNTHLIB_VERSION_STRING` and `SYNTHLIB_RELEASE_BUILD`
apply. The first tick names the product and starts the weekly check if one is due; any later tick shows a finished
check's answer through the alert dialog, so the product needs no code of its own to show it. And
`synthlib_update_check_now()` from a "Check for Updates..." menu item. One check is in flight at a time, per process
copy of SynthLib (each plug-in bundle links its own, so two products in one host keep apart).

## 2. Which release counts
A version is `V1.2.3` or `V1.2.3-beta.4`, the V optional (AllAlike's builds carry `1.2.3`). Anything else - a
`git describe` with commits after the tag, "development build" - is not a release. The newest is the highest
version, not the newest date, among published releases; `-beta` tags are offered only to a build that is itself a
beta, or to a development build whose `git describe` starts from one (it contains `-beta.`) - without that, a
product with only beta releases, GenBridge for one, told its development builds they were up to date. That goes by the tag alone: GitHub's pre-release mark is the maintainer's to use (Osmoser marks every release
so while it is young, with final-looking tags), so it is not read. Only a build made by `do-release` (`SYNTHLIB_RELEASE_BUILD`) compares its own version: a
development build's version may look like a release (AllAlike's `VERSION` file lagged its tags by eight releases),
so a development build goes by date instead: its build time (`__DATE__ " " __TIME__`, passed by the macro)
against the newest release's `published_at`. Built after it, it already holds that release's work; built before,
the menu offers the release's page. Dates cannot judge a release build, which is compiled before its GitHub
release is published, so a release build compares versions. The weekly check never runs in a development build.

## 3. The request
`GET https://api.github.com/repos/<owner>/<repo>/releases?per_page=30`, with `Accept: application/vnd.github+json`,
`X-GitHub-Api-Version: 2022-11-28` and a `User-Agent` (GitHub refuses requests without one), anonymous, 10 s
timeout. Not `/releases/latest`: that skips prereleases and drafts and picks by creation date, so a beta line or a
fix released for an older version would be judged wrongly. The list comes newest first, prereleases included;
drafts are not shown to an anonymous caller. Anonymous calls are limited to 60 an hour per address, far above a
weekly check. Nothing is sent but the repository name and the User-Agent ("<Product>/<version> (update check)").
The fetch is the platform half: NSURLSession in `synthlibUpdateMac.m`, WinHTTP in `synthlibUpdateWin.c` (§9);
elsewhere a stub answers that checks are not available yet. The answer arrives on a network thread and is handed to the UI thread
under a mutex, with a redraw request so an idle application wakes to show it. `synthlib_open_url()` opens only https.

When the hour's calls are used up GitHub answers 403 or 429, and its `x-ratelimit-reset` header says when it will answer
again: the message gives that time on this computer's clock, rounded up to the minute, or "later" without it.

## 4. Preferences
In the product's own `prefs.txt` (`prefs_get_string_from` / `prefs_set_string_in`, so a plug-in never writes
another product's file): `updateCheckWeekly` (1 checks at most once a week, 0 never; default 1) and
`updateCheckLast` (seconds since 1970 of the last answer). A failed check leaves `updateCheckLast` alone, so the
next start tries again.

## 5. What it says
Weekly, only when there is something newer: "Update Available" with Download and Install, Open Page and Later (Open
Page, Later and Stop Weekly Checks where installing is not on offer, §6). From the menu, always: Update Available
(the same three, or Open Page), Up to Date (offering Stop Weekly Checks while weekly checks are on and Check Weekly
while they are off; the dialog has room for three buttons, so this is where the switch lives), the development-build
answer (newer or older than the newest release, with both dates, and Open Page either way), or why the check
failed. An offered release carries its date: "V1.0.11 (released 3 Dec 2026) is available."

## 6. Download and Install
Added 2026-12-08. Offered on the Mac and on Windows (§9) (`synthlib_update_can_install()`) to a release build older than the newest
release, and (owner, same day) to a development build made before that release was published; never to one made
after it. A development build is the build tool's, so there the running application is not replaced (the copies
installed in the application and plug-in folders are). Only for a release whose assets include a `.dmg` with GitHub's
`digest` (`sha256:...`, which GitHub computes when the file is uploaded). On
the click a note says the download has started; the rest runs off the UI thread and the answer comes back through the
tick, like a check's.

1. Only a link under `https://github.com/<owner>/<repo>/releases/download/` is fetched, so a reply cannot point the
   download anywhere else, and only with a 64-digit digest to check it against.
2. The file is checked against the digest before anything else; a mismatch installs nothing.
3. The image is mounted read-only and out of sight (`hdiutil attach -nobrowse`), and its top-level `.app`, `.vst3`
   and `.component` bundles are matched against what is installed HERE: the running application (unless it runs
   from a disk image), `/Applications` and `~/Applications`, and the system and user plug-in folders. Only what is
   already installed is replaced, so a TiAlike user updating from AllAlike's one `.dmg` gets every AllAlike plug-in
   they have and none they do not. Nothing installed: nothing is done, and the answer says so.
4. Each bundle is copied beside its old self (`ditto`, which keeps the signature), stripped of any quarantine flag
   (a host that quarantines what it writes would otherwise mark it), then swapped in with two renames, so a
   failure leaves the old one. A replaced Audio Unit restarts `AudioComponentRegistrar`, as `do-plugin` does.
5. When a folder is not writable by this account (`Components` after a macOS upgrade), the same script runs through
   `do shell script ... with administrator privileges`, so macOS asks for the password; the copies are given back
   to the account (`chown`). Cancelling changes nothing.
6. A replaced running application offers Relaunch Now: a shell waits for this process to end and opens the new one.
   A plug-in, or an application replaced from inside a plug-in, needs its host restarted, and the answer says so.
   The running copy keeps working meanwhile: the old files stay mapped after the rename.
   Relaunch Now only asks for the quit: it sets `synthlib_quit_requested()`, which the GLFW applications poll. A
   plain Cocoa application has to act on it itself (`[NSApp terminate:nil]` from a timer), as
   `synthlibPluginApp.m` does since 2026-12-24; before that the button did nothing there until a quit by hand.

Any failure ends in "Update Not Installed" with Open Page. Releases are ad-hoc signed and not notarised, so what is
installed is trusted on GitHub's HTTPS and its digest, as a manual download is. `SYNTHLIB_UPDATE_ROOT`, when set,
looks every install folder up under that folder instead (and leaves the running application alone), which is how it
is tested without touching real installs. Relaunch Now was tested 2026-12-24 in
a plain Cocoa application updating itself from a real release. Not tested yet: the password path.

## 7. Products that draw no SynthLib dialogs
GenBridge (its plug-ins and the Monitor app) and MidiSyncTool draw their own panels through `synthlibPanelView.m`,
which has no alert dialog. They call `synthlib_update_use_native_dialogs()` before the tick, and every answer then
goes to `synthlib_update_native_dialog()`: on the Mac an `NSAlert`, shown later on the main thread, never from
inside the frame or click that produced it. The tick sits in the panel's frame callback, so a plug-in checks while
its editor is open. Those plug-ins have no menu, so they get the weekly check only; the Monitor app's menu has
Check for Updates.

Users (2026-12-08): G2Alike (app, plug-in), every AllAlike plug-in, SynthPatchLibEdit, Osmoser, GenBridge (plug-ins,
Monitor), MidiSyncTool.

## 8. The test switch
Added 2026-12-08 (owner), the way `synthlibLog` is switched on: while `/tmp/synthlib-update-test` exists, every
SynthLib product started after it was created acts as release V0.0.1 and checks at once, so a development build
shows Update Available, Download and Install and the rest of §6 against the real newest release. The offer says
"(Test mode ...)". An empty file installs into the real folders, replacing the installed copies with the release
(the owner's `do-plugin` builds come back with another run); a folder named on its first line takes the install
instead, as `SYNTHLIB_UPDATE_ROOT` does. The running application is never replaced in test mode. Delete the file to
end it; it is read once, at the first tick.

    touch /tmp/synthlib-update-test                          # test, installing for real
    echo /tmp/update-sandbox > /tmp/synthlib-update-test     # test, installing under that folder
    rm /tmp/synthlib-update-test

On Windows the file is `%TEMP%\synthlib-update-test` (there is no /tmp), and a folder named in it holds every install
folder with its drive taken off (§9):

    New-Item $env:TEMP\synthlib-update-test                                   # test, installing for real
    Set-Content $env:TEMP\synthlib-update-test C:\update-sandbox               # test, installing under that folder
    Remove-Item $env:TEMP\synthlib-update-test

## 9. Windows (`synthlibUpdateWin.c`)
Added 2026-12-08, the same answers as the Mac's through the same `synthlibUpdate.c`; only the platform half differs.

- **The fetch.** WinHTTP, loaded with `LoadLibrary` when first needed, so no product's link line names it (MinGW
  ignores `#pragma comment(lib)`). The rest it uses - CryptoAPI for SHA-256, `ShellExecuteEx`, `SHFileOperation` -
  is in `advapi32` and `shell32`, which MinGW links by default. GitHub's list is read by a small JSON reader that keeps
  only the fields of §3 and skips everything else; nothing it reads is shown but the tag.
- **The asset** is the release's `*-windows.zip` (G2Alike's and AllAlike's `do-release-windows` make one per
  release), with GitHub's digest, in place of the `.dmg`. Its layout is what both scripts write: an `x64\` and an
  `arm64\` folder, each holding single-file `.exe` and `.vst3`s.
- **Unpacking** is Windows' own `tar.exe` (Windows 10 1803 and later), into a folder in `%TEMP%` that goes when the
  install ends, before its answer is given: a relaunch ends the process.
- **What is replaced** is only what is installed here: the running `.exe` (unless it runs from inside the zip,
  which Explorer unpacks into `%TEMP%`, or this is a test), an `.exe` of the same name in its own folder in
  `%ProgramFiles%` or `%LOCALAPPDATA%\Programs`, and `.vst3`s in `%CommonProgramFiles%\VST3` and the account's
  `%LOCALAPPDATA%\Programs\Common\VST3`. Each copy is replaced by the zip's file for the SAME MACHINE, read from its
  own PE header - not this process's: an x64 host emulated on Windows on ARM (Ableton Live there) loads the x64
  plug-in, and that is the one installed. A `.vst3` installed as a bundle folder has each of its
  `Contents\x86_64-win` and `Contents\arm64-win` DLLs replaced alike.
- **The swap** is a PowerShell script, as the Mac's is a shell script: a copy beside each file, then two renames, so a
  failure leaves the old one. A running `.exe` or a loaded `.vst3` can be renamed on Windows but not deleted, so its
  old copy stays as `<name>.update-old` until the next check, which deletes the one beside the running module.
- **Elevation.** `%CommonProgramFiles%\VST3` is not writable by an ordinary account, so when any target folder is not
  (tried by making a file there), the script runs through `ShellExecuteEx` with the `runas` verb and Windows asks;
  declining changes nothing and says so.
- **Relaunch Now** starts a hidden PowerShell that waits for this process to end and starts the new `.exe`.
- **Native dialogs** (§7) are task dialogs since 2026-12-24, which need version 6 of the common controls in the program's
  manifest; without it, a message box with Windows' own button words. Shown from a timer, so never from inside the frame that asked.
- **The JSON reader** is `synthlibJson.h`, and `synthlibUpdateWin.h` offers the fetch, for a product's own requests.

Tested 2026-12-08 on Windows 11 on ARM against V1.0.11 of both repositories, installing into a test folder: the
fetch, digest, unpacking, a single-file and a bundle `.vst3`, an `.exe` replaced while running, only the installed
AllAlike plug-ins replaced, and nothing installed. Not tested yet: the elevated path, Relaunch Now, and a real
release build's weekly check.

## 10. Chosen bundles, for an installer
Added 2026-12-24. `synthlib_update_install_bundles()` is §6 with two differences: the caller names the bundles, and one not
installed yet goes in `/Applications` or the system plug-in folder of its kind. Everything else is the same code: the
link and digest rules, the read-only mount, the copy and two renames, the password only when a folder needs it. A copy
already installed is replaced where it is, in the account's own folder too, so there are never two.

`keepIn` keeps the checked download, named by its SHA-256, so installing one plug-in after another from a release that
holds sixteen fetches it once. It is checked against the digest again each time. The caller empties the folder.

`synthlib_update_remove_bundles()` moves every installed copy to the Trash, never deletes, and leaves settings and presets
alone. macOS moves what it can; the rest goes through the password script. `synthlib_update_progress()` is the running
download's. With `SYNTHLIB_UPDATE_ROOT` set, installing and removing stay under that folder, its Trash included.

First user: ChrisPurushaInstaller.

**Windows** (2026-12-24). A file not installed yet: an `.exe` goes in its own folder in `%LOCALAPPDATA%\Programs`, which needs no
administrator, with a Start menu entry, and with the folders beside it in the zip when it is the zip's only `.exe`
(SynthPatchLibEdit's `layouts`). A `.vst3` goes in `%CommonProgramFiles%\VST3`: a single file on an Intel PC, and on an ARM one a
bundle with both machines' DLLs, as a host there may be an emulated Intel one. Removing sends an application's whole folder,
its Start menu entry or the plug-in to the Recycle Bin, and refuses first if a file is open somewhere, since Windows would otherwise take
half a folder.

## 11. Live's own scripts
Added 2026-12-24 for ChrisPurushaInstaller and SetPad. A control surface script for Ableton Live is a folder of Python in
`Remote Scripts` in Live's User Library. `SetPad.livescript` stands for the folder `SetPad` in §10's calls: no file has that
extension. The library is where the newest Live's `Library.cfg` says (its `ProjectPath` and `ProjectName`), else
`~/Music/Ableton/User Library`, or `Ableton\User Library` in Documents on Windows. With neither there,
`synthlib_update_has_place()` is false and an install says that Live has to be started once. It never makes a library.

Such a release has one file for every platform, `<repository>-<version>.zip`, with the folder at its top. A release's `.dmg` or
`-windows.zip` still comes first, and no other `.zip` (a Linux or MPC one) is ever taken. On the Mac the whole folder is swapped; on
Windows each file is, so one the new version no longer has stays behind.

## 12. Linux (`synthlibUpdateLinux.c`)
Added 2026-12-25. The same check, download, digest and swap as elsewhere; the parts it shares with Windows, reading a release's list and
choosing its file, are in `synthlibReleaseList.h`.

**libcurl by dlopen.** A product runs without it, and says so when asked to check. Nothing else is linked in for it.

**The file** is the release's `*-linux.tar.gz`, checked against GitHub's SHA-256 and unpacked by `tar`.

**Where things go.** A program `X` goes in `~/.local/opt/X/X`, with a `.desktop` file so that the applications menu has it; `X.app` stands for it in
§10's calls. A plug-in goes in `~/.vst3`. A copy already in `/usr/local/lib/vst3` or `/usr/lib/vst3` is replaced where it is, through `pkexec` if the
account may not write there. A program that updates itself is replaced where it runs.

**Remove** goes to the desktop's Trash, as the freedesktop specification lays it out. A program that is running is refused.

**Dialogs.** A product that draws none has `zenity`, then `kdialog`, then `xmessage`. Each is its own process: the answer is read by
`synthlib_linux_dialogs_tick()`, on the thread that calls `synthlib_update_tick()`.

**A USB rule** in the archive that is not in `/etc/udev/rules.d` is named at the end of an install, with the command that puts it there. It is never
copied by itself.

**Tried** on Ubuntu 26.04, aarch64: install, update, remove, a running program refused, and Osmoser 1.0.0 fetching 1.1.0 and starting again as it.
Not tried: `pkexec`, and any other desktop than GNOME.
