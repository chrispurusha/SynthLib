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
// Notes: Docs/code-notes/fileBrowser.cpp.md - "// notes §k" refers there.

#define GL_SILENCE_DEPRECATION    1
// GLFW here is for its KEY CONSTANTS only — no GLFW function is called, so this links into
// a build with no GLFW library. get_time_ms() replaced the one call that was (glfwGetTime).
#include <GLFW/glfw3.h>

#include "utils.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

#include "synthlibDefs.h"
#include "geometry.h"
#include "utilsGraphics.h"
#include "synthlibHost.h"
#include "synthlibGlobals.h"
#include "fileBrowser.h"

namespace fs = std::filesystem;

namespace
{

struct tFileBrowserEntry {
    std::string name;
    bool        isDir;
};

// notes §1
struct tSidebarItem {
    std::string label;
    std::string path;    // Empty for a section header — headers aren't clickable.
    bool        isHeader;
};

struct tFileBrowserState {
    bool                           active              = false;
    tFileBrowserMode               mode                = fileBrowserModeOpenFile;
    tFileBrowserCallback           callback            = nullptr;
    std::string                    title;
    std::string                    currentDir;
    std::vector<tFileBrowserEntry> entries;
    bool                           accessDenied        = false; // the listing failed for want of permission - notes §1a
    std::vector<tSidebarItem>      sidebar;
    int32_t                        selectedIndex       = -1;
    double                         scrollOffset        = 0.0;
    double                         sidebarScroll       = 0.0;   // notes §6: the sidebar's first row shown
    bool                           sidebarDragging     = false; // its scrollbar, not the list's, is being dragged
    char                           filenameBuffer[512] = {0};
    uint32_t                       filenameCursor      = 0;
    bool                           filenameFocused     = false; // Only accepts keyboard input / shows a cursor once clicked
    bool                           overwriteArmed      = false; // Save mode: first click on an existing name arms a second confirm
    tRectangle                     panelRect           = {};
    bool                           closePressed        = false;
    bool                           cancelPressed       = false;
    bool                           confirmPressed      = false;
    int32_t                        lastClickedRow      = -1;  // Double-click detection - tracked across all row
    double                         lastClickTime       = 0.0; // kinds/modes, since selectedIndex only applies in Open mode
};

tFileBrowserState                    sState;
std::string                          sLastDirectory;
tFileBrowserDirectoryChangedCallback sDirectoryChangedCallback = nullptr;
tFileBrowserStartDirectoryProvider   sStartDirectoryProvider   = nullptr;
tFileBrowserFilter                   sFilter                   = nullptr;

const double                         kRowHeight                = STANDARD_TEXT_HEIGHT + 8.0;
const int                            kMaxVisibleRows           = 12;
const int                            kMinVisibleRows           = 4;
// AS MANY ROWS AS THE WINDOW HOLDS, up to 12, set when the browser opens. The applications' windows take all 12;
// a plug-in's editor can be far shorter (Pulse2Alike's is 300 logical units), and a fixed 12 ran off its bottom.
int                                  sVisibleRows              = kMaxVisibleRows;
const double                         kSidebarWidth             = 150.0;
const double                         kMaxPanelWidth            = 730.0;
const double                         kMinPanelWidth            = 420.0;
const double                         kPanelEdge                = 8.0;
// AS WIDE AS THE WINDOW HOLDS, up to 730, set when the browser opens - as the rows are: a plug-in's editor can be narrower.
double                               sPanelWidth               = kMaxPanelWidth;

double panel_height(void) {
    return 60.0 + (kRowHeight * sVisibleRows) + 70.0;
}

// X origin every content-area element (path label, listing, filename field) hangs off — the
// sidebar occupies the strip to its left.
double content_x(void) {
    return sState.panelRect.coord.x + kSidebarWidth + 10.0;
}

// render_text() doesn't clip to its rectangle — a name wider than the row it's drawn in just
// overruns whatever's to its right (this is how the sidebar's longer volume/app names were
// bleeding into the file list). Shortens from the end with an ellipsis until it fits maxWidth.
std::string truncate_to_width(const std::string &text, double maxWidth) {
    if (get_text_width(text.c_str(), STANDARD_TEXT_HEIGHT, eNoCache) <= maxWidth) {
        return text;
    }
    std::string truncated = text;

    while (!truncated.empty()) {
        truncated.pop_back();
        std::string withEllipsis = truncated + "...";

        if (get_text_width(withEllipsis.c_str(), STANDARD_TEXT_HEIGHT, eNoCache) <= maxWidth) {
            return withEllipsis;
        }
    }
    return "...";
}

std::string default_start_directory(void) {
    const char *    home = getenv("HOME");

    if (home == nullptr) {
        home = getenv("USERPROFILE"); // Windows
    }

    if (home != nullptr) {
        return std::string(home);
    }
    std::error_code ec;
    fs::path        cwd  = fs::current_path(ec);

    return ec ? std::string(".") : cwd.string();
}

#ifdef _WIN32
// notes §8
std::string known_folder(const GUID &id) {
    PWSTR       wide = nullptr;
    std::string path;

    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &wide))) {
        char narrow[MAX_PATH * 2] = {0};

        if (WideCharToMultiByte(CP_ACP, 0, wide, -1, narrow, (int)sizeof(narrow), nullptr, nullptr) > 0) {
            path = narrow;
        }
    }
    CoTaskMemFree(wide);
    return path;
}

