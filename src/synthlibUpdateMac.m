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
#include <CommonCrypto/CommonDigest.h>
#include <limits.h>
#include <unistd.h>

#include "synthlibUpdate.h"
#include "synthlibGlobals.h"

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
            char text[128];

            if ((status == 403) || (status == 429)) {
                synthlib_update_limit_text([[(NSHTTPURLResponse *)response valueForHTTPHeaderField:@"x-ratelimit-reset"] integerValue], text, sizeof(text));
            } else {
                snprintf(text, sizeof(text), "GitHub answered %ld.", (long)status);
            }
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

            r->assetUrl[0]    = '\0';
            r->assetSha256[0] = '\0';
            r->assetBytes     = 0;

            // notes §6 - the release's .dmg, with the SHA-256 GitHub computed when it was uploaded; or §11's plain .zip
            for (id asset in ([item[@"assets"] isKindOfClass:[NSArray class]] ? item[@"assets"] : @[])) {
                if (![asset isKindOfClass:[NSDictionary class]]) {
                    continue;
                }
                NSString * name   = asset[@"name"];
                NSString * link   = asset[@"browser_download_url"];
                NSString * digest = asset[@"digest"];

                if (![name isKindOfClass:[NSString class]] || ![link isKindOfClass:[NSString class]]) {
                    continue;
                }
                bool       image  = [name hasSuffix:@".dmg"];

                if (!image && ((r->assetUrl[0] != '\0') || !synthlib_update_is_plain_zip(r->tag, [link UTF8String]))) {
                    continue;
                }
                r->assetSha256[0] = '\0';
                snprintf(r->assetUrl, sizeof(r->assetUrl), "%s", [link UTF8String]);

                if ([digest isKindOfClass:[NSString class]] && [digest hasPrefix:@"sha256:"] && ([digest length] == 71)) {
                    snprintf(r->assetSha256, sizeof(r->assetSha256), "%s", [[digest substringFromIndex:7] UTF8String]);
                }
                r->assetBytes = [asset[@"size"] respondsToSelector:@selector(longValue)] ? [asset[@"size"] longValue] : 0;

                if (image) {
                    break;
                }
            }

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

// ---- notes §6: Download and Install ---------------------------------------------------------------------------

#define DOWNLOAD_TIMEOUT_SECONDS    (60.0)
#define ADMIN_CANCELLED             (-128)

static char sRelaunchPath[PATH_MAX];
static char sTestRoot[PATH_MAX];
static NSURLSessionTask * sDownload;       // notes §10 - under @synchronized on the application

void synthlib_update_set_test_root(const char * root) {
    snprintf(sTestRoot, sizeof(sTestRoot), "%s", (root != NULL) ? root : "");
}

bool synthlib_update_can_install(void) {
    return true;
}

static NSString * shell_quoted(NSString * text) {
    return [NSString stringWithFormat:@"'%@'", [text stringByReplacingOccurrencesOfString:@"'" withString:@"'\\''"]];
}

static bool file_sha256(NSString * path, char hex[65]) {
    FILE *        file = fopen([path fileSystemRepresentation], "rb");
    CC_SHA256_CTX context;
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    static unsigned char buffer[1 << 16];
    size_t        got;

    if (file == NULL) {
        return false;
    }
    CC_SHA256_Init(&context);

    while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        CC_SHA256_Update(&context, buffer, (CC_LONG)got);
    }
    fclose(file);
    CC_SHA256_Final(digest, &context);

    for (int i = 0; i < CC_SHA256_DIGEST_LENGTH; i++) {
        snprintf(hex + (2 * i), 3, "%02x", digest[i]);
    }
    return true;
}

static int run_tool(NSString * tool, NSArray<NSString *> * arguments) {
    NSTask * task = [[NSTask alloc] init];

    [task setExecutableURL:[NSURL fileURLWithPath:tool]];
    [task setArguments:arguments];
    [task setStandardOutput:[NSFileHandle fileHandleWithNullDevice]];
    [task setStandardError:[NSFileHandle fileHandleWithNullDevice]];

    if (![task launchAndReturnError:nil]) {
        return -1;
    }
    [task waitUntilExit];
    return [task terminationStatus];
}

