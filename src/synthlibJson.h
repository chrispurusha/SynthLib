/*
 * SynthLib - just enough JSON to read what GitHub answers: a reader that walks the text and copies out only what is asked for.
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

#ifndef __SYNTHLIB_JSON_H__
#define __SYNTHLIB_JSON_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char * p;
    const char * end;
} tJson;

static inline void json_space(tJson * j) {
    while ((j->p < j->end) && ((*j->p == ' ') || (*j->p == '\t') || (*j->p == '\r') || (*j->p == '\n'))) {
        j->p++;
    }
}

static inline bool json_take(tJson * j, char c) {
    json_space(j);

    if ((j->p < j->end) && (*j->p == c)) {
        j->p++;
        return true;
    }
    return false;
}

static inline bool json_peek(tJson * j, char c) {
    json_space(j);
    return (j->p < j->end) && (*j->p == c);
}

// A string into out (truncated to size; out NULL skips it). A \u escape outside ASCII becomes '?': only tags, links
// and digests are kept, and those are ASCII.
static inline bool json_string(tJson * j, char * out, size_t size) {
    size_t used = 0;

    if (!json_take(j, '"')) {
        return false;
    }

    while (j->p < j->end) {
        char c = *j->p++;

        if (c == '"') {
            if (out != NULL) {
                out[used] = '\0';
            }
            return true;
        }

        if (c == '\\') {
            if (j->p >= j->end) {
                return false;
            }
            c = *j->p++;

            if (c == 'u') {
                unsigned code = 0;

                if ((j->end - j->p < 4) || (sscanf(j->p, "%4x", &code) != 1)) {
                    return false;
                }
                j->p += 4;
                c     = (code < 0x80) ? (char)code : '?';
            } else if (c == 'n') {
                c = '\n';
            } else if (c == 't') {
                c = '\t';
            } else if (c == 'r') {
                c = '\r';
            } else if (c == 'b') {
                c = '\b';
            } else if (c == 'f') {
                c = '\f';
            }   // otherwise \" \\ \/ stand for themselves
        }

        if ((out != NULL) && (used + 1 < size)) {
            out[used++] = c;
        }
    }
    return false;
}

static inline bool json_skip(tJson * j);

static inline bool json_skip_container(tJson * j, char close, bool keyed) {
    if (json_take(j, close)) {
        return true;
    }

    do {
        if (keyed && (!json_string(j, NULL, 0) || !json_take(j, ':'))) {
            return false;
        }

        if (!json_skip(j)) {
            return false;
        }
    } while (json_take(j, ','));

    return json_take(j, close);
}

static inline bool json_skip(tJson * j) {
    const char * start;

    json_space(j);

    if (j->p >= j->end) {
        return false;
    }

    if (*j->p == '"') {
        return json_string(j, NULL, 0);
    }

    if (*j->p == '{') {
        j->p++;
        return json_skip_container(j, '}', true);
    }

    if (*j->p == '[') {
        j->p++;
        return json_skip_container(j, ']', false);
    }
    start = j->p;   // a number, true, false or null

    while ((j->p < j->end) && (strchr(",}] \t\r\n", *j->p) == NULL)) {
        j->p++;
    }
    return j->p > start;
}

static inline bool json_bool(tJson * j, bool * out) {
    json_space(j);
    *out = (j->end - j->p >= 4) && (strncmp(j->p, "true", 4) == 0);
    return json_skip(j);
}

static inline bool json_long(tJson * j, long * out) {
    json_space(j);
    *out = strtol(j->p, NULL, 10);
    return json_skip(j);
}

// A string when there is one (null is skipped)
static inline bool json_string_or_null(tJson * j, char * out, size_t size) {
    return json_peek(j, '"') ? json_string(j, out, size) : json_skip(j);
}

#endif // __SYNTHLIB_JSON_H__
