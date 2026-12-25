/*
 * SynthLib - common library for synthesizer editor applications.
 *
 * Copyright (C) 2026 Chris Turner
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
// Notes: Docs/code-notes/synthlibUpdate.md, §12

#if defined (__linux__)

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "synthlibGlobals.h"
#include "synthlibReleaseList.h"
#include "synthlibUpdate.h"
#include "synthlibUpdateLinux.h"

#define MAX_RELEASES       (30)
#define TIMEOUT_SECONDS    (10L)
#define STALL_SECONDS      (60L)
#define PATH_BYTES         (1024)
#define MAX_STEPS          (384)
#define PLACES             (3)

extern char ** environ;

static void text_set(char * out, size_t size, const char * format, ...) __attribute__((format(printf, 3, 4)));

// snprintf(), for the paths: one too long is cut short, and then is not there
static void text_set(char * out, size_t size, const char * format, ...) {
    va_list args;

    va_start(args, format);
    (void)vsnprintf(out, size, format, args);
    va_end(args);
}

// ---- Other programs ---------------------------------------------------------------------------------------------

typedef struct {
    pid_t pid;
    int   in;     // to its standard input, -1 when it has none
    int   out;    // from its standard output, -1
} tChild;

static bool child_start(const char *const * argv, bool wantsIn, bool wantsOut, tChild * child) {
    int                        in[2]  = {-1, -1};
    int                        out[2] = {-1, -1};
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t          attributes;
    sigset_t                   none;
    sigset_t                   defaults;
    bool                       ok     = (!wantsIn || (pipe2(in, O_CLOEXEC) == 0)) && (!wantsOut || (pipe2(out, O_CLOEXEC) == 0));

    posix_spawn_file_actions_init(&actions);
    posix_spawnattr_init(&attributes);
    sigemptyset(&none);
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    posix_spawnattr_setsigmask(&attributes, &none);
    posix_spawnattr_setsigdefault(&attributes, &defaults);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);

    if (wantsIn) {
        posix_spawn_file_actions_adddup2(&actions, in[0], STDIN_FILENO);
    } else {
        posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    }

    if (wantsOut) {
        posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
    } else {
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    }
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    ok         = ok && (posix_spawnp(&child->pid, argv[0], &actions, &attributes, (char *const *)argv, environ) == 0);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);

    if (in[0] >= 0) {
        close(in[0]);
    }

    if (out[1] >= 0) {
        close(out[1]);
    }
    child->in  = in[1];
    child->out = out[0];

    if (!ok) {
        if (in[1] >= 0) {
            close(in[1]);
        }

        if (out[0] >= 0) {
            close(out[0]);
        }
    }
    return ok;
}

static int child_wait(pid_t pid) {
    int status = 0;

    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return -1;
        }
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int synthlib_linux_run(const char *const * argv, const void * in, size_t inLength, char * out, size_t size) {
    tChild   child;
    size_t   sent = 0, used = 0;

    if (out != NULL) {
        out[0] = '\0';
    }

    if (!child_start(argv, in != NULL, out != NULL, &child)) {
        return -1;
    }
    sigset_t pipes, before;

    sigemptyset(&pipes);
    sigaddset(&pipes, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipes, &before);    // a program that reads no more must not end this one

    if (child.in >= 0) {
        (void)fcntl(child.in, F_SETFL, O_NONBLOCK);
    }

    while ((child.in >= 0) || (child.out >= 0)) {
        struct pollfd both[2] = {{child.in, POLLOUT, 0}, {child.out, POLLIN, 0}};

        if ((poll(both, 2, -1) < 0) && (errno != EINTR)) {
            break;
        }

        if ((child.in >= 0) && (both[0].revents != 0)) {
            ssize_t n = write(child.in, (const char *)in + sent, inLength - sent);

            sent += (n > 0) ? (size_t)n : 0;

            if ((sent >= inLength) || ((n < 0) && (errno != EAGAIN) && (errno != EINTR))) {
                close(child.in);
                child.in = -1;
            }
        }

        if ((child.out >= 0) && (both[1].revents != 0)) {
            char    more[4096];
            ssize_t n = read(child.out, more, sizeof(more));

            if (n > 0) {
                size_t room = size - 1 - used;
                size_t take = ((size_t)n < room) ? (size_t)n : room;

                memcpy(out + used, more, take);
                used     += take;
                out[used] = '\0';
            } else if ((n == 0) || (errno != EINTR)) {
                close(child.out);
                child.out = -1;
            }
        }
    }

    if (child.in >= 0) {
        close(child.in);
    }

    if (child.out >= 0) {
        close(child.out);
    }
    const struct timespec now = {0, 0};

    while (sigtimedwait(&pipes, NULL, &now) > 0) {
    }
    pthread_sigmask(SIG_SETMASK, &before, NULL);
    return child_wait(child.pid);
}

static bool start_thread(void * (*routine)(void *), void * arg) {
    pthread_t thread;

    if (pthread_create(&thread, NULL, routine, arg) != 0) {
        return false;
    }
    pthread_detach(thread);
    return true;
}

// ---- notes §12: libcurl, loaded when first needed, so a product runs without it --------------------------------------

typedef struct tCurl    tCurl;
typedef struct tSlist   tSlist;

// Its options, whose numbers are fixed: curl.h is not needed to build
enum {
    eOptTimeoutConnect = 78,
    eOptLowSpeedLimit  = 19,
    eOptLowSpeedTime   = 20,
    eOptFollow         = 52,
    eOptMaxRedirects   = 68,
    eOptNoSignal       = 99,
    eOptProtocols      = 181,
    eOptRedirProtocols = 182,
    eOptWriteData      = 10001,
    eOptUrl = 10002,
    eOptRange = 10007,
    eOptUserAgent      = 10018,
    eOptHttpHeader     = 10023,
    eOptHeaderData     = 10029,
    eOptWriteFunction  = 20011,
    eOptHeaderFunction = 20079,
    eInfoResponseCode  = 0x200002,
    eProtocolHttps     = 2,
};

static struct {
    bool         loaded;
    int          (*global_init)(long);
    tCurl *      (*init)(void);
    int          (*setopt)(tCurl *, int, ...);
    int          (*perform)(tCurl *);
    int          (*getinfo)(tCurl *, int, ...);
    void         (*cleanup)(tCurl *);
    const char * (*strerror)(int);
    tSlist *     (*append)(tSlist *, const char *);
    void         (*freeAll)(tSlist *);
} sCurl;

static void curl_load(void) {
    static const char *const kNames[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl-nss.so.4", "libcurl.so"};
    void *                   lib      = NULL;

    for (size_t i = 0; (lib == NULL) && (i < sizeof(kNames) / sizeof(kNames[0])); i++) {
        lib = dlopen(kNames[i], RTLD_NOW | RTLD_LOCAL);
    }

    if (lib == NULL) {
        return;
    }
    *(void **) &sCurl.global_init = dlsym(lib, "curl_global_init");
    *(void **) &sCurl.init        = dlsym(lib, "curl_easy_init");
    *(void **) &sCurl.setopt      = dlsym(lib, "curl_easy_setopt");
    *(void **) &sCurl.perform     = dlsym(lib, "curl_easy_perform");
    *(void **) &sCurl.getinfo     = dlsym(lib, "curl_easy_getinfo");
    *(void **) &sCurl.cleanup     = dlsym(lib, "curl_easy_cleanup");
    *(void **) &sCurl.strerror    = dlsym(lib, "curl_easy_strerror");
    *(void **) &sCurl.append      = dlsym(lib, "curl_slist_append");
    *(void **) &sCurl.freeAll     = dlsym(lib, "curl_slist_free_all");
    sCurl.loaded                  = (sCurl.global_init != NULL) && (sCurl.init != NULL) && (sCurl.setopt != NULL) && (sCurl.perform != NULL)
                                    && (sCurl.getinfo != NULL) && (sCurl.cleanup != NULL) && (sCurl.strerror != NULL) && (sCurl.append != NULL)
                                    && (sCurl.freeAll != NULL) && (sCurl.global_init(3L /* CURL_GLOBAL_ALL */) == 0);
}

