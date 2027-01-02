# synthlibDrop.h, synthlibDropWin.c, synthlibDropX11.c

Files dropped onto a panel (2027-01-01). A panel with `drop` in its `tSynthLibPanel` takes them (`synthlibPanelView.h` notes
§5); the Mac's half is in `synthlibPanelView.m` (notes §18).

## 1. Windows

`IDropTarget`, not `WM_DROPFILES`, so the panel can show where a drop would go and refuse one. Paths are converted to the code
page, as SynthLib's file browser gives them: a name outside it cannot be opened by `fopen()` either way. Not yet run on
Windows.

## 2. Linux

XDND version 5, text/uri-list only, copy only. Checked with a source of our own on Xwayland: a list of more than three
types, percent escapes, a drop and a leave.

## 3. A host's window that takes no drops

A source looks at the window on top of the stack, the host's, and no further in. Where the host has not said it takes drops
itself, its window gets `XdndProxy` and `XdndAware` pointing to ours, and the messages then name the host's window as the
target. They are taken off when the editor closes. A host that takes drops keeps them, and decides whether the plug-in
gets any. With two editors in one window the first has them.

## 4. Paths

`file:///path`, `file://host/path` and `file:/path`, `%xx` decoded. Anything else in the list is passed over.
