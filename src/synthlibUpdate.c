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

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "synthlibUpdate.h"
#include "synthlibUpdateLinux.h"
#include "synthlibDefs.h"
#include "synthlibGlobals.h"
#include "alertDialog.h"
#include "prefs.h"

#define WEEK_SECONDS      (7L * 24L * 60L * 60L)
#define KEY_WEEKLY        "updateCheckWeekly"    // notes §4: 1 checks once a week, 0 never
#define KEY_LAST_CHECK    "updateCheckLast"      // seconds since 1970 of the last answer
#define TEST_NAME         "synthlib-update-test" // notes §8: present, every product acts as an old release
#define TEST_VERSION      "V0.0.1"

typedef enum {
    eCheckIdle,
    eCheckRunning,
    eCheckAnswered,
} tCheckState;

typedef tSynthLibVersion tVersion;

static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static bool            sNamed;
static char            sApp[64];
static char            sRepo[128];
static char            sVersion[64];
static bool            sRelease;
static long            sBuilt;                  // the build's compile time, seconds since 1970; 0 unknown
static tCheckState     sState;
static bool            sManual;
static bool            sFound;                  // the answer names a release
static char            sNewest[64];
static char            sNewestUrl[256];
static long            sNewestDate;
static char            sNewestAsset[256];       // notes §6 - its file for this platform and that file's SHA-256, "" when none
static char            sNewestSha256[65];
static long            sNewestBytes;
static char            sError[192];
static bool            sTestMode;               // notes §8
static char            sTestFile[512];
static tCheckState     sInstallState;           // notes §6 - Download and Install: idle, running, answered
static bool            sInstallOk;
static bool            sInstallRelaunch;
static char            sInstallMessage[512];

bool synthlib_version_parse(const char * text, tVersion * v) {
    int consumed = 0;

    memset(v, 0, sizeof(*v));

    if ((*text == 'V') || (*text == 'v')) {
        text++;
    }

    if (sscanf(text, "%d.%d.%d%n", &v->major, &v->minor, &v->patch, &consumed) != 3) {
        return false;
    }
    text += consumed;

    if (*text == '\0') {
        return true;
    }

    if ((sscanf(text, "-beta.%d%n", &v->beta, &consumed) == 1) && (text[consumed] == '\0') && (v->beta > 0)) {
        return true;
    }
    return false;
}

// __DATE__ " " __TIME__, local time: "Dec  8 2026 15:32:10"
static long parse_build_time(const char * text) {
    static const char * kMonths  = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char                month[4] = "";
    struct tm           when     = {0};

    if ((text == NULL) || (sscanf(text, "%3s %d %d %d:%d:%d", month, &when.tm_mday, &when.tm_year, &when.tm_hour, &when.tm_min, &when.tm_sec) != 6)) {
        return 0;
    }
    const char *        found    = strstr(kMonths, month);

    if ((found == NULL) || (strlen(month) != 3)) {
        return 0;
    }
    when.tm_mon   = (int)(found - kMonths) / 3;
    when.tm_year -= 1900;
    when.tm_isdst = -1;
    return (long)mktime(&when);
}

static void format_date(long seconds, char * out, size_t size) {
    time_t    t    = (time_t)seconds;
    struct tm when = {0};

#ifdef _WIN32
    localtime_s(&when, &t);
#else
    localtime_r(&t, &when);
#endif
    strftime(out, size, "%d %b %Y", &when);

    if (out[0] == '0') {
        memmove(out, out + 1, strlen(out));
    }
}

int synthlib_version_compare(const tVersion * a, const tVersion * b) {
    if (a->major != b->major) {
        return (a->major < b->major) ? -1 : 1;
    }

    if (a->minor != b->minor) {
        return (a->minor < b->minor) ? -1 : 1;
    }

    if (a->patch != b->patch) {
        return (a->patch < b->patch) ? -1 : 1;
    }

    if (a->beta == b->beta) {
        return 0;
    }

    if (a->beta == 0) {
        return 1;           // the final release comes after its betas
    }

    if (b->beta == 0) {
        return -1;
    }
    return (a->beta < b->beta) ? -1 : 1;
}

