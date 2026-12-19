# synthlibPluginVst3ViewX11.cpp - notes

## 1. What it is (2026-12-19)

The Linux IPlugView, the X11 counterpart to `synthlibPluginVst3View.mm` and `synthlibPluginVst3ViewWin.cpp`, linked
in their place by a Linux build. It is the Windows file with the window calls replaced, with the same size logic,
content scale and `synthlib_vst3_request_resize()`. The platform type is `kPlatformTypeX11EmbedWindowID`: the host
passes the X11 Window to embed in. All of it is under `#if defined (__linux__)`.

## 2. The host's run loop

A Linux plug-in has no event loop of its own: VST3 hosts give one through the IPlugFrame as
`Steinberg::Linux::IRunLoop`. `attached()` asks the frame for it, and fails without it, since an editor nobody
drives never draws. It calls `createView()` for the `tSynthLibViewX11` (synthlibViewX11.h notes §1), puts it in the
host's window, and registers an event handler on the view's connection fd and a 33 ms timer. `removed()`
unregisters both before the view is destroyed. The two handlers are members of the view and are not
reference-counted: their lifetime is the registration's.

## 3. Content scale

As Windows notes §3. Linux has no system DPI to start from, so the scale is 1 until a host says otherwise through
`setContentScaleFactor()`.
