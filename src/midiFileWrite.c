/*
 * SynthLib - a Standard MIDI File of one track, written for a pattern dragged out as a clip.
 *
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If not, see
 * <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/midiFileWrite.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "midiFileWrite.h"

static int rank(const tMfwEvent * e) {   // at one tick: offs, controllers, ons
    uint8_t kind = e->status & 0xf0;

    return ((kind == 0x80) || ((kind == 0x90) && (e->data2 == 0))) ? 0 : (kind == 0x90) ? 2 : 1;
}

static int by_time(const void * a, const void * b) {
    const tMfwEvent * x = a, * y = b;

    if (x->tick != y->tick) {
        return (x->tick < y->tick) ? -1 : 1;
    }
    return rank(x) - rank(y);
}

static void put_var(FILE * f, uint32_t v) {   // a variable-length quantity
    uint8_t b[5];
    int     n = 0;

    do {
        b[n++] = (uint8_t)(v & 0x7f);
        v    >>= 7;
    } while (v != 0);

    while (n-- > 0) {
        fputc(b[n] | ((n > 0) ? 0x80 : 0x00), f);
    }
}

static void put_be(FILE * f, uint32_t v, int bytes) {
    while (bytes-- > 0) {
        fputc((int)((v >> (8 * bytes)) & 0xff), f);
    }
}

bool mfw_write(const char * path, tMfwEvent * events, size_t count, double tempo, uint32_t endTick, const char * name) {   // notes §1
    FILE *   f       = fopen(path, "wb");
    long     lengthAt, end;
    uint32_t now = 0, us = (uint32_t)lround(60.0e6 / ((tempo > 0.0) ? tempo : 120.0));
    size_t   nameLen = (name != NULL) ? strlen(name) : 0;

    if (f == NULL) {
        return false;
    }

    for (size_t i = 1; i < count; i++) {   // an insertion sort keeps equal events in their order
        tMfwEvent e = events[i];
        size_t    j = i;

        for ( ; (j > 0) && (by_time(&events[j - 1], &e) > 0); j--) {
            events[j] = events[j - 1];
        }

        events[j] = e;
    }

    fwrite("MThd", 1, 4, f);
    put_be(f, 6, 4);
    put_be(f, 0, 2);   // format 0: one track
    put_be(f, 1, 2);
    put_be(f, MFW_PPQ, 2);
    fwrite("MTrk", 1, 4, f);
    lengthAt = ftell(f);
    put_be(f, 0, 4);

    if (nameLen > 0) {
        fputc(0x00, f);
        fputc(0xff, f);
        fputc(0x03, f);
        put_var(f, (uint32_t)nameLen);
        fwrite(name, 1, nameLen, f);
    }
    fputc(0x00, f);   // the tempo, and 4/4
    fputc(0xff, f);
    fputc(0x51, f);
    fputc(0x03, f);
    put_be(f, us, 3);
    fputc(0x00, f);
    fwrite("\xff\x58\x04\x04\x02\x18\x08", 1, 7, f);

    for (size_t i = 0; i < count; i++) {
        uint32_t at = (events[i].tick > endTick) ? endTick : events[i].tick;

        put_var(f, at - now);
        now = at;
        fputc(events[i].status, f);
        fputc(events[i].data1 & 0x7f, f);
        fputc(events[i].data2 & 0x7f, f);
    }

    put_var(f, (endTick > now) ? endTick - now : 0);   // the end, where the clip loops
    fwrite("\xff\x2f\x00", 1, 3, f);
    end = ftell(f);
    fseek(f, lengthAt, SEEK_SET);
    put_be(f, (uint32_t)(end - lengthAt - 4), 4);
    return fclose(f) == 0;
}

bool mfw_temp_path(const char * folder, const char * name, char * out, size_t len) {   // notes §2
    const char * tmp = getenv("TMPDIR");
    char         safe[96];
    size_t       n   = 0;

    for (const char * c = name; (c != NULL) && (*c != 0) && (n + 1 < sizeof(safe)); c++) {
        safe[n++] = ((*c == '/') || (*c == ':') || ((unsigned char)*c < 32)) ? '-' : *c;
    }

    safe[n] = 0;
    snprintf(out, len, "%s/%s", ((tmp != NULL) && (*tmp != 0)) ? tmp : "/tmp", folder);
    mkdir(out, 0755);
    return snprintf(out, len, "%s/%s/%s.mid", ((tmp != NULL) && (*tmp != 0)) ? tmp : "/tmp", folder, (n > 0) ? safe : "Pattern") < (int)len;
}
