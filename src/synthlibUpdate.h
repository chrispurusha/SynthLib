/*
 * SynthLib - common library for synthesizer editor applications.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/synthlibUpdate.md - "// notes §k" refers there.

#ifndef SYNTHLIB_UPDATE_H
#define SYNTHLIB_UPDATE_H

#include <stdbool.h>
#include <stddef.h>
#include "synthlibVersion.h"

#ifdef __cplusplus
extern "C" {
#endif

// notes §1 - every frame, before synthlib_popups_tick(): names the product once, starts the weekly
// check when one is due (release builds only), and shows a finished check's answer
void synthlib_update_tick(const char * appName, const char * repo, const char * version, bool releaseBuild, const char * built);

// The "Check for Updates..." menu item: checks now, in any build, and always answers
void synthlib_update_check_now(void);

// One release, as the platform's fetch hands it over
typedef struct {
    char tag[64];
    char url[256];
    bool prerelease;
    bool draft;
    long published;     // seconds since 1970 (UTC), 0 when not known
    char assetUrl[256]; // notes §6 - the release's file for this platform (.dmg, -windows.zip), "" when none
    char assetSha256[65];
    long assetBytes;
} tSynthLibRelease;

// notes §3 - platform half: GET the repository's releases off the calling thread, then call done
// (on any thread) with them, or with count 0 and an error
typedef void (*tSynthLibReleasesDone)(const tSynthLibRelease * releases, int count, const char * error);
void synthlib_update_fetch(const char * repo, const char * userAgent, tSynthLibReleasesDone done);
void synthlib_open_url(const char * url);

// notes §6 - platform half: download the asset off the calling thread, check it against its SHA-256, and put
// whatever of it is installed here in its place; then call done (on any thread). replaceRunning: the running
// application counts as installed (false in a development build, which is the build tool's). relaunchable: the
// running application itself was replaced, so synthlib_update_relaunch() can start the new one.
typedef void (*tSynthLibInstallDone)(bool ok, bool relaunchable, const char * message);
bool synthlib_update_can_install(void);
void synthlib_update_install(const char * repo, const char * assetUrl, const char * sha256, const char * userAgent, bool replaceRunning, tSynthLibInstallDone done);
void synthlib_update_relaunch(void);                   // asks to quit, then opens the new copy - notes §6
void synthlib_update_set_test_root(const char * root); // notes §8 - "" for the real folders

// notes §10 - for an installer: the bundles asked for, installed or not ("TiAlike.vst3"). An
// installed copy is replaced where it is; the rest go in /Applications and the system plug-in folders. keepIn, not
// NULL: a folder the checked download stays in, so that the next install from the same release needs none.
#define SYNTHLIB_INSTALL_MAX     (96)
#define SYNTHLIB_INSTALL_PATH    (1024)
#define SYNTHLIB_LIVE_SCRIPT     ".livescript"    // notes §11 - "SetPad.livescript": the folder SetPad, in Ableton Live's Remote Scripts
typedef struct {
    const char *        repo;
    const char *        assetUrl;
    const char *        sha256;
    const char *        userAgent;
    const char *        keepIn;
    const char *const * bundles;
    int                 count;
} tSynthLibInstall;
void synthlib_update_install_bundles(const tSynthLibInstall * what, tSynthLibInstallDone done);         // copied before it returns
double synthlib_update_progress(void);                                                                  // of the download, 0-1; below 0 when none is running
int synthlib_update_installed(const char * bundle, char paths[][SYNTHLIB_INSTALL_PATH], int max);       // where it is installed; how many
void synthlib_update_remove_bundles(const char *const * bundles, int count, tSynthLibInstallDone done); // to the Trash

bool synthlib_update_has_place(const char * bundle);                                                    // false: a Live script, and Live's library is not found

// notes §3 - GitHub's hourly limit is reached: what to say. resets: when it ends, in seconds since 1970, or 0
void synthlib_update_limit_text(long resets, char * out, size_t len);

// notes §11 - is this link a release's one file for every platform, <repository>-<version>.zip?
bool synthlib_update_is_plain_zip(const char * tag, const char * link);

// notes §2 - "V1.2.3" or "V1.2.3-beta.4", the V optional; false for anything else
typedef struct {
    int major;
    int minor;
    int patch;
    int beta;          // 0: a final release
} tSynthLibVersion;
bool synthlib_version_parse(const char * text, tSynthLibVersion * v);
int synthlib_version_compare(const tSynthLibVersion * a, const tSynthLibVersion * b);              // -1, 0, 1

// notes §7 - for a product that draws no SynthLib popups (a panel of its own): answers in the system's dialogs.
// Call once, before the first tick.
void synthlib_update_use_native_dialogs(void);
// Platform half: up to three buttons (label0 the default), done(index of the button, or -1) on the main thread
void synthlib_update_native_dialog(const char * title, const char * message, const char * label0, const char * label1, const char * label2, void (*done)(int choice));

#if defined (SYNTHLIB_RELEASE_BUILD)
#define SYNTHLIB_IS_RELEASE_BUILD    (true)
#else
#define SYNTHLIB_IS_RELEASE_BUILD    (false)
#endif

// Expanded in the product's source, so its own SYNTHLIB_VERSION_STRING, SYNTHLIB_RELEASE_BUILD and compile time apply
#define SYNTHLIB_UPDATE_TICK(appName, repo) \
   synthlib_update_tick((appName), (repo), SYNTHLIB_VERSION_STRING, SYNTHLIB_IS_RELEASE_BUILD, __DATE__ " " __TIME__)

#ifdef __cplusplus
}
#endif

#endif // SYNTHLIB_UPDATE_H
