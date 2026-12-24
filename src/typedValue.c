/*
 * SynthLib - what a hand types over a dial: the box it is typed into, and what it means.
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
// Notes: Docs/code-notes/typedValue.md - "// notes §k" refers there.

#include "typedValue.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GLFW/glfw3.h>

#define LOOK_POINTS    (256)
#define LOOK_FINER     (40)
#define STEPS_EACH     (4096)

static const char * past_space(const char * s) {
    while (isspace((unsigned char)*s)) {
        s++;
    }
    return s;
}

static bool begins(const char * s, const char * with) {   // in small letters
    while ((*with != '\0') && (tolower((unsigned char)*s) == *with)) {
        s++;
        with++;
    }
    return *with == '\0';
}

bool synthlib_typed_number(const char * text, tTypedNumber * n) {
    char *       end;
    size_t       count = 0;

    memset(n, 0, sizeof(*n));
    text     = past_space(text);

    if (begins(text, "-inf") || begins(text, "inf")) {
        n->least = *text == '-';
        n->most  = !n->least;
        return true;
    }
    const char * digit = text + (((*text == '-') || (*text == '+')) ? 1 : 0);

    digit   += (*digit == '.') ? 1 : 0;

    if (!isdigit((unsigned char)*digit)) {
        return false;
    }
    n->value = strtod(text, &end);

    if (!isfinite(n->value)) {
        return false;
    }

    for ( ; (*end != '\0') && (count + 1 < sizeof(n->unit)); end++) {
        if (!isspace((unsigned char)*end)) {
            n->unit[count++] = (char)tolower((unsigned char)*end);
        }
    }

    return true;
}

bool synthlib_typed_gain(const char * text, double most, float * gain) {
    tTypedNumber n;

    if (!synthlib_typed_number(text, &n)) {
        return false;
    }
    *gain = n.least ? 0.0f : (float)pow(10.0, (n.most ? most : fmin(n.value, most)) / 20.0);
    return true;
}

bool synthlib_typed_pan(const char * text, double * pan) {
    tTypedNumber n;

    if (begins(past_space(text), "c")) {
        *pan = 0.0;
        return true;
    }

    if (!synthlib_typed_number(text, &n) || n.least || n.most) {
        return false;
    }
    double       at = n.value / 50.0;

    at   = (n.unit[0] == 'l') ? -fabs(at) : (n.unit[0] == 'r') ? fabs(at) : (n.unit[0] == 'c') ? 0.0 : at;
    *pan = fmin(fmax(at, -1.0), 1.0);
    return true;
}

bool synthlib_typed_key(const char * text, int * key) {
    static const int kFrom[] = {9, 11, 0, 2, 4, 5, 7};   // A to G, over C
    tTypedNumber     n;

    text = past_space(text);
    int              letter  = tolower((unsigned char)*text) - 'a';

    if ((letter >= 0) && (letter < 7)) {
        int at = kFrom[letter];

        text++;

        if ((*text == '#') || (*text == 'b')) {
            at += (*text == '#') ? 1 : -1;
            text++;
        }

        if (!synthlib_typed_number(text, &n) || n.least || n.most) {
            return false;
        }
        at  += 12 * ((int)fmin(fmax(n.value, -2.0), 9.0) + 2);
        *key = (at < 0) ? 0 : (at > 127) ? 127 : at;
        return true;
    }

    if (!synthlib_typed_number(text, &n) || n.least || n.most) {
        return false;
    }
    *key = (int)lround(fmin(fmax(n.value, 0.0), 127.0));
    return true;
}

bool synthlib_typed_ratio(const char * text, double * ratio) {
    const char * colon = strchr(text, ':');
    tTypedNumber a, b = {.value = 1.0};

    if (!synthlib_typed_number(text, &a) || a.least || ((colon != NULL) && (!synthlib_typed_number(colon + 1, &b) || b.least))) {
        return false;
    }

    if (a.most || b.most) {
        *ratio = INFINITY;
        return true;
    }

    if ((a.value <= 0.0) || (b.value <= 0.0)) {
        return false;
    }
    *ratio = (a.value == 1.0) ? b.value : a.value / b.value;   // 1 : 4 and 4 : 1 say the same of a compressor
    return true;
}

bool synthlib_typed_place(const char * text, int part[3]) {
    int n = 0;

    part[0] = part[1] = part[2] = -1;

    while ((n < 3) && (*text != '\0')) {
        char * end;
        long   v = strtol(text, &end, 10);

        if (end == text) {
            break;
        }
        part[n++] = (int)((v > 1000000) ? 1000000 : (v < 0) ? 0 : v);

        while ((*end == '.') || (*end == ' ') || (*end == ':')) {
            end++;
        }
        text      = end;
    }
    return (n > 0) && (*text == '\0');
}

// ---- a dial found by its text: notes §2 ---------------------------------------------------------------------------

typedef struct {
    tTypedShow show;
    void *     user;
    double     want;
} tLook;

static double unit_of(const tTypedNumber * n) {   // what one of it is, beside the plain one
    const char * u = n->unit;

    return ((u[0] == 'k') && ((u[1] == '\0') || (u[1] == 'h'))) ? 1e3 : ((u[0] == 'm') && (u[1] == 's')) ? 1e-3 : ((u[0] == 'u') && (u[1] == 's')) ? 1e-6 : 1.0;
}

static bool shown(const tLook * l, double along, double * value) {
    char         text[64] = "";
    tTypedNumber n;

    l->show(l->user, along, text, sizeof(text));

    if (!synthlib_typed_number(text, &n)) {
        return false;
    }
    *value = n.least ? -1e30 : n.most ? 1e30 : n.value * unit_of(&n);
    return true;
}

static double edge(const tLook * l, double in, double step, double value) {   // how far from `in` it still says that
    double v, out = in;

    do {
        in    = out;
        out   = fmin(fmax(out + step, 0.0), 1.0);
        step *= 2.0;

        if (out == in) {   // the end of the dial
            return out;
        }
    } while (shown(l, out, &v) && (v == value));

    for (int i = 0; i < LOOK_FINER; i++) {
        double mid = (in + out) / 2.0;

        if (shown(l, mid, &v) && (v == value)) {
            in = mid;
        } else {
            out = mid;
        }
    }

    return in;
}

static double between(const tLook * l, double lo, double hi, bool up) {   // the text passes what is wanted from lo to hi
    double v;

    for (int i = 0; i < LOOK_FINER; i++) {
        double mid = (lo + hi) / 2.0;

        if (shown(l, mid, &v) && ((v < l->want) == up) && (v != l->want)) {
            lo = mid;
        } else {
            hi = mid;
        }
    }

    return hi;
}

bool synthlib_typed_match(const char * text, double now, int steps, tTypedShow show, void * user, double * along) {
    tTypedNumber n;
    tLook        l        = {.show = show, .user = user};
    char         here[64] = "";
    int          points   = ((steps > 0) && (steps <= STEPS_EACH)) ? steps : LOOK_POINTS;
    double       best = -1.0, least = INFINITY, was = 0.0;
    bool         had      = false;

    if (!synthlib_typed_number(text, &n)) {
        return false;
    }

    if (n.unit[0] == '\0') {   // in the unit it shows now
        tTypedNumber as;

        show(user, now, here, sizeof(here));

        if (synthlib_typed_number(here, &as)) {
            snprintf(n.unit, sizeof(n.unit), "%s", as.unit);
        }
    }
    l.want = n.least ? -1e30 : n.most ? 1e30 : n.value * unit_of(&n);

    for (int i = 0; i <= points; i++) {
        double at = (double)i / points, v, found = at;

        if (!shown(&l, at, &v)) {
            had = false;
            continue;
        }

        if ((steps <= 0) && had && ((was < l.want) != (v < l.want)) && (was != l.want) && (v != l.want)) {
            found = between(&l, (double)(i - 1) / points, at, v > was);

            if (!shown(&l, found, &v)) {
                v = INFINITY;
            }
        }

        if (fabs(v - l.want) < least) {
            least = fabs(v - l.want);
            best  = found;
        }
        had = shown(&l, at, &was);
    }

    if (best < 0.0) {
        return false;
    }

    if (steps <= 0) {   // the middle of all that say so
        double v, step = 1.0 / points;

        shown(&l, best, &v);
        double lo = edge(&l, best, -step, v), hi = edge(&l, best, step, v);

        best = (lo <= 0.0) ? 0.0 : (hi >= 1.0) ? 1.0 : (lo + hi) / 2.0;
    }
    *along = best;
    return true;
}

// ---- the box: notes §1 --------------------------------------------------------------------------------------------

// What may follow a number, in small letters; the first letters of one are enough
static bool unit_begins(tTypedKind kind, const char * s) {
    static const char *const kDb[] = {"db", NULL}, *const kHz[] = {"hz", "khz", NULL}, *const kTime[] = {"ms", "s", NULL}, *const kPercent[] = {"%", NULL}, *const kPan[] = {"l", "r", NULL};
    static const char *const kAny[] = {"db", "hz", "khz", "ms", "s", "%", "l", "r", "st", "ct", "oct", NULL}, *const kNone[] = {NULL};
    const char *const *      unit = (kind == eTypedDb) ? kDb : (kind == eTypedHz) ? kHz : (kind == eTypedTime) ? kTime : (kind == eTypedPercent) ? kPercent
                                      : (kind == eTypedPan) ? kPan : (kind == eTypedAny) ? kAny : kNone;

    if (*s == '\0') {
        return true;
    }

    for ( ; *unit != NULL; unit++) {
        size_t i = 0;

        while ((s[i] != '\0') && ((*unit)[i] == tolower((unsigned char)s[i]))) {
            i++;
        }

        if (s[i] == '\0') {
            return true;
        }
    }

    return false;
}

static int digits(const char ** s, int most) {   // how many, and past them; -1 for too many
    int n = 0;

    for ( ; isdigit((unsigned char)**s); (*s)++) {
        n++;
    }

    return (n > most) ? -1 : n;
}

static bool number_begins(const char ** s, bool negative, bool whole, int * count) {   // past it
    int before, after = 0;

    if (**s == '-') {
        if (!negative) {
            return false;
        }
        (*s)++;
    }
    before = digits(s, 7);

    if ((**s == '.') && !whole) {
        (*s)++;
        after = digits(s, 6);
    }
    *count = before + after;
    return (before >= 0) && (after >= 0);
}

static bool place_begins(const char * s) {
    for (int i = 0; i < 3; i++) {
        int n = digits(&s, 5);

        if (n < 0) {
            return false;
        }

        if ((*s == '\0') || (n == 0)) {
            return *s == '\0';
        }

        if (*s++ != '.') {
            return false;
        }
    }

    return false;   // a third point
}

static bool key_begins(const char * s) {
    int letter = tolower((unsigned char)*s);

    if ((letter < 'a') || (letter > 'g')) {
        return (digits(&s, 3) >= 0) && (*s == '\0');
    }
    s++;
    s += ((*s == '#') || (*s == 'b')) ? 1 : 0;
    s += (*s == '-') ? 1 : 0;
    return (digits(&s, 1) >= 0) && (*s == '\0');
}

bool synthlib_typed_may(tTypedKind kind, bool negative, const char * s) {
    int count;

    if (kind == eTypedPlace) {
        return place_begins(s);
    }

    if (kind == eTypedKey) {
        return key_begins(s);
    }

    if ((kind == eTypedPan) && ((*s == 'c') || (*s == 'C'))) {
        return s[1] == '\0';
    }

    if ((kind == eTypedDb) && negative && (strlen(s) > 1) && (strlen(s) <= 4) && (strncasecmp(s, "-inf", strlen(s)) == 0)) {
        return true;
    }

    if ((kind == eTypedRatio) && (strlen(s) > 0) && (strlen(s) <= 3) && (strncasecmp(s, "inf", strlen(s)) == 0)) {
        return true;
    }

    if (!number_begins(&s, negative, kind == eTypedWhole, &count)) {
        return false;
    }

    if (*s == '\0') {
        return true;
    }

    if (count == 0) {   // a unit of nothing
        return false;
    }
    s += (*s == ' ') ? 1 : 0;

    if ((kind == eTypedRatio) && (*s == ':')) {
        s++;
        s += (*s == ' ') ? 1 : 0;

        if ((*s != '\0') && (strlen(s) <= 3) && (strncasecmp(s, "inf", strlen(s)) == 0)) {
            return true;
        }
        return number_begins(&s, false, false, &count) && (*s == '\0');
    }
    return unit_begins(kind, s);
}

void synthlib_typing_aim(tTyping * t, tTypedKind kind, bool negative) {
    *t = (tTyping){
        .kind = kind, .negative = negative
    };
}

static bool starts(const tTyping * t, unsigned int codepoint) {   // a letter only where it is a key: the rest are the product's
    return ((codepoint >= '0') && (codepoint <= '9')) || (codepoint == '.') || (codepoint == '-') || ((t->kind == eTypedKey) && isalpha((int)codepoint));
}

bool synthlib_typing_char(tTyping * t, unsigned int codepoint) {
    size_t len = t->on ? strlen(t->text) : 0;
    char   next[sizeof(t->text)];

    if ((codepoint < 32) || (codepoint > 126) || (len + 1 >= sizeof(t->text)) || (!t->on && !starts(t, codepoint))) {
        return false;
    }
    memcpy(next, t->text, len);
    next[len]     = (char)codepoint;
    next[len + 1] = '\0';

    if (!synthlib_typed_may(t->kind, t->negative, next)) {
        return false;
    }
    memcpy(t->text, next, len + 2);
    t->on         = true;
    return true;
}

tTypingKey synthlib_typing_key(tTyping * t, int key) {
    size_t len = strlen(t->text);

    if ((key == GLFW_KEY_ENTER) || (key == GLFW_KEY_KP_ENTER) || (key == GLFW_KEY_ESCAPE)) {
        t->on = false;
        return (key == GLFW_KEY_ESCAPE) ? eTypingLeave : eTypingGive;
    }

    if ((key == GLFW_KEY_BACKSPACE) && (len > 0)) {
        t->text[len - 1] = '\0';
    }
    return eTypingGoesOn;
}
