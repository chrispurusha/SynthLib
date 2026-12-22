# Notes for `audio/deviceLinux.c`

Linux's `audio/device.c`, behind the same `device.h`. A Linux build has this one and leaves that one out; this file is
empty elsewhere. `platform/linux/CoreAudio/CoreAudio.h` supplies the two types the header names.

## 1. miniaudio, in this file alone
`MA_API static` keeps its names out of the link: G2Alike has its own copy, and a host may load several plug-ins with one.
PulseAudio first (PipeWire answers as it), then ALSA; both libraries are opened at run time, so neither is linked.

## 2. One device for both directions
The sound server lists an output and an input separately. CoreAudio's device is both, and so are the callers' lists, so
the two are put together by the part of their names that is the unit's: `alsa_output.<unit>.<profile>`. That part is the
UID, which is saved. Monitors (what an output is playing) are left out. An id is a place in `gKnown`, which only grows.

The answers are kept for LIST_AGE_MS: a panel asks as it draws, and each device costs a question to the server.

## 3. Rate and buffer are this process's own
On the Mac they belong to the device, for every program. Here the server converts for each stream, so what is set is
remembered and used by the next `device_open()`; nothing else hears of it, and an open stream keeps what it had.
`device_is_running_somewhere()` therefore speaks for this process only. The latency is the buffer asked for, not a
measurement.

## 4. The unit's own channel order
The server gives surround positions in its own order (FL FR RL RR FC LFE SL SR), where USB and ALSA's plain device have
FL FR FC LFE RL RR SL SR, so channel 3 of an eight-channel interface came as channel 5. miniaudio 0.11.25 looks the server's map
up and then asks for a general one (AIFF's), which has other positions: the server remixes, and the Helix's dry guitar on 7
was dropped. `keep_map()` stands in for the one function it does that with and leaves the server's map. `set_order()` then
sorts the positions back; miniaudio numbers them in USB's order. A map with
any other position in it (AUX, mono, top speakers) is left as it comes.

## 5. Changes are looked for, not told
miniaudio has no notice of a device coming or going: one thread looks every two seconds while anyone is watching.

The last `device_unwatch_list()` ends the thread and waits for it. It used to run on until the library's destructor, and a
host that unloaded the plug-in at once, as REAPER's scan does, could hang (2026-12-22): the destructor runs with the
loader's lock held and waited for the thread, which was waiting for that lock to `dlopen()` PulseAudio's library. So every
watcher must unwatch before its library is unloaded, and never from its own callback.

## 6. Silence is played to a unit that is recorded
The Helix sends nothing until something is played to it: its USB output and input share a clock, and `arecord` alone gets an
I/O error (in a Parallels VM, 2026-12-22; not tried on a PC). An input stream therefore opens the same unit's output
too, playing silence, for as long as it is open. CoreAudio runs both directions by itself. If the output does not open, the input goes on.
