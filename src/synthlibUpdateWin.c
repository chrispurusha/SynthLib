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
// Notes: Docs/code-notes/synthlibUpdate.md - "// notes §k" refers there.

#if defined (_WIN32)

#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "synthlibJson.h"
#include "synthlibUpdate.h"
#include "synthlibUpdateWin.h"
#include "synthlibGlobals.h"

#define MAX_RELEASES           (30)
#define TIMEOUT_MS             (10000)
#define DOWNLOAD_TIMEOUT_MS    (60000)
#define WIDE_PATH              (1024)
#define MAX_STEPS              (384)
#define CHUNK_BYTES            (1 << 16)
#define GITHUB_HEADERS         L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n"

// ---- notes §9: WinHTTP, loaded when first needed, so no product's link line has to name it ---------------------

typedef HINTERNET (WINAPI * tOpen)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
typedef HINTERNET (WINAPI * tConnect)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
typedef HINTERNET (WINAPI * tOpenRequest)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD);
typedef BOOL (WINAPI * tSendRequest)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
typedef BOOL (WINAPI * tReceiveResponse)(HINTERNET, LPVOID);
typedef BOOL (WINAPI * tQueryHeaders)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
typedef BOOL (WINAPI * tReadData)(HINTERNET, LPVOID, DWORD, LPDWORD);
typedef BOOL (WINAPI * tSetTimeouts)(HINTERNET, int, int, int, int);
typedef BOOL (WINAPI * tCloseHandle)(HINTERNET);

static struct {
    bool             loaded;
    tOpen            open;
    tConnect         connect;
    tOpenRequest     openRequest;
    tSendRequest     sendRequest;
    tReceiveResponse receiveResponse;
    tQueryHeaders    queryHeaders;
    tReadData        readData;
    tSetTimeouts     setTimeouts;
    tCloseHandle     closeHandle;
} sHttp;

static bool http_load(void) {
    static INIT_ONCE once    = INIT_ONCE_STATIC_INIT;
    BOOL             pending = FALSE;

    if (InitOnceBeginInitialize(&once, 0, &pending, NULL) && pending) {
        HMODULE dll = LoadLibraryExW(L"winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);

        if (dll != NULL) {
            sHttp.open            = (tOpen)(void *)GetProcAddress(dll, "WinHttpOpen");
            sHttp.connect         = (tConnect)(void *)GetProcAddress(dll, "WinHttpConnect");
            sHttp.openRequest     = (tOpenRequest)(void *)GetProcAddress(dll, "WinHttpOpenRequest");
            sHttp.sendRequest     = (tSendRequest)(void *)GetProcAddress(dll, "WinHttpSendRequest");
            sHttp.receiveResponse = (tReceiveResponse)(void *)GetProcAddress(dll, "WinHttpReceiveResponse");
            sHttp.queryHeaders    = (tQueryHeaders)(void *)GetProcAddress(dll, "WinHttpQueryHeaders");
            sHttp.readData        = (tReadData)(void *)GetProcAddress(dll, "WinHttpReadData");
            sHttp.setTimeouts     = (tSetTimeouts)(void *)GetProcAddress(dll, "WinHttpSetTimeouts");
            sHttp.closeHandle     = (tCloseHandle)(void *)GetProcAddress(dll, "WinHttpCloseHandle");
            sHttp.loaded          = sHttp.open && sHttp.connect && sHttp.openRequest && sHttp.sendRequest && sHttp.receiveResponse
                                    && sHttp.queryHeaders && sHttp.readData && sHttp.setTimeouts && sHttp.closeHandle;
        }
        InitOnceComplete(&once, 0, NULL);
    }
    return sHttp.loaded;
}

static void to_wide(const char * text, wchar_t * out, int count) {
    if (MultiByteToWideChar(CP_UTF8, 0, (text != NULL) ? text : "", -1, out, count) == 0) {
        out[0] = L'\0';
    }
}

static void to_utf8(const wchar_t * text, char * out, int size) {
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, out, size, NULL, NULL) == 0) {
        out[0] = '\0';
    }
}

static volatile LONG sGotKb   = 0;    // notes §10 - the running download's, for synthlib_update_progress()
static volatile LONG sTotalKb = 0;

double synthlib_update_progress(void) {
    LONG total = sTotalKb;

    return (total > 0) ? ((double)sGotKb / (double)total) : -1.0;
}

// GET an https URL: the body into a growing buffer (sink NULL) or a file. headers: more of them, or NULL. Returns the
// HTTP status, 0 on failure. error: what went wrong, or on a 403 or 429 when GitHub will answer again.
static int http_get(const char * url, const char * userAgent, const wchar_t * headers, int timeoutMs, char ** body, size_t * length, HANDLE sink,
                    char * error, size_t errorSize) {
    wchar_t      host[256];
    wchar_t      path[1024];
    wchar_t      agent[256];
    char         hostText[256];
    const char * slash;
    HINTERNET    session  = NULL;
    HINTERNET    connect  = NULL;
    HINTERNET    request  = NULL;
    DWORD        status   = 0;
    DWORD        size     = sizeof(status);
    size_t       used     = 0;
    size_t       capacity = 0;
    char *       buffer   = NULL;
    bool         ok       = false;
    char *       chunk;

    snprintf(error, errorSize, "the connection failed");

    if (!http_load()) {
        snprintf(error, errorSize, "WinHTTP is not available");
        return 0;
    }

    if (strncmp(url, "https://", 8) != 0) {
        return 0;
    }
    slash   = strchr(url + 8, '/');

    if ((slash == NULL) || ((size_t)(slash - (url + 8)) >= sizeof(hostText))) {
        return 0;
    }
    snprintf(hostText, sizeof(hostText), "%.*s", (int)(slash - (url + 8)), url + 8);
    to_wide(hostText, host, 256);
    to_wide(slash, path, 1024);
    to_wide(userAgent, agent, 256);

    session = sHttp.open(agent, 4 /* WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 8.1 and later */, NULL, NULL, 0);

    if (session == NULL) {
        session = sHttp.open(agent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    }

    if (session == NULL) {
        return 0;
    }
    sHttp.setTimeouts(session, TIMEOUT_MS, TIMEOUT_MS, timeoutMs, timeoutMs);
    connect = sHttp.connect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    request = (connect != NULL) ? sHttp.openRequest(connect, L"GET", path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH) : NULL;

    if (request != NULL) {
        ok = sHttp.sendRequest(request, headers, (headers != NULL) ? (DWORD)-1L : 0, NULL, 0, 0, 0) && sHttp.receiveResponse(request, NULL)
             && sHttp.queryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &size, NULL);
    }

    if (ok && ((status == 403) || (status == 429))) {
        wchar_t resets[32] = L"";

        size = sizeof(resets);

        if (!sHttp.queryHeaders(request, WINHTTP_QUERY_CUSTOM, L"x-ratelimit-reset", resets, &size, NULL)) {
            resets[0] = L'\0';
        }
        synthlib_update_limit_text(wcstol(resets, NULL, 10), error, errorSize);
    }
    chunk   = ok ? malloc(CHUNK_BYTES) : NULL;
    ok      = ok && (chunk != NULL);

    if (ok && (sink != NULL)) {
        DWORD total = 0;

        size = sizeof(total);

        if (sHttp.queryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, NULL, &total, &size, NULL)) {
            sGotKb   = 0;
            sTotalKb = (LONG)(total / 1024);
        }
    }

    while (ok && ((status == 200) || (status == 206))) {
        DWORD got = 0;

        if (!sHttp.readData(request, chunk, CHUNK_BYTES, &got)) {
            ok = false;
            break;
        }

        if (got == 0) {
            break;
        }

        if (sink != NULL) {
            DWORD wrote = 0;

            if (!WriteFile(sink, chunk, got, &wrote, NULL) || (wrote != got)) {
                snprintf(error, errorSize, "the download could not be saved");
                ok = false;
            }
            used  += got;
            sGotKb = (LONG)(used / 1024);
            continue;
        }

        if (used + got + 1 > capacity) {
            char * grown;

            capacity = (used + got + 1) * 2;
            grown    = realloc(buffer, capacity);

            if (grown == NULL) {
                ok = false;
                break;
            }
            buffer   = grown;
        }
        memcpy(buffer + used, chunk, got);
        used += got;
    }
    free(chunk);

    if (sink != NULL) {
        sTotalKb = 0;
    }

    if (request != NULL) {
        sHttp.closeHandle(request);
    }

    if (connect != NULL) {
        sHttp.closeHandle(connect);
    }
    sHttp.closeHandle(session);

    if (!ok) {
        free(buffer);
        return 0;
    }

    if (body != NULL) {
        if (buffer == NULL) {
            buffer = calloc(1, 1);
        } else {
            buffer[used] = '\0';
        }
        *body   = buffer;
        *length = used;
    } else {
        free(buffer);
    }
    return (int)status;
}

