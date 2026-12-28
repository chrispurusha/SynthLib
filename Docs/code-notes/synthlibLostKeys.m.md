# synthlibLostKeys.m

## 1. What is lost
While a window is dragged by its title bar, macOS delivers no key events to the application. A key held as the drag starts
and let go during it never has its release delivered, so a host whose computer keyboard plays notes (Ableton Live) leaves the
note sounding. Measured 2026-12-28 in a bare Cocoa window: three drags, three releases that never came. The owner found it
with BlofeldAlikePriv's window in Live. It is nothing to do with the plug-in's own code, but only the plug-in can put it right.

Both view wrappers call this, so it covers every plug-in with an editor. Only its own windows are watched, not the host's.

## 2. What is done
Every press is remembered until its release. When a drag of an editor's window ends, each key still remembered gets a release
of its own, posted to the application as if it had come from the keyboard.

A key really still held is let go too, and its note ends with the drag. macOS's own reading of which keys are down
(`CGEventSourceKeyState`) cannot decide it: in the same measurement it went on saying "down" after the key was let go. A note
cut short is better than one that never ends. The real release, when it comes, is a second one and does no harm.

`touch /tmp/<name>-log` logs each release sent (synthlibLog).