void add_places(void) {
    static const struct {
        const char * label;
        GUID         id;
    }     kFolders[] = {
        {"Desktop",   {0xB4BFCC3A, 0xDB2C, 0x424C, {0xB0, 0x29, 0x7F, 0xE9, 0x9A, 0x87, 0xC6, 0x41}}},
        {"Documents", {0xFDD39AD0, 0x238F, 0x46AF, {0xAD, 0xB4, 0x6C, 0x85, 0x48, 0x03, 0x69, 0xC7}}},
        {"Downloads", {0x374DE290, 0x123F, 0x4565, {0x91, 0x64, 0x39, 0xC4, 0x92, 0x5E, 0x46, 0x7B}}}, };
    DWORD drives     = GetLogicalDrives();

    for (const auto &folder : kFolders) {
        std::string path = known_folder(folder.id);

        if (!path.empty()) {
            sState.sidebar.push_back({folder.label, path, false});
        }
    }

    sState.sidebar.push_back({"Drives", "", true});

    for (int i = 0; i < 26; i++) {
        if ((drives & (1u << i)) != 0) {
            std::string drive = std::string(1, (char)('A' + i)) + ":";

            sState.sidebar.push_back({drive, drive + "\\", false});
        }
    }
}
#endif

void refresh_sidebar(void) {
    sState.sidebar.clear();

    std::string               home                  = default_start_directory();

    sState.sidebar.push_back({"Favorites", "", true});
    sState.sidebar.push_back({"Home", home, false});

#ifdef _WIN32
    add_places();
#else
    static const char *       kFavoriteSubfolders[] = {"Desktop", "Documents", "Downloads"};

    for (const char * sub : kFavoriteSubfolders) {
        std::error_code ec;
        std::string     path = home + "/" + sub;

        if (fs::exists(path, ec) && !ec) {
            sState.sidebar.push_back({sub, path, false});
        }
    }

    std::error_code           icloudEc;
    std::string               icloudPath            = home + "/Library/Mobile Documents/com~apple~CloudDocs";

    if (fs::exists(icloudPath, icloudEc) && !icloudEc) {
        sState.sidebar.push_back({"iCloud Drive", icloudPath, false});
    }
    sState.sidebar.push_back({"Locations", "", true});
#ifdef __linux__   // notes §10
    const char *              user                  = getenv("USER");
    std::string               mounts                = std::string("/media/") + ((user != nullptr) ? user : "");
    std::error_code           mediaEc;

    if (!fs::is_directory(mounts, mediaEc)) {
        mounts = "/run" + mounts;
    }
    sState.sidebar.push_back({"Computer", "/", false});
#else
    std::string               mounts                = "/Volumes";

    sState.sidebar.push_back({"Macintosh HD", "/", false});
#endif

    std::error_code           volEc;
    fs::directory_iterator    volIt(mounts, volEc);
    std::vector<tSidebarItem> volumes;

    if (!volEc) {
        for (const auto &entry : volIt) {
            std::error_code eqEc;

            if (fs::equivalent(entry.path(), "/", eqEc) && !eqEc) {
                continue; // Already listed as "Macintosh HD" above
            }
            std::string     name = entry.path().filename().string();

            if (name.empty() || (name[0] == '.')) {
                continue;
            }
            volumes.push_back({name, entry.path().string(), false});
        }
    }
    std::sort(volumes.begin(), volumes.end(), [](const tSidebarItem &a, const tSidebarItem &b) {
        return a.label < b.label;
    });

    for (const tSidebarItem &v : volumes) {
        sState.sidebar.push_back(v);
    }
#endif
}

void refresh_directory_listing(void) {
    sState.entries.clear();
    std::error_code        ec;
    fs::directory_iterator it(sState.currentDir, ec);

    sState.accessDenied = (ec == std::errc::operation_not_permitted) || (ec == std::errc::permission_denied);

    if (!ec) {
        for (const auto &entry : it) {
            std::error_code isDirEc;
            bool            isDir = entry.is_directory(isDirEc);
            std::string     name  = entry.path().filename().string();

            if (isDirEc || name.empty() || name[0] == '.') {
                continue;
            }

            if (!isDir && (sFilter != nullptr) && !sFilter(name.c_str())) {   // notes §7
                continue;
            }
            sState.entries.push_back({name, isDir});
        }
    }
    std::sort(sState.entries.begin(), sState.entries.end(), [](const tFileBrowserEntry &a, const tFileBrowserEntry &b) {
        if (a.isDir != b.isDir) {
            return a.isDir;
        }
        return a.name < b.name;
    });

    sState.selectedIndex  = -1;
    sState.scrollOffset   = 0.0;
    sState.overwriteArmed = false;
}