char * synthlib_win_fetch(const char * url, const char * userAgent, long from, long to, size_t * length) {
    char    error[128];
    char *  body = NULL;
    wchar_t range[64];
    int     status;

    _snwprintf(range, 64, L"Range: bytes=%ld-%ld\r\n", from, to);
    *length = 0;
    status  = http_get(url, userAgent, (to > 0) ? range : NULL, TIMEOUT_MS, &body, length, NULL, error, sizeof(error));

    if (status != ((to > 0) ? 206 : 200)) {
        free(body);
        return NULL;
    }
    return body;
}

// ---- notes §9: GitHub's list of releases ------------------------------------------------------------------------

static long parse_utc(const char * text) {   // "2026-12-03T09:39:37Z"
    struct tm when = {0};

    if (sscanf(text, "%d-%d-%dT%d:%d:%dZ", &when.tm_year, &when.tm_mon, &when.tm_mday, &when.tm_hour, &when.tm_min, &when.tm_sec) != 6) {
        return 0;
    }
    when.tm_year -= 1900;
    when.tm_mon  -= 1;
    return (long)_mkgmtime(&when);
}

static bool ends_with(const char * text, const char * tail) {
    size_t a = strlen(text);
    size_t b = strlen(tail);

    return (a >= b) && (_stricmp(text + a - b, tail) == 0);
}

// notes §9 - an asset, kept when it is the release's -windows.zip, or for want of one §11's plain .zip:
// its link, GitHub's digest and its size
static bool parse_asset(tJson * j, tSynthLibRelease * r) {
    char name[256]  = "";
    char link[256]  = "";
    char digest[80] = "";
    long bytes      = 0;

    if (!json_take(j, '{')) {
        return json_skip(j);
    }

    if (!json_take(j, '}')) {
        do {
            char key[48];
            bool ok;

            if (!json_string(j, key, sizeof(key)) || !json_take(j, ':')) {
                return false;
            }

            if (strcmp(key, "name") == 0) {
                ok = json_string_or_null(j, name, sizeof(name));
            } else if (strcmp(key, "browser_download_url") == 0) {
                ok = json_string_or_null(j, link, sizeof(link));
            } else if (strcmp(key, "digest") == 0) {
                ok = json_string_or_null(j, digest, sizeof(digest));
            } else if (strcmp(key, "size") == 0) {
                ok = json_long(j, &bytes);
            } else {
                ok = json_skip(j);
            }

            if (!ok) {
                return false;
            }
        } while (json_take(j, ','));

        if (!json_take(j, '}')) {
            return false;
        }
    }
    bool windows = ends_with(name, "-windows.zip") && (link[0] != '\0') && !ends_with(r->assetUrl, "-windows.zip");

    if (windows || ((r->assetUrl[0] == '\0') && synthlib_update_is_plain_zip(r->tag, link))) {
        snprintf(r->assetUrl, sizeof(r->assetUrl), "%s", link);
        r->assetSha256[0] = '\0';

        if ((strncmp(digest, "sha256:", 7) == 0) && (strlen(digest) == 71)) {
            snprintf(r->assetSha256, sizeof(r->assetSha256), "%s", digest + 7);
        }
        r->assetBytes     = bytes;
    }
    return true;
}

static bool parse_release(tJson * j, tSynthLibRelease * r) {
    char published[40] = "";

    memset(r, 0, sizeof(*r));

    if (!json_take(j, '{')) {
        return false;
    }

    if (json_take(j, '}')) {
        return true;
    }

    do {
        char key[48];
        bool ok;

        if (!json_string(j, key, sizeof(key)) || !json_take(j, ':')) {
            return false;
        }

        if (strcmp(key, "tag_name") == 0) {
            ok = json_string_or_null(j, r->tag, sizeof(r->tag));
        } else if (strcmp(key, "html_url") == 0) {
            ok = json_string_or_null(j, r->url, sizeof(r->url));
        } else if (strcmp(key, "prerelease") == 0) {
            ok = json_bool(j, &r->prerelease);
        } else if (strcmp(key, "draft") == 0) {
            ok = json_bool(j, &r->draft);
        } else if (strcmp(key, "published_at") == 0) {
            ok = json_string_or_null(j, published, sizeof(published));
        } else if ((strcmp(key, "assets") == 0) && json_take(j, '[')) {
            ok = true;

            if (!json_take(j, ']')) {
                do {
                    ok = parse_asset(j, r);
                } while (ok && json_take(j, ','));

                ok = ok && json_take(j, ']');
            }
        } else {
            ok = json_skip(j);
        }

        if (!ok) {
            return false;
        }
    } while (json_take(j, ','));

    r->published = (published[0] != '\0') ? parse_utc(published) : 0;
    return json_take(j, '}');
}

// ---- notes §3: the check ---------------------------------------------------------------------------------------

typedef struct {
    char                  url[256];
    char                  userAgent[160];
    tSynthLibReleasesDone done;
} tFetchJob;

static void remove_stale_update(void);

static DWORD WINAPI fetch_thread(LPVOID arg) {
    tFetchJob *             job    = arg;
    static tSynthLibRelease releases[MAX_RELEASES];
    char *                  body   = NULL;
    size_t                  length = 0;
    char                    error[128];
    char                    text[160];
    int                     count  = 0;
    int                     status;

    remove_stale_update();
    status = http_get(job->url, job->userAgent, GITHUB_HEADERS, TIMEOUT_MS, &body, &length, NULL, error, sizeof(error));

    if (status == 0) {
        snprintf(text, sizeof(text), "%s.", error);
        job->done(NULL, 0, text);
    } else if (status != 200) {
        snprintf(text, sizeof(text), "GitHub answered %d.", status);
        job->done(NULL, 0, ((status == 403) || (status == 429)) ? error : text);
    } else {
        tJson j  = {body, body + length};
        bool  ok = json_take(&j, '[');

        if (ok && !json_take(&j, ']')) {
            do {
                tSynthLibRelease r;

                ok = parse_release(&j, &r);

                if (ok && (count < MAX_RELEASES) && (r.tag[0] != '\0') && (r.url[0] != '\0')) {
                    releases[count++] = r;
                }
            } while (ok && json_take(&j, ','));
        }

        if (ok) {
            job->done(releases, count, NULL);
        } else {
            job->done(NULL, 0, "GitHub's answer was not a list of releases.");
        }
    }
    free(body);
    free(job);
    return 0;
}

static bool start_thread(LPTHREAD_START_ROUTINE routine, void * arg) {
    HANDLE thread = CreateThread(NULL, 0, routine, arg, 0, NULL);

    if (thread == NULL) {
        return false;
    }
    CloseHandle(thread);
    return true;
}

void synthlib_update_fetch(const char * repo, const char * userAgent, tSynthLibReleasesDone done) {
    tFetchJob * job = calloc(1, sizeof(*job));

    if (job == NULL) {
        done(NULL, 0, "out of memory.");
        return;
    }
    snprintf(job->url, sizeof(job->url), "https://api.github.com/repos/%s/releases?per_page=%d", repo, MAX_RELEASES);
    snprintf(job->userAgent, sizeof(job->userAgent), "%s", userAgent);
    job->done = done;

    if (!start_thread(fetch_thread, job)) {
        free(job);
        done(NULL, 0, "the check could not be started.");
    }
}