static atomic_long sGot;      // notes §10 - the running download's, for synthlib_update_progress()
static atomic_long sTotal;

double synthlib_update_progress(void) {
    long total = atomic_load(&sTotal);

    return (total > 0) ? ((double)atomic_load(&sGot) / (double)total) : -1.0;
}

typedef struct {
    FILE * sink;       // NULL: into body
    char * body;
    size_t used;
    size_t capacity;
    long   bytes;      // what the last answer's headers said of itself
    long   resets;
    bool   full;       // the file could not be written
} tTransfer;

static size_t take_body(char * data, size_t size, size_t count, void * user) {
    tTransfer * t = (tTransfer *)user;
    size_t      n = size * count;

    if (t->sink != NULL) {
        if (atomic_load(&sTotal) == 0) {
            atomic_store(&sTotal, t->bytes);
        }

        if (fwrite(data, 1, n, t->sink) != n) {
            t->full = true;
            return 0;
        }
        atomic_fetch_add(&sGot, (long)n);
        return n;
    }

    if (t->used + n + 1 > t->capacity) {
        size_t capacity = (t->used + n + 1) * 2;
        char * grown    = realloc(t->body, capacity);

        if (grown == NULL) {
            return 0;
        }
        t->body     = grown;
        t->capacity = capacity;
    }
    memcpy(t->body + t->used, data, n);
    t->used         += n;
    t->body[t->used] = '\0';
    return n;
}

static size_t take_header(char * data, size_t size, size_t count, void * user) {
    tTransfer * t = (tTransfer *)user;
    char        line[128];

    text_set(line, sizeof(line), "%.*s", (int)((size * count < 127) ? size * count : 127), data);

    if (strncasecmp(line, "content-length:", 15) == 0) {
        t->bytes = atol(line + 15);
    } else if (strncasecmp(line, "x-ratelimit-reset:", 18) == 0) {
        t->resets = atol(line + 18);
    }
    return size * count;
}

// GET an https URL: the body into memory (sink NULL) or a file. Returns the HTTP status, 0 on failure. error: what went
// wrong, or on a 403 or 429 when GitHub will answer again.
static int http_get(const char * url, const char * userAgent, bool github, const char * range, char ** body, size_t * length, FILE * sink, char * error, size_t errorSize) {
    static pthread_once_t once    = PTHREAD_ONCE_INIT;
    tTransfer             t       = {.sink = sink};
    tSlist *              headers = NULL;
    long                  status  = 0;

    pthread_once(&once, curl_load);

    if (!sCurl.loaded) {
        text_set(error, errorSize, "libcurl is not installed; on Ubuntu or Debian: sudo apt install libcurl4");
        return 0;
    }
    text_set(error, errorSize, "the connection failed");
    tCurl *               c       = (strncmp(url, "https://", 8) == 0) ? sCurl.init() : NULL;

    if (c == NULL) {
        return 0;
    }

    if (github) {
        headers = sCurl.append(headers, "Accept: application/vnd.github+json");
        headers = sCurl.append(headers, "X-GitHub-Api-Version: 2022-11-28");
        sCurl.setopt(c, eOptHttpHeader, headers);
    }

    if (range != NULL) {
        sCurl.setopt(c, eOptRange, range);
    }
    sCurl.setopt(c, eOptUrl, url);
    sCurl.setopt(c, eOptUserAgent, userAgent);
    sCurl.setopt(c, eOptFollow, 1L);
    sCurl.setopt(c, eOptMaxRedirects, 5L);
    sCurl.setopt(c, eOptProtocols, (long)eProtocolHttps);
    sCurl.setopt(c, eOptRedirProtocols, (long)eProtocolHttps);
    sCurl.setopt(c, eOptNoSignal, 1L);
    sCurl.setopt(c, eOptTimeoutConnect, TIMEOUT_SECONDS);
    sCurl.setopt(c, eOptLowSpeedLimit, 1L);
    sCurl.setopt(c, eOptLowSpeedTime, (sink != NULL) ? STALL_SECONDS : TIMEOUT_SECONDS);
    sCurl.setopt(c, eOptWriteFunction, take_body);
    sCurl.setopt(c, eOptWriteData, &t);
    sCurl.setopt(c, eOptHeaderFunction, take_header);
    sCurl.setopt(c, eOptHeaderData, &t);

    if (sink != NULL) {
        atomic_store(&sGot, 0);
        atomic_store(&sTotal, 0);
    }
    int failed = sCurl.perform(c);

    if (sink != NULL) {
        atomic_store(&sTotal, 0);
    }

    if (t.full) {
        text_set(error, errorSize, "the download could not be saved");
    } else if (failed != 0) {
        text_set(error, errorSize, "%s", sCurl.strerror(failed));
    } else {
        sCurl.getinfo(c, eInfoResponseCode, &status);
    }
    sCurl.cleanup(c);

    if (headers != NULL) {
        sCurl.freeAll(headers);
    }

    if ((status == 403) || (status == 429)) {
        synthlib_update_limit_text(t.resets, error, errorSize);
    }

    if ((body == NULL) || (status == 0)) {
        free(t.body);
        return (int)status;
    }
    *body   = (t.body != NULL) ? t.body : calloc(1, 1);
    *length = t.used;
    return (int)status;
}

