/*
 * SynthLib - the VST3 editor window on Linux, the X11 counterpart to synthlibPluginVst3View.mm.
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
// Notes: Docs/code-notes/synthlibPluginVst3ViewX11.cpp.md - "// notes §k" refers there.

#if defined (__linux__)

// notes §1

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"

#include "synthlibPlugin.h"
#include "synthlibPluginVst3View.h"
#include "synthlibEditorSize.h"
#include "synthlibViewX11.h"

using namespace Steinberg;

class SynthLibVst3ViewX11;

static std::vector<SynthLibVst3ViewX11 *> gOpenViews;

// notes §2: the host's run loop calls these; each lives inside its view and is unregistered before the view goes
class SynthLibX11Events : public Linux::IEventHandler {
public:
    tSynthLibViewX11 * view = nullptr;

    void PLUGIN_API onFDIsSet(Linux::FileDescriptor fd) SMTG_OVERRIDE {
        (void)fd;

        if (view != nullptr) {
            view->dispatch(view->self);
        }
    }

    tresult PLUGIN_API queryInterface(const TUID iid, void ** obj) SMTG_OVERRIDE {
        QUERY_INTERFACE(iid, obj, FUnknown::iid, Linux::IEventHandler)
        QUERY_INTERFACE(iid, obj, Linux::IEventHandler::iid, Linux::IEventHandler)
        *obj = nullptr;
        return kNoInterface;
    }

    uint32 PLUGIN_API addRef(void) SMTG_OVERRIDE {
        return 1;    // owned by the view, not counted
    }

    uint32 PLUGIN_API release(void) SMTG_OVERRIDE {
        return 1;
    }
};

class SynthLibX11Timer : public Linux::ITimerHandler {
public:
    tSynthLibViewX11 * view = nullptr;

    void PLUGIN_API onTimer(void) SMTG_OVERRIDE {
        if (view != nullptr) {
            view->tick(view->self);
        }
    }

    tresult PLUGIN_API queryInterface(const TUID iid, void ** obj) SMTG_OVERRIDE {
        QUERY_INTERFACE(iid, obj, FUnknown::iid, Linux::ITimerHandler)
        QUERY_INTERFACE(iid, obj, Linux::ITimerHandler::iid, Linux::ITimerHandler)
        *obj = nullptr;
        return kNoInterface;
    }

    uint32 PLUGIN_API addRef(void) SMTG_OVERRIDE {
        return 1;
    }

    uint32 PLUGIN_API release(void) SMTG_OVERRIDE {
        return 1;
    }
};

#define TICK_MS    (33u)    // 30 Hz, as the Mac and Windows views

class SynthLibVst3ViewX11 : public IPlugView, public IPlugViewContentScaleSupport {
public:
    SynthLibVst3ViewX11(const tSynthLibPluginDesc * descriptor, void * pluginInstance, FUnknown * ownerIn,
                        double initialWidth, double * widthSinkIn)
        : refCount(1), desc(descriptor), inst(pluginInstance), owner(ownerIn), widthSink(widthSinkIn) {
        if (owner != nullptr) {
            owner->addRef();
        }
        tSynthLibEditorShape open  = shape();
        double               width = open.defaultWidth;

        if (open.alternate) {
            // the plug-in keeps this layout's width: synthlibPlugin.h notes §25b
        } else if (initialWidth > 0.0) {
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

    virtual ~SynthLibVst3ViewX11(void) {
        removed();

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
        tSynthLibEditorShape s    = shape();
        ViewRect             rect = {};
        int                  w, h;

        synthlib_editor_pixels(&s, scale, width, height, &w, &h);
        rect.right  = w;
        rect.bottom = h;
        return (plugFrame->resizeView(this, &rect) == kResultOk);
    }

    tresult PLUGIN_API queryInterface(const TUID iid, void ** obj) SMTG_OVERRIDE {
        QUERY_INTERFACE(iid, obj, FUnknown::iid, IPlugView)
        QUERY_INTERFACE(iid, obj, IPlugView::iid, IPlugView)
        QUERY_INTERFACE(iid, obj, IPlugViewContentScaleSupport::iid, IPlugViewContentScaleSupport)
        *obj = nullptr;
        return kNoInterface;
    }

    // notes §3: what the host says the scale is, as on Windows
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) SMTG_OVERRIDE {
        if (!(factor >= 0.5f) || !(factor <= 8.0f)) {
            return kInvalidArgument;
        }

        if (fabs((double)factor - scale) < 0.001) {
            return kResultOk;
        }
        scale = (double)factor;

        if (view != nullptr) {
            tSynthLibEditorShape s = shape();
            int                  w, h;

            synthlib_editor_pixels(&s, scale, currentWidth, currentHeight, &w, &h);
            view->resize(view->self, w, h);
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
        return (strcmp(type, kPlatformTypeX11EmbedWindowID) == 0) ? kResultTrue : kResultFalse;
    }

    // notes §2
    tresult PLUGIN_API attached(void * parent, FIDString type) SMTG_OVERRIDE {
        if ((parent == nullptr) || (isPlatformTypeSupported(type) != kResultTrue) || (desc->cb.createView == nullptr) ||
            (plugFrame == nullptr)) {
            return kResultFalse;
        }

        if ((plugFrame->queryInterface(Linux::IRunLoop::iid, (void **)&runLoop) != kResultOk) || (runLoop == nullptr)) {
            runLoop = nullptr;
            return kResultFalse;    // no run loop, no events and no timer: an editor that never draws
        }
        view = (tSynthLibViewX11 *)desc->cb.createView(desc, inst, currentWidth, currentHeight);

        if (view == nullptr) {
            runLoop->release();
            runLoop = nullptr;
            return kResultFalse;
        }
        view->attach(view->self, (unsigned long)(uintptr_t)parent);
        tSynthLibEditorShape now = shape();
        int                  w, h;

        synthlib_editor_pixels(&now, scale, currentWidth, currentHeight, &w, &h);
        view->resize(view->self, w, h);
        events.view = view;
        timer.view  = view;
        runLoop->registerEventHandler(&events, view->fd);
        runLoop->registerTimer(&timer, TICK_MS);
        forget();
        gOpenViews.push_back(this);
        return kResultOk;
    }

    tresult PLUGIN_API removed(void) SMTG_OVERRIDE {
        if (runLoop != nullptr) {
            runLoop->unregisterTimer(&timer);
            runLoop->unregisterEventHandler(&events);
            runLoop->release();
            runLoop = nullptr;
        }
        events.view = nullptr;
        timer.view  = nullptr;

        if (view != nullptr) {
            if (desc->cb.destroyView != nullptr) {
                desc->cb.destroyView(inst, (void *)view);   // the plug-in ends its own view
            } else {
                view->destroy(view->self);    // a synthlibPanelViewX11.c panel, or any view that ends itself
            }
            view = nullptr;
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
        tSynthLibEditorShape s = shape();
        int                  width, height;

        synthlib_editor_pixels(&s, scale, currentWidth, currentHeight, &width, &height);
        size->left   = 0;
        size->top    = 0;
        size->right  = width;
        size->bottom = height;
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

        bool own = shape().alternate;   // synthlibPlugin.h notes §25b

        if (!own && (widthSink != nullptr)) {
            *widthSink = currentWidth;
        }

        if (!own && (desc->editorWidthSave != nullptr)) {
            desc->editorWidthSave((long)currentWidth);
        }

        if (view != nullptr) {
            view->resize(view->self, pixelWidth, pixelHeight);

            if (desc->cb.viewResized != nullptr) {
                desc->cb.viewResized(inst, (void *)view, currentWidth, currentHeight);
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
        tSynthLibEditorShape s     = shape();
        int                  width = (int)(rect->right - rect->left), height = (int)(rect->bottom - rect->top);

        synthlib_editor_constrain(&s, scale, &width, &height);
        rect->right  = rect->left + width;
        rect->bottom = rect->top + height;
        return kResultTrue;
    }

private:
    void forget(void) {
        for (size_t i = 0; i < gOpenViews.size(); i++) {
            if (gOpenViews[i] == this) {
                gOpenViews.erase(gOpenViews.begin() + (long)i);
                return;
            }
        }
    }

    tSynthLibEditorShape shape(void) const {
        return synthlib_editor_shape(desc, inst);
    }

    // free-resizing editors get a square default and the host's own frame after
    double height_for(double width) const {
        tSynthLibEditorShape s = shape();

        return (s.aspect > 0.0) ? (width / s.aspect) : width;
    }

    double clamp_width(double width) const {
        tSynthLibEditorShape s = shape();

        return synthlib_editor_clamp(&s, width);
    }

    std::atomic<int32>          refCount;
    const tSynthLibPluginDesc * desc;
    void *                      inst;
    FUnknown *                  owner;
    double *                    widthSink;
    tSynthLibViewX11 *          view          = nullptr;
    Linux::IRunLoop *           runLoop       = nullptr;
    SynthLibX11Events           events;
    SynthLibX11Timer            timer;
    double                      currentWidth  = 0.0;
    double                      currentHeight = 0.0;    // logical; the window is these times scale
    double                      scale         = 1.0;    // pixels per logical unit, notes §3
    IPlugFrame *                plugFrame     = nullptr;
};

IPlugView * synthlib_vst3_create_view(const tSynthLibPluginDesc * desc, void * inst, FUnknown * owner,
                                      double initialWidth, double * widthSink) {
    return new SynthLibVst3ViewX11(desc, inst, owner, initialWidth, widthSink);
}

extern "C" bool synthlib_vst3_request_resize(void * inst, double width, double height) {
    for (SynthLibVst3ViewX11 * view : gOpenViews) {
        if (view->instance() == inst) {
            return view->request_resize(width, height);
        }
    }
    return false;
}

#endif // __linux__