// notes §7 - SynthLib's own dialogs, or the system's for a product that does not draw SynthLib's popups
static bool                  sNativeDialogs;
static tAlertConfirmCallback sNativeConfirm;

static void native_confirm_done(int choice) {
    if (sNativeConfirm != NULL) {
        sNativeConfirm(choice == 0);
    }
}

static void ui_alert(const char * title, const char * message) {
    if (sNativeDialogs) {
        synthlib_update_native_dialog(title, message, "OK", NULL, NULL, NULL);
    } else {
        show_alert(title, message);
    }
}

static void ui_confirm(const char * title, const char * message, const char * label, tAlertConfirmCallback callback) {
    if (sNativeDialogs) {
        sNativeConfirm = callback;
        synthlib_update_native_dialog(title, message, label, "Cancel", NULL, native_confirm_done);
    } else {
        show_confirm(title, message, label, callback);
    }
}

static void ui_choice(const char * title, const char * message, const char * label0, const char * label1, const char * label2,
                      tAlertChoiceCallback callback) {
    if (sNativeDialogs) {
        synthlib_update_native_dialog(title, message, label0, label1, label2, callback);
    } else {
        show_choice(title, message, label0, label1, label2, callback);
    }
}

void synthlib_update_use_native_dialogs(void) {
    sNativeDialogs = true;
}

static bool weekly_enabled(void) {
    return atol(prefs_get_string_from(sApp, KEY_WEEKLY, "1")) != 0;
}

// notes §2 - the highest version among published releases; betas only for a build that is a beta
static void releases_done(const tSynthLibRelease * releases, int count, const char * error) {
    tVersion current     = {0};
    bool     haveCurrent = false;
    bool     takeBetas   = false;
    tVersion best        = {0};
    int      bestIndex   = -1;

    pthread_mutex_lock(&sLock);
    haveCurrent = synthlib_version_parse(sVersion, &current);
    takeBetas   = haveCurrent ? (current.beta > 0) : (strstr(sVersion, "-beta.") != NULL);   // a development build from a beta tag too

    for (int i = 0; i < count; i++) {
        tVersion v = {0};

        if (releases[i].draft || !synthlib_version_parse(releases[i].tag, &v)) {
            continue;
        }

        if ((v.beta > 0) && !takeBetas) {   // notes §2 - by the tag: GitHub's pre-release mark is left to the maintainer
            continue;
        }

        if ((bestIndex < 0) || (synthlib_version_compare(&v, &best) > 0)) {
            best      = v;
            bestIndex = i;
        }
    }

    sFound      = (bestIndex >= 0);

    if (sFound) {
        snprintf(sNewest, sizeof(sNewest), "%s", releases[bestIndex].tag);
        snprintf(sNewestUrl, sizeof(sNewestUrl), "%s", releases[bestIndex].url);
        sNewestDate  = releases[bestIndex].published;
        snprintf(sNewestAsset, sizeof(sNewestAsset), "%s", releases[bestIndex].assetUrl);
        snprintf(sNewestSha256, sizeof(sNewestSha256), "%s", releases[bestIndex].assetSha256);
        sNewestBytes = releases[bestIndex].assetBytes;
    }
    snprintf(sError, sizeof(sError), "%s", (error != NULL) ? error : ((count > 0) ? "" : "No releases are published yet."));
    sState      = eCheckAnswered;
    pthread_mutex_unlock(&sLock);
    synthlib_request_redraw();
}

static void start_check(bool manual) {
    char userAgent[160];

    pthread_mutex_lock(&sLock);

    if (sState != eCheckIdle) {
        sManual = sManual || manual;    // a menu click during a weekly check still gets its answer
        pthread_mutex_unlock(&sLock);
        return;
    }
    sState  = eCheckRunning;
    sManual = manual;
    snprintf(userAgent, sizeof(userAgent), "%s/%s (update check)", sApp, sVersion);
    pthread_mutex_unlock(&sLock);
    synthlib_update_fetch(sRepo, userAgent, releases_done);
}