void navigate_to(const std::string &dir) {
    sState.currentDir = dir;
    refresh_directory_listing();
    synthlib_request_redraw();
}

void begin_browse(tFileBrowserMode mode, tFileBrowserCallback callback, const char * title, const char * defaultName) {
    sState.active          = true;
    sState.mode            = mode;
    sState.callback        = callback;
    sState.title           = (title != nullptr) ? title : "";

    // Asked afresh at every open, so a folder another process chose since is where this one starts.
    if (sStartDirectoryProvider != nullptr) {
        const char * start = sStartDirectoryProvider();

        if ((start != nullptr) && (start[0] != '\0') && fs::is_directory(fs::path(start))) {
            sLastDirectory = start;
        }
    }

    if (sLastDirectory.empty()) {
        sLastDirectory = default_start_directory();
    }
    sState.currentDir      = sLastDirectory;

    std::memset(sState.filenameBuffer, 0, sizeof(sState.filenameBuffer));
    sState.filenameFocused = false;

    if (defaultName != nullptr) {
        std::strncpy(sState.filenameBuffer, defaultName, sizeof(sState.filenameBuffer) - 1);
        sState.filenameCursor = (uint32_t)std::strlen(sState.filenameBuffer);
    } else {
        sState.filenameCursor = 0;
    }
    refresh_directory_listing();
    refresh_sidebar();

    double renderW = get_render_width() / gGlobalGuiScale;
    double renderH = get_render_height() / gGlobalGuiScale;
    int    fit     = (int)((renderH - 130.0 - 16.0) / kRowHeight);

    sVisibleRows           = std::max(kMinVisibleRows, std::min(kMaxVisibleRows, fit));
    sPanelWidth            = std::max(kMinPanelWidth, std::min(kMaxPanelWidth, renderW - (2.0 * kPanelEdge)));
    sState.panelRect       = (tRectangle){
        {
            (renderW - sPanelWidth) / 2.0, (renderH - panel_height()) / 2.0
        }, {sPanelWidth, panel_height()}
    };

    synthlib_request_redraw();
}

void finish_browse(const char * resultPath) {
    tFileBrowserCallback callback = sState.callback;

    if (resultPath != nullptr) {
        sLastDirectory = sState.currentDir;

        if (sDirectoryChangedCallback != nullptr) {
            sDirectoryChangedCallback(sLastDirectory.c_str());
        }
    }
    sState.active   = false;
    sState.callback = nullptr;
    synthlib_request_redraw();

    if (callback != nullptr) {
        callback(resultPath);
    }
}

tRectangle list_area_rect(void) {
    return (tRectangle){
        {
            content_x(), sState.panelRect.coord.y + 60.0
        }, {sPanelWidth - kSidebarWidth - 20.0, kRowHeight * sVisibleRows}
    };
}

tRectangle sidebar_rect(void) {
    return (tRectangle){
        {
            sState.panelRect.coord.x + 10.0, sState.panelRect.coord.y + 60.0
        }, {kSidebarWidth - 10.0, kRowHeight * sVisibleRows}
    };
}

// notes §6: more places than rows - the sidebar scrolls, with a scrollbar of its own
bool sidebar_overflows(void) {
    return sState.sidebar.size() > (size_t)sVisibleRows;
}

double sidebar_scroll_limit(void) {
    return sidebar_overflows() ? (double)(sState.sidebar.size() - (size_t)sVisibleRows) : 0.0;
}

tRectangle sidebar_row_rect(int index) {
    tRectangle rect = sidebar_rect();

    return (tRectangle){
        {
            rect.coord.x, rect.coord.y + ((double)(index - (int)sState.sidebarScroll) * kRowHeight)
        }, {rect.size.w - (sidebar_overflows() ? LIST_SCROLLBAR_WIDTH : 0.0), kRowHeight}
    };
}

bool sidebar_row_shown(int index) {
    return (index >= (int)sState.sidebarScroll) && (index < (int)sState.sidebarScroll + sVisibleRows);
}

int32_t row_count_scrolled(void) {
    return (int32_t)((sState.entries.size() > (size_t)sVisibleRows) ? (sState.entries.size() - (size_t)sVisibleRows) : 0);
}

// notes §2
const double kButtonH = STANDARD_TEXT_HEIGHT;

double button_row_y(void) {
    return sState.panelRect.coord.y + panel_height() - 10.0 - kButtonH;
}

