# synthlibPluginApp.m - a plug-in as an application

Added 2026-12-24. The design is `Docs/standalone-apps.md`; what the owner of one sees is each product's own guide.

## 1. The plug-in
The product's own Audio Unit is registered in this process and made from the handle that returns, so an installed copy is never
the one that runs. What is registered is named "(app)", for this process only. The first variant is the one used: an
instrument's effect version is for a host's audio track and has no application.

## 2. The transport
Beat, tempo and playing are given through the Audio Unit's host callbacks, so an arpeggiator or a sequencer runs as in a host.
Play begins at bar 1. The beat is the audio thread's own; the window only asks for a start or a stop. The tempo is kept between
runs. A product that wants no transport (`wantsTransport`) has no Play or tempo.
A plug-in's own tempo control sets it through `synthlib_plugin_set_tempo()`, which does nothing where the tempo is a host's.

## 3. Settings
`appOutput`, `appBuffer`, `appMidiInput`, `appMidiChannel` and `appTempo`, in the product's own preferences beside the plug-in's.

## 4. Audio
The system's output, or the device chosen by its lasting id, at that device's own rate and with a buffer asked for this program
alone. Once a second the device and its rate are looked at: a change of either, a chosen device that has gone and one that has
come back all restart it. A plug-in's separate outputs are added to the main one, so a
drum sent to its own is still heard.

## 5. MIDI in
Every source, or the one chosen, and a destination of the product's name for another program to play. SysEx is not passed on:
hardwareLink listens for itself. While Notes plays the linked instrument, what arrives from that instrument's own port is left
out, for its keyboard would come back to it through here.

## 6. The sound it was left with
`App.state` in the product's folder holds what a host's project would, written every 30 seconds when it has changed and on
leaving. A second copy of the application would share the file, so starting one brings the first forward instead.
