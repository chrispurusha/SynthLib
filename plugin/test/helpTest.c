/*
 * SynthLib - checks of controlHelp.c: its patterns, and which words win.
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

#include <stdio.h>
#include <string.h>

#include "controlHelp.h"

static int gFailed;

static void check(const char * what, bool ok) {
    printf("  %-60s %s\n", what, ok ? "ok" : "FAILED");
    gFailed += ok ? 0 : 1;
}

int main(void) {
    static const tSynthLibHelp kOwn[] = {{"OSC #", "Cutoff", "own"}, {"ENV", "Attack", NULL}};
    const char *               filter = synthlib_help_find(NULL, 0, NULL, "FILTER ENV", "Attack");
    const char *               amp    = synthlib_help_find(NULL, 0, NULL, "AMP ENV", "Attack");

    printf("words for a control\n");
    check("case does not matter", synthlib_help_matches("Cutoff", "CUTOFF"));
    check("the whole text, not its start", !synthlib_help_matches("Cut", "Cutoff") && !synthlib_help_matches("Cutoff", "Cut"));
    check("a number", synthlib_help_matches("Osc #", "OSC 12") && !synthlib_help_matches("Osc #", "OSC ") && !synthlib_help_matches("Osc #", "OSC 1b"));
    check("anything", synthlib_help_matches("*env*", "Filter Env 2") && synthlib_help_matches("*", ""));
    check("the second of two", synthlib_help_matches("A|B*", "Bend") && !synthlib_help_matches("A|B", "C"));
    check("no pattern fits nothing", !synthlib_help_matches(NULL, "A"));
    check("the section decides", (filter != NULL) && (amp != NULL) && (strcmp(filter, amp) != 0));
    check("the page stands in for a section", synthlib_help_find(NULL, 0, "FILTER ENV", "", "Attack") == filter);
    check("the product's own first", strcmp(synthlib_help_find(kOwn, 2, NULL, "OSC 1", "Cutoff"), "own") == 0);
    check("a product can silence one", synthlib_help_find(kOwn, 2, NULL, "ENV", "Attack") == NULL);
    check("an arpeggiator is no EG", synthlib_help_find(NULL, 0, NULL, "ARPEGGIATOR", "Invert") == NULL);
    check("EG, EG 1 and AMP EG are", (synthlib_help_find(NULL, 0, NULL, "EG", "Invert") != NULL) && (synthlib_help_find(NULL, 0, NULL, "AMP EG", "Invert") != NULL) && (synthlib_help_find(NULL, 0, NULL, "EG 1", "Invert") != NULL));
    check("a sequencer is no EQ", synthlib_help_find(NULL, 0, NULL, "SEQUENCER", "High") == NULL);
    check("a filter envelope's Mode is not the filter's", synthlib_help_find(NULL, 0, NULL, "FILTER ENV", "Mode") == NULL);
    check("no label, no words", synthlib_help_find(NULL, 0, NULL, "FILTER", "") == NULL);
    check("a bar's button", (synthlib_help_button("< Prev") != NULL) && (synthlib_help_button("Banana") == NULL));
    printf(gFailed ? "FAILED\n" : "ALL PASSED\n");
    return gFailed;
}
