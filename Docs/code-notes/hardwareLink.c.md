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

## 8. Controllers from the instrument
`hardware_link_listen_controllers()` passes each controller message on, for an instrument that answers a request, or says
its knobs moved, that way. Running status is followed. It shares the one input connection with §6.

## 9. Playing the instrument
A `tHardwarePlayer` sends an instance's notes from the audio thread, each stamped with the time it should sound: the
block's own time plus its place in the block. The block's time runs on from the last by its length and is drawn to the
host's clock a twentieth of the way each block, so the jitter of the audio callback does not reach the notes; more than
30 ms apart (the transport stopped, a new buffer size) it starts again from the clock. The port is looked up on the main
thread, `hardware_link_play_find()`, for looking is slow and may lock; it stays found when the link
ends, so that the held keys can still be let go. Keys sent down are remembered, so that
`hardware_player_quiet()` can let them go.

A message never goes ahead of the one before it: when the block's time starts again earlier, as with a host whose blocks come unevenly, a key's release
could otherwise be stamped before its press and leave it sounding (2026-12-28).

## 10. The Help texts
How to set Link up and how to use it in a project are the same for every instrument but for the port and channel, so
the words are here and each plug-in gives its own line. They must fit the lowest panel, 320 high.

`hardware_link_help_menu()` (2026-12-24) is the Help menu round them: the product's own topics, these two, Check for Updates and About.

## 11. Paused for a transfer (2026-12-24)
`hardwareStore` reads and writes the instrument's stored sounds and must have it to itself, but Link in the same process may
already hold the lock. `hardware_link_pause(true)` makes every ordinary claim let go and fail, as if another instance had the
instrument; the transfer then takes the lock with `hardware_link_claim_paused()`. An instance lets go at its next idle
tick, a thirtieth of a second later, which is why the transfer waits before it claims. When
the pause ends Link claims it again and sends its sound afresh.

## 12. Every channel message, and a message for later (2026-12-30)

`hardware_link_listen_channel` gives notes, pressure, programs and the rest, for an instrument that says which sound was chosen on
its panel, or how hard each key is pressed. It is separate from the controllers' listener (§8): either, both or neither may be on.
`m[2]` is 0 for a program or a channel's pressure, which have one value.

`hardware_link_send_in` puts a message a little later, so that a tick thirty times a second can send several edits to an instrument
that loses them when they come together. 0 is at once, which is what `hardware_link_send` does.