// notes §6, §8 - a test: every folder under it; nil for the real ones
static NSString * test_root(void) {
    const char * root = (sTestRoot[0] != '\0') ? sTestRoot : getenv("SYNTHLIB_UPDATE_ROOT");

    return ((root != NULL) && (root[0] != '\0')) ? [NSString stringWithUTF8String:root] : nil;
}

static NSString * home_folder(void) {
    NSString * base = test_root();

    return (base != nil) ? [base stringByAppendingPathComponent:@"home"] : NSHomeDirectory();
}

// notes §11 - the User Library the newest Live was told to use, or the usual one; nil when there is none
static NSString * live_library(void) {
    NSFileManager * files  = [NSFileManager defaultManager];
    NSString *      prefs  = [home_folder() stringByAppendingPathComponent:@"Library/Preferences/Ableton"];
    NSString *      usual  = [home_folder() stringByAppendingPathComponent:@"Music/Ableton/User Library"];
    NSString *      newest = nil;
    NSDate *        when   = nil;
    BOOL            folder = NO;

    for (NSString * live in [files contentsOfDirectoryAtPath:prefs error:nil]) {
        NSString * file = [[prefs stringByAppendingPathComponent:live] stringByAppendingPathComponent:@"Library.cfg"];
        NSDate *   date = [[files attributesOfItemAtPath:file error:nil] fileModificationDate];

        if ((date != nil) && ((when == nil) || ([date compare:when] == NSOrderedDescending))) {
            newest = file;
            when   = date;
        }
    }

    if (newest != nil) {
        NSXMLDocument * config = [[NSXMLDocument alloc] initWithContentsOfURL:[NSURL fileURLWithPath:newest] options:0 error:nil];
        NSString *      path   = [[[config nodesForXPath:@"//UserLibrary/LibraryProject/ProjectPath/@Value" error:nil] firstObject] stringValue];
        NSString *      name   = [[[config nodesForXPath:@"//UserLibrary/LibraryProject/ProjectName/@Value" error:nil] firstObject] stringValue];
        NSString *      chosen = [path isAbsolutePath] && ([name length] > 0) ? [path stringByAppendingPathComponent:name] : nil;

        // A test stays under its root, whatever the file says
        if ((chosen != nil) && ((test_root() == nil) || [chosen hasPrefix:test_root()]) && [files fileExistsAtPath:chosen isDirectory:&folder] && folder) {
            return chosen;
        }
    }
    return ([files fileExistsAtPath:usual isDirectory:&folder] && folder) ? usual : nil;
}

static bool is_live_script(NSString * name) {
    return [name hasSuffix:@SYNTHLIB_LIVE_SCRIPT];
}

// What it is called on the disk: a Live script is a folder with no extension
static NSString * disk_name(NSString * name) {
    return is_live_script(name) ? [name stringByDeletingPathExtension] : name;
}

// Where bundles of this kind go: everyone's folder, then the account's own
static NSArray<NSString *> * folders_for(NSString * name) {
    NSString * ext    = [name pathExtension];
    NSString * base   = test_root();
    NSString * shared = nil;
    NSString * own    = nil;

    if ([ext isEqualToString:@"app"]) {
        shared = @"/Applications";
        own    = @"Applications";
    } else if ([ext isEqualToString:@"vst3"]) {
        shared = @"/Library/Audio/Plug-Ins/VST3";
        own    = @"Library/Audio/Plug-Ins/VST3";
    } else if ([ext isEqualToString:@"component"]) {
        shared = @"/Library/Audio/Plug-Ins/Components";
        own    = @"Library/Audio/Plug-Ins/Components";
    } else if (is_live_script(name)) {
        NSString * library = live_library();

        return (library != nil) ? @[[library stringByAppendingPathComponent:@"Remote Scripts"]] : @[];
    } else {
        return @[];
    }
    return @[(base != nil) ? [base stringByAppendingPathComponent:shared] : shared, [home_folder() stringByAppendingPathComponent:own]];
}

