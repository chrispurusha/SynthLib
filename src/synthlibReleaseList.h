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
// Notes: Docs/code-notes/synthlibUpdate.md, §9 and §12. GitHub's list of releases, read by the Windows and Linux halves; the Mac's
// has Foundation's own reader. Include it once, in the platform half.

#ifndef __SYNTHLIB_RELEASE_LIST_H__
#define __SYNTHLIB_RELEASE_LIST_H__

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "synthlibJson.h"
#include "synthlibUpdate.h"

#if defined (_WIN32)
#define RELEASE_ASSET        "-windows.zip"
#define RELEASE_PLAIN_ZIP    (true)
#define RELEASE_TIMEGM(t)        _mkgmtime(t)
#define RELEASE_STRICMP(a, b)    _stricmp((a), (b))
#else
#include <strings.h>
#define RELEASE_ASSET        "-linux.tar.gz"
#define RELEASE_PLAIN_ZIP    (false)      // a Live script: there is no Live here
#define RELEASE_TIMEGM(t)        timegm(t)
#define RELEASE_STRICMP(a, b)    strcasecmp((a), (b))
#endif

static long parse_utc(const char * text) {   // "2026-12-03T09:39:37Z"
    struct tm when = {0};

    if (sscanf(text, "%d-%d-%dT%d:%d:%dZ", &when.tm_year, &when.tm_mon, &when.tm_mday, &when.tm_hour, &when.tm_min, &when.tm_sec) != 6) {
        return 0;
    }
    when.tm_year -= 1900;
    when.tm_mon  -= 1;
    return (long)RELEASE_TIMEGM(&when);
}

static bool ends_with(const char * text, const char * tail) {
    size_t a = strlen(text);
    size_t b = strlen(tail);

    return (a >= b) && (RELEASE_STRICMP(text + a - b, tail) == 0);
}

// notes §9 - an asset, kept when it is the release's one for this platform, or for want of one §11's plain .zip:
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
    bool ours = ends_with(name, RELEASE_ASSET) && (link[0] != '\0') && !ends_with(r->assetUrl, RELEASE_ASSET);

    if (ours || (RELEASE_PLAIN_ZIP && (r->assetUrl[0] == '\0') && synthlib_update_is_plain_zip(r->tag, link))) {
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

// How many went into releases, or -1 when the text is no list of them
static int parse_release_list(const char * body, size_t length, tSynthLibRelease * releases, int max) {
    tJson j     = {body, body + length};
    bool  ok    = json_take(&j, '[');
    int   count = 0;

    if (ok && !json_take(&j, ']')) {
        do {
            tSynthLibRelease r;

            ok = parse_release(&j, &r);

            if (ok && (count < max) && (r.tag[0] != '\0') && (r.url[0] != '\0')) {
                releases[count++] = r;
            }
        } while (ok && json_take(&j, ','));
    }
    return ok ? count : -1;
}

#endif // __SYNTHLIB_RELEASE_LIST_H__
