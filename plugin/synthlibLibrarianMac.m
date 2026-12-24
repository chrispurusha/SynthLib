/*
 * SynthLib - shared code for Chris Purusha's applications and plug-ins.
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
// Notes: Docs/code-notes/synthlibLibrarian.md - "// notes §k" refers there.

#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "synthlibLibrarianDraw.h"
#include "synthlibLibrarianModel.h"
#include "synthlibPanelView.h"
#include "synthlibUpdate.h"

static bool gLeaving;

static const tSynthLibPanel kPanel = {
    .canvasWidth  = SYNTHLIB_LIBRARIAN_W,
    .init         = librarian_draw_init,
    .frame        = librarian_draw_frame,
    .press        = librarian_draw_press,
    .release      = librarian_draw_release,
    .pointer      = librarian_draw_pointer,
    .scroll       = librarian_draw_scroll,
    .keepsPointer = librarian_draw_keeps_pointer,
    .dragTo       = librarian_draw_drag_to,
    .key          = librarian_draw_key,
};

void * synthlib_librarian_view_create(const tSynthLibLibrarianDesc * desc, const tSynthLibPluginDesc * plugin, void * inst) {
    static NSTimer * ticker;

    if (!librarian_init(desc, plugin, inst)) {
        return NULL;
    }

    if (ticker == nil) {    // its own, for a transfer goes on with the window closed; common modes, and with a menu open
        ticker = [NSTimer timerWithTimeInterval:0.02 repeats:YES block:^(NSTimer * timer) {
                      (void)timer;
                      librarian_tick();
                  }];
        [[NSRunLoop mainRunLoop] addTimer:ticker forMode:NSRunLoopCommonModes];
    }
    return synthlib_panel_view_create(&kPanel, NULL, SYNTHLIB_LIBRARIAN_W, SYNTHLIB_LIBRARIAN_H);
}

void synthlib_librarian_quit(void) {
    gLeaving = true;
    [NSApp terminate:nil];
}

static void leave_answered(int choice) {
    if (choice == 0) {
        synthlib_librarian_quit();
    }
}

bool synthlib_librarian_may_close(void) {
    char message[200];
    int  changes;

    if (gLeaving || (librarian_desc() == NULL)) {
        return true;
    }

    if ((librarian_step() == eLibrarianWriting) || (librarian_step() == eLibrarianVerifying)) {
        synthlib_update_native_dialog("Still writing", "The instrument is being written to. Quit when it has finished, or press Stop in the librarian first.", "OK", NULL,
                                      NULL, NULL);
        return false;
    }
    changes = librarian_changes();

    if (changes == 0) {
        return true;
    }
    snprintf(message, sizeof(message), "%d %s in the librarian not written to the %s will be lost.", changes, (changes == 1) ? "change" : "changes",
             librarian_desc()->store->instrument);
    synthlib_update_native_dialog("Quit without writing?", message, "Quit", "Cancel", NULL, leave_answered);
    return false;
}

// ---- questions, each later on the main thread, as synthlib_update_native_dialog's are

void synthlib_librarian_ask_name(const char * title, const char * name, uint32_t length, void (*done)(const char * name)) {
    NSString * heading = [NSString stringWithUTF8String:title];
    NSString * was     = [NSString stringWithUTF8String:name];

    dispatch_async(dispatch_get_main_queue(), ^{
        NSAlert *     alert = [[NSAlert alloc] init];
        NSTextField * field = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 260, 24)];

        field.stringValue          = was;
        alert.messageText          = heading;
        alert.informativeText      = [NSString stringWithFormat:@"Up to %u characters.", length];
        alert.accessoryView        = field;
        [alert addButtonWithTitle:@"Rename"];
        [alert addButtonWithTitle:@"Cancel"];
        alert.window.initialFirstResponder = field;

        if ([alert runModal] == NSAlertFirstButtonReturn) {
            NSData *   plain = [field.stringValue dataUsingEncoding:NSASCIIStringEncoding allowLossyConversion:YES];
            NSString * text  = [[NSString alloc] initWithData:plain encoding:NSASCIIStringEncoding];

            done([[text substringToIndex:MIN((NSUInteger)length, text.length)] UTF8String]);
        }
    });
}

void synthlib_librarian_ask_open(void (*done)(const char * path)) {
    dispatch_async(dispatch_get_main_queue(), ^{
        NSOpenPanel * panel = [NSOpenPanel openPanel];

        panel.message             = @"A .syx file whose sounds say where they go: a backup, or a file saved here.";
        panel.allowedContentTypes = @[[UTType typeWithFilenameExtension:@"syx"]];

        if ([panel runModal] == NSModalResponseOK) {
            done(panel.URL.path.fileSystemRepresentation);
        }
    });
}

void synthlib_librarian_ask_save(const char * suggestion, void (*done)(const char * path)) {
    NSString * name = [NSString stringWithFormat:@"%s.syx", suggestion];

    dispatch_async(dispatch_get_main_queue(), ^{
        NSSavePanel * panel = [NSSavePanel savePanel];

        panel.message              = @"The sounds chosen, or with one or none chosen every sound that has been read.";
        panel.nameFieldStringValue = name;

        if ([panel runModal] == NSModalResponseOK) {
            done(panel.URL.path.fileSystemRepresentation);
        }
    });
}