// notes §6 - where a bundle of this name is installed here: the running application, the application folders,
// the system and user plug-in folders
static NSArray<NSString *> * installed_copies(NSString * name, bool replaceRunning) {
    NSMutableArray<NSString *> * found   = [NSMutableArray array];
    NSString *                   running = [[NSBundle mainBundle] bundlePath];

    if (replaceRunning && (test_root() == nil) && [[name pathExtension] isEqualToString:@"app"] && [[running lastPathComponent] isEqualToString:name]
        && ![running hasPrefix:@"/Volumes/"]) {   // not one run from a disk image
        [found addObject:[running stringByResolvingSymlinksInPath]];
    }

    for (NSString * folder in folders_for(name)) {
        NSString * path = [[folder stringByAppendingPathComponent:disk_name(name)] stringByResolvingSymlinksInPath];

        if ([[NSFileManager defaultManager] fileExistsAtPath:path] && ![found containsObject:path]) {
            [found addObject:path];
        }
    }
    return found;
}

static bool writable(NSString * path) {
    NSString * folder = [path stringByDeletingLastPathComponent];
    bool       there  = [[NSFileManager defaultManager] fileExistsAtPath:path];

    if (there && (access([path fileSystemRepresentation], W_OK) != 0)) {
        return false;
    }

    // A folder not made yet is made in the nearest one that is there
    while (([folder length] > 1) && ![[NSFileManager defaultManager] fileExistsAtPath:folder]) {
        folder = [folder stringByDeletingLastPathComponent];
    }
    return access([folder fileSystemRepresentation], W_OK) == 0;
}

// The swap, one bundle at a time: a copy beside it, then two renames, so a failure leaves the old one in place
static NSString * swap_script(NSArray<NSArray<NSString *> *> * plan, bool admin) {
    NSMutableString * script     = [NSMutableString string];
    bool              components = false;

    for (NSArray<NSString *> * step in plan) {
        NSString * from = shell_quoted(step[0]);
        NSString * to   = shell_quoted(step[1]);
        NSString * fresh = shell_quoted([step[1] stringByAppendingString:@".update-new"]);
        NSString * old   = shell_quoted([step[1] stringByAppendingString:@".update-old"]);

        [script appendFormat:@"mkdir -p %@ || exit 1\n", shell_quoted([step[1] stringByDeletingLastPathComponent])];
        [script appendFormat:@"rm -rf %@ %@ || exit 1\n", fresh, old];
        [script appendFormat:@"/usr/bin/ditto %@ %@ || exit 1\n", from, fresh];
        [script appendFormat:@"/usr/bin/xattr -dr com.apple.quarantine %@ 2>/dev/null\n", fresh];

        if (admin) {    // as root, so give it back to the person installing, as their own install would be
            [script appendFormat:@"/usr/sbin/chown -R %u %@\n", (unsigned)getuid(), fresh];
        }
        [script appendFormat:@"[ ! -e %@ ] || mv %@ %@ || exit 1\n", to, to, old];
        [script appendFormat:@"mv %@ %@ || { [ ! -e %@ ] || mv %@ %@; exit 1; }\n", fresh, to, old, old, to];
        [script appendFormat:@"rm -rf %@\n", old];
        components = components || [step[1] hasSuffix:@".component"];
    }

    if (components) {   // as do-plugin does: an Audio Unit host sees a replaced bundle only after a rescan
        if (test_root() == nil) {
            [script appendString:@"/usr/bin/killall -9 AudioComponentRegistrar 2>/dev/null\n"];
        }
    }
    [script appendString:@"exit 0\n"];
    return script;
}