static void open_newest(bool confirmed) {
    if (confirmed) {
        synthlib_open_url(sNewestUrl);
    }
}

// notes §6 - a release with a file for this platform GitHub gave a checksum for, to a release build older than it
// or a development build made before it was published
static bool can_offer_install(void) {
    return synthlib_update_can_install() && (sNewestAsset[0] != '\0') && (strlen(sNewestSha256) == 64);
}

static void install_done(bool ok, bool relaunchable, const char * message) {
    pthread_mutex_lock(&sLock);
    sInstallOk       = ok;
    sInstallRelaunch = relaunchable;
    snprintf(sInstallMessage, sizeof(sInstallMessage), "%s", (message != NULL) ? message : "");
    sInstallState    = eCheckAnswered;
    pthread_mutex_unlock(&sLock);
    synthlib_request_redraw();
}

static void start_install(void) {
    static char message[256];
    char        userAgent[160];

    pthread_mutex_lock(&sLock);

    if (sInstallState != eCheckIdle) {
        pthread_mutex_unlock(&sLock);
        return;
    }
    sInstallState = eCheckRunning;
    snprintf(userAgent, sizeof(userAgent), "%s/%s (update)", sApp, sVersion);
    pthread_mutex_unlock(&sLock);

    snprintf(message, sizeof(message), "Downloading %s %s (%.1f MB). Carry on working: you will be told when it is installed.",
             sApp, sNewest, (double)sNewestBytes / 1.0e6);
    ui_alert("Downloading Update", message);
    synthlib_update_install(sRepo, sNewestAsset, sNewestSha256, userAgent, sRelease && !sTestMode, install_done);
}

static void relaunch_now(bool confirmed) {
    if (confirmed) {
        synthlib_update_relaunch();
    }
}

static void update_choice(int choice) {
    if (choice == 0) {
        start_install();
    } else if (choice == 1) {
        synthlib_open_url(sNewestUrl);
    }
}

static void stop_weekly(bool confirmed) {
    if (confirmed) {
        prefs_set_string_in(sApp, KEY_WEEKLY, "0");
    }
}

static void show_install_answer(void) {
    static char message[640];

    if (sInstallOk && sInstallRelaunch) {
        ui_confirm("Update Installed", sInstallMessage, "Relaunch Now", relaunch_now);
    } else if (sInstallOk) {
        ui_alert("Update Installed", sInstallMessage);
    } else {
        snprintf(message, sizeof(message), "%s Its page has the download.", sInstallMessage);
        ui_confirm("Update Not Installed", message, "Open Page", open_newest);
    }
}

static void weekly_choice(int choice) {
    if (choice == 0) {
        synthlib_open_url(sNewestUrl);
    } else if (choice == 2) {
        prefs_set_string_in(sApp, KEY_WEEKLY, "0");
    }
}

static void restart_weekly(bool confirmed) {
    if (confirmed) {
        prefs_set_string_in(sApp, KEY_WEEKLY, "1");
    }
}

