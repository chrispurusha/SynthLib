# synthlibMidiTimedAlsa.c notes

`src/synthlibMidiTimedAlsa.{c,h}`: MIDI stamped with the time it belongs at, on the ALSA sequencer, for the plug-ins that
keep time (first user: MidiSyncTool). Written 2026-12-22. Empty off Linux. It uses `synthlibMidiPortsAlsa.c` for the ports,
so a plug-in that links it leaves the MIDI stubs out.

## 1. The host clock
CoreMIDI and CoreAudio share the Mac's host clock. Here it is CLOCK_MONOTONIC in nanoseconds, given CoreAudio's names by
`platform/linux/CoreAudio/HostTime.h`, so the timing code includes `<CoreAudio/HostTime.h>` on both. A Linux build adds
`-I SynthLib/platform/linux`. The folder is on no other platform's include path.

## 2. `synthlib_midi_timed_send()`
The kernel's sequencer queue holds the event until it is due, as CoreMIDI does with a stamped packet. The time given is
the queue's own, found from the host's by `gQueueZero`, which `calibrate()` measures at the start and once a second after.
Not a relative time: the kernel counts one from the queue's last tick, not from the present, so events left up to a tick
early. The queue's timer is asked for 4000 ticks a second; the kernel's own choice, 1000, rounds a clock to a millisecond.

Called from the audio thread: the event is built by hand (alsa-lib's encoder holds state), and
`snd_seq_event_output_direct()` with a fixed-length event is one write() that touches nothing shared. SysEx is refused for that reason.

## 3. Arrival times
The input port has the kernel stamp each event with the queue's time as it arrives, and `gQueueZero` makes that the
host's, so the service thread's own delay in waking is not in the answer.

## 4. `synthlib_midi_timed_defer()`
What a GCD worker does on the Mac: connecting a source takes locks, and a parameter can ask for it in process(). An atomic
store and a write to an eventfd; the service thread does the work.

## 5. Unloading
A host may unload the plug-in. A thread left running in its code would crash the host, so the library's destructor wakes the
thread and joins it.