// notes §6 - a folder this account cannot write (Components after a macOS upgrade): macOS asks for the password
static NSString * run_as_admin(NSString * script, bool * cancelled) {
    if (test_root() != nil) {        // a test never asks
        return @"a test may not ask for a password";
    }
    NSString * escaped = [[[script stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"]
                           stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""]
                          stringByReplacingOccurrencesOfString:@"\n" withString:@"\\n"];
    NSString * source = [NSString stringWithFormat:@"do shell script \"%@\" with administrator privileges", escaped];
    __block NSString * failure = nil;
    __block bool       userCancelled = false;

    dispatch_sync(dispatch_get_main_queue(), ^{   // NSAppleScript belongs on the main thread
        NSDictionary * error  = nil;
        NSAppleScript * apple = [[NSAppleScript alloc] initWithSource:source];

        if ([apple executeAndReturnError:&error] == nil) {
            userCancelled = ([error[NSAppleScriptErrorNumber] intValue] == ADMIN_CANCELLED);
            failure       = [error[NSAppleScriptErrorMessage] isKindOfClass:[NSString class]] ? error[NSAppleScriptErrorMessage] : @"the install script failed";
        }
    });
    *cancelled = userCancelled;
    return failure;
}

// The download's files, in a folder: a disk image is mounted there and a zip unpacked
static bool open_download(NSString * file, NSString * folder) {
    if ([[file pathExtension] isEqualToString:@"zip"]) {
        return run_tool(@"/usr/bin/ditto", @[@"-xk", file, folder]) == 0;
    }
    return run_tool(@"/usr/bin/hdiutil", @[@"attach", @"-readonly", @"-nobrowse", @"-noautoopen", @"-mountpoint", folder, file]) == 0;
}

static void close_download(NSString * file, NSString * folder) {
    if (![[file pathExtension] isEqualToString:@"zip"]) {    // what a zip held goes with the work folder
        run_tool(@"/usr/bin/hdiutil", @[@"detach", folder, @"-force"]);
    }
}

// chosen: the bundles to install, or nil for whatever is installed already
static void install_from(NSString * dmg, NSString * work, NSArray<NSString *> * chosen, bool replaceRunning, tSynthLibInstallDone done) {
    NSString *                          mount   = [work stringByAppendingPathComponent:@"mount"];
    NSFileManager *                     files   = [NSFileManager defaultManager];
    NSMutableArray<NSArray<NSString *> *> * plan = [NSMutableArray array];
    NSMutableArray<NSString *> *        names   = [NSMutableArray array];
    bool                                admin   = false;
    bool                                relaunch = false;
    bool                                plugins  = false;
    NSString *                          running = [[[NSBundle mainBundle] bundlePath] stringByResolvingSymlinksInPath];
    char                                message[512];

    [files createDirectoryAtPath:mount withIntermediateDirectories:YES attributes:nil error:nil];

    if (!open_download(dmg, mount)) {
        done(false, false, "The download would not open.");
        return;
    }

    for (NSString * found in [files contentsOfDirectoryAtPath:mount error:nil]) {
        NSString * script = [found stringByAppendingString:@SYNTHLIB_LIVE_SCRIPT];
        NSString * name   = [chosen containsObject:script] ? script : found;
        NSString * ext    = [name pathExtension];

        if (!is_live_script(name) && ![ext isEqualToString:@"app"] && ![ext isEqualToString:@"vst3"] && ![ext isEqualToString:@"component"]) {
            continue;
        }
        NSArray<NSString *> * targets = installed_copies(name, replaceRunning);

        if (chosen != nil) {
            if (![chosen containsObject:name]) {
                continue;
            }

            if ([targets count] == 0) {
                NSString * folder = [folders_for(name) firstObject];

                if (folder == nil) {
                    close_download(dmg, mount);
                    done(false, false, "Ableton Live's User Library was not found. Start Live once, then try again.");
                    return;
                }
                targets = @[[folder stringByAppendingPathComponent:disk_name(name)]];
            }
        }

        for (NSString * target in targets) {
            [plan addObject:@[[mount stringByAppendingPathComponent:found], target]];
            admin    = admin || !writable(target);
            plugins  = plugins || ![ext isEqualToString:@"app"];
            relaunch = relaunch || [target isEqualToString:running];

            if (![names containsObject:found]) {
                [names addObject:found];
            }
        }
    }

    if ([plan count] == 0) {
        close_download(dmg, mount);
        done(false, false, (chosen != nil) ? "This release does not hold what was asked for."
             : "Nothing from this release is installed on this Mac, so there was nothing to replace.");
        return;
    }
    NSString * script  = swap_script(plan, admin);
    NSString * failure = nil;
    bool       cancelled = false;

    if (admin) {
        failure = run_as_admin(script, &cancelled);
    } else if (run_tool(@"/bin/sh", @[@"-c", script]) != 0) {
        failure = @"copying into place failed";
    }
    close_download(dmg, mount);

    if (cancelled) {
        done(false, false, "Installing needs an administrator's password here, and none was given. Nothing was changed.");
        return;
    }

    if (failure != nil) {
        snprintf(message, sizeof(message), "The update could not be installed (%s).", [failure UTF8String]);
        done(false, false, message);
        return;
    }

    if (relaunch) {
        snprintf(sRelaunchPath, sizeof(sRelaunchPath), "%s", [running fileSystemRepresentation]);
    }
    snprintf(message, sizeof(message), "Installed %s. %s", [[names componentsJoinedByString:@", "] UTF8String],
             relaunch ? "Relaunch to use the new version." : ((chosen != nil) && !plugins) ? "" : "Restart any program using it, such as your DAW, to use the new version.");
    done(true, relaunch, message);
}

static void set_download(NSURLSessionTask * task) {
    @synchronized ([NSFileManager defaultManager]) {
        sDownload = task;
    }
}

double synthlib_update_progress(void) {
    @synchronized ([NSFileManager defaultManager]) {
        return (sDownload != nil) ? [[sDownload progress] fractionCompleted] : -1.0;
    }
}

static bool matches(NSString * file, NSString * expected) {
    char got[65] = "";

    return file_sha256(file, got) && [expected isEqualToString:[NSString stringWithUTF8String:got]];
}

// keep: a folder for the checked download, or nil
static void fetch_and_install(const char * repo, const char * dmgUrl, const char * sha256, const char * userAgent, NSString * keep,
                              NSArray<NSString *> * chosen, bool replaceRunning, tSynthLibInstallDone done) {
    char prefix[200];

    snprintf(prefix, sizeof(prefix), "https://github.com/%s/releases/download/", repo);

    // Only this repository's own release files, and only with a digest to check them against
    if ((dmgUrl == NULL) || (strncmp(dmgUrl, prefix, strlen(prefix)) != 0) || (sha256 == NULL) || (strlen(sha256) != 64)
        || (strspn(sha256, "0123456789abcdefABCDEF") != 64)) {
        done(false, false, "This release has no download that can be checked, so it cannot be installed from here.");
        return;
    }
    NSString *            expected = [[NSString stringWithUTF8String:sha256] lowercaseString];
    NSString *            work     = [NSTemporaryDirectory() stringByAppendingPathComponent:[[NSUUID UUID] UUIDString]];
    NSString *            type     = (strcmp(dmgUrl + strlen(dmgUrl) - 4, ".zip") == 0) ? @"zip" : @"dmg";
    NSString *            kept     = [keep stringByAppendingPathComponent:[expected stringByAppendingPathExtension:type]];
    NSFileManager *       files    = [NSFileManager defaultManager];
    NSMutableURLRequest * request  = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithUTF8String:dmgUrl]]
                                                             cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                         timeoutInterval:DOWNLOAD_TIMEOUT_SECONDS];

    [request setValue:[NSString stringWithUTF8String:userAgent] forHTTPHeaderField:@"User-Agent"];
    [files createDirectoryAtPath:work withIntermediateDirectories:YES attributes:nil error:nil];

    NSURLSessionDownloadTask * task = [[NSURLSession sharedSession] downloadTaskWithRequest:request
                                                                          completionHandler:^(NSURL * location, NSURLResponse * response, NSError * error) {
        NSInteger  status = [response isKindOfClass:[NSHTTPURLResponse class]] ? [(NSHTTPURLResponse *)response statusCode] : 0;
        NSString * dmg    = [work stringByAppendingPathComponent:[@"update" stringByAppendingPathExtension:type]];

        set_download(nil);

        if ((error != nil) || (status != 200) || (location == nil)) {
            char text[256];

            snprintf(text, sizeof(text), "The download failed (%s).",
                     (error != nil) ? [[error localizedDescription] UTF8String] : "GitHub did not send the file");
            [files removeItemAtPath:work error:nil];
            done(false, false, text);
            return;
        }
        // The downloaded file is deleted when this handler returns, so it moves first
        [files moveItemAtPath:[location path] toPath:dmg error:nil];

        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            if (!matches(dmg, expected)) {
                done(false, false, "The download does not match the checksum GitHub published for it, so it was not installed.");
            } else {
                NSString * from = dmg;

                if ((kept != nil) && [files createDirectoryAtPath:keep withIntermediateDirectories:YES attributes:nil error:nil]
                    && [files moveItemAtPath:dmg toPath:kept error:nil]) {
                    from = kept;
                }
                install_from(from, work, chosen, replaceRunning, done);
            }
            [files removeItemAtPath:work error:nil];
        });
    }];

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        if ((kept != nil) && [files fileExistsAtPath:kept]) {
            if (matches(kept, expected)) {      // checked again: it has been lying in a folder since
                install_from(kept, work, chosen, replaceRunning, done);
                [files removeItemAtPath:work error:nil];
                return;
            }
            [files removeItemAtPath:kept error:nil];
        }
        set_download(task);
        [task resume];
    });
}

