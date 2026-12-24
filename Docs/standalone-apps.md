# A plug-in as a stand-alone application

Design note, started 2026-12-24. macOS so far. Built the same day; the librarian has met only simulated instruments.

## What it is
Every instrument plug-in is also an application of the same name: the same engine and the same editor in a window of its own,
with audio out, MIDI in, a tempo and Play, and, for an instrument whose hardware can be read over MIDI, a librarian. It is built
from the plug-in's own objects by `do-plugin app`, so there is nothing to keep in step.

## How it hosts
`plugin/synthlibPluginApp.m` registers the product's own Audio Unit in its process (`AudioComponentRegister` with
`SynthLibAUFactory`) and makes an instance from the handle that returns, so an installed copy of the plug-in is never the one it
runs. Audio, tempo, MIDI and state all go through the Audio Unit's ordinary interface, and the editor is the one the Cocoa view
factory makes. A plug-in cannot tell the difference, which is the point: no product has code for being an application.

## The librarian
`src/hardwareStore` moves sounds, `plugin/synthlibLibrarian` is what the window shows and does. A product describes its
instrument in one source file that only its application is built from (`APP_SOURCES`, `LIBRARIAN` in its do-plugin). So **a
plug-in holds no code of the librarian's**, and goes on touching only the instrument's edit buffer.

What the owner of an instrument needs from it:
- read one sound, a bank or everything; write the same;
- the instrument's banks beside the presets on the Mac, with copy, move, rename and compare;
- nothing written without a backup of what it replaces, a question naming that, and a check by reading back;
- writes paced, and only of places that differ.

It works on a copy. Every edit is to the copy; Write sends the difference.

## Not done
- Windows and Linux: the shell is Cocoa, CoreAudio and CoreMIDI. The librarian's model and drawing are plain C.
- Following MIDI clock.