char * synthlib_linux_fetch(const char * url, const char * userAgent, long from, long to, size_t * length) {
    char   error[160];
    char   range[64];
    char * body   = NULL;

    text_set(range, sizeof(range), "%ld-%ld", from, to);
    *length = 0;
    int    status = http_get(url, userAgent, strncmp(url, "https://api.github.com/", 23) == 0, (to > 0) ? range : NULL, &body, length, NULL, error, sizeof(error));

    if (status != ((to > 0) ? 206 : 200)) {
        free(body);
        return NULL;
    }
    return body;
}

// ---- notes §3: the check ---------------------------------------------------------------------------------------

typedef struct {
    char                  url[256];
    char                  userAgent[160];
    tSynthLibReleasesDone done;
} tFetchJob;

static void * fetch_thread(void * arg) {
    tFetchJob *        job      = (tFetchJob *)arg;
    tSynthLibRelease * releases = calloc(MAX_RELEASES, sizeof(tSynthLibRelease));
    char *             body     = NULL;
    size_t             length   = 0;
    char               error[160];
    char               text[200];
    int                count    = -1;
    int                status   = http_get(job->url, job->userAgent, true, NULL, &body, &length, NULL, error, sizeof(error));

    if (status == 0) {
        text_set(text, sizeof(text), "%s.", error);
        job->done(NULL, 0, text);
    } else if (status != 200) {
        text_set(text, sizeof(text), "GitHub answered %d.", status);
        job->done(NULL, 0, ((status == 403) || (status == 429)) ? error : text);
    } else {
        count = (releases != NULL) ? parse_release_list(body, length, releases, MAX_RELEASES) : -1;
        job->done(releases, (count >= 0) ? count : 0, (count >= 0) ? NULL : "GitHub's answer was not a list of releases.");
    }
    free(releases);
    free(body);
    free(job);
    return NULL;
}

void synthlib_update_fetch(const char * repo, const char * userAgent, tSynthLibReleasesDone done) {
    tFetchJob * job = calloc(1, sizeof(*job));

    if (job == NULL) {
        done(NULL, 0, "out of memory.");
        return;
    }
    text_set(job->url, sizeof(job->url), "https://api.github.com/repos/%s/releases?per_page=%d", repo, MAX_RELEASES);
    text_set(job->userAgent, sizeof(job->userAgent), "%s", userAgent);
    job->done = done;

    if (!start_thread(fetch_thread, job)) {
        free(job);
        done(NULL, 0, "the check could not be started.");
    }
}

static void * open_thread(void * arg) {
    const char * argv[] = {"xdg-open", (const char *)arg, NULL};

    (void)synthlib_linux_run(argv, NULL, 0, NULL, 0);
    free(arg);
    return NULL;
}

// Only https: a page on GitHub, never a scheme a reply could slip in
void synthlib_open_url(const char * url) {
    char * copy = ((url != NULL) && (strncmp(url, "https://", 8) == 0)) ? strdup(url) : NULL;

    if ((copy != NULL) && !start_thread(open_thread, copy)) {
        free(copy);
    }
}

// ---- notes §12: where things go --------------------------------------------------------------------------------

static char sRelaunchPath[PATH_BYTES];
static char sTestRoot[PATH_BYTES];

void synthlib_update_set_test_root(const char * root) {
    text_set(sTestRoot, sizeof(sTestRoot), "%s", (root != NULL) ? root : "");
}

bool synthlib_update_can_install(void) {
    return true;
}

static const char * test_root(void) {
    const char * env = getenv("SYNTHLIB_UPDATE_ROOT");

    return (sTestRoot[0] != '\0') ? sTestRoot : (env != NULL) ? env : "";
}

static bool is_directory(const char * path) {
    struct stat about;

    return (stat(path, &about) == 0) && S_ISDIR(about.st_mode);
}

static bool is_file(const char * path) {
    struct stat about;

    return (stat(path, &about) == 0) && S_ISREG(about.st_mode);
}

static bool has_extension(const char * name, const char * extension) {
    const char * dot = strrchr(name, '.');

    return (dot != NULL) && (strcmp(dot, extension) == 0);
}

static void in_home(const char * below, char * out) {
    const char * home = getenv("HOME");

    text_set(out, PATH_BYTES, "%s%s/%s", test_root(), (home != NULL) ? home : "", below);
}

// The account's own data folder: its applications menu and its Trash are in it
static void in_data(const char * below, char * out) {
    const char * data = getenv("XDG_DATA_HOME");
    char         path[PATH_BYTES];

    if ((data != NULL) && (data[0] == '/')) {
        text_set(out, PATH_BYTES, "%s%s/%s", test_root(), data, below);
        return;
    }
    text_set(path, sizeof(path), ".local/share/%s", below);
    in_home(path, out);
}

// "G2Alike.app" is the program G2Alike, in a folder of its own. A plug-in: 0 the account's own folder, then everyone's
static bool place_for(const char * name, int place, char * out) {
    static const char *const kShared[PLACES] = {"", "/usr/local/lib/vst3", "/usr/lib/vst3"};
    char                     below[PATH_BYTES];
    int                      stem            = (int)strlen(name) - 4;

    if (has_extension(name, ".app") && (place == 0)) {
        text_set(below, sizeof(below), ".local/opt/%.*s/%.*s", stem, name, stem, name);
        in_home(below, out);
        return true;
    }

    if (!has_extension(name, ".vst3")) {
        return false;
    }

    if (place == 0) {
        text_set(below, sizeof(below), ".vst3/%s", name);
        in_home(below, out);
    } else {
        text_set(out, PATH_BYTES, "%s%s/%s", test_root(), kShared[place], name);
    }
    return true;
}

static bool is_installed(const char * name, const char * path) {
    return has_extension(name, ".app") ? is_file(path) : is_directory(path);
}

static void menu_entry(const char * name, char * out) {
    char below[128];

    text_set(below, sizeof(below), "applications/%.*s.desktop", (int)strlen(name) - 4, name);
    in_data(below, out);
}

// Can this account write into the folder the file is in, or into the nearest one that is there?
static bool folder_writable(const char * file) {
    char folder[PATH_BYTES];

    text_set(folder, sizeof(folder), "%s", file);

    for (char * slash = strrchr(folder, '/'); slash != NULL; slash = strrchr(folder, '/')) {
        *slash = '\0';

        if (is_directory((folder[0] != '\0') ? folder : "/")) {
            return access((folder[0] != '\0') ? folder : "/", W_OK) == 0;
        }
    }

    return false;
}