// notes §3
tRectangle button_rect(int fromRight, double y) {
    double w         = 64.0;
    double gap       = 8.0;
    double rightEdge = sState.panelRect.coord.x + sPanelWidth - 10.0 - (double)fromRight * (w + gap);

    return (tRectangle){
        {
            rightEdge - w, y
        }, {w, kButtonH}
    };
}

tRectangle up_button_rect(void) {
    return (tRectangle){
        {
            content_x(), sState.panelRect.coord.y + 30.0
        }, {36.0, kButtonH}
    };
}

// The shared close button's geometry, top left of the panel (utilsGraphics.h).
tRectangle close_button_rect(void) {
    return panel_close_button_rect(sState.panelRect);
}

tRectangle filename_field_rect(void) {
    double y = sState.panelRect.coord.y + panel_height() - 70.0;

    // kButtonH + 12.0, not + 6.0 — extra headroom below the text baseline so descenders (g, y, p)
    // aren't clipped by the field's own border (same margin graphics.cpp's Patch Notes editor uses
    // for the same reason).
    return (tRectangle){
        {
            content_x(), y
        }, {sPanelWidth - kSidebarWidth - 20.0, kButtonH + 12.0}
    };
}

// relativeX is the click's X position measured from the start of the text (i.e. already offset
// past the field's left padding) — finds the character boundary closest to that click.
uint32_t filename_cursor_from_click_x(double relativeX) {
    size_t len = std::strlen(sState.filenameBuffer);

    if (relativeX <= 0.0) {
        return 0;
    }

    for (size_t i = 0; i <= len; i++) {
        std::string prefix(sState.filenameBuffer, i);

        if (get_text_width(prefix.c_str(), STANDARD_TEXT_HEIGHT, eNoCache) >= relativeX) {
            return (uint32_t)i;
        }
    }

    return (uint32_t)len;
}

bool current_dir_confirmable(void) {
    return sState.mode == fileBrowserModeChooseFolder;
}

bool filename_confirmable(void) {
    return (sState.mode == fileBrowserModeSaveFile) && (sState.filenameBuffer[0] != '\0');
}

void insert_char_in_filename(char c) {
    size_t len = std::strlen(sState.filenameBuffer);

    if (len >= sizeof(sState.filenameBuffer) - 1) {
        return;
    }
    std::memmove(&sState.filenameBuffer[sState.filenameCursor + 1],
                 &sState.filenameBuffer[sState.filenameCursor],
                 len - sState.filenameCursor + 1);
    sState.filenameBuffer[sState.filenameCursor] = c;
    sState.filenameCursor++;
    sState.overwriteArmed                        = false;
}

void confirm_current(void) {
    if (sState.mode == fileBrowserModeChooseFolder) {
        finish_browse(sState.currentDir.c_str());
        return;
    }

    if (sState.mode == fileBrowserModeSaveFile) {
        if (sState.filenameBuffer[0] == '\0') {
            return;
        }
        fs::path target = fs::path(sState.currentDir) / sState.filenameBuffer;

        if (fs::exists(target) && !sState.overwriteArmed) {
            sState.overwriteArmed = true; // Confirm button becomes "Replace" — next click actually confirms
            synthlib_request_redraw();
            return;
        }
        finish_browse(target.string().c_str());
        return;
    }

    // fileBrowserModeOpenFile
    if ((sState.selectedIndex < 0) || (sState.selectedIndex >= (int32_t)sState.entries.size())) {
        return;
    }
    const tFileBrowserEntry &entry = sState.entries[(size_t)sState.selectedIndex];

    if (entry.isDir) {
        return;
    }
    fs::path                target = fs::path(sState.currentDir) / entry.name;
    finish_browse(target.string().c_str());
}

} // namespace