// notes §5 - what an answer says, on the UI thread
static void show_answer(void) {
    static char message[512];
    tVersion    current      = {0};
    bool        haveCurrent  = sRelease && synthlib_version_parse(sVersion, &current);  // notes §2: a development build has no version to compare
    tVersion    newest       = {0};
    bool        newer        = sFound && synthlib_version_parse(sNewest, &newest) && haveCurrent && (synthlib_version_compare(&newest, &current) > 0);
    char        released[48] = "";
    char        built[32]    = "";

    if (sNewestDate > 0) {
        char day[24];

        format_date(sNewestDate, day, sizeof(day));
        snprintf(released, sizeof(released), " (released %s)", day);
    }

    if (sBuilt > 0) {
        format_date(sBuilt, built, sizeof(built));
    }

    if (sError[0] != '\0') {
        if (sManual) {
            snprintf(message, sizeof(message), "Could not check for updates: %s", sError);
            ui_alert("Check for Updates", message);
        }
        return;
    }
    char        now[32];

    snprintf(now, sizeof(now), "%ld", (long)time(NULL));
    prefs_set_string_in(sApp, KEY_LAST_CHECK, now);

    if (newer) {
        snprintf(message, sizeof(message), "%s %s%s is available. This is %s.%s%s%s", sApp, sNewest, released, sVersion,
                 sTestMode ? " (Test mode: " : "", sTestMode ? sTestFile : "", sTestMode ? " is present.)" : "");

        if (can_offer_install()) {
            ui_choice("Update Available", message, "Download and Install", "Open Page", "Later", update_choice);
        } else if (sManual) {
            ui_confirm("Update Available", message, "Open Page", open_newest);
        } else {
            ui_choice("Update Available", message, "Open Page", "Later", "Stop Weekly Checks", weekly_choice);
        }
        return;
    }

    if (!sManual) {
        return;
    }

    // notes §2 - a development build goes by date: built after the newest release was published, or not
    if (!haveCurrent && sFound && (sBuilt > 0) && (sNewestDate > 0) && (sBuilt >= sNewestDate)) {
        snprintf(message, sizeof(message), "This development build (%s, built %s) is newer than the newest release, %s%s.",
                 sVersion, built, sNewest, released);
        ui_confirm("Check for Updates", message, "Open Page", open_newest);
    } else if (!haveCurrent && sFound) {
        snprintf(message, sizeof(message), "This development build (%s%s%s) is older than the newest release, %s%s.",
                 sVersion, (built[0] != '\0') ? ", built " : "", built, sNewest, released);

        if (can_offer_install() && (sBuilt > 0)) {
            snprintf(message + strlen(message), sizeof(message) - strlen(message),
                     " Download and Install puts it in place of the installed copies (not this build).");
            ui_choice("Check for Updates", message, "Download and Install", "Open Page", "Later", update_choice);
        } else {
            ui_confirm("Check for Updates", message, "Open Page", open_newest);
        }
    } else if (!weekly_enabled()) {
        snprintf(message, sizeof(message), "%s is up to date. Weekly checks are off.", sVersion);
        ui_confirm("Up to Date", message, "Check Weekly", restart_weekly);
    } else {
        snprintf(message, sizeof(message), "%s is up to date. It checks for a newer release once a week.", sVersion);
        ui_confirm("Up to Date", message, "Stop Weekly Checks", stop_weekly);
    }
}

void synthlib_update_tick(const char * appName, const char * repo, const char * version, bool releaseBuild, const char * built) {
    bool answered = false;

#if defined (__linux__)
    synthlib_linux_dialogs_tick();
#endif

    if (!sNamed) {
        snprintf(sApp, sizeof(sApp), "%s", appName);
        snprintf(sRepo, sizeof(sRepo), "%s", repo);
        snprintf(sVersion, sizeof(sVersion), "%s", version);
        sRelease = releaseBuild;
        sBuilt   = parse_build_time(built);
        sNamed   = true;

        // notes §8 - the test switch: an old release that checks at once; a folder named in the file takes the install
#if defined (_WIN32)
        const char * temp = getenv("TEMP");   // no /tmp on Windows: %TEMP%\synthlib-update-test

        snprintf(sTestFile, sizeof(sTestFile), "%s\\" TEST_NAME, (temp != NULL) ? temp : ".");
#else
        snprintf(sTestFile, sizeof(sTestFile), "/tmp/" TEST_NAME);
#endif
        FILE *       test = fopen(sTestFile, "r");

        if (test != NULL) {
            char root[512] = "";

            if (fgets(root, sizeof(root), test) != NULL) {
                root[strcspn(root, "\r\n")] = '\0';
            }
            fclose(test);
            sTestMode = true;
            sRelease  = true;
            snprintf(sVersion, sizeof(sVersion), "%s", TEST_VERSION);
            synthlib_update_set_test_root(root);
            start_check(false);
        }
        long         last = atol(prefs_get_string_from(sApp, KEY_LAST_CHECK, "0"));

        if (!sTestMode && sRelease && weekly_enabled() && ((long)time(NULL) - last >= WEEK_SECONDS)) {
            start_check(false);
        }
    }
    pthread_mutex_lock(&sLock);
    answered = (sState == eCheckAnswered);
    pthread_mutex_unlock(&sLock);

    if (answered) {
        show_answer();
        pthread_mutex_lock(&sLock);
        sState = eCheckIdle;
        pthread_mutex_unlock(&sLock);
    }
    pthread_mutex_lock(&sLock);
    answered = (sInstallState == eCheckAnswered);
    pthread_mutex_unlock(&sLock);

    if (answered) {
        show_install_answer();
        pthread_mutex_lock(&sLock);
        sInstallState = eCheckIdle;
        pthread_mutex_unlock(&sLock);
    }
}

