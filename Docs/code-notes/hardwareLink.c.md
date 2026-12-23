# hardwareLink - a plug-in's link to the hardware instrument

`src/hardwareLink.c/.h` and the port menu, `src/hardwareLinkMenu.c/.h`. Shared since 2026-12-23: seven plug-ins each
had a copy. A plug-in describes its instrument in a `tHardwareLinkDesc` (its messages, times and identity) and hands
it to `hardware_link_init()` once; everything about MIDI ports, ownership and pacing is here.

## 1. The ports
One output name is kept for the process, with the input of the same name beside it (`inputPort` when the instrument's
input is always one port). A name is matched exactly; with `partOfName` the first port containing it, in any case, is
taken instead, for an instrument whose interface puts its own words around the name. `hardware_link_menu_init()`
restores the choice from the plug-in's preferences and `hardware_link_port_menu()` lists the machine's outputs.
The CoreMIDI client and ports are made on first use.

## 2. One owner
An exclusive, non-blocking `flock()` on `hardware.lock` beside the presets file. Each instance opens the file itself, so
the lock separates instances in one process as well as in different hosts, and the system drops it when the descriptor
closes, however the process ends, so it can never be left held.

## 3. A sound to the edit buffer
`tHardwareSender` is one instance's sending side. The whole sound goes when it differs from the last one sent, once
the edits have been still for `settle` seconds, and never more often than `interval`. A sound of several messages has
them sent apart, `interval` between. A new device id, or the lock coming free after another instance, sends the sound
again. `hardware_sender_has()` says the instrument already holds a sound, for one that came from it or went by
controllers.

## 4. Reading every sound
`request()` gives the message for one location, and the next is asked for as each answer comes; an instrument that
sends everything for one request has `sounds` 0. `judge()` sorts what arrives: a sound to count and keep, a message to
keep without counting, one to drop, or the end. The read is done when the last sound has come or the data has stopped
for `quiet` seconds, and times out if nothing has come within `firstWait`. `skip` moves past a location that does not
answer. What was kept is written with `hardware_link_read_save()`; nothing is stored until the import's confirm.

## 5. Which instrument, and on what id
Choosing a port sends the universal identity request (F0 7E 7F 06 01 F7) and listens for two seconds. A reply whose
bytes after 06 02 are the description's `identity` gives its id once from `hardware_link_identified()`, -1 otherwise.

## 6. Listening
`hardware_link_listen()` passes every whole SysEx message from the instrument to a callback on the MIDI thread, until
NULL. `hardware_link_heard()` is when anything last arrived. Input is a MIDI 1.0 protocol port: SysEx comes as SysEx7
packets of up to six bytes with F0 and F7 left out, and is put back together here.

## 7. Where there is no MIDI
Windows, Linux and the editor-less builds compile the same file with nothing behind it: no ports, `eHardwareNoMidi`
from every send, and a claim that always succeeds. So a plug-in needs no stand-in of its own.
