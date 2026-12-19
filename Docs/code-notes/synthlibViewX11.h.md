# synthlibViewX11.h - notes

## 1. What it is (2026-12-19)

What `createView()` returns on Linux. On the Mac it is an NSView and on Windows an HWND: things the host's own
toolkit can hold. An X11 plug-in has neither a toolkit object nor an event loop of its own. Its window is a plain
X11 Window on a Display connection it opened itself, and it is driven through the host's
`Steinberg::Linux::IRunLoop`: a file descriptor to watch and a timer. So the view is a small struct of the Window,
that connection's fd, and five calls (attach, dispatch, tick, resize, destroy) on `self`.

`synthlibPluginVst3ViewX11.cpp` knows nothing beyond this struct. So `synthlibPanelViewX11.c`'s panel and a
product's own canvas (G2Alike's, to come as `g2ViewX11.c`) both plug into it, with no symbol a product must define
and no per-product `#ifdef` in SynthLib. A product with a `destroyView()` callback is given the struct back there.
Without one, the wrapper calls `destroy()`, as it calls `DestroyWindow()` on Windows.

The header is all `#if defined (__linux__)`, so the Mac and Windows see none of it.
