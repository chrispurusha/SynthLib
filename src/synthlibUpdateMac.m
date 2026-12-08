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

#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>

#include "synthlibUpdate.h"

#define MAX_RELEASES       (30)
#define TIMEOUT_SECONDS    (10.0)

// notes §3 - GitHub's list of releases (newest first, prereleases included, drafts not shown to
// strangers); /releases/latest would skip prereleases and goes by creation date, not version
void synthlib_update_fetch(const char * repo, const char * userAgent, tSynthLibReleasesDone done) {
    NSString *            path    = [NSString stringWithFormat:@"https://api.github.com/repos/%s/releases?per_page=%d", repo, MAX_RELEASES];
    NSMutableURLRequest * request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:path]
                                                            cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                        timeoutInterval:TIMEOUT_SECONDS];

    [request setValue:@"application/vnd.github+json" forHTTPHeaderField:@"Accept"];
    [request setValue:@"2022-11-28" forHTTPHeaderField:@"X-GitHub-Api-Version"];
    [request setValue:[NSString stringWithUTF8String:userAgent] forHTTPHeaderField:@"User-Agent"];

    NSURLSessionDataTask * task = [[NSURLSession sharedSession] dataTaskWithRequest:request
                                                                  completionHandler:^(NSData * data, NSURLResponse * response, NSError * error) {
        static tSynthLibRelease releases[MAX_RELEASES];
        int                     count  = 0;
        NSInteger               status = [response isKindOfClass:[NSHTTPURLResponse class]] ? [(NSHTTPURLResponse *)response statusCode] : 0;

        if (error != nil) {
            done(NULL, 0, [[error localizedDescription] UTF8String]);
            return;
        }

        if (status != 200) {
            char text[64];

            snprintf(text, sizeof(text), "GitHub answered %ld.", (long)status);
            done(NULL, 0, text);
            return;
        }
        id      list   = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];

        if (![list isKindOfClass:[NSArray class]]) {
            done(NULL, 0, "GitHub's answer was not a list of releases.");
            return;
        }

        for (id item in (NSArray *)list) {
            if (![item isKindOfClass:[NSDictionary class]] || (count >= MAX_RELEASES)) {
                continue;
            }
            NSString * tag = item[@"tag_name"];
            NSString * url = item[@"html_url"];

            if (![tag isKindOfClass:[NSString class]] || ![url isKindOfClass:[NSString class]]) {
                continue;
            }
            tSynthLibRelease * r = &releases[count++];

            snprintf(r->tag, sizeof(r->tag), "%s", [tag UTF8String]);
            snprintf(r->url, sizeof(r->url), "%s", [url UTF8String]);
            r->prerelease = [item[@"prerelease"] respondsToSelector:@selector(boolValue)] && [item[@"prerelease"] boolValue];
            r->draft      = [item[@"draft"] respondsToSelector:@selector(boolValue)] && [item[@"draft"] boolValue];
            r->published  = 0;

            NSString * published = item[@"published_at"];   // "2026-12-03T09:39:37Z", UTC

            if ([published isKindOfClass:[NSString class]]) {
                struct tm when = {0};

                if (strptime([published UTF8String], "%Y-%m-%dT%H:%M:%SZ", &when) != NULL) {
                    r->published = (long)timegm(&when);
                }
            }
        }
        done(releases, count, NULL);
    }];

    [task resume];
}

// Only https: a page on GitHub, never a scheme a reply could slip in
void synthlib_open_url(const char * url) {
    if ((url == NULL) || (strncmp(url, "https://", 8) != 0)) {
        return;
    }
    NSURL * target = [NSURL URLWithString:[NSString stringWithUTF8String:url]];

    if (target != nil) {
        [[NSWorkspace sharedWorkspace] openURL:target];
    }
}
