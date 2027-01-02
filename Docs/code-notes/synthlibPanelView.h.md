# synthlibPanelView.h notes

The longer comments from `synthlibPanelView.h`, moved here 2026-09-12 so the code reads cleanly. The code points at each as `// notes §k`. Verbatim and in file order; each is titled by what it documents.

## 1. file scope

A PLUG-IN PANEL: the NSView a plug-in draws its own controls on, repainted continuously while it can
be seen. The window around it is SynthLib's - synthlibPluginVst3View.mm on VST3,
synthlibPluginAuView.m on an Audio Unit - and this is what both put inside.

GenBridge and MidiSyncTool each had their own copy (gbView.m, msView.m), 91% the same and already
drifting; since 2026-09-11 they share this. What differs between them is WHAT is drawn, so that is
all a plug-in supplies: the draw calls below. G2Alike's editor is not one of these - it is the
application's own canvas, with input and redraw needs of its own (plugin/g2View.m in G2Alike).

THE OBJECTIVE-C CLASS NAME COMES FROM THE BUILD: -DSYNTHLIB_PANEL_VIEW_CLASS=<a name of the plug-in's
own>. Class names are global to the host's process, so two plug-ins both calling theirs
"SynthLibPanelView" would collide - and the runtime would keep ONE, so one plug-in's editor would
run the other plug-in's copy of this file, drawing through the other's renderer. The Audio Unit
view's class name is chosen the same way, for the same reason.

PLAIN C INTERFACE: the plug-in describing itself (gbPlugin.c, msPlugin.c) is C and must not import
AppKit.

## 2. A drag out (2026-12-20)

`dragOut` lets a panel hand the host a file by dragging it out of the view - first use, a sequencer's pattern as a
MIDI clip dropped on a DAW's track. The panel writes the file when asked and returns its path; the view only drags
it. It is asked once per press, on the press's first movement, and only when the press grabbed nothing (no dial, no
held pointer), so the panel decides from where the press landed - a DRAG button, say - and a press anywhere else
answers false and drags nothing. The file should stay until the drop has been taken: a host copies a dropped MIDI
file into its clip, so the system's temporary folder is enough. The Windows and Linux views do not ask yet.

## 3. A right-click (2026-12-20)

`contextPress` gives a panel the right-click, and a Control-click with the one-button habit, at the point clicked -
for a menu of its own, such as a sequencer's Cut/Copy/Paste on a pattern's variation (the panel opens it with
`synthlib_panel_ui_open_menu()`, and a later left click picks from it). Answering false hands a right-click to the
host, which may have a menu of its own there, and lets a Control-click go on as a press. Windows and Linux ask too since
2026-12-22, for the right button only: Control-click is a Mac habit, and there it stays an ordinary press.

## 4. A second layout (2026-12-29)

`canvasWidthNow()` answers the logical width for one view, for a panel with two layouts (synthlibPlugin.h notes §25b). It takes
the view's own `user`, since two editors may show different ones. The product's `sync()` sets the same width for drawing.

## 5. Files dropped on the view (2027-01-01)

`dropOver` is asked as files move over the view, in the panel's units, so it can light what they would land on; its answer
is the pointer's "can drop here". `drop` comes once. Both after `sync()`. At most 32 files are taken. A product should refuse
while a pop-up is open.