int synthlib_update_installed(const char * bundle, char paths[][SYNTHLIB_INSTALL_PATH], int max) {
    char path[PATH_BYTES];
    int  count = 0;

    for (int i = 0; (i < PLACES) && (count < max); i++) {
        if (place_for(bundle, i, path) && is_installed(bundle, path)) {
            text_set(paths[count++], SYNTHLIB_INSTALL_PATH, "%s", path);
        }
    }

    return count;
}

bool synthlib_update_has_place(const char * bundle) {
    char path[PATH_BYTES];

    return place_for(bundle, 0, path);
}

// ---- notes §6 and §12: Download and Install ----------------------------------------------------------------------

typedef struct {
    char name[SYNTHLIB_INSTALL_MAX][64];
    int  count;
} tNames;

typedef struct {
    char from[PATH_BYTES];
    char to[PATH_BYTES];
} tStep;

typedef struct {
    tStep steps[MAX_STEPS];
    int   count;
    char  apps[SYNTHLIB_INSTALL_MAX][64];    // new in the applications menu, once it is done
    int   appCount;
    bool  admin;
    bool  relaunch;
    char  names[512];
    char  rule[256];                         // notes §12 - a USB rule that is not in place, and its application's folder
    char  ruleFolder[PATH_BYTES];
} tPlan;

typedef struct {
    bool ok;
    bool relaunch;
    char message[2048];
} tResult;

static void result_set(tResult * result, bool ok, bool relaunch, const char * message) {
    result->ok       = ok;
    result->relaunch = relaunch;
    text_set(result->message, sizeof(result->message), "%s", message);
}

// A name, never a path
static void take_names(tNames * names, const char *const * bundles, int count) {
    names->count = 0;

    for (int i = 0; (i < count) && (names->count < SYNTHLIB_INSTALL_MAX); i++) {
        if ((bundles[i][0] != '\0') && (bundles[i][0] != '.') && (strchr(bundles[i], '/') == NULL) && (strlen(bundles[i]) < 64)) {
            text_set(names->name[names->count++], 64, "%s", bundles[i]);
        }
    }
}

static void plan_add(tPlan * plan, const char * from, const char * to) {
    for (int i = 0; i < plan->count; i++) {
        if (strcmp(plan->steps[i].to, to) == 0) {
            return;
        }
    }

    if (plan->count < MAX_STEPS) {
        text_set(plan->steps[plan->count].from, PATH_BYTES, "%s", from);
        text_set(plan->steps[plan->count].to, PATH_BYTES, "%s", to);
        plan->count++;
        plan->admin = plan->admin || !folder_writable(to);
    }
}

static void plan_name(tPlan * plan, const char * name) {
    size_t used = strlen(plan->names);
    int    stem = (int)strlen(name) - (has_extension(name, ".app") ? 4 : 0);

    text_set(plan->names + used, sizeof(plan->names) - used, "%s%.*s", (used > 0) ? ", " : "", stem, name);
}

static const char * machine_folder(void) {
    static struct utsname about;

    if (uname(&about) != 0) {
        return "";
    }
    return (strcmp(about.machine, "arm64") == 0) ? "aarch64" : about.machine;
}

// The archive's program beside `to`, and what goes with it: the folders beside a release's one application, its Read Me and
// its USB rule
static void plan_program(tPlan * plan, const char * top, const char * name, const char * to) {
    char            folder[PATH_BYTES], from[PATH_BYTES], beside[PATH_BYTES], path[PATH_BYTES];
    struct dirent * entry;
    int             programs = 0;

    text_set(folder, sizeof(folder), "%s/%s", top, machine_folder());
    text_set(from, sizeof(from), "%s/%.*s", folder, (int)strlen(name) - 4, name);
    text_set(beside, sizeof(beside), "%.*s", (int)(strrchr(to, '/') - to), to);

    if (!is_file(from)) {
        return;
    }
    plan_add(plan, from, to);

    for (int pass = 0; pass < 2; pass++) {
        DIR * dir = opendir(folder);

        while ((dir != NULL) && ((entry = readdir(dir)) != NULL)) {
            text_set(path, sizeof(path), "%s/%s", folder, entry->d_name);

            if (entry->d_name[0] == '.') {
                continue;
            }

            if (pass == 0) {
                programs += (is_file(path) && (access(path, X_OK) == 0)) ? 1 : 0;
            } else if (is_directory(path) && (programs == 1)) {
                char there[PATH_BYTES];

                text_set(there, sizeof(there), "%s/%s", beside, entry->d_name);
                plan_add(plan, path, there);
            }
        }

        if (dir != NULL) {
            closedir(dir);
        }
    }

    DIR * dir = opendir(top);

    while ((dir != NULL) && ((entry = readdir(dir)) != NULL)) {
        bool rule = has_extension(entry->d_name, ".rules");

        if ((entry->d_name[0] != '.') && (rule || (strcmp(entry->d_name, "Read Me First.txt") == 0))) {
            char there[PATH_BYTES], active[PATH_BYTES], shipped[PATH_BYTES];

            text_set(path, sizeof(path), "%s/%s", top, entry->d_name);
            text_set(there, sizeof(there), "%s/%s", beside, entry->d_name);
            plan_add(plan, path, there);
            text_set(active, sizeof(active), "/etc/udev/rules.d/%s", entry->d_name);
            text_set(shipped, sizeof(shipped), "/usr/lib/udev/rules.d/%s", entry->d_name);

            if (rule && !is_file(active) && !is_file(shipped)) {
                text_set(plan->rule, sizeof(plan->rule), "%s", entry->d_name);
                text_set(plan->ruleFolder, sizeof(plan->ruleFolder), "%s", beside);
            }
        }
    }

    if (dir != NULL) {
        closedir(dir);
    }
}

static void plan_bundle(tPlan * plan, const char * top, const char * name, const char * to) {
    char from[PATH_BYTES];

    if (has_extension(name, ".app")) {
        plan_program(plan, top, name, to);
        return;
    }
    text_set(from, sizeof(from), "%s/%s", top, name);

    if (is_directory(from)) {
        plan_add(plan, from, to);
    }
}