void synthlib_update_install(const char * repo, const char * dmgUrl, const char * sha256, const char * userAgent, bool replaceRunning,
                             tSynthLibInstallDone done) {
    fetch_and_install(repo, dmgUrl, sha256, userAgent, nil, nil, replaceRunning, done);
}

// ---- notes §10: chosen bundles ----------------------------------------------------------------------------------

static NSArray<NSString *> * bundle_names(const char * const * bundles, int count) {
    NSMutableArray<NSString *> * names = [NSMutableArray array];

    for (int i = 0; i < count; i++) {
        NSString * name = [NSString stringWithUTF8String:bundles[i]];

        if (([name length] > 0) && [[name lastPathComponent] isEqualToString:name]) {    // a name, never a path
            [names addObject:name];
        }
    }
    return names;
}

void synthlib_update_install_bundles(const tSynthLibInstall * what, tSynthLibInstallDone done) {
    fetch_and_install(what->repo, what->assetUrl, what->sha256, what->userAgent,
                      (what->keepIn != NULL) ? [NSString stringWithUTF8String:what->keepIn] : nil,
                      bundle_names(what->bundles, what->count), false, done);
}

int synthlib_update_installed(const char * bundle, char paths[][SYNTHLIB_INSTALL_PATH], int max) {
    int count = 0;

    for (NSString * path in installed_copies([NSString stringWithUTF8String:bundle], false)) {
        if (count < max) {
            snprintf(paths[count++], SYNTHLIB_INSTALL_PATH, "%s", [path fileSystemRepresentation]);
        }
    }
    return count;
}

