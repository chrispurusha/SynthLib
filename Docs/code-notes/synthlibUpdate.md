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
Weekly, only when there is something newer: "Update Available" with Open Page, Later and Stop Weekly Checks. From the
menu, always: Update Available (Open Page), Up to Date (offering Check Weekly when weekly checks are off), the
development-build answer (newer or older than the newest release, with both dates, and Open Page either way), or why the check failed. An
offered release carries its date: "V1.0.11 (released 3 Dec 2026) is available."
