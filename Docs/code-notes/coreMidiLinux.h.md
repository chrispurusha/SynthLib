# coreMidiLinux.h notes

`src/coreMidiLinux.h`: on Linux, CoreMIDI's few names, which the applications' `midiComms.c` use, built on
the ALSA sequencer (`synthlibMidiAlsa.h`). An application's `src/sysIncludes.h` includes it on Linux in place
of `<CoreMIDI/CoreMIDI.h>`, as Windows builds include their own `platform/windows/coreMidiWin.h`. The code
points at each as `// notes §k`.

## 1. `MIDIPacket`, `MIDIPacketList`

CoreMIDI's packet list, in the shape `midi_read_cb` reads it, so that the read callback and its SysEx
reassembly are the Mac's code unchanged: the ALSA reader's bytes are put in a list of one packet
(EmuUtility's `midi_receive_alsa` in its `midiComms.c`). A packet's data is sized for the longest message the reader passes
on, and there is only ever one packet, so `MIDIPacketNext` is never followed to a packet that is not there.