bool synthlib_update_has_place(const char * bundle) {
    return [folders_for([NSString stringWithUTF8String:bundle]) count] > 0;
}

// A free name in the Trash: "TiAlike.vst3", "TiAlike 2.vst3", ...
static NSString * trash_path(NSString * path) {
    NSString * trash = [home_folder() stringByAppendingPathComponent:@".Trash"];
    NSString * name  = [path lastPathComponent];
    NSString * to    = [trash stringByAppendingPathComponent:name];

    for (int n = 2; [[NSFileManager defaultManager] fileExistsAtPath:to]; n++) {
        to = [trash stringByAppendingPathComponent:[NSString stringWithFormat:@"%@ %d%s%@", [name stringByDeletingPathExtension], n,
                                                    ([[name pathExtension] length] > 0) ? "." : "", [name pathExtension]]];
    }
    return to;
}

void synthlib_update_remove_bundles(const char * const * bundles, int count, tSynthLibInstallDone done) {
    NSArray<NSString *> * names = bundle_names(bundles, count);

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        NSFileManager *   files     = [NSFileManager defaultManager];
        NSMutableString * script    = [NSMutableString string];
        bool              cancelled = false;
        int               found     = 0;
        bool              units     = false;
        NSString *        failure   = nil;

        for (NSString * name in names) {
            for (NSString * path in installed_copies(name, false)) {
                found++;
                units = units || [name hasSuffix:@".component"];

                if ((test_root() == nil) && [files trashItemAtURL:[NSURL fileURLWithPath:path] resultingItemURL:nil error:nil]) {
                    continue;
                }
                NSString * to = trash_path(path);

                if (test_root() != nil) {
                    [files createDirectoryAtPath:[to stringByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil error:nil];
                    failure = [files moveItemAtPath:path toPath:to error:nil] ? failure : @"a file could not be moved";
                } else {
                    [script appendFormat:@"mv -n %@ %@ || exit 1\n/usr/sbin/chown -R %u %@\n", shell_quoted(path), shell_quoted(to), (unsigned)getuid(), shell_quoted(to)];
                }
            }
        }

        if ([script length] > 0) {
            failure = run_as_admin([script stringByAppendingString:@"exit 0\n"], &cancelled);
        }

        if (units && (test_root() == nil)) {
            run_tool(@"/usr/bin/killall", @[@"-9", @"AudioComponentRegistrar"]);
        }

        if (cancelled) {
            done(false, false, "Removing needs an administrator's password here, and none was given.");
        } else if (failure != nil) {
            char message[256];

            snprintf(message, sizeof(message), "Not everything could be removed (%s).", [failure UTF8String]);
            done(false, false, message);
        } else {
            done(true, false, (found > 0) ? "Moved to the Trash." : "It was not installed.");
        }
    });
}