// Each copy that is there; with fresh, a new one when there is none
static void plan_file(tPlan * plan, const char * top, const char * name, bool fresh, bool replaceRunning) {
    char    path[PATH_BYTES];
    char    running[PATH_BYTES];
    int     before = plan->count;
    ssize_t n      = readlink("/proc/self/exe", running, sizeof(running) - 1);

    running[(n > 0) ? n : 0] = '\0';

    for (int i = 0; i < PLACES; i++) {
        if (place_for(name, i, path) && is_installed(name, path)) {
            plan_bundle(plan, top, name, path);
        }
    }

    // The application that is running, wherever its owner keeps it, unless this is a test
    if (replaceRunning && has_extension(name, ".app") && (test_root()[0] == '\0') && (running[0] != '\0')) {
        const char * leaf = strrchr(running, '/') + 1;
        size_t       stem = strlen(name) - 4;

        if ((strlen(leaf) == stem) && (strncmp(leaf, name, stem) == 0)) {
            plan_bundle(plan, top, name, running);

            for (int i = before; i < plan->count; i++) {
                plan->relaunch = plan->relaunch || (strcmp(plan->steps[i].to, running) == 0);
            }
        }
    }

    if (fresh && (plan->count == before) && place_for(name, 0, path)) {
        plan_bundle(plan, top, name, path);
    }

    if (plan->count > before) {
        plan_name(plan, name);

        if (fresh && has_extension(name, ".app") && (plan->appCount < SYNTHLIB_INSTALL_MAX)) {
            text_set(plan->apps[plan->appCount++], 64, "%s", name);
        }
    }
}

// Whatever of the archive is installed here
static void plan_all(tPlan * plan, const char * top, bool replaceRunning) {
    char            folder[PATH_BYTES], path[PATH_BYTES], name[300];
    struct dirent * entry;

    for (int k = 0; k < 2; k++) {
        text_set(folder, sizeof(folder), "%s/%s", top, (k == 0) ? "" : machine_folder());

        DIR * dir = opendir(folder);

        while ((dir != NULL) && ((entry = readdir(dir)) != NULL)) {
            text_set(path, sizeof(path), "%s/%s", folder, entry->d_name);

            if ((k == 0) && has_extension(entry->d_name, ".vst3")) {
                plan_file(plan, top, entry->d_name, false, false);
            } else if ((k == 1) && is_file(path) && (access(path, X_OK) == 0)) {
                text_set(name, sizeof(name), "%s.app", entry->d_name);
                plan_file(plan, top, name, false, replaceRunning);
            }
        }

        if (dir != NULL) {
            closedir(dir);
        }
    }
}

static void quoted(FILE * out, const char * text) {
    fputc('\'', out);

    for (const char * c = text; *c != '\0'; c++) {
        if (*c == '\'') {
            fputs("'\\'", out);
        }
        fputc(*c, out);
    }

    fputc('\'', out);
}

// A copy beside each, then two renames, so a failure leaves the old one. A library a host has open goes on working.
static bool write_install_script(const tPlan * plan, const char * script, const char * errorFile) {
    FILE * out = fopen(script, "wb");

    if (out == NULL) {
        return false;
    }
    fputs("exec 2>", out);
    quoted(out, errorFile);
    fputs("\numask 022\nswap() {\n"
          "    new=\"$2.update-new\"; old=\"$2.update-old\"\n"
          "    mkdir -p \"$(dirname \"$2\")\" && rm -rf \"$new\" \"$old\" && cp -R \"$1\" \"$new\" && chmod -R a+rX \"$new\" || exit 1\n"
          "    if [ -e \"$2\" ]; then mv \"$2\" \"$old\" || exit 1; fi\n"
          "    mv \"$new\" \"$2\" || { [ -e \"$old\" ] && mv \"$old\" \"$2\"; exit 1; }\n"
          "    rm -rf \"$old\"\n"
          "}\n", out);

    for (int i = 0; i < plan->count; i++) {
        fputs("swap ", out);
        quoted(out, plan->steps[i].from);
        fputc(' ', out);
        quoted(out, plan->steps[i].to);
        fputc('\n', out);
    }

    fputs("exit 0\n", out);
    return fclose(out) == 0;
}

// Runs the script, as the administrator when a folder needs it (the desktop then asks for the password)
static int run_script(const char * script, bool admin, bool * cancelled) {
    const char * argv[] = {"pkexec", "/bin/sh", script, NULL};
    int          code   = synthlib_linux_run(admin ? argv : argv + 1, NULL, 0, NULL, 0);

    *cancelled = admin && ((code == 126) || (code == 127) || (code == -1));    // refused, or no pkexec to ask with
    return code;
}

// The last line of what the script had to say
static void read_reason(const char * errorFile, char * reason, size_t size, const char * otherwise) {
    FILE * in = fopen(errorFile, "rb");
    char   line[512];

    text_set(reason, size, "%s", otherwise);

    while ((in != NULL) && (fgets(line, sizeof(line), in) != NULL)) {
        line[strcspn(line, "\r\n")] = '\0';

        if (line[0] != '\0') {
            text_set(reason, size, "%s", line);
        }
    }

    if (in != NULL) {
        fclose(in);
    }
}

static void make_folders(const char * path) {
    const char * argv[] = {"mkdir", "-p", path, NULL};

    (void)synthlib_linux_run(argv, NULL, 0, NULL, 0);
}

static void remove_tree(const char * folder) {
    const char * argv[] = {"rm", "-rf", "--", folder, NULL};

    (void)synthlib_linux_run(argv, NULL, 0, NULL, 0);
}

static bool make_work_folder(char * work) {
    const char * temp = getenv("TMPDIR");

    text_set(work, PATH_BYTES, "%s/synthlib-update-XXXXXX", ((temp != NULL) && (temp[0] == '/')) ? temp : "/tmp");
    return mkdtemp(work) != NULL;
}

// The desktop's applications menu. Path: SynthPatchLibEdit looks for its layouts in the folder it is started in
static void write_menu_entry(const char * name) {
    char   entry[PATH_BYTES], folder[PATH_BYTES], program[PATH_BYTES];
    int    stem = (int)strlen(name) - 4;

    if (!place_for(name, 0, program) || !is_file(program)) {
        return;
    }
    menu_entry(name, entry);
    text_set(folder, sizeof(folder), "%.*s", (int)(strrchr(entry, '/') - entry), entry);
    make_folders(folder);

    FILE * out  = fopen(entry, "wb");

    if (out != NULL) {
        fprintf(out, "[Desktop Entry]\nType=Application\nName=%.*s\nExec=\"%s\"\nPath=%.*s\nIcon=audio-x-generic\nTerminal=false\nCategories=AudioVideo;Audio;\n",
                stem, name, program, (int)(strrchr(program, '/') - program), program);
        fclose(out);
    }
}