// Only https: a page on GitHub, never a scheme a reply could slip in
void synthlib_open_url(const char * url) {
    wchar_t wide[512];

    if ((url == NULL) || (strncmp(url, "https://", 8) != 0)) {
        return;
    }
    to_wide(url, wide, 512);
    ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL);
}

// ---- notes §9: Download and Install ----------------------------------------------------------------------------

static wchar_t sRelaunchPath[WIDE_PATH];
static wchar_t sTestRoot[WIDE_PATH];

void synthlib_update_set_test_root(const char * root) {
    to_wide((root != NULL) ? root : "", sTestRoot, WIDE_PATH);
}

bool synthlib_update_can_install(void) {
    return true;
}

// The file this code runs from: the application's .exe, or the plug-in's .vst3 inside a host
static void this_module(wchar_t * out, DWORD count) {
    HMODULE self = NULL;

    out[0] = L'\0';

    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(void *)this_module, &self)) {
        GetModuleFileNameW(self, out, count);
    }
}

// notes §9 - an .exe or .vst3 replaced while running cannot be deleted then; its old copy goes on the next check
static void remove_stale_update(void) {
    wchar_t old[WIDE_PATH + 16];

    this_module(old, WIDE_PATH);

    if (old[0] != L'\0') {
        wcscat(old, L".update-old");
        DeleteFileW(old);
    }
}

static bool file_sha256(const wchar_t * path, char hex[65]) {
    HANDLE      file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    HCRYPTPROV  prov = 0;
    HCRYPTHASH  hash = 0;
    BYTE        digest[32];
    DWORD       size = sizeof(digest);
    bool        ok   = false;
    static BYTE buffer[1 << 16];

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    if (CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) && CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
        DWORD got = 0;

        ok = true;

        while (ok && ReadFile(file, buffer, sizeof(buffer), &got, NULL) && (got > 0)) {
            ok = CryptHashData(hash, buffer, got, 0);
        }
        ok = ok && CryptGetHashParam(hash, HP_HASHVAL, digest, &size, 0) && (size == 32);
    }

    if (hash != 0) {
        CryptDestroyHash(hash);
    }

    if (prov != 0) {
        CryptReleaseContext(prov, 0);
    }
    CloseHandle(file);

    for (int i = 0; ok && (i < 32); i++) {
        snprintf(hex + (2 * i), 3, "%02x", digest[i]);
    }

    return ok;
}

// Runs a program with no window and waits for it; returns its exit code, -1 when it could not start
static int run_hidden(const wchar_t * program, wchar_t * commandLine) {
    STARTUPINFOW        start = {.cb = sizeof(start)};
    PROCESS_INFORMATION info  = {0};
    DWORD               code  = (DWORD)-1;

    start.dwFlags     = STARTF_USESHOWWINDOW;
    start.wShowWindow = SW_HIDE;

    if (!CreateProcessW(program, commandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &start, &info)) {
        return -1;
    }
    WaitForSingleObject(info.hProcess, INFINITE);
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
    return (int)code;
}

static void system_tool(const wchar_t * relative, wchar_t * out, size_t count) {
    wchar_t system[MAX_PATH];

    GetSystemDirectoryW(system, MAX_PATH);
    _snwprintf(out, count, L"%ls\\%ls", system, relative);
    out[count - 1] = L'\0';
}