void synthlib_update_relaunch(void) {
    if (sRelaunchPath[0] == '\0') {
        return;
    }
    NSString * wait = [NSString stringWithFormat:@"while kill -0 %d 2>/dev/null; do sleep 0.2; done; /usr/bin/open %@",
                       (int)getpid(), shell_quoted([NSString stringWithUTF8String:sRelaunchPath])];
    NSTask *   task = [[NSTask alloc] init];

    [task setExecutableURL:[NSURL fileURLWithPath:@"/bin/sh"]];
    [task setArguments:@[@"-c", wait]];

    if ([task launchAndReturnError:nil]) {   // it outlives this process, and opens the new one once this has gone
        synthlib_request_quit();
    }
}

// ---- notes §7: the system's dialogs ----------------------------------------------------------------------------

void synthlib_update_native_dialog(const char * title, const char * message, const char * label0, const char * label1,
                                   const char * label2, void (*done)(int choice)) {
    NSString * heading = [NSString stringWithUTF8String:(title != NULL) ? title : ""];
    NSString * text    = [NSString stringWithUTF8String:(message != NULL) ? message : ""];
    NSMutableArray<NSString *> * labels = [NSMutableArray array];

    if (label0 != NULL) {
        [labels addObject:[NSString stringWithUTF8String:label0]];
    }
    if (label1 != NULL) {
        [labels addObject:[NSString stringWithUTF8String:label1]];
    }
    if (label2 != NULL) {
        [labels addObject:[NSString stringWithUTF8String:label2]];
    }

    // Later, on the main thread: never from inside the frame or click that asked
    dispatch_async(dispatch_get_main_queue(), ^{
        NSAlert * alert = [[NSAlert alloc] init];

        [alert setMessageText:heading];
        [alert setInformativeText:text];

        for (NSString * label in labels) {
            [alert addButtonWithTitle:label];
        }
        NSModalResponse response = [alert runModal];
        int             choice   = (int)(response - NSAlertFirstButtonReturn);

        if (done != NULL) {
            done(((choice >= 0) && (choice < (int)[labels count])) ? choice : -1);
        }
    });
}