// The archive's one folder
static bool find_top(const char * unpacked, char * top) {
    DIR *           dir   = opendir(unpacked);
    struct dirent * entry;
    bool            found = false;

    while ((dir != NULL) && !found && ((entry = readdir(dir)) != NULL)) {
        text_set(top, PATH_BYTES, "%s/%s", unpacked, entry->d_name);
        found = (entry->d_name[0] != '.') && is_directory(top);
    }

    if (dir != NULL) {
        closedir(dir);
    }
    return found;
}

// chosen: the bundles to install, or NULL for whatever is installed already
static void install_unpacked(const char * work, const tNames * chosen, bool replaceRunning, tResult * result) {
    char    unpacked[PATH_BYTES], top[PATH_BYTES], script[PATH_BYTES], errorFile[PATH_BYTES], message[2048], reason[256];
    bool    cancelled = false;
    tPlan * plan      = calloc(1, sizeof(tPlan));

    text_set(unpacked, sizeof(unpacked), "%s/unpacked", work);
    text_set(script, sizeof(script), "%s/install.sh", work);
    text_set(errorFile, sizeof(errorFile), "%s/error.txt", work);

    if ((plan == NULL) || !find_top(unpacked, top)) {
        free(plan);
        result_set(result, false, false, "The downloaded archive is not laid out as a release is.");
        return;
    }

    if (chosen == NULL) {
        plan_all(plan, top, replaceRunning);
    }

    for (int i = 0; (chosen != NULL) && (i < chosen->count); i++) {
        plan_file(plan, top, chosen->name[i], true, false);
    }

    if (plan->count == 0) {
        result_set(result, false, false, (chosen != NULL) ? "This release does not hold what was asked for, for this computer."
                   : "Nothing from this release is installed on this computer, so there was nothing to replace.");
        free(plan);
        return;
    }

    if (!write_install_script(plan, script, errorFile)) {
        result_set(result, false, false, "The update could not be installed (its install script could not be written).");
        free(plan);
        return;
    }
    int code = run_script(script, plan->admin, &cancelled);

    if (cancelled) {
        result_set(result, false, false, "Installing needs an administrator's permission here, and it was not given. Nothing was changed.");
    } else if (code != 0) {
        read_reason(errorFile, reason, sizeof(reason), "the install script failed");
        text_set(message, sizeof(message), "The update could not be installed (%s).", reason);
        result_set(result, false, false, message);
    } else {
        for (int i = 0; i < plan->appCount; i++) {
            write_menu_entry(plan->apps[i]);
        }

        if (plan->relaunch) {
            ssize_t n    = readlink("/proc/self/exe", sRelaunchPath, sizeof(sRelaunchPath) - 1);

            sRelaunchPath[(n > 0) ? n : 0] = '\0';

            char *  gone = strstr(sRelaunchPath, " (deleted)");      // what the kernel calls the file it was

            if (gone != NULL) {
                *gone = '\0';
            }
            gone                           = strstr(sRelaunchPath, ".update-old");

            if (gone != NULL) {
                *gone = '\0';
            }
        }
        text_set(message, sizeof(message), "Installed %s. %s", plan->names,
                 plan->relaunch ? "Relaunch to use the new version." : "Restart any program using it, such as your DAW, to use the new version.");

        if (plan->rule[0] != '\0') {
            size_t used = strlen(message);

            text_set(message + used, sizeof(message) - used, "\nFor its USB connection, once, in a terminal: sudo cp '%s/%s' /etc/udev/rules.d/ - then plug the instrument in again.", plan->ruleFolder, plan->rule);
        }
        result_set(result, true, plan->relaunch, message);
    }
    free(plan);
}

static bool matches_digest(const char * path, const char * sha256) {
    const char * argv[]  = {"sha256sum", "-b", path, NULL};
    char         out[80] = "";

    return (synthlib_linux_run(argv, NULL, 0, out, sizeof(out)) == 0) && (strlen(sha256) == 64) && (strncasecmp(out, sha256, 64) == 0);
}

typedef struct {
    char                 url[256];
    char                 sha256[65];
    char                 userAgent[160];
    char                 keepIn[PATH_BYTES];
    bool                 choosing;
    bool                 replaceRunning;
    tNames               names;
    tSynthLibInstallDone done;
} tInstallJob;

// The checked download in `archive`, or why not
static bool have_download(const tInstallJob * job, char * archive, tResult * result) {
    char   kept[PATH_BYTES] = "";
    char   error[160], text[256];

    if (job->keepIn[0] != '\0') {
        text_set(kept, sizeof(kept), "%s/%s.tar.gz", job->keepIn, job->sha256);

        if (is_file(kept) && matches_digest(kept, job->sha256)) {
            text_set(archive, PATH_BYTES, "%s", kept);
            return true;
        }
    }
    FILE * file             = fopen(archive, "wb");

    if (file == NULL) {
        result_set(result, false, false, "The download could not be saved.");
        return false;
    }
    int    status           = http_get(job->url, job->userAgent, false, NULL, NULL, NULL, file, error, sizeof(error));

    if ((fclose(file) != 0) || (status != 200)) {
        text_set(text, sizeof(text), "The download failed (%s).", (status == 0) ? error : (status == 200) ? "the disk may be full" : "GitHub did not send the file");
        result_set(result, false, false, text);
        return false;
    }

    if (!matches_digest(archive, job->sha256)) {
        result_set(result, false, false, "The download does not match the checksum GitHub published for it, so it was not installed.");
        return false;
    }

    if (kept[0] != '\0') {
        const char * argv[] = {"mv", "-f", "--", archive, kept, NULL};

        make_folders(job->keepIn);

        if (synthlib_linux_run(argv, NULL, 0, NULL, 0) == 0) {
            text_set(archive, PATH_BYTES, "%s", kept);
        }
    }
    return true;
}

static void * install_thread(void * arg) {
    tInstallJob * job    = (tInstallJob *)arg;
    tResult       result = {0};
    char          work[PATH_BYTES], archive[PATH_BYTES], unpacked[PATH_BYTES];

    if (!make_work_folder(work)) {
        job->done(false, false, "The download could not be saved.");
        free(job);
        return NULL;
    }
    text_set(archive, sizeof(archive), "%s/update.tar.gz", work);
    text_set(unpacked, sizeof(unpacked), "%s/unpacked", work);

    if (have_download(job, archive, &result)) {
        const char * argv[] = {"tar", "-xzf", archive, "-C", unpacked, "--no-same-owner", NULL};

        if ((mkdir(unpacked, 0755) != 0) || (chmod(work, 0755) != 0) || (synthlib_linux_run(argv, NULL, 0, NULL, 0) != 0)) {
            result_set(&result, false, false, "The downloaded archive would not unpack.");
        } else {
            install_unpacked(work, job->choosing ? &job->names : NULL, job->replaceRunning, &result);
        }
    }
    remove_tree(work);
    job->done(result.ok, result.relaunch, result.message);
    free(job);
    return NULL;
}

