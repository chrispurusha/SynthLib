/*
 * SynthLib - files dropped onto a panel on Windows, by OLE drag and drop.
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
// Notes: Docs/code-notes/synthlibDrop.md - "// notes §k" refers there.

#if defined (_WIN32)

#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <stdlib.h>

#include "synthlibDrop.h"
#include "synthlibPanelView.h"   // SYNTHLIB_DROP_MAX

#define PATH_BYTES    (2048)

typedef struct {
    IDropTarget   base;
    LONG          count;
    HWND          hwnd;
    tSynthLibDrop target;
    bool          files;   // what is being dragged has files in it
} tDropTarget;

static const GUID kUnknown    = {0x00000000, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
static const GUID kDropTarget = {0x00000122, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

static FORMATETC files_format(void) {
    return (FORMATETC){
        CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL
    };
}

static bool over(tDropTarget * t, POINTL at, bool inside) {
    POINT p = {at.x, at.y};

    ScreenToClient(t->hwnd, &p);
    return t->target.over(t->target.self, p.x, p.y, inside);
}

static HRESULT STDMETHODCALLTYPE target_query(IDropTarget * This, REFIID id, void ** out) {
    if (IsEqualGUID(id, &kUnknown) || IsEqualGUID(id, &kDropTarget)) {
        *out = This;
        InterlockedIncrement(&((tDropTarget *)This)->count);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE target_add_ref(IDropTarget * This) {
    return (ULONG)InterlockedIncrement(&((tDropTarget *)This)->count);
}

static ULONG STDMETHODCALLTYPE target_release(IDropTarget * This) {
    LONG left = InterlockedDecrement(&((tDropTarget *)This)->count);

    if (left == 0) {
        free(This);
    }
    return (ULONG)left;
}

static HRESULT STDMETHODCALLTYPE target_over(IDropTarget * This, DWORD keys, POINTL at, DWORD * effect) {
    tDropTarget * t = (tDropTarget *)This;

    (void)keys;
    *effect = (t->files && over(t, at, true)) ? (*effect & DROPEFFECT_COPY) : DROPEFFECT_NONE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE target_enter(IDropTarget * This, IDataObject * data, DWORD keys, POINTL at, DWORD * effect) {
    FORMATETC format = files_format();

    ((tDropTarget *)This)->files = (data != NULL) && (IDataObject_QueryGetData(data, &format) == S_OK);
    return target_over(This, keys, at, effect);
}

static HRESULT STDMETHODCALLTYPE target_leave(IDropTarget * This) {
    (void)over((tDropTarget *)This, (POINTL){0, 0}, false);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE target_drop(IDropTarget * This, IDataObject * data, DWORD keys, POINTL at, DWORD * effect) {
    tDropTarget * t                        = (tDropTarget *)This;
    FORMATETC     format                   = files_format();
    STGMEDIUM     medium                   = {0};
    const char *  paths[SYNTHLIB_DROP_MAX] = {NULL};
    char *        store                    = (char *)calloc(SYNTHLIB_DROP_MAX, PATH_BYTES);
    int           count                    = 0;
    POINT         p                        = {at.x, at.y};

    (void)keys;
    (void)over(t, at, false);

    if ((store != NULL) && (data != NULL) && (IDataObject_GetData(data, &format, &medium) == S_OK)) {
        UINT files = DragQueryFileW((HDROP)medium.hGlobal, 0xFFFFFFFFu, NULL, 0);

        for (UINT i = 0; (i < files) && (count < SYNTHLIB_DROP_MAX); i++) {
            wchar_t wide[PATH_BYTES / 2];
            char *  path = store + ((size_t)count * PATH_BYTES);

            // the code page, as fopen() and SynthLib's file browser take a path
            if (  (DragQueryFileW((HDROP)medium.hGlobal, i, wide, PATH_BYTES / 2) > 0)
               && (WideCharToMultiByte(CP_ACP, 0, wide, -1, path, PATH_BYTES, NULL, NULL) > 0)) {
                paths[count++] = path;
            }
        }

        ReleaseStgMedium(&medium);
    }
    ScreenToClient(t->hwnd, &p);
    *effect = ((count > 0) && t->target.drop(t->target.self, p.x, p.y, paths, count)) ? (*effect & DROPEFFECT_COPY) : DROPEFFECT_NONE;
    free(store);
    return S_OK;
}

static IDropTargetVtbl gVtbl = {
    target_query, target_add_ref, target_release, target_enter, target_over, target_leave, target_drop
};

// notes §1
void synthlib_drop_register(void * hwnd, const tSynthLibDrop * target) {
    tDropTarget * t = (tDropTarget *)calloc(1, sizeof(tDropTarget));

    if (t == NULL) {
        return;
    }
    (void)OleInitialize(NULL);   // counted: paired in synthlib_drop_revoke()
    t->base.lpVtbl = &gVtbl;
    t->count       = 1;
    t->hwnd        = (HWND)hwnd;
    t->target      = *target;
    (void)RegisterDragDrop((HWND)hwnd, &t->base);
    (void)target_release(&t->base);   // OLE holds its own
}

void synthlib_drop_revoke(void * hwnd) {
    (void)RevokeDragDrop((HWND)hwnd);
    OleUninitialize();
}

#endif // _WIN32
