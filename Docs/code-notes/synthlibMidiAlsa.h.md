# synthlibMidiAlsa.h notes

`src/synthlibMidiAlsa.h`: on Linux, the ALSA sequencer's MIDI ports, which `synthlibMidiAlsa.c` and
`synthlibMidiPortsAlsa.c` implement in place of `synthlibMidi.c` and `synthlibMidiPorts.c`, beyond what
`synthlibMidi.h` declares. `coreMidiLinux.h` builds CoreMIDI's few names on it. The code points at each as
`// notes §k`.

## 1. Endpoints

An endpoint is a handle into a registry of every port seen, by name and occurrence (the first port of a
name, the second...), not a sequencer address: ALSA gives a device a new client number when it is plugged
in again after another has taken its old one, and the shared code keeps endpoints across rescans as it
does CoreMIDI's. `synthlibMidiPortsAlsa.c` §1 has the registry, the same as Windows' winmm one.

## 2. `synthlib_midi_alsa_dest_for_source()`

What the Mac's `find_dest_for_source()` does with CoreMIDI entities. The sequencer has no entities, but all
of one device's ports belong to one client, so a source's destination is the port of the same number on
the same client (a USB interface's ports are both ways), else that client's first destination, else one of
the same name, as on Windows. `synthlibMidiPortsAlsa.c` §5.

## 3. `synthlib_midi_alsa_open_inputs()`

What `MIDIPortConnectSource()` for every source does on the Mac: one sequencer port, subscribed to from
every source present, with a thread reading it. Called at each scan, so idempotent: sources already heard
stay connected, ones gone are let go. `synthlibMidiAlsa.c` §5-§8.

## 4. `synthlib_midi_alsa_ports_changed()`

CoreMIDI's `kMIDIMsgSetupChanged`, asked for rather than sent: the application's MIDI thread asks while it
waits (SynthPatchLibEdit every fourth wait, as on Windows; EmuUtility at most ten times a second). True when the sequencer has announced a port or client coming or going since the last call
(`synthlibMidiAlsa.c` §8), or when the list of ports differs from the last call's (the backstop for a
sequencer whose announcements could not be subscribed to). `synthlibMidiPortsAlsa.c` §6.