static void fetch_and_install(const tSynthLibInstall * what, bool replaceRunning, tSynthLibInstallDone done) {
    char          prefix[200];

    text_set(prefix, sizeof(prefix), "https://github.com/%s/releases/download/", what->repo);

    // Only this repository's own release files, and only with a digest to check them against
    if ((what->assetUrl == NULL) || (strncmp(what->assetUrl, prefix, strlen(prefix)) != 0) || (what->sha256 == NULL) || (strlen(what->sha256) != 64)) {
        done(false, false, "This release has no download for Linux that can be checked, so it cannot be installed from here.");
        return;
    }
    tInstallJob * job = calloc(1, sizeof(*job));

    if (job == NULL) {
        done(false, false, "Out of memory.");
        return;
    }
    text_set(job->url, sizeof(job->url), "%s", what->assetUrl);
    text_set(job->sha256, sizeof(job->sha256), "%s", what->sha256);
    text_set(job->userAgent, sizeof(job->userAgent), "%s", what->userAgent);
    text_set(job->keepIn, sizeof(job->keepIn), "%s", (what->keepIn != NULL) ? what->keepIn : "");
    job->choosing       = (what->bundles != NULL);
    take_names(&job->names, what->bundles, what->count);
    job->replaceRunning = replaceRunning;
    job->done           = done;

    if (!start_thread(install_thread, job)) {
        free(job);
        done(false, false, "The download could not be started.");
    }
}

void synthlib_update_install(const char * repo, const char * assetUrl, const char * sha256, const char * userAgent, bool replaceRunning,
                             tSynthLibInstallDone done) {
    fetch_and_install(&(tSynthLibInstall){.repo = repo, .assetUrl = assetUrl, .sha256 = sha256, .userAgent = userAgent}, replaceRunning, done);
}

void synthlib_update_install_bundles(const tSynthLibInstall * what, tSynthLibInstallDone done) {
    fetch_and_install(what, false, done);
}

// ---- notes §10 and §12: Remove ---------------------------------------------------------------------------------

typedef struct {
    tNames               names;
    tSynthLibInstallDone done;
} tRemoveJob;

