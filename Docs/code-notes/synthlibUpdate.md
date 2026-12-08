# synthlibUpdate.c, synthlibUpdate.h, synthlibUpdateMac.m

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
version, not the newest date, among published releases; prereleases and `-beta` tags are offered only to a build
that is itself a beta. Only a build made by `do-release` (`SYNTHLIB_RELEASE_BUILD`) compares its own version: a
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
The fetch is the platform half: NSURLSession in `synthlibUpdateMac.m`; elsewhere a stub answers that checks are not
available yet (Windows would want WinHTTP). The answer arrives on a network thread and is handed to the UI thread
under a mutex, with a redraw request so an idle application wakes to show it. `synthlib_open_url()` opens only https.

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
Added 2026-12-08. Offered on the Mac (`synthlib_update_can_install()`) to a release build older than the newest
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

Any failure ends in "Update Not Installed" with Open Page. Releases are ad-hoc signed and not notarised, so what is
installed is trusted on GitHub's HTTPS and its digest, as a manual download is. `SYNTHLIB_UPDATE_ROOT`, when set,
looks every install folder up under that folder instead (and leaves the running application alone), which is how it
is tested without touching real installs. Not tested yet: the password path and Relaunch Now in a real release.
