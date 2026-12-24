/*
 * SynthLib - checks what is typed over a dial.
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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <GLFW/glfw3.h>

#include "typedValue.h"

static int gBad;

static void check(bool ok, const char * what) {
    if (!ok) {
        printf("  NOT: %s\n", what);
        gBad++;
    }
}

static bool near(double a, double b) {
    return fabs(a - b) < 1e-4;
}

static void percent(void * u, double at, char * out, size_t len) {
    (void)u;
    snprintf(out, len, "%.1f %%", 100.0 * at);
}

static void decibels(void * u, double at, char * out, size_t len) {
    (void)u;

    if (at <= 0.0) {
        snprintf(out, len, "-inf dB");
    } else {
        snprintf(out, len, "%.1f dB", -60.0 + 66.0 * at);
    }
}

static void hertz(void * u, double at, char * out, size_t len) {
    double hz = 20.0 * pow(1000.0, at);

    (void)u;
    snprintf(out, len, (hz >= 1000.0) ? "%.2f kHz" : "%.0f Hz", (hz >= 1000.0) ? hz / 1000.0 : hz);
}

static void times(void * u, double at, char * out, size_t len) {
    double ms = 10000.0 * at * at;

    (void)u;
    snprintf(out, len, (ms >= 1000.0) ? "%.2f s" : "%.1f ms", (ms >= 1000.0) ? ms / 1000.0 : ms);
}

static void falling(void * u, double at, char * out, size_t len) {
    (void)u;
    snprintf(out, len, "%.0f", 100.0 - 100.0 * at);
}

static void raw(void * u, double at, char * out, size_t len) {   // a stepped dial, 64 its middle
    (void)u;
    snprintf(out, len, "%d", (int)lround(127.0 * at) - 64);
}

static void words(void * u, double at, char * out, size_t len) {
    (void)u;
    snprintf(out, len, "%s", (at < 0.5) ? "Saw" : "Square");
}

static double match(const char * text, double now, int steps, tTypedShow show) {
    double along;

    return synthlib_typed_match(text, now, steps, show, NULL, &along) ? along : -1.0;
}

int main(void) {
    tTypedNumber n;
    float        g;
    double       p;
    int          k, part[3];
    tTyping      t = {0};

    check(synthlib_typed_number(" 1.5 kHz", &n) && near(n.value, 1.5) && (strcmp(n.unit, "khz") == 0), "a number and its unit");
    check(synthlib_typed_number("-.5", &n) && near(n.value, -0.5), "a point first");
    check(synthlib_typed_number("-inf dB", &n) && n.least, "minus infinity");
    check(!synthlib_typed_number("-", &n) && !synthlib_typed_number("abc", &n) && !synthlib_typed_number("", &n) && !synthlib_typed_number("nan", &n), "no number");
    check(synthlib_typed_gain("-6", 6.0, &g) && near(g, 0.501187) && synthlib_typed_gain("40", 6.0, &g) && near(g, 1.995262) && synthlib_typed_gain("-inf", 6.0, &g) && (g == 0.0f), "decibels");
    check(synthlib_typed_pan("20L", &p) && near(p, -0.4) && synthlib_typed_pan("50 r", &p) && near(p, 1.0) && synthlib_typed_pan("C", &p) && near(p, 0.0) && synthlib_typed_pan("-25", &p) && near(p, -0.5), "a pan");
    check(synthlib_typed_key("C3", &k) && (k == 60) && synthlib_typed_key("f#-1", &k) && (k == 18) && synthlib_typed_key("Bb3", &k) && (k == 70) && synthlib_typed_key("64", &k) && (k == 64) && !synthlib_typed_key("H2", &k), "a key");
    check(synthlib_typed_ratio("4", &p) && near(p, 4.0) && synthlib_typed_ratio("4:1", &p) && near(p, 4.0) && synthlib_typed_ratio("1 : 4", &p) && near(p, 4.0) && synthlib_typed_ratio("inf:1", &p) && isinf(p) && !synthlib_typed_ratio("0", &p), "a ratio");
    check(synthlib_typed_place("5.2.1", part) && (part[0] == 5) && (part[1] == 2) && (part[2] == 1) && synthlib_typed_place("7", part) && (part[1] == -1) && !synthlib_typed_place("5.x", part), "a place");

    check(match("50", 0.0, 0, percent) == 0.5, "the middle of all that say it");
    check((match("0", 0.3, 0, percent) == 0.0) && (match("100", 0.3, 0, percent) == 1.0) && (match("250", 0.3, 0, percent) == 1.0), "the ends, and beyond");
    check(near(match("440", 0.0, 0, hertz), log(22.0) / log(1000.0)) || (fabs(match("440", 0.0, 0, hertz) - log(22.0) / log(1000.0)) < 2e-4), "440 Hz");
    check(fabs(match("2k", 0.0, 0, hertz) - log(100.0) / log(1000.0)) < 1e-3, "2 kHz typed over Hz");
    check(fabs(match("500", 0.1, 0, times) - sqrt(0.05)) < 1e-3, "ms, as it shows now");
    check(fabs(match("2", 0.9, 0, times) - sqrt(0.2)) < 1e-3, "s, as it shows now");
    check(fabs(match("250 ms", 0.9, 0, times) - sqrt(0.025)) < 1e-3, "ms over s");
    check(match("-inf", 0.5, 0, decibels) == 0.0, "-inf is the bottom");
    check(fabs(match("-6", 0.5, 0, decibels) - 54.0 / 66.0) < 1e-3, "dB");
    check(fabs(match("30", 0.5, 0, falling) - 0.7) < 1e-6, "one that falls");
    check(near(match("-10", 0.5, 127, raw), 54.0 / 127.0) && near(match("63", 0.5, 127, raw), 1.0), "one with steps");
    check(match("3", 0.0, 0, words) < 0.0, "one with no numbers");

    static const struct {
        tTypedKind   kind;
        bool         negative;
        const char * takes, * keeps;
    } kTyped[] = {
        {eTypedNumber, false, "a-1x.2.3k", "1.23"  }, {eTypedNumber, true,  "-1-2",   "-12" }, {eTypedWhole,  true,  "-1.5 k",    "-15 "   }, {eTypedPercent, false, "50db%%",   "50%"   },
        {eTypedDb,     true,  "-6hzdbb",   "-6db"  }, {eTypedDb,     true,  "-infx3", "-inf"}, {eTypedDb,     false, "-inf6",     "6"      }, {eTypedHz,      false, "2.5mskhz", "2.5khz"},
        {eTypedHz,     false, "440 dBHz",  "440 Hz"}, {eTypedTime,   false, "12kms",  "12ms"}, {eTypedPan,    true,  "-20rq",     "-20r"   }, {eTypedKey,     false, "Hf#x-1",   "f#-1"  },
        {eTypedKey,    false, "64a",       "64"    }, {eTypedRatio,  false, "4:1x",   "4:1" }, {eTypedRatio,  false, "1:infx",    "1:inf"  }, {eTypedPlace,   false, "5..2.1.x", "5.2.1" },
        {eTypedAny,    true,  "-3.5dhB",   "-3.5dB"}, {eTypedNumber, false, "e5",     "5"   }, {eTypedNumber, false, "123456789", "1234567"}
    };

    for (size_t i = 0; i < sizeof(kTyped) / sizeof(kTyped[0]); i++) {   // each character is taken or refused by itself
        synthlib_typing_aim(&t, kTyped[i].kind, kTyped[i].negative);

        for (const char * c = kTyped[i].takes; *c != '\0'; c++) {
            synthlib_typing_char(&t, (unsigned char)*c);
        }

        if (strcmp(t.text, kTyped[i].keeps) != 0) {
            printf("    %s gave %s, not %s\n", kTyped[i].takes, t.text, kTyped[i].keeps);
            check(false, "only what the field can hold is taken");
        }
    }

    synthlib_typing_aim(&t, eTypedHz, false);
    check(!synthlib_typing_char(&t, 'k') && !t.on, "a letter starts nothing");
    check(synthlib_typing_char(&t, '1') && synthlib_typing_char(&t, '2') && t.on, "typed");
    check((synthlib_typing_key(&t, GLFW_KEY_BACKSPACE) == eTypingGoesOn) && (strcmp(t.text, "1") == 0) && t.on, "one taken away");
    check((synthlib_typing_key(&t, GLFW_KEY_ENTER) == eTypingGive) && !t.on && (strcmp(t.text, "1") == 0), "given");
    check(synthlib_typing_char(&t, '7') && (strcmp(t.text, "7") == 0) && (synthlib_typing_key(&t, GLFW_KEY_ESCAPE) == eTypingLeave) && !t.on, "a new one, left");
    printf("typed values: %s\n", (gBad == 0) ? "good" : "BAD");
    return (gBad == 0) ? 0 : 1;
}