void synthlib_update_check_now(void) {
    if (!sNamed) {
        ui_alert("Check for Updates", "Not available in this build.");
        return;
    }
    start_check(true);
}

// notes §3 - the platform half: synthlibUpdateMac.m, synthlibUpdateWin.c, synthlibUpdateLinux.c, and nothing elsewhere
#if !defined (__APPLE__) && !defined (_WIN32) && !defined (__linux__)

void synthlib_update_fetch(const char * repo, const char * userAgent, tSynthLibReleasesDone done) {
    (void)repo;
    (void)userAgent;
    done(NULL, 0, "update checks are not available on this platform yet.");
}

void synthlib_open_url(const char * url) {
    (void)url;
}

bool synthlib_update_can_install(void) {
    return false;
}

void synthlib_update_install(const char * repo, const char * assetUrl, const char * sha256, const char * userAgent, bool replaceRunning,
                             tSynthLibInstallDone done) {
    (void)replaceRunning;
    (void)repo;
    (void)assetUrl;
    (void)sha256;
    (void)userAgent;
    done(false, false, "Installing updates is not available on this platform yet.");
}

void synthlib_update_relaunch(void) {
}

void synthlib_update_set_test_root(const char * root) {
    (void)root;
}

void synthlib_update_native_dialog(const char * title, const char * message, const char * label0, const char * label1,
                                   const char * label2, void (*done)(int choice)) {
    (void)label1;
    (void)label2;
    show_alert(title, message);

    if (done != NULL) {
        done(-1);
    }
}
#endif

// notes §11 - https://github.com/<owner>/<repository>/releases/download/<tag>/<repository>-<version>.zip
bool synthlib_update_is_plain_zip(const char * tag, const char * link) {
    char repo[64], at[64], file[128], wanted[160];

    if (sscanf(link, "https://github.com/%*[^/]/%63[^/]/releases/download/%63[^/]/%127[^/]", repo, at, file) != 3) {
        return false;
    }
    snprintf(wanted, sizeof(wanted), "%s-%s.zip", repo, ((*tag == 'V') || (*tag == 'v')) ? (tag + 1) : tag);
    return (strcmp(at, tag) == 0) && (strcmp(file, wanted) == 0);
}

// notes §3
void synthlib_update_limit_text(long resets, char * out, size_t len) {
    time_t      now    = time(NULL);
    time_t      when   = (time_t)resets + 59;  // the minute shown is over by then
    char        at[16] = "later";
    struct tm * local  = ((when > now) && (when < now + 7200)) ? localtime(&when) : NULL;

    if (local != NULL) {
        (void)strftime(at, sizeof(at), "after %H:%M", local);
    }
    snprintf(out, len, "GitHub allows only so many checks an hour, and they are used up. Try again %s.", at);
}