static bool is_directory(const wchar_t * path) {
    DWORD attributes = GetFileAttributesW(path);

    return (attributes != INVALID_FILE_ATTRIBUTES) && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static bool is_file(const wchar_t * path) {
    DWORD attributes = GetFileAttributesW(path);

    return (attributes != INVALID_FILE_ATTRIBUTES) && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// The zip's folder for an .exe or DLL's machine: x64 or arm64, NULL for anything else
static const wchar_t * pe_folder(const wchar_t * path) {
    HANDLE file    = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    BYTE   dos[64];
    BYTE   pe[6];
    DWORD  got     = 0;
    WORD   machine = 0;

    if (file == INVALID_HANDLE_VALUE) {
        return NULL;
    }

    if (ReadFile(file, dos, sizeof(dos), &got, NULL) && (got == sizeof(dos)) && (dos[0] == 'M') && (dos[1] == 'Z')) {
        LONG offset = (LONG)(dos[0x3C] | (dos[0x3D] << 8) | (dos[0x3E] << 16) | ((DWORD)dos[0x3F] << 24));

        if (  (SetFilePointer(file, offset, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER) && ReadFile(file, pe, sizeof(pe), &got, NULL)
           && (got == sizeof(pe)) && (memcmp(pe, "PE\0\0", 4) == 0)) {
            machine = (WORD)(pe[4] | (pe[5] << 8));
        }
    }
    CloseHandle(file);

    if (machine == IMAGE_FILE_MACHINE_AMD64) {
        return L"x64";
    }
    return (machine == 0xAA64 /* IMAGE_FILE_MACHINE_ARM64 */) ? L"arm64" : NULL;
}

static void test_root(wchar_t * out) {
    const char * env = getenv("SYNTHLIB_UPDATE_ROOT");

    if (sTestRoot[0] != L'\0') {
        wcsncpy(out, sTestRoot, WIDE_PATH);
        out[WIDE_PATH - 1] = L'\0';
    } else {
        to_wide((env != NULL) ? env : "", out, WIDE_PATH);
    }
}

// notes §9 - a folder as the install sees it: under the test root when there is one, with its drive taken off
static void install_folder(const wchar_t * folder, wchar_t * out, size_t count) {
    wchar_t root[WIDE_PATH];

    test_root(root);

    if (root[0] == L'\0') {
        _snwprintf(out, count, L"%ls", folder);
    } else {
        _snwprintf(out, count, L"%ls%ls", root, ((folder[0] != L'\0') && (folder[1] == L':')) ? folder + 2 : folder);
    }
    out[count - 1] = L'\0';
}

typedef struct {
    wchar_t from[WIDE_PATH];
    wchar_t to[WIDE_PATH];
} tStep;

typedef struct {
    tStep   steps[MAX_STEPS];
    int     count;
    tStep   links[SYNTHLIB_INSTALL_MAX];    // notes §10 - an application, and its place in the Start menu
    int     linkCount;
    bool    admin;
    bool    relaunch;
    wchar_t names[512];
} tPlan;

// Can this account write into the file's folder? A file made there and dropped again says so.
static bool folder_writable(const wchar_t * file) {
    wchar_t   probe[WIDE_PATH + 64];
    wchar_t * slash;
    HANDLE    handle;

    _snwprintf(probe, WIDE_PATH, L"%ls", file);
    probe[WIDE_PATH - 1] = L'\0';
    slash                = wcsrchr(probe, L'\\');

    if (slash == NULL) {
        return false;
    }

    // A folder not made yet is made in the nearest one that is there
    for (*slash = L'\0'; !is_directory(probe); *slash = L'\0') {
        slash = wcsrchr(probe, L'\\');

        if (slash == NULL) {
            return false;
        }
    }

    _snwprintf(slash, 64, L"\\.synthlib-update-%lu", (unsigned long)GetCurrentProcessId());
    handle               = CreateFileW(probe, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);

    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    CloseHandle(handle);
    return true;
}

static void plan_add(tPlan * plan, const wchar_t * from, const wchar_t * to, const wchar_t * name, const wchar_t * running) {
    if ((plan->count >= MAX_STEPS) || !is_file(from)) {
        return;
    }

    for (int i = 0; i < plan->count; i++) {
        if (_wcsicmp(plan->steps[i].to, to) == 0) {
            return;
        }
    }

    wcsncpy(plan->steps[plan->count].from, from, WIDE_PATH - 1);
    wcsncpy(plan->steps[plan->count].to, to, WIDE_PATH - 1);
    plan->count++;
    plan->admin    = plan->admin || !folder_writable(to);
    plan->relaunch = plan->relaunch || (_wcsicmp(to, running) == 0);

    if (wcsstr(plan->names, name) == NULL) {
        if (plan->names[0] != L'\0') {
            wcsncat(plan->names, L", ", 511 - wcslen(plan->names));
        }
        wcsncat(plan->names, name, 511 - wcslen(plan->names));
    }
}

// An installed single file: replaced by the zip's file built for the same machine
static void plan_same_machine(tPlan * plan, const wchar_t * unpacked, const wchar_t * path, const wchar_t * name, const wchar_t * running) {
    const wchar_t * machine = is_file(path) ? pe_folder(path) : NULL;
    wchar_t         from[WIDE_PATH];

    if (machine != NULL) {
        _snwprintf(from, WIDE_PATH, L"%ls\\%ls\\%ls", unpacked, machine, name);
        plan_add(plan, from, path, name, running);
    }
}

// A folder Windows names in the environment, as the install sees it
static bool known_folder(const wchar_t * variable, const wchar_t * below, wchar_t * out) {
    const wchar_t * where = _wgetenv(variable);
    wchar_t         path[WIDE_PATH];

    if (where == NULL) {
        return false;
    }
    _snwprintf(path, WIDE_PATH, L"%ls\\%ls", where, below);
    path[WIDE_PATH - 1] = L'\0';
    install_folder(path, out, WIDE_PATH);
    return true;
}

static bool has_extension(const wchar_t * name, const wchar_t * extension) {
    const wchar_t * ext = wcsrchr(name, L'.');

    return (ext != NULL) && (_wcsicmp(ext, extension) == 0);
}

// The Value of an element of Live's Library.cfg, from its User Library's part
static bool config_value(const char * part, const char * element, wchar_t * out) {
    static const char *const kEntities[5][2] = {{"&amp;", "&"}, {"&apos;", "'"}, {"&quot;", "\""}, {"&lt;", "<"}, {"&gt;", ">"}};
    char                     open[64];
    char                     value[WIDE_PATH];
    size_t                   n               = 0;
    const char *             end             = strstr(part, "</UserLibrary>");
    const char *             at;

    snprintf(open, sizeof(open), "<%s Value=\"", element);
    at = strstr(part, open);

    if ((at == NULL) || ((end != NULL) && (at > end))) {
        return false;
    }

    for (at += strlen(open); (*at != '\0') && (*at != '"') && (n + 1 < sizeof(value));) {
        size_t length = 1;

        value[n] = (*at == '/') ? '\\' : *at;

        for (int e = 0; e < 5; e++) {
            if (strncmp(at, kEntities[e][0], strlen(kEntities[e][0])) == 0) {
                value[n] = kEntities[e][1][0];
                length   = strlen(kEntities[e][0]);
            }
        }

        n       += 1;
        at      += length;
    }

    value[n] = '\0';
    to_wide(value, out, WIDE_PATH);
    return out[0] != L'\0';
}

static bool configured_library(const wchar_t * config, wchar_t * out) {
    static char  text[64 * 1024];    // the User Library is at its start
    FILE *       in = _wfopen(config, L"rb");
    const char * part;
    wchar_t      path[WIDE_PATH];
    wchar_t      name[WIDE_PATH];
    wchar_t      whole[WIDE_PATH];

    if (in == NULL) {
        return false;
    }
    text[fread(text, 1, sizeof(text) - 1, in)] = '\0';
    fclose(in);
    part                                       = strstr(text, "<UserLibrary>");

    if ((part == NULL) || !config_value(part, "ProjectPath", path) || !config_value(part, "ProjectName", name)) {
        return false;
    }
    _snwprintf(whole, WIDE_PATH, L"%ls\\%ls", path, name);
    whole[WIDE_PATH - 1]                       = L'\0';
    install_folder(whole, out, WIDE_PATH);
    return is_directory(out);
}

// notes §11 - the User Library the newest Live was told to use, or the usual one; false when there is none
static bool live_library(wchar_t * out) {
    wchar_t          prefs[WIDE_PATH];
    wchar_t          path[WIDE_PATH];
    wchar_t          newest[WIDE_PATH] = L"";
    FILETIME         when              = {0};
    WIN32_FIND_DATAW found;
    HANDLE           search            = INVALID_HANDLE_VALUE;

    if (known_folder(L"APPDATA", L"Ableton", prefs)) {
        _snwprintf(path, WIDE_PATH, L"%ls\\Live *", prefs);
        search = FindFirstFileW(path, &found);
    }

    if (search != INVALID_HANDLE_VALUE) {
        do {
            WIN32_FILE_ATTRIBUTE_DATA about;

            _snwprintf(path, WIDE_PATH, L"%ls\\%ls\\Preferences\\Library.cfg", prefs, found.cFileName);

            if (GetFileAttributesExW(path, GetFileExInfoStandard, &about) && (CompareFileTime(&about.ftLastWriteTime, &when) > 0)) {
                when = about.ftLastWriteTime;
                wcscpy(newest, path);
            }
        } while (FindNextFileW(search, &found));

        FindClose(search);
    }

    if ((newest[0] != L'\0') && configured_library(newest, out)) {
        return true;
    }

    if (SHGetFolderPathW(NULL, CSIDL_PERSONAL, NULL, SHGFP_TYPE_CURRENT, path) != S_OK) {
        return false;
    }
    _snwprintf(newest, WIDE_PATH, L"%ls\\Ableton\\User Library", path);
    install_folder(newest, out, WIDE_PATH);
    return is_directory(out);
}

static bool is_live_script(const wchar_t * name) {
    return has_extension(name, L"" SYNTHLIB_LIVE_SCRIPT);
}

// What it is called on the disk: a Live script is a folder with no extension
static int disk_length(const wchar_t * name) {
    return (int)(wcslen(name) - (is_live_script(name) ? strlen(SYNTHLIB_LIVE_SCRIPT) : 0));
}

// The two places a file of this name may be: 0 everyone's, 1 the account's own. An application has its own folder there
static bool place_for(const wchar_t * name, int place, wchar_t * out) {
    wchar_t below[WIDE_PATH];
    wchar_t dir[WIDE_PATH];

    if (is_live_script(name)) {
        if ((place != 0) || !live_library(dir)) {
            return false;
        }
        _snwprintf(out, WIDE_PATH, L"%ls\\Remote Scripts\\%.*ls", dir, disk_length(name), name);
        out[WIDE_PATH - 1] = L'\0';
        return true;
    }

    if (has_extension(name, L".exe")) {
        _snwprintf(below, WIDE_PATH, (place == 0) ? L"%.*ls" : L"Programs\\%.*ls", (int)wcslen(name) - 4, name);
    } else if (has_extension(name, L".vst3")) {
        _snwprintf(below, WIDE_PATH, (place == 0) ? L"VST3" : L"Programs\\Common\\VST3");
    } else {
        return false;
    }

    if (!known_folder((place == 1) ? L"LOCALAPPDATA" : has_extension(name, L".exe") ? L"ProgramFiles" : L"CommonProgramFiles", below, dir)) {
        return false;
    }
    _snwprintf(out, WIDE_PATH, L"%ls\\%ls", dir, name);
    out[WIDE_PATH - 1] = L'\0';
    return true;
}

static const wchar_t *const kBundle[2][2] = {{L"x86_64-win", L"x64"}, {L"arm64-win", L"arm64"}};

// A .vst3 that is a folder: each of its DLLs
static void plan_bundle(tPlan * plan, const wchar_t * unpacked, const wchar_t * path, const wchar_t * name, bool all, const wchar_t * running) {
    for (int k = 0; k < 2; k++) {
        wchar_t inner[WIDE_PATH];
        wchar_t from[WIDE_PATH];

        _snwprintf(inner, WIDE_PATH, L"%ls\\Contents\\%ls\\%ls", path, kBundle[k][0], name);

        if (all || is_file(inner)) {
            _snwprintf(from, WIDE_PATH, L"%ls\\%ls\\%ls", unpacked, kBundle[k][1], name);
            plan_add(plan, from, inner, name, running);
        }
    }
}

// notes §9 - where a file of this name is installed here, and which of the zip's files replaces each copy
static void plan_file(tPlan * plan, const wchar_t * unpacked, const wchar_t * name, bool replaceRunning) {
    wchar_t running[WIDE_PATH];
    wchar_t temp[MAX_PATH];
    wchar_t root[WIDE_PATH];
    wchar_t path[WIDE_PATH];

    this_module(running, WIDE_PATH);
    GetTempPathW(MAX_PATH, temp);
    test_root(root);

    if (has_extension(name, L".exe")) {
        const wchar_t * leaf = wcsrchr(running, L'\\');

        // The running application, unless it is a test or runs from inside the zip (Explorer unpacks that into %TEMP%)
        if (  replaceRunning && (root[0] == L'\0') && (leaf != NULL) && (_wcsicmp(leaf + 1, name) == 0)
           && (_wcsnicmp(running, temp, wcslen(temp)) != 0)) {
            plan_same_machine(plan, unpacked, running, name, running);
        }
    }

    for (int i = 0; i < 2; i++) {
        if (!place_for(name, i, path)) {
            continue;
        }

        if (is_directory(path)) {
            plan_bundle(plan, unpacked, path, name, false, running);
        } else {
            plan_same_machine(plan, unpacked, path, name, running);
        }
    }
}

// ---- notes §10: chosen files -----------------------------------------------------------------------------------

// The PC's own machine, whatever this process is built for: 0 x64, 1 arm64
static int native_machine(void) {
    typedef BOOL (WINAPI * tIsWow64Process2)(HANDLE, USHORT *, USHORT *);
    tIsWow64Process2 ask     = (tIsWow64Process2)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2");
    USHORT           process = 0;
    USHORT           native  = 0;

    return ((ask != NULL) && ask(GetCurrentProcess(), &process, &native) && (native == 0xAA64 /* IMAGE_FILE_MACHINE_ARM64 */)) ? 1 : 0;
}

// Everything in a folder of the zip, to the same place beside an application
static void plan_tree(tPlan * plan, const wchar_t * from, const wchar_t * to, const wchar_t * name) {
    wchar_t          pattern[WIDE_PATH];
    WIN32_FIND_DATAW found;
    HANDLE           search;

    _snwprintf(pattern, WIDE_PATH, L"%ls\\*", from);
    search = FindFirstFileW(pattern, &found);

    if (search == INVALID_HANDLE_VALUE) {
        return;
    }

    do {
        wchar_t a[WIDE_PATH];
        wchar_t b[WIDE_PATH];

        if (found.cFileName[0] == L'.') {
            continue;
        }
        _snwprintf(a, WIDE_PATH, L"%ls\\%ls", from, found.cFileName);
        _snwprintf(b, WIDE_PATH, L"%ls\\%ls", to, found.cFileName);

        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            plan_tree(plan, a, b, name);
        } else {
            plan_add(plan, a, b, name, L"");
        }
    } while (FindNextFileW(search, &found));

    FindClose(search);
}

// The folders beside a zip's one application (SynthPatchLibEdit's layouts) go with it
static void plan_companions(tPlan * plan, const wchar_t * folder, const wchar_t * exe, const wchar_t * name) {
    wchar_t          pattern[WIDE_PATH];
    wchar_t          beside[WIDE_PATH];
    WIN32_FIND_DATAW found;
    HANDLE           search;
    int              programs = 0;

    _snwprintf(beside, WIDE_PATH, L"%.*ls", (int)(wcsrchr(exe, L'\\') - exe), exe);
    _snwprintf(pattern, WIDE_PATH, L"%ls\\*", folder);

    for (int pass = 0; pass < 2; pass++) {
        search = FindFirstFileW(pattern, &found);

        if (search == INVALID_HANDLE_VALUE) {
            return;
        }

        do {
            bool dir = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

            if (pass == 0) {
                programs += (!dir && has_extension(found.cFileName, L".exe")) ? 1 : 0;
            } else if (dir && (found.cFileName[0] != L'.') && !has_extension(found.cFileName, L".vst3")) {
                wchar_t from[WIDE_PATH];
                wchar_t to[WIDE_PATH];

                _snwprintf(from, WIDE_PATH, L"%ls\\%ls", folder, found.cFileName);
                _snwprintf(to, WIDE_PATH, L"%ls\\%ls", beside, found.cFileName);
                plan_tree(plan, from, to, name);
            }
        } while (FindNextFileW(search, &found));

        FindClose(search);

        if (programs != 1) {
            return;
        }
    }
}

static bool start_menu_link(const wchar_t * name, wchar_t * out) {
    wchar_t below[WIDE_PATH];

    _snwprintf(below, WIDE_PATH, L"Microsoft\\Windows\\Start Menu\\Programs\\%.*ls.lnk", (int)wcslen(name) - 4, name);
    return known_folder(L"APPDATA", below, out);
}

// Each copy there is, or a new one: an application in the account's Programs, which needs no administrator, and a plug-in
// in everyone's VST3 folder, where every host looks
static void plan_chosen(tPlan * plan, const wchar_t * unpacked, const wchar_t * name) {
    bool    app    = has_extension(name, L".exe");
    int     native = native_machine();
    int     before = plan->count;
    wchar_t path[WIDE_PATH];
    wchar_t x64[WIDE_PATH];
    wchar_t arm64[WIDE_PATH];

    if (is_live_script(name)) {
        if (place_for(name, 0, path)) {
            _snwprintf(x64, WIDE_PATH, L"%ls\\%.*ls", unpacked, disk_length(name), name);
            plan_tree(plan, x64, path, name);
        }
        return;
    }
    plan_file(plan, unpacked, name, false);

    if ((plan->count == before) && place_for(name, app ? 1 : 0, path)) {
        _snwprintf(x64, WIDE_PATH, L"%ls\\x64\\%ls", unpacked, name);
        _snwprintf(arm64, WIDE_PATH, L"%ls\\arm64\\%ls", unpacked, name);

        if (!app && (native == 1) && is_file(x64) && is_file(arm64)) {    // an emulated host wants the x64 one
            plan_bundle(plan, unpacked, path, name, true, L"");
        } else {
            plan_add(plan, ((native == 1) && is_file(arm64)) ? arm64 : x64, path, name, L"");
        }
    }

    if (!app) {
        return;
    }

    for (int i = before, end = plan->count; i < end; i++) {
        tStep * step = &plan->steps[i];
        wchar_t folder[WIDE_PATH];

        _snwprintf(folder, WIDE_PATH, L"%.*ls", (int)(wcsrchr(step->from, L'\\') - step->from), step->from);
        plan_companions(plan, folder, step->to, name);

        if ((plan->linkCount < SYNTHLIB_INSTALL_MAX) && start_menu_link(name, plan->links[plan->linkCount].to)) {
            wcscpy(plan->links[plan->linkCount++].from, step->to);
        }
    }
}

// notes §9 - every file the zip holds in either architecture's folder
static void plan_all(tPlan * plan, const wchar_t * unpacked, bool replaceRunning) {
    static const wchar_t * kFolders[] = {L"x64", L"arm64"};

    for (int f = 0; f < 2; f++) {
        wchar_t          pattern[WIDE_PATH];
        WIN32_FIND_DATAW found;
        HANDLE           search;

        _snwprintf(pattern, WIDE_PATH, L"%ls\\%ls\\*", unpacked, kFolders[f]);
        search = FindFirstFileW(pattern, &found);

        if (search == INVALID_HANDLE_VALUE) {
            continue;
        }

        do {
            if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                plan_file(plan, unpacked, found.cFileName, replaceRunning);
            }
        } while (FindNextFileW(search, &found));

        FindClose(search);
    }
}

static void ps_quoted(FILE * out, const wchar_t * text) {
    static char utf8[WIDE_PATH * 3];

    to_utf8(text, utf8, (int)sizeof(utf8));
    fputc('\'', out);

    for (const char * c = utf8; *c != '\0'; c++) {
        if (*c == '\'') {
            fputc('\'', out);   // PowerShell doubles a quote inside single quotes
        }
        fputc(*c, out);
    }

    fputc('\'', out);
}

// notes §9 - the swap, one file at a time: a copy beside it, then two renames, so a failure leaves the old one
static bool write_install_script(const tPlan * plan, const wchar_t * script, const wchar_t * errorFile) {
    FILE * out = _wfopen(script, L"wb");

    if (out == NULL) {
        return false;
    }
    fputs("\xEF\xBB\xBF$ErrorActionPreference = 'Stop'\r\n", out);   // the BOM: PowerShell 5 then reads the paths as UTF-8
    fputs("function Swap($from, $to) {\r\n"
          "    $new = \"$to.update-new\"; $old = \"$to.update-old\"\r\n"
          "    Remove-Item -LiteralPath $new -Force -ErrorAction SilentlyContinue\r\n"
          "    if (Test-Path -LiteralPath $old) {\r\n"
          "        try { Remove-Item -LiteralPath $old -Force } catch { $old = \"$to.update-old-\" + [guid]::NewGuid().ToString('N').Substring(0, 8) }\r\n"
          "    }\r\n"
          "    New-Item -ItemType Directory -Force -Path (Split-Path -LiteralPath $to) | Out-Null\r\n"
          "    Copy-Item -LiteralPath $from -Destination $new -Force\r\n"
          "    if (-not (Test-Path -LiteralPath $to)) { Move-Item -LiteralPath $new -Destination $to; return }\r\n"
          "    Move-Item -LiteralPath $to -Destination $old\r\n"
          "    try { Move-Item -LiteralPath $new -Destination $to } catch { Move-Item -LiteralPath $old -Destination $to; throw }\r\n"
          "    try { Remove-Item -LiteralPath $old -Force } catch { }\r\n"
          "}\r\n"
          "function Link($target, $link) {\r\n"
          "    try {\r\n"
          "        New-Item -ItemType Directory -Force -Path (Split-Path -LiteralPath $link) | Out-Null\r\n"
          "        $s = (New-Object -ComObject WScript.Shell).CreateShortcut($link); $s.TargetPath = $target; $s.Save()\r\n"
          "    } catch { }\r\n"
          "}\r\n"
          "try {\r\n", out);

    for (int i = 0; i < plan->count; i++) {
        fputs("    Swap ", out);
        ps_quoted(out, plan->steps[i].from);
        fputc(' ', out);
        ps_quoted(out, plan->steps[i].to);
        fputs("\r\n", out);
    }

    for (int i = 0; i < plan->linkCount; i++) {
        fputs("    Link ", out);
        ps_quoted(out, plan->links[i].from);
        fputc(' ', out);
        ps_quoted(out, plan->links[i].to);
        fputs("\r\n", out);
    }

    fputs("    exit 0\r\n} catch {\r\n    [IO.File]::WriteAllText(", out);
    ps_quoted(out, errorFile);
    fputs(", $_.Exception.Message)\r\n    exit 1\r\n}\r\n", out);
    return fclose(out) == 0;
}

// Runs the script, elevated when a folder needs it (Windows then asks); returns its exit code, -1 when not started
static int run_script(const wchar_t * script, bool admin, bool * cancelled) {
    wchar_t           powershell[MAX_PATH];
    wchar_t           arguments[WIDE_PATH + 128];
    wchar_t           commandLine[WIDE_PATH + 256];
    SHELLEXECUTEINFOW info = {.cbSize = sizeof(info)};
    DWORD             code = (DWORD)-1;

    *cancelled        = false;
    system_tool(L"WindowsPowerShell\\v1.0\\powershell.exe", powershell, MAX_PATH);
    _snwprintf(arguments, WIDE_PATH + 128, L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File \"%ls\"", script);

    if (!admin) {
        _snwprintf(commandLine, WIDE_PATH + 256, L"\"%ls\" %ls", powershell, arguments);
        return run_hidden(powershell, commandLine);
    }
    info.fMask        = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb       = L"runas";
    info.lpFile       = powershell;
    info.lpParameters = arguments;
    info.nShow        = SW_HIDE;

    if (!ShellExecuteExW(&info) || (info.hProcess == NULL)) {
        *cancelled = (GetLastError() == ERROR_CANCELLED);
        return -1;
    }
    WaitForSingleObject(info.hProcess, INFINITE);
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    return (int)code;
}

static void remove_tree(const wchar_t * folder) {
    static wchar_t  from[WIDE_PATH + 2];   // double-terminated, as SHFileOperation wants
    SHFILEOPSTRUCTW op = {0};

    memset(from, 0, sizeof(from));
    wcsncpy(from, folder, WIDE_PATH - 1);
    op.wFunc  = FO_DELETE;
    op.pFrom  = from;
    op.fFlags = FOF_NO_UI;
    SHFileOperationW(&op);
}

// What an install comes to: reported only once its folder in %TEMP% is gone, since a relaunch ends this process
typedef struct {
    bool ok;
    bool relaunch;
    char message[768];
} tInstallResult;

static void result_set(tInstallResult * result, bool ok, bool relaunch, const char * message) {
    result->ok       = ok;
    result->relaunch = relaunch;
    snprintf(result->message, sizeof(result->message), "%s", message);
}

// What the script left in its error file, or `otherwise`
static void read_reason(const wchar_t * errorFile, char * reason, size_t size, const char * otherwise) {
    FILE * file = _wfopen(errorFile, L"rb");

    snprintf(reason, size, "%s", otherwise);

    if (file != NULL) {
        size_t got = fread(reason, 1, size - 1, file);

        reason[got]                     = '\0';

        if (got <= 3) {
            snprintf(reason, size, "%s", otherwise);
        } else if ((unsigned char)reason[0] == 0xEF) {    // a BOM
            memmove(reason, reason + 3, got - 2);
        }
        reason[strcspn(reason, "\r\n")] = '\0';
        fclose(file);
    }
}

typedef struct {
    wchar_t name[SYNTHLIB_INSTALL_MAX][64];
    int     count;
} tNames;

// A name, never a path
static void take_names(tNames * names, const char *const * bundles, int count) {
    names->count = 0;

    for (int i = 0; (i < count) && (names->count < SYNTHLIB_INSTALL_MAX); i++) {
        if ((bundles[i][0] != '\0') && (bundles[i][0] != '.') && (strpbrk(bundles[i], "\\/:") == NULL)) {
            to_wide(bundles[i], names->name[names->count++], 64);
        }
    }
}

// chosen: the files to install, or NULL for whatever is installed already
static void install_unpacked(const wchar_t * work, const tNames * chosen, bool replaceRunning, tInstallResult * result) {
    static tPlan plan;
    wchar_t      unpacked[WIDE_PATH];
    wchar_t      script[WIDE_PATH];
    wchar_t      errorFile[WIDE_PATH];
    char         names[1024];
    char         message[768];
    bool         cancelled = false;
    int          code;

    memset(&plan, 0, sizeof(plan));
    _snwprintf(unpacked, WIDE_PATH, L"%ls\\unpacked", work);
    _snwprintf(script, WIDE_PATH, L"%ls\\install.ps1", work);
    _snwprintf(errorFile, WIDE_PATH, L"%ls\\error.txt", work);

    if (chosen == NULL) {
        plan_all(&plan, unpacked, replaceRunning);
    }

    for (int i = 0; (chosen != NULL) && (i < chosen->count); i++) {
        wchar_t place[WIDE_PATH];

        if (is_live_script(chosen->name[i]) && !place_for(chosen->name[i], 0, place)) {
            result_set(result, false, false, "Ableton Live's User Library was not found. Start Live once, then try again.");
            return;
        }
        plan_chosen(&plan, unpacked, chosen->name[i]);
    }

    if (plan.count == 0) {
        result_set(result, false, false, (chosen != NULL) ? "This release does not hold what was asked for."
                   : "Nothing from this release is installed on this PC, so there was nothing to replace.");
        return;
    }

    if (!write_install_script(&plan, script, errorFile)) {
        result_set(result, false, false, "The update could not be installed (its install script could not be written).");
        return;
    }
    code = run_script(script, plan.admin, &cancelled);

    if (cancelled) {
        result_set(result, false, false, "Installing needs an administrator's permission here, and it was not given. Nothing was changed.");
        return;
    }

    if (code != 0) {
        char reason[256];

        read_reason(errorFile, reason, sizeof(reason), "the install script failed");
        snprintf(message, sizeof(message), "The update could not be installed (%s).", reason);
        result_set(result, false, false, message);
        return;
    }

    if (plan.relaunch) {
        this_module(sRelaunchPath, WIDE_PATH);
    }
    to_utf8(plan.names, names, (int)sizeof(names));
    snprintf(message, sizeof(message), "Installed %s. %s", names,
             plan.relaunch ? "Relaunch to use the new version." : "Restart any program using it, such as your DAW, to use the new version.");
    result_set(result, true, plan.relaunch, message);
}

typedef struct {
    char                 url[256];
    char                 sha256[65];
    char                 userAgent[160];
    bool                 replaceRunning;
    wchar_t              keepIn[WIDE_PATH];     // "" not to keep the download
    bool                 choosing;
    tNames               names;
    tSynthLibInstallDone done;
} tInstallJob;

// notes §10 - the download named by its digest in the caller's folder: there already, and still what it says
static bool kept_download(const tInstallJob * job, wchar_t * kept) {
    wchar_t digest[65];
    char    got[65] = "";

    if (job->keepIn[0] == L'\0') {
        return false;
    }
    to_wide(job->sha256, digest, 65);
    _snwprintf(kept, WIDE_PATH, L"%ls\\%ls.zip", job->keepIn, digest);
    kept[WIDE_PATH - 1] = L'\0';
    return is_file(kept) && file_sha256(kept, got) && (_stricmp(got, job->sha256) == 0);
}

static DWORD WINAPI install_thread(LPVOID arg) {
    tInstallJob *  job             = arg;
    wchar_t        temp[MAX_PATH];
    wchar_t        work[WIDE_PATH];
    wchar_t        zip[WIDE_PATH];
    wchar_t        kept[WIDE_PATH] = L"";
    wchar_t        unpacked[WIDE_PATH];
    wchar_t        tar[MAX_PATH];
    wchar_t        commandLine[WIDE_PATH * 2 + 64];
    char           error[128];
    char           got[65]         = "";
    char           text[256];
    HANDLE         file;
    int            status;
    tInstallResult result          = {0};

    GetTempPathW(MAX_PATH, temp);
    _snwprintf(work, WIDE_PATH, L"%lssynthlib-update-%lu-%lu", temp, (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount());
    _snwprintf(zip, WIDE_PATH, L"%ls\\update.zip", work);
    _snwprintf(unpacked, WIDE_PATH, L"%ls\\unpacked", work);
    CreateDirectoryW(work, NULL);
    CreateDirectoryW(unpacked, NULL);

    if (kept_download(job, kept)) {
        wcscpy(zip, kept);
        goto unpack;
    }
    file   = CreateFileW(zip, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (file == INVALID_HANDLE_VALUE) {
        result_set(&result, false, false, "The download could not be saved.");
        goto finish;
    }
    status = http_get(job->url, job->userAgent, NULL, DOWNLOAD_TIMEOUT_MS, NULL, NULL, file, error, sizeof(error));
    CloseHandle(file);

    if (status != 200) {
        snprintf(text, sizeof(text), "The download failed (%s).", (status == 0) ? error : "GitHub did not send the file");
        result_set(&result, false, false, text);
        goto finish;
    }

    if (!file_sha256(zip, got) || (_stricmp(got, job->sha256) != 0)) {
        result_set(&result, false, false, "The download does not match the checksum GitHub published for it, so it was not installed.");
        goto finish;
    }

    if (kept[0] != L'\0') {
        SHCreateDirectoryExW(NULL, job->keepIn, NULL);

        if (MoveFileExW(zip, kept, MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING)) {
            wcscpy(zip, kept);
        }
    }
unpack:
    // notes §9 - Windows' own tar (10 1803 and later) unpacks a zip
    system_tool(L"tar.exe", tar, MAX_PATH);
    _snwprintf(commandLine, WIDE_PATH * 2 + 64, L"\"%ls\" -xf \"%ls\" -C \"%ls\"", tar, zip, unpacked);

    if (run_hidden(tar, commandLine) != 0) {
        result_set(&result, false, false, "The downloaded zip would not unpack.");
        goto finish;
    }
    install_unpacked(work, job->choosing ? &job->names : NULL, job->replaceRunning, &result);

finish:
    remove_tree(work);
    job->done(result.ok, result.relaunch, result.message);
    free(job);
    return 0;
}

static void fetch_and_install(const tSynthLibInstall * what, bool replaceRunning, tSynthLibInstallDone done) {
    char          prefix[200];
    tInstallJob * job;

    snprintf(prefix, sizeof(prefix), "https://github.com/%s/releases/download/", what->repo);

    // Only this repository's own release files, and only with a digest to check them against
    if ((what->assetUrl == NULL) || (strncmp(what->assetUrl, prefix, strlen(prefix)) != 0) || (what->sha256 == NULL) || (strlen(what->sha256) != 64)) {
        done(false, false, "This release has no download for Windows that can be checked, so it cannot be installed from here.");
        return;
    }
    job                 = calloc(1, sizeof(*job));

    if (job == NULL) {
        done(false, false, "Out of memory.");
        return;
    }
    snprintf(job->url, sizeof(job->url), "%s", what->assetUrl);
    snprintf(job->sha256, sizeof(job->sha256), "%s", what->sha256);
    snprintf(job->userAgent, sizeof(job->userAgent), "%s", what->userAgent);
    to_wide(what->keepIn, job->keepIn, WIDE_PATH);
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

int synthlib_update_installed(const char * bundle, char paths[][SYNTHLIB_INSTALL_PATH], int max) {
    wchar_t name[64];
    wchar_t path[WIDE_PATH];
    int     count = 0;

    to_wide(bundle, name, 64);

    for (int i = 0; i < 2; i++) {
        if (place_for(name, i, path) && (is_file(path) || (!has_extension(name, L".exe") && is_directory(path))) && (count < max)) {
            to_utf8(path, paths[count++], SYNTHLIB_INSTALL_PATH);
        }
    }

    return count;
}

bool synthlib_update_has_place(const char * bundle) {
    wchar_t name[64];
    wchar_t path[WIDE_PATH];

    to_wide(bundle, name, 64);
    return place_for(name, 0, path);
}

// ---- notes §10: Remove -----------------------------------------------------------------------------------------

typedef struct {
    tNames               names;
    tSynthLibInstallDone done;
} tRemoveJob;

// Each to the Recycle Bin, or under a test root to its own. First sees that nothing has one of the files open: Windows
// would recycle half a folder, and ask about the rest in a window nobody sees
static bool write_remove_script(const tNames * names, const wchar_t * script, const wchar_t * errorFile, int * found, bool * admin) {
    FILE *  out = _wfopen(script, L"wb");
    wchar_t root[WIDE_PATH];
    wchar_t path[WIDE_PATH];

    if (out == NULL) {
        return false;
    }
    test_root(root);
    fputs("\xEF\xBB\xBF$ErrorActionPreference = 'Stop'\r\n$bin = ", out);
    ps_quoted(out, root);
    fputs("\r\nAdd-Type -AssemblyName Microsoft.VisualBasic\r\n"
          "function Free($path) {\r\n"
          "    Get-ChildItem -LiteralPath $path -Recurse -File -Force | ForEach-Object {\r\n"
          "        $name = $_.Name\r\n"
          "        try { [IO.File]::Open($_.FullName, 'Open', 'ReadWrite', 'None').Close() }\r\n"
          "        catch [UnauthorizedAccessException] { }\r\n"
          "        catch { throw \"$name is in use: quit your DAW or whatever else has it open\" }\r\n"
          "    }\r\n"
          "}\r\n"
          "function Recycle($path) {\r\n"
          "    if (-not (Test-Path -LiteralPath $path)) { return }\r\n"
          "    if ($bin) {\r\n"
          "        New-Item -ItemType Directory -Force -Path \"$bin\\Recycled\" | Out-Null\r\n"
          "        Move-Item -LiteralPath $path -Destination (\"$bin\\Recycled\\\" + [guid]::NewGuid().ToString('N').Substring(0, 8) + ' ' + (Split-Path -Leaf $path))\r\n"
          "    } elseif (Test-Path -LiteralPath $path -PathType Container) {\r\n"
          "        [Microsoft.VisualBasic.FileIO.FileSystem]::DeleteDirectory($path, 'OnlyErrorDialogs', 'SendToRecycleBin')\r\n"
          "    } else {\r\n"
          "        [Microsoft.VisualBasic.FileIO.FileSystem]::DeleteFile($path, 'OnlyErrorDialogs', 'SendToRecycleBin')\r\n"
          "    }\r\n"
          "}\r\n"
          "try {\r\n", out);

    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < names->count; i++) {
            bool app = has_extension(names->name[i], L".exe");

            for (int place = 0; place < 2; place++) {
                if (!place_for(names->name[i], place, path) || (!is_file(path) && (app || !is_directory(path)))) {
                    continue;
                }

                if (app) {    // the folder that is its own
                    *wcsrchr(path, L'\\') = L'\0';
                }
                *found += pass;
                *admin  = *admin || !folder_writable(path);
                fputs((pass == 0) ? "    Free " : "    Recycle ", out);
                ps_quoted(out, path);
                fputs("\r\n", out);
            }

            if (app && (pass == 1) && start_menu_link(names->name[i], path) && is_file(path)) {
                fputs("    Recycle ", out);
                ps_quoted(out, path);
                fputs("\r\n", out);
            }
        }
    }

    fputs("    exit 0\r\n} catch {\r\n    [IO.File]::WriteAllText(", out);
    ps_quoted(out, errorFile);
    fputs(", $_.Exception.Message)\r\n    exit 1\r\n}\r\n", out);
    return fclose(out) == 0;
}

static DWORD WINAPI remove_thread(LPVOID arg) {
    tRemoveJob * job       = arg;
    wchar_t      temp[MAX_PATH];
    wchar_t      work[WIDE_PATH];
    wchar_t      script[WIDE_PATH];
    wchar_t      errorFile[WIDE_PATH];
    char         reason[256];
    char         message[400];
    int          found     = 0;
    bool         admin     = false;
    bool         cancelled = false;
    int          code      = -1;

    GetTempPathW(MAX_PATH, temp);
    _snwprintf(work, WIDE_PATH, L"%lssynthlib-remove-%lu-%lu", temp, (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount());
    _snwprintf(script, WIDE_PATH, L"%ls\\remove.ps1", work);
    _snwprintf(errorFile, WIDE_PATH, L"%ls\\error.txt", work);
    CreateDirectoryW(work, NULL);

    if (write_remove_script(&job->names, script, errorFile, &found, &admin)) {
        code = (found > 0) ? run_script(script, admin, &cancelled) : 0;
    }
    read_reason(errorFile, reason, sizeof(reason), "the script that removes it failed");
    remove_tree(work);

    if (cancelled) {
        job->done(false, false, "Removing needs an administrator's permission here, and it was not given. Nothing was changed.");
    } else if (code != 0) {
        snprintf(message, sizeof(message), "Not everything could be removed (%s).", reason);
        job->done(false, false, message);
    } else {
        job->done(true, false, (found > 0) ? "Moved to the Recycle Bin." : "It was not installed.");
    }
    free(job);
    return 0;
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

// A hidden PowerShell waits for this process to end, then starts the replaced application
void synthlib_update_relaunch(void) {
    wchar_t             powershell[MAX_PATH];
    wchar_t             commandLine[WIDE_PATH * 2 + 256];
    wchar_t             quoted[WIDE_PATH * 2];
    size_t              used  = 0;
    STARTUPINFOW        start = {.cb = sizeof(start)};
    PROCESS_INFORMATION info  = {0};

    if (sRelaunchPath[0] == L'\0') {
        return;
    }

    for (const wchar_t * c = sRelaunchPath; (*c != L'\0') && (used + 2 < WIDE_PATH * 2); c++) {
        if (*c == L'\'') {
            quoted[used++] = L'\'';
        }
        quoted[used++] = *c;
    }

    quoted[used]      = L'\0';
    system_tool(L"WindowsPowerShell\\v1.0\\powershell.exe", powershell, MAX_PATH);
    _snwprintf(commandLine, WIDE_PATH * 2 + 256,
               L"\"%ls\" -NoProfile -NonInteractive -WindowStyle Hidden -Command \"Wait-Process -Id %lu -ErrorAction SilentlyContinue; Start-Process -FilePath '%ls'\"",
               powershell, (unsigned long)GetCurrentProcessId(), quoted);
    start.dwFlags     = STARTF_USESHOWWINDOW;
    start.wShowWindow = SW_HIDE;

    if (CreateProcessW(powershell, commandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &start, &info)) {
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
        synthlib_request_quit();
    }
}

// ---- notes §7: the system's dialogs -----------------------------------------------------------------------------

typedef struct tDialog {
    UINT_PTR         timer;
    wchar_t          title[256];
    wchar_t          message[4096];
    wchar_t          label[3][64];
    int              labels;
    void (*done)(int choice);
    struct tDialog * next;
} tDialog;

static tDialog * sDialogs;    // waiting for their timers; the main thread's only

static int show_dialog(const tDialog * d) {
    typedef HRESULT (WINAPI * tTaskDialog)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);
    static const UINT kBoxes[3] = {MB_OK, MB_OKCANCEL, MB_YESNOCANCEL};
    HMODULE           controls  = LoadLibraryW(L"comctl32.dll");
    tTaskDialog       ask       = (controls != NULL) ? (tTaskDialog)(void *)GetProcAddress(controls, "TaskDialogIndirect") : NULL;
    TASKDIALOG_BUTTON buttons[3];
    TASKDIALOGCONFIG  config    = {.cbSize = sizeof(config)};
    int               pressed   = 0;

    for (int i = 0; i < d->labels; i++) {
        buttons[i].nButtonID     = 100 + i;
        buttons[i].pszButtonText = d->label[i];
    }

    config.hwndParent         = GetActiveWindow();
    config.dwFlags            = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    config.pszWindowTitle     = d->title;
    config.pszMainInstruction = d->title;
    config.pszContent         = d->message;
    config.cButtons           = (UINT)d->labels;
    config.pButtons           = buttons;
    config.nDefaultButton     = 100;

    if ((ask != NULL) && SUCCEEDED(ask(&config, &pressed, NULL, NULL))) {
        return ((pressed >= 100) && (pressed < 100 + d->labels)) ? (pressed - 100) : -1;
    }

    // Without version 6 of the common controls in the program's manifest: Windows' own words on the buttons
    switch (MessageBoxW(GetActiveWindow(), d->message, d->title, kBoxes[d->labels - 1])) {
        case IDOK:
        case IDYES:
            return 0;

        case IDNO:
            return 1;

        default:
            return (d->labels == 2) ? 1 : -1;
    }
}

static VOID CALLBACK dialog_due(HWND hwnd, UINT message, UINT_PTR id, DWORD time) {
    (void)hwnd;
    (void)message;
    (void)time;
    KillTimer(NULL, id);

    for (tDialog ** at = &sDialogs; *at != NULL; at = &(*at)->next) {
        if ((*at)->timer == id) {
            tDialog * d      = *at;

            *at = d->next;

            int       choice = show_dialog(d);

            if (d->done != NULL) {
                d->done(choice);
            }
            free(d);
            return;
        }
    }
}

// Later, from the message loop: never from inside the frame or click that asked
void synthlib_update_native_dialog(const char * title, const char * message, const char * label0, const char * label1,
                                   const char * label2, void (*done)(int choice)) {
    const char * labels[3] = {label0, label1, label2};
    tDialog *    d         = calloc(1, sizeof(*d));

    if (d == NULL) {
        return;
    }
    to_wide(title, d->title, 256);
    to_wide(message, d->message, 4096);

    for (int i = 0; i < 3; i++) {
        if (labels[i] != NULL) {
            to_wide(labels[i], d->label[d->labels++], 64);
        }
    }

    if (d->labels == 0) {
        wcscpy(d->label[d->labels++], L"OK");
    }
    d->done  = done;
    d->next  = sDialogs;
    sDialogs = d;
    d->timer = SetTimer(NULL, 0, USER_TIMER_MINIMUM, dialog_due);
}

#endif // _WIN32
