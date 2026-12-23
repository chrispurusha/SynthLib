/*
 * SynthLib - the VST3 editor window on Windows, the HWND counterpart to synthlibPluginVst3View.mm.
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
// Notes: Docs/code-notes/synthlibPluginVst3ViewWin.cpp.md - "// notes §k" refers there.

// notes §1

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"

#include "synthlibPlugin.h"
#include "synthlibPluginVst3View.h"

using namespace Steinberg;

class SynthLibVst3ViewWin;

static std::vector<SynthLibVst3ViewWin *> gOpenViews;

// notes §3: the scale before a host says - the system DPI as THIS PROCESS sees it, which is 96 in a host
// Windows scales as a bitmap. GetDpiForSystem() is Windows 10 1607 on, so looked up rather than linked.
static double system_scale(void) {
    typedef UINT (WINAPI * tGetDpiForSystem)(void);
    HMODULE          user32 = GetModuleHandleW(L"user32.dll");
    tGetDpiForSystem get    = (user32 != nullptr) ?
                              (tGetDpiForSystem)(void *)GetProcAddress(user32, "GetDpiForSystem") : nullptr;
    UINT             dpi    = (get != nullptr) ? get() : 96u;

    return (dpi >= 96u) ? ((double)dpi / 96.0) : 1.0;
}

class SynthLibVst3ViewWin : public IPlugView, public IPlugViewContentScaleSupport {
public:
    SynthLibVst3ViewWin(const tSynthLibPluginDesc * descriptor, void * pluginInstance, FUnknown * ownerIn,
                        double initialWidth, double * widthSinkIn)
        : refCount(1), desc(descriptor), inst(pluginInstance), owner(ownerIn), widthSink(widthSinkIn) {
        if (owner != nullptr) {
            owner->addRef();
        }
        scale = system_scale();
        double width = desc->editorDefaultWidth;

        if (initialWidth > 0.0) {
            width = initialWidth;
        } else if (desc->editorWidthLoad != nullptr) {
            double saved = (double)desc->editorWidthLoad();

            if (saved >= desc->editorMinWidth) {
                width = saved;
            }
        }
        currentWidth  = clamp_width(width);
        currentHeight = height_for(currentWidth);
    }

    virtual ~SynthLibVst3ViewWin(void) {
        forget();

        if (owner != nullptr) {
            owner->release();
            owner = nullptr;
        }
    }

    void * instance(void) const {
        return inst;
    }

    bool request_resize(double width, double height) {
        if (plugFrame == nullptr) {
            return false;
        }
        ViewRect rect = {};

        rect.right  = pixels(width);
        rect.bottom = pixels(height);
        return (plugFrame->resizeView(this, &rect) == kResultOk);
    }

    tresult PLUGIN_API queryInterface(const TUID iid, void ** obj) SMTG_OVERRIDE {
        QUERY_INTERFACE(iid, obj, FUnknown::iid, IPlugView)
        QUERY_INTERFACE(iid, obj, IPlugView::iid, IPlugView)
        QUERY_INTERFACE(iid, obj, IPlugViewContentScaleSupport::iid, IPlugViewContentScaleSupport)
        *obj = nullptr;
        return kNoInterface;
    }

    // notes §3: what the host says the scale is. The editor keeps its logical size and asks for the
    // pixels that now take; both kinds of panel draw and hit-test from the window's pixel width.
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) SMTG_OVERRIDE {
        if (!(factor >= 0.5f) || !(factor <= 8.0f)) {
            return kInvalidArgument;
        }

        if (fabs((double)factor - scale) < 0.001) {
            return kResultOk;
        }
        scale = (double)factor;

        if (editorWindow != nullptr) {
            SetWindowPos(editorWindow, nullptr, 0, 0, pixels(currentWidth), pixels(currentHeight),
                         SWP_NOZORDER | SWP_NOACTIVATE);
            request_resize(currentWidth, currentHeight);
        }
        return kResultOk;
    }

    uint32 PLUGIN_API addRef(void) SMTG_OVERRIDE {
        return (uint32)++refCount;
    }

    uint32 PLUGIN_API release(void) SMTG_OVERRIDE {
        int32 c = --refCount;

        if (c == 0) {
            delete this;
            return 0;
        }
        return (uint32)c;
    }

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) SMTG_OVERRIDE {
        return (strcmp(type, kPlatformTypeHWND) == 0) ? kResultTrue : kResultFalse;
    }

    // notes §2
    tresult PLUGIN_API attached(void * parent, FIDString type) SMTG_OVERRIDE {
        if ((parent == nullptr) || (isPlatformTypeSupported(type) != kResultTrue) || (desc->cb.createView == nullptr)) {
            return kResultFalse;
        }
        editorWindow = (HWND)desc->cb.createView(desc, inst, currentWidth, currentHeight);

        if (editorWindow == nullptr) {
            return kResultFalse;
        }
        LONG_PTR style = GetWindowLongPtrW(editorWindow, GWL_STYLE);

        style &= ~(LONG_PTR)(WS_POPUP | WS_CAPTION | WS_THICKFRAME);
        style |= (LONG_PTR)(WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
        SetWindowLongPtrW(editorWindow, GWL_STYLE, style);
        SetParent(editorWindow, (HWND)parent);
        SetWindowPos(editorWindow, nullptr, 0, 0, pixels(currentWidth), pixels(currentHeight),
                     SWP_NOZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        forget();
        gOpenViews.push_back(this);
        return kResultOk;
    }

    tresult PLUGIN_API removed(void) SMTG_OVERRIDE {
        if (editorWindow != nullptr) {
            ShowWindow(editorWindow, SW_HIDE);
            SetParent(editorWindow, nullptr);

            if (desc->cb.destroyView != nullptr) {
                desc->cb.destroyView(inst, (void *)editorWindow);   // the plug-in destroys its own window
            } else {
                DestroyWindow(editorWindow);    // a synthlibPanelViewWin.c panel cleans up on WM_DESTROY
            }
            editorWindow = nullptr;
        }
        forget();
        return kResultOk;
    }

    // Declined: the editor window has the keyboard focus after a click and reads keys itself
    tresult PLUGIN_API onWheel(float distance) SMTG_OVERRIDE {
        (void)distance;
        return kResultFalse;
    }

    tresult PLUGIN_API onKeyDown(char16 key, int16 code, int16 mods) SMTG_OVERRIDE {
        (void)key;
        (void)code;
        (void)mods;
        return kResultFalse;
    }

    tresult PLUGIN_API onKeyUp(char16 key, int16 code, int16 mods) SMTG_OVERRIDE {
        (void)key;
        (void)code;
        (void)mods;
        return kResultFalse;
    }

    tresult PLUGIN_API getSize(ViewRect * size) SMTG_OVERRIDE {
        if (size == nullptr) {
            return kInvalidArgument;
        }
        size->left   = 0;
        size->top    = 0;
        size->right  = pixels(currentWidth);
        size->bottom = pixels(currentHeight);
        return kResultOk;
    }

    // The host's sizes are pixels; currentWidth/Height, the saved width and the descriptor's limits are logical
    tresult PLUGIN_API onSize(ViewRect * newSize) SMTG_OVERRIDE {
        if (newSize == nullptr) {
            return kInvalidArgument;
        }
        int pixelWidth  = (int)(newSize->right - newSize->left);
        int pixelHeight = (int)(newSize->bottom - newSize->top);

        currentWidth  = (double)pixelWidth / scale;
        currentHeight = (double)pixelHeight / scale;

        if (widthSink != nullptr) {
            *widthSink = currentWidth;
        }

        if (desc->editorWidthSave != nullptr) {
            desc->editorWidthSave((long)currentWidth);
        }

        if (editorWindow != nullptr) {
            SetWindowPos(editorWindow, nullptr, 0, 0, pixelWidth, pixelHeight, SWP_NOZORDER | SWP_NOACTIVATE);

            if (desc->cb.viewResized != nullptr) {
                desc->cb.viewResized(inst, (void *)editorWindow, currentWidth, currentHeight);
            }
        }
        return kResultOk;
    }

    tresult PLUGIN_API onFocus(TBool state) SMTG_OVERRIDE {
        (void)state;
        return kResultOk;
    }

    tresult PLUGIN_API setFrame(IPlugFrame * frame) SMTG_OVERRIDE {
        plugFrame = frame;
        return kResultOk;
    }

    tresult PLUGIN_API canResize(void) SMTG_OVERRIDE {
        return (desc->editorMinWidth < desc->editorDefaultWidth) ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API checkSizeConstraint(ViewRect * rect) SMTG_OVERRIDE {
        if (rect == nullptr) {
            return kInvalidArgument;
        }
        double wanted = (double)(rect->right - rect->left) / scale;

        if (desc->editorFreeAspect) {   // synthlibPlugin.h notes §25a
            double minHeight = (desc->editorAspect > 0.0) ? (desc->editorMinWidth / desc->editorAspect) : desc->editorMinWidth;

            rect->right = rect->left + pixels(clamp_width(wanted));

            if ((double)(rect->bottom - rect->top) / scale < minHeight) {
                rect->bottom = rect->top + pixels(minHeight);
            }
            return kResultTrue;
        }

        if (desc->editorAspect > 0.0) {
            double fromHeight = (double)(rect->bottom - rect->top) / scale * desc->editorAspect;

            wanted = (wanted + fromHeight) * 0.5;
        }
        wanted      = clamp_width(wanted);
        rect->right = rect->left + pixels(wanted);

        if (desc->editorAspect > 0.0) {
            rect->bottom = rect->top + pixels(wanted / desc->editorAspect);
        }
        return kResultTrue;
    }

private:
    int32 pixels(double logical) const {
        return (int32)lround(logical * scale);
    }

    void forget(void) {
        for (size_t i = 0; i < gOpenViews.size(); i++) {
            if (gOpenViews[i] == this) {
                gOpenViews.erase(gOpenViews.begin() + (long)i);
                return;
            }
        }
    }

    double height_for(double width) const {
        return (desc->editorAspect > 0.0) ? (width / desc->editorAspect) : width;
    }

    double clamp_width(double width) const {
        if (width < desc->editorMinWidth) {
            width = desc->editorMinWidth;
        }

        if ((desc->editorMaxWidth > 0.0) && (width > desc->editorMaxWidth)) {
            width = desc->editorMaxWidth;
        }
        return width;
    }

    std::atomic<int32>          refCount;
    const tSynthLibPluginDesc * desc;
    void *                      inst;
    FUnknown *                  owner;
    double *                    widthSink;
    HWND                        editorWindow  = nullptr;
    double                      currentWidth  = 0.0;
    double                      currentHeight = 0.0;    // logical; the window is these times scale
    double                      scale         = 1.0;    // pixels per logical unit, notes §3
    IPlugFrame *                plugFrame     = nullptr;
};

IPlugView * synthlib_vst3_create_view(const tSynthLibPluginDesc * desc, void * inst, FUnknown * owner,
                                      double initialWidth, double * widthSink) {
    return new SynthLibVst3ViewWin(desc, inst, owner, initialWidth, widthSink);
}

extern "C" bool synthlib_vst3_request_resize(void * inst, double width, double height) {
    for (SynthLibVst3ViewWin * view : gOpenViews) {
        if (view->instance() == inst) {
            return view->request_resize(width, height);
        }
    }
    return false;
}