// Into the desktop's Trash, with the note that lets it be put back
static bool plan_trash(FILE * script, const char * path) {
    static const char kPlain[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789/-_.~";
    char              files[PATH_BYTES], infos[PATH_BYTES], to[PATH_BYTES], info[PATH_BYTES], when[32];
    const char *      leaf     = strrchr(path, '/') + 1;
    time_t            now      = time(NULL);
    struct tm         local;

    in_data("Trash/files", files);
    in_data("Trash/info", infos);
    make_folders(files);
    make_folders(infos);

    // Creating the note is what claims the name
    FILE *            note     = NULL;

    for (int n = 1; (note == NULL) && (n < 1000); n++) {
        char number[16] = "";

        if (n > 1) {
            text_set(number, sizeof(number), ".%d", n);
        }
        text_set(to, sizeof(to), "%s/%s%s", files, leaf, number);
        text_set(info, sizeof(info), "%s/%s%s.trashinfo", infos, leaf, number);
        note = (access(to, F_OK) != 0) ? fopen(info, "wbx") : NULL;
    }

    if (note == NULL) {
        return false;
    }
    localtime_r(&now, &local);
    strftime(when, sizeof(when), "%Y-%m-%dT%H:%M:%S", &local);
    fputs("[Trash Info]\nPath=", note);

    for (const char * c = path; *c != '\0'; c++) {
        fprintf(note, (strchr(kPlain, *c) != NULL) ? "%c" : "%%%02X", (unsigned char)*c);
    }

    fprintf(note, "\nDeletionDate=%s\n", when);
    fclose(note);
    fputs("trash ", script);
    quoted(script, path);
    fputc(' ', script);
    quoted(script, to);
    fputc(' ', script);
    quoted(script, info);
    fputc('\n', script);
    return true;
}

static void * remove_thread(void * arg) {
    tRemoveJob * job       = (tRemoveJob *)arg;
    char         work[PATH_BYTES], script[PATH_BYTES], errorFile[PATH_BYTES], path[PATH_BYTES], message[400], reason[256];
    int          found     = 0;
    bool         admin     = false;
    bool         ok        = make_work_folder(work);
    bool         cancelled = false;
    int          code      = 0;

    text_set(script, sizeof(script), "%s/remove.sh", work);
    text_set(errorFile, sizeof(errorFile), "%s/error.txt", work);

    FILE *       out       = ok ? fopen(script, "wb") : NULL;

    ok = (out != NULL);

    if (ok) {
        fputs("exec 2>", out);
        quoted(out, errorFile);
        fprintf(out, "\ntrash() { mv \"$1\" \"$2\" || { rm -f \"$3\"; exit 1; }; [ \"$(id -u)\" = %u ] || chown -R %u:%u \"$2\"; }\n",
                (unsigned)getuid(), (unsigned)getuid(), (unsigned)getgid());
    }

    for (int i = 0; ok && (i < job->names.count); i++) {
        const char * name = job->names.name[i];
        bool         app  = has_extension(name, ".app");

        for (int place = 0; ok && (place < PLACES); place++) {
            if (!place_for(name, place, path) || !is_installed(name, path)) {
                continue;
            }

            if (app) {      // the folder that is its own
                *strrchr(path, '/') = '\0';
            }
            admin  = admin || !folder_writable(path);
            ok     = plan_trash(out, path);
            found += 1;
        }

        if (app) {
            menu_entry(name, path);

            if (is_file(path)) {
                ok = ok && plan_trash(out, path);
            }
        }
    }

    if (out != NULL) {
        fputs("exit 0\n", out);
        ok = (fclose(out) == 0) && ok;
    }

    if (ok && (found > 0)) {
        (void)chmod(work, 0755);
        code = run_script(script, admin, &cancelled);
    }
    read_reason(errorFile, reason, sizeof(reason), ok ? "the script that removes it failed" : "the Trash could not be used");

    if (work[0] != '\0') {
        remove_tree(work);
    }

    if (cancelled) {
        job->done(false, false, "Removing needs an administrator's permission here, and it was not given. Nothing was changed.");
    } else if (!ok || (code != 0)) {
        text_set(message, sizeof(message), "Not everything could be removed (%s).", reason);
        job->done(false, false, message);
    } else {
        job->done(true, false, (found > 0) ? "Moved to the Trash." : "It was not installed.");
    }
    free(job);
    return NULL;
}

void synthlib_update_remove_bundles(const char *const * bundles, int count, tSynthLibInstallDone done) {
    tRemoveJob * job = calloc(1, sizeof(*job));

    if (job == NULL) {
        done(false, false, "Out of memory.");
        return;
    }
    take_names(&job->names, bundles, count);
    job->done = done;

    if (!start_thread(remove_thread, job)) {
        free(job);
        done(false, false, "It could not be started.");
    }
}

// A shell waits for this process to end, then starts the replaced application
void synthlib_update_relaunch(void) {
    char         pid[24];
    const char * argv[] = {"setsid", "-f", "/bin/sh", "-c", "while kill -0 \"$1\"; do sleep 0.2; done; cd \"$(dirname \"$2\")\"; exec \"$2\"", "relaunch", pid, sRelaunchPath, NULL};

    if (sRelaunchPath[0] == '\0') {
        return;
    }
    text_set(pid, sizeof(pid), "%ld", (long)getpid());

    if (synthlib_linux_run(argv, NULL, 0, NULL, 0) == 0) {
        synthlib_request_quit();
    }
}

// ---- notes §7 and §12: the desktop's dialogs ---------------------------------------------------------------------

typedef struct tDialog {
    char             title[256];
    char             message[4096];
    char             label[3][64];
    int              labels;
    int              choice;
    bool             answered;
    void (*done)(int choice);
    struct tDialog * next;
} tDialog;

static tDialog *       sDialogs;       // in the order they were asked for
static pthread_mutex_t sDialogLock = PTHREAD_MUTEX_INITIALIZER;

static bool ask_zenity(tDialog * d) {
    char         out[80];
    const char * argv[20] = {"zenity", (d->labels == 1) ? "--info" : "--question", "--no-markup", "--width=480", "--title", d->title, "--text", d->message, "--ok-label", d->label[0]};
    int          n        = 10;

    if (d->labels > 1) {
        argv[n++] = "--cancel-label";
        argv[n++] = d->label[d->labels - 1];
    }

    if (d->labels > 2) {
        argv[n++] = "--extra-button";
        argv[n++] = d->label[1];
    }
    int          code     = synthlib_linux_run(argv, NULL, 0, out, sizeof(out));

    if ((code != 0) && (code != 1)) {
        return false;
    }
    d->choice = (code == 0) ? 0 : (d->labels == 1) ? -1 : ((d->labels == 3) && (out[0] != '\0')) ? 1 : (d->labels - 1);
    return true;
}

static bool ask_kdialog(tDialog * d) {
    static const char *const kKinds[3] = {"--msgbox", "--yesno", "--yesnocancel"};
    const char *             argv[20]  = {"kdialog", "--title", d->title, kKinds[d->labels - 1], d->message};
    int                      n         = 5;

    if (d->labels > 1) {
        argv[n++] = "--yes-label";
        argv[n++] = d->label[0];
        argv[n++] = "--no-label";
        argv[n++] = d->label[1];
    }

    if (d->labels > 2) {
        argv[n++] = "--cancel-label";
        argv[n++] = d->label[2];
    }
    int                      code      = synthlib_linux_run(argv, NULL, 0, NULL, 0);

    if ((code < 0) || (code > 2)) {
        return false;
    }
    d->choice = (code < d->labels) ? code : -1;
    return true;
}

static bool ask_xmessage(tDialog * d) {
    char         buttons[240] = "";
    const char * argv[]       = {"xmessage", "-center", "-title", d->title, "-buttons", buttons, "-default", d->label[0], d->message, NULL};

    for (int i = 0; i < d->labels; i++) {
        size_t used = strlen(buttons);

        text_set(buttons + used, sizeof(buttons) - used, "%s%s:%d", (i > 0) ? "," : "", d->label[i], 101 + i);
    }

    int          code         = synthlib_linux_run(argv, NULL, 0, NULL, 0);

    d->choice = ((code >= 101) && (code < 101 + d->labels)) ? (code - 101) : -1;
    return code >= 0;
}

static void * dialog_thread(void * arg) {
    tDialog * d = (tDialog *)arg;

    if (!ask_zenity(d) && !ask_kdialog(d) && !ask_xmessage(d)) {
        d->choice = -1;
    }
    pthread_mutex_lock(&sDialogLock);
    d->answered = true;
    pthread_mutex_unlock(&sDialogLock);
    return NULL;
}

void synthlib_update_native_dialog(const char * title, const char * message, const char * label0, const char * label1,
                                   const char * label2, void (*done)(int choice)) {
    const char * labels[3] = {label0, label1, label2};
    tDialog *    d         = calloc(1, sizeof(*d));

    if (d == NULL) {
        return;
    }
    text_set(d->title, sizeof(d->title), "%s", title);
    text_set(d->message, sizeof(d->message), "%s", message);

    for (int i = 0; i < 3; i++) {
        if (labels[i] != NULL) {
            text_set(d->label[d->labels++], sizeof(d->label[0]), "%s", labels[i]);
        }
    }

    if (d->labels == 0) {
        text_set(d->label[d->labels++], sizeof(d->label[0]), "OK");
    }
    d->done = done;
    pthread_mutex_lock(&sDialogLock);

    tDialog **   at        = &sDialogs;

    while (*at != NULL) {
        at = &(*at)->next;
    }
    *at     = d;
    pthread_mutex_unlock(&sDialogLock);

    if (!start_thread(dialog_thread, d)) {
        pthread_mutex_lock(&sDialogLock);
        d->choice   = -1;
        d->answered = true;
        pthread_mutex_unlock(&sDialogLock);
    }
}

void synthlib_linux_dialogs_tick(void) {
    tDialog * answered = NULL;

    pthread_mutex_lock(&sDialogLock);

    for (tDialog ** at = &sDialogs; (*at != NULL) && (answered == NULL); at = (*at != NULL) ? &(*at)->next : at) {
        if ((*at)->answered) {
            answered = *at;
            *at      = answered->next;
            break;
        }
    }

    pthread_mutex_unlock(&sDialogLock);

    if (answered != NULL) {
        if (answered->done != NULL) {
            answered->done(answered->choice);
        }
        free(answered);
    }
}

#endif // __linux__