extern "C" {
void open_file_browser_read(tFileBrowserCallback callback) {
    begin_browse(fileBrowserModeOpenFile, callback, "Open File", nullptr);
}

void open_file_browser_write(tFileBrowserCallback callback, const char * defaultName) {
    begin_browse(fileBrowserModeSaveFile, callback, "Save File", (defaultName != nullptr) ? defaultName : "patch.pch2");
}

void open_file_browser_folder(tFileBrowserCallback callback, const char * title) {
    begin_browse(fileBrowserModeChooseFolder, callback, (title != nullptr) ? title : "Choose Folder", nullptr);
}

void set_file_browser_start_directory(const char * path) {
    if ((path != nullptr) && (path[0] != '\0')) {
        sLastDirectory = path;
    }
}

void set_file_browser_directory_changed_callback(tFileBrowserDirectoryChangedCallback callback) {
    sDirectoryChangedCallback = callback;
}

void set_file_browser_start_directory_provider(tFileBrowserStartDirectoryProvider provider) {
    sStartDirectoryProvider = provider;
}

void set_file_browser_filter(tFileBrowserFilter filter) {
    sFilter = filter;
}

bool file_browser_active(void) {
    return sState.active;
}

// notes §11
int file_browser_places(void) {
    refresh_sidebar();
    return (int)sState.sidebar.size();
}

const char * file_browser_place(int index, const char ** path) {
    *path = nullptr;

    if ((index < 0) || ((size_t)index >= sState.sidebar.size())) {
        return "";
    }
    const tSidebarItem &item = sState.sidebar[(size_t)index];

    *path = item.isHeader ? nullptr : item.path.c_str();
    return item.label.c_str();
}

// notes §4
void handle_file_browser_mouse_down(tCoord coord) {
    if (!sState.active) {
        return;
    }
    sState.closePressed    = within_rectangle(coord, close_button_rect());
    sState.cancelPressed   = within_rectangle(coord, draw_button_bounds(button_rect(1, button_row_y())));
    sState.confirmPressed  = within_rectangle(coord, draw_button_bounds(button_rect(0, button_row_y())));
    sState.sidebarDragging = sidebar_overflows()
                             && list_scrollbar_mouse_down(sidebar_rect(), (int32_t)sState.sidebar.size(), sVisibleRows, sState.sidebarScroll, coord);

    if (!sState.sidebarDragging) {
        list_scrollbar_mouse_down(list_area_rect(), (int32_t)sState.entries.size(), sVisibleRows, sState.scrollOffset, coord);
    }
    synthlib_request_redraw();
}

bool handle_file_browser_mouse_move(tCoord coord) {
    if (!sState.active || !list_scrollbar_dragging()) {
        return false;
    }

    if (sState.sidebarDragging) {
        sState.sidebarScroll = list_scrollbar_mouse_drag(coord);
    } else {
        sState.scrollOffset = list_scrollbar_mouse_drag(coord);
    }
    synthlib_request_redraw();
    return true;
}

bool handle_file_browser_click(tCoord coord) {
    if (!sState.active) {
        return false;
    }
    sState.closePressed    = false;
    sState.cancelPressed   = false;
    sState.confirmPressed  = false;

    if (list_scrollbar_dragging()) {
        list_scrollbar_mouse_up();
        sState.sidebarDragging = false;
        return true; // Swallow the release that ends a drag - not also a row click.
    }

    if (!within_rectangle(coord, sState.panelRect)) {
        return true; // Modal — swallow clicks outside without closing (matches other G2Alike popups)
    }
    // Clicking anywhere other than the filename field itself (handled below) takes focus away
    // from it — re-armed to true only if the click actually landed there.
    sState.filenameFocused = false;

    if (within_rectangle(coord, close_button_rect())) {
        finish_browse(nullptr);
        return true;
    }

    if (within_rectangle(coord, draw_button_bounds(up_button_rect()))) {
        fs::path parent = fs::path(sState.currentDir).parent_path();

        if (!parent.empty()) {
            navigate_to(parent.string());
        }
        return true;
    }

    if (within_rectangle(coord, sidebar_rect())) {
        for (size_t i = 0; i < sState.sidebar.size(); i++) {
            const tSidebarItem &item = sState.sidebar[i];

            if (item.isHeader || !sidebar_row_shown((int)i)) {
                continue;
            }

            if (within_rectangle(coord, sidebar_row_rect((int)i))) {
                navigate_to(item.path);
                break;
            }
        }

        return true;
    }
    tRectangle listRect        = list_area_rect();
    bool       hasScrollbar    = sState.entries.size() > (size_t)sVisibleRows;
    double     scrollbarStripX = listRect.coord.x + listRect.size.w - LIST_SCROLLBAR_WIDTH;

    if (within_rectangle(coord, listRect) && !(hasScrollbar && (coord.x >= scrollbarStripX))) {
        int32_t rowInView = (int32_t)((coord.y - listRect.coord.y) / kRowHeight);
        int32_t index     = rowInView + (int32_t)sState.scrollOffset;

        if ((index >= 0) && (index < (int32_t)sState.entries.size())) {
            const tFileBrowserEntry &entry        = sState.entries[(size_t)index];
            double                  now           = (get_time_ms() / 1000.0);
            bool                    isDoubleClick = (index == sState.lastClickedRow) && ((now - sState.lastClickTime) <= DOUBLE_CLICK_DELAY_SECS);

            sState.lastClickedRow = index;
            sState.lastClickTime  = now;

            if (entry.isDir) {
                fs::path next = fs::path(sState.currentDir) / entry.name;
                navigate_to(next.string());
            } else if (sState.mode == fileBrowserModeSaveFile) {
                std::strncpy(sState.filenameBuffer, entry.name.c_str(), sizeof(sState.filenameBuffer) - 1);
                sState.filenameCursor = (uint32_t)std::strlen(sState.filenameBuffer);
                sState.overwriteArmed = false;
                synthlib_request_redraw();

                if (isDoubleClick) {
                    confirm_current();
                }
            } else if (sState.mode == fileBrowserModeOpenFile) {
                sState.selectedIndex = index;
                synthlib_request_redraw();

                if (isDoubleClick) {
                    confirm_current();
                }
            }
        }
        return true;
    }

    if ((sState.mode == fileBrowserModeSaveFile) && within_rectangle(coord, filename_field_rect())) {
        tRectangle fieldRect = filename_field_rect();

        sState.filenameFocused = true;
        sState.filenameCursor  = filename_cursor_from_click_x(coord.x - (fieldRect.coord.x + 6.0));
        synthlib_request_redraw();
        return true;
    }
    bool wantsConfirm = within_rectangle(coord, draw_button_bounds(button_rect(0, button_row_y())));
    bool wantsCancel  = within_rectangle(coord, draw_button_bounds(button_rect(1, button_row_y())));

    if (wantsCancel) {
        finish_browse(nullptr);
        return true;
    }

    if (wantsConfirm) {
        confirm_current();
        return true;
    }
    return true;
}

// notes §9
static bool list_scroll_key(int key) {
    double rows = 0.0;

    switch (key) {
        case GLFW_KEY_UP:         rows = -1.0;
            break;

        case GLFW_KEY_DOWN:       rows = 1.0;
            break;

        case GLFW_KEY_PAGE_UP:    rows = -(double)sVisibleRows;
            break;

        case GLFW_KEY_PAGE_DOWN:  rows = (double)sVisibleRows;
            break;

        default:
            return false;
    }
    sState.scrollOffset = std::max(0.0, std::min(sState.scrollOffset + rows, (double)row_count_scrolled()));
    synthlib_request_redraw();
    return true;
}

void handle_file_browser_key(int key, int action) {
    if (!sState.active) {
        return;
    }

    if ((action != GLFW_PRESS) && (action != GLFW_REPEAT)) {
        return;
    }

    if (key == GLFW_KEY_ESCAPE) {
        finish_browse(nullptr);
        return;
    }

    if ((key == GLFW_KEY_ENTER) || (key == GLFW_KEY_KP_ENTER)) {
        confirm_current();
        return;
    }

    if (list_scroll_key(key)) {   // notes §9
        return;
    }

    if ((sState.mode == fileBrowserModeSaveFile) && sState.filenameFocused) {
        size_t len = std::strlen(sState.filenameBuffer);

        if (key == GLFW_KEY_BACKSPACE) {
            if (sState.filenameCursor > 0) {
                std::memmove(&sState.filenameBuffer[sState.filenameCursor - 1],
                             &sState.filenameBuffer[sState.filenameCursor],
                             len - sState.filenameCursor + 1);
                sState.filenameCursor--;
                sState.overwriteArmed = false;
            }
        } else if (key == GLFW_KEY_DELETE) {
            if (sState.filenameCursor < len) {
                std::memmove(&sState.filenameBuffer[sState.filenameCursor],
                             &sState.filenameBuffer[sState.filenameCursor + 1],
                             len - sState.filenameCursor);
                sState.overwriteArmed = false;
            }
        } else if (key == GLFW_KEY_LEFT) {
            if (sState.filenameCursor > 0) {
                sState.filenameCursor--;
            }
        } else if (key == GLFW_KEY_RIGHT) {
            if (sState.filenameCursor < len) {
                sState.filenameCursor++;
            }
        } else if (key == GLFW_KEY_HOME) {
            sState.filenameCursor = 0;
        } else if (key == GLFW_KEY_END) {
            sState.filenameCursor = (uint32_t)len;
        }
    }
    synthlib_request_redraw();
}

void handle_file_browser_char(unsigned int codepoint) {
    if (!sState.active || (sState.mode != fileBrowserModeSaveFile) || !sState.filenameFocused) {
        return;
    }

    if ((codepoint >= 0x20) && (codepoint <= 0x7e)) {
        insert_char_in_filename((char)codepoint);
        synthlib_request_redraw();
    }
}

void handle_file_browser_scroll(double yDelta) {
    if (!sState.active) {
        return;
    }
    tCoord mouse = {};

    synthlib_host_mouse_coord(&mouse);

    // notes §6: the wheel scrolls whichever of the two the pointer is over
    if (within_rectangle(mouse, sidebar_rect())) {
        sState.sidebarScroll = std::max(0.0, std::min(std::round(sState.sidebarScroll - yDelta), sidebar_scroll_limit()));
    } else {
        sState.scrollOffset -= yDelta;
        sState.scrollOffset  = std::max(0.0, std::min(sState.scrollOffset, (double)row_count_scrolled()));
    }
    synthlib_request_redraw();
}

void render_file_browser(void) {
    if (!sState.active) {
        return;
    }
    tCoord     mouseCoord     = {};

    synthlib_host_mouse_coord(&mouseCoord);

    // Dim background overlay — solid, not translucent, matching every other modal panel in the
    // app (draw_dialog_background_overlay() in graphics.cpp uses the same RGB_GREY_2 technique;
    // this file can't call that G2Alike-local helper directly, so it duplicates just the color).
    set_rgb_colour((tRgb)RGB_GREY_2);
    render_rectangle(mainArea, (tRectangle){
            {0.0, 0.0}, {get_render_width() / gGlobalGuiScale, get_render_height() / gGlobalGuiScale}
        });

    double     titleH         = 26.0;

    draw_panel_chrome(mainArea, sState.panelRect, titleH, sState.title.c_str());
    draw_panel_close_button(mainArea, sState.panelRect, sState.closePressed);

    // Up button + current path
    draw_button(mainArea, up_button_rect(), "Up", (tRgb)RGB_GREY_7);
    set_rgb_colour((tRgb)RGB_BLACK);
    double     pathLabelWidth = sPanelWidth - kSidebarWidth - 78.0;
    render_text(mainArea, (tRectangle){
            {up_button_rect().coord.x + 44.0, up_button_rect().coord.y + 4.0}, {pathLabelWidth, STANDARD_TEXT_HEIGHT}
        }, truncate_to_width(sState.currentDir, pathLabelWidth).c_str());

    // Sidebar — Favorites/Locations quick-access, mirroring the native panel's sidebar.
    tRectangle sidebarRect    = sidebar_rect();

    set_rgb_colour((tRgb)RGB_GREY_5);
    render_rectangle(mainArea, sidebarRect);
    set_rgb_colour((tRgb)RGB_GREY_3);
    render_rectangle_with_border(mainArea, sidebarRect);

    sState.sidebarScroll = std::max(0.0, std::min(sState.sidebarScroll, sidebar_scroll_limit()));   // the places may have shrunk

    for (size_t i = 0; i < sState.sidebar.size(); i++) {
        const tSidebarItem &item     = sState.sidebar[i];
        tRectangle         rowRect   = sidebar_row_rect((int)i);

        if (!sidebar_row_shown((int)i)) {
            continue;
        }

        if (item.isHeader) {
            set_rgb_colour((tRgb)RGB_GREY_3);
            render_text(mainArea, (tRectangle){
                    {rowRect.coord.x + 4.0, rowRect.coord.y + 4.0}, {BLANK_SIZE, STANDARD_TEXT_HEIGHT}
                }, truncate_to_width(item.label, rowRect.size.w - 8.0).c_str());
            continue;
        }
        bool               isCurrent = (item.path == sState.currentDir);
        bool               isHovered = !list_scrollbar_dragging() && within_rectangle(mouseCoord, rowRect);   // notes §6: not while a scrollbar is dragged

        // Inset from the sidebar box's own left/right border by BORDER_LINE_WIDTH — rowRect runs
        // edge-to-edge with sidebarRect, so a full-width highlight fill would otherwise paint over
        // that border (drawn as a ring just inside sidebarRect's own bounds) on every current/hovered row.
        if (isCurrent || isHovered) {
            set_rgb_colour(isCurrent ? (tRgb)RGB_ORANGE_2 : (tRgb)RGB_GREY_7);
            render_rectangle(mainArea, (tRectangle){
                    {rowRect.coord.x + BORDER_LINE_WIDTH, rowRect.coord.y}, {rowRect.size.w - (2.0 * BORDER_LINE_WIDTH), rowRect.size.h}
                });
        }
        set_rgb_colour((tRgb)RGB_BLACK);
        render_text(mainArea, (tRectangle){
                {rowRect.coord.x + 10.0, rowRect.coord.y + 4.0}, {BLANK_SIZE, STANDARD_TEXT_HEIGHT}
            }, truncate_to_width(item.label, rowRect.size.w - 14.0).c_str());
    }

    if (sidebar_overflows()) {
        render_list_scrollbar(sidebarRect, (int32_t)sState.sidebar.size(), sVisibleRows, sState.sidebarScroll);
    }
    // Directory listing
    tRectangle listRect     = list_area_rect();
    bool       hasScrollbar = sState.entries.size() > (size_t)sVisibleRows;

    set_rgb_colour((tRgb)RGB_WHITE);
    render_rectangle(mainArea, listRect);
    set_rgb_colour((tRgb)RGB_GREY_5);
    render_rectangle_with_border(mainArea, listRect);

    for (int row = 0; row < sVisibleRows; row++) {
        int32_t                 index    = row + (int32_t)sState.scrollOffset;

        if ((index < 0) || (index >= (int32_t)sState.entries.size())) {
            continue;
        }
        const tFileBrowserEntry &entry   = sState.entries[(size_t)index];

        tRectangle              rowRect  = {
            {listRect.coord.x, listRect.coord.y + (row * kRowHeight)}, {listRect.size.w - (hasScrollbar ? LIST_SCROLLBAR_WIDTH : 0.0), kRowHeight}};
        bool                    selected = (sState.mode == fileBrowserModeOpenFile) && (index == sState.selectedIndex);
        bool                    hovered  = !list_scrollbar_dragging() && within_rectangle(mouseCoord, rowRect);

        // Inset from the list box's own left/right border by BORDER_LINE_WIDTH — see the matching
        // comment on the sidebar's highlight above.
        if (selected || hovered) {
            set_rgb_colour(selected ? (tRgb)RGB_ORANGE_2 : (tRgb)RGB_GREY_7);
            render_rectangle(mainArea, (tRectangle){
                    {rowRect.coord.x + BORDER_LINE_WIDTH, rowRect.coord.y}, {rowRect.size.w - (2.0 * BORDER_LINE_WIDTH), rowRect.size.h}
                });
        }
        set_rgb_colour((tRgb)RGB_BLACK);

        std::string             label    = entry.name + (entry.isDir ? "/" : "");
        render_text(mainArea, (tRectangle){
                {rowRect.coord.x + 6.0, rowRect.coord.y + 4.0}, {BLANK_SIZE, STANDARD_TEXT_HEIGHT}
            }, truncate_to_width(label, rowRect.size.w - 12.0).c_str());
    }

    render_list_scrollbar(listRect, (int32_t)sState.entries.size(), sVisibleRows, sState.scrollOffset);

    // notes §1a - an empty list that is really a refusal says so
    if (sState.accessDenied) {
        static const char * kDenied[] = {"This folder cannot be read: the system has not given this app access to it.",
#ifdef __APPLE__
                                         "To allow it: System Settings > Privacy & Security > Files & Folders,",
                                         "find this app, and switch on the folder (Documents, Desktop or Downloads).",
                                         "Then open this folder again.",
#endif
        };

        set_rgb_colour((tRgb)RGB_BLACK);

        for (size_t line = 0; line < (sizeof(kDenied) / sizeof(kDenied[0])); line++) {
            render_text(mainArea, (tRectangle){
                    {listRect.coord.x + 8.0, listRect.coord.y + 8.0 + ((double)line * kRowHeight)}, {BLANK_SIZE, STANDARD_TEXT_HEIGHT}
                }, truncate_to_width(kDenied[line], listRect.size.w - 16.0).c_str());
        }
    }

    // Filename field (Save mode only) — a lighter grey background plus a visible cursor means
    // "you're editing this"; unfocused is a darker flat grey with no cursor, so it's clear a click
    // is needed before typing does anything.
    if (sState.mode == fileBrowserModeSaveFile) {
        tRectangle  fieldRect = filename_field_rect();

        // notes §5
        set_rgb_colour(sState.filenameFocused ? (tRgb)RGB_GREY_7 : (tRgb)RGB_GREY_5);
        render_rectangle_with_border(mainArea, fieldRect);
        set_rgb_colour((tRgb)RGB_BLACK);

        // Same "insert a literal | at the cursor position before rendering" convention the app
        // already uses for patch name/notes editing (see graphics.cpp's gPatchNameEdit handling)
        // — a visible cursor, and confirmation the field really is editable.
        std::string display(sState.filenameBuffer);

        if (sState.filenameFocused) {
            display.insert((size_t)sState.filenameCursor, "|");
        }
        render_text(mainArea, (tRectangle){
                {fieldRect.coord.x + 6.0, fieldRect.coord.y + 6.0}, {BLANK_SIZE, STANDARD_TEXT_HEIGHT}
            }, display.c_str());
    }
    // Confirm / Cancel buttons — Confirm rightmost (primary action), Cancel to its left.
    double       buttonY        = button_row_y();

    bool         confirmEnabled = current_dir_confirmable() || filename_confirmable() || (sState.selectedIndex >= 0);
    const char * confirmLabel   = "Open";

    if (sState.mode == fileBrowserModeSaveFile) {
        confirmLabel = sState.overwriteArmed ? "Replace" : "Save";
    } else if (sState.mode == fileBrowserModeChooseFolder) {
        confirmLabel = "Choose";
    }
    tRgb         confirmColour  = sState.confirmPressed ? (tRgb)RGB_GREY_7 : (confirmEnabled ? (tRgb)RGB_GREEN_ON : (tRgb)RGB_GREY_5);
    tRgb         cancelColour   = sState.cancelPressed ? (tRgb)RGB_GREY_7 : (tRgb)RGB_BACKGROUND_GREY;

    draw_button(mainArea, button_rect(0, buttonY), confirmLabel, confirmColour);
    draw_button(mainArea, button_rect(1, buttonY), "Cancel", cancelColour);
}
} // extern "C"
