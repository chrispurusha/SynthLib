# Linux port - plan

Living design note, started 2026-12-19. Covers every product on SynthLib. Read it first in a Linux session: it was
written on the Mac, for a session that has none of the Mac session's memory. The Windows port
(`G2Alike/Docs/windows-port-plan.md`) is the template; most of what it learnt holds here.

## The decisions

- **Cross-build on the Mac, run in a VM.** As llvm-mingw does for Windows, zig builds for Linux from the Mac: one
  compiler for both architectures, its own glibc headers, libc++ linked in statically, so a plug-in needs nothing
  beside it but glibc. The zig in the MPC SDK (`mpc-plugin-builder-sdk/.sdk-tools/zigenv/.../ziglang/zig`, 0.17.1)
  is the one `AllAlike/tools/do-mpc` already uses for the MPC, which runs Linux on ARM.
- **Both architectures**: `x86_64-linux` and `aarch64-linux`, at **glibc 2.31** (Ubuntu 20.04, Debian 11 and
  later). A VM under Parallels on Apple silicon runs only the aarch64 build; x86_64 needs an Intel machine to run.
- **OpenGL, as on Windows.** `renderBackendSelect.h` already picks `renderBackendGL.c` off Apple. Plug-in editors
  get a GLX context on their own X11 child window; applications keep GLFW, which builds for X11.
- **Conditional only.** Linux differences go under `#if defined (__linux__)` or in their own `*X11.c` / `*Alsa.c`
  files; the Mac and Windows compile exactly what they did. Proof is the Windows rule's: preprocess before and after.
- **VST3 only**, as on Windows. The bundle is Steinberg's layout, a folder for `~/.vst3`:
  `<Product>.vst3/Contents/x86_64-linux/<Product>.so` and `.../aarch64-linux/<Product>.so`.

## What a build needs beyond zig

The editor-less plug-in needs nothing more. Everything that draws or talks to hardware needs Linux headers zig does
not carry: X11 (`Xlib.h`), GLX/OpenGL, ALSA (`asoundlib.h`), and for G2Alike libusb's udev. The plan is a
**sysroot copied out of the VM** (`~/Developer/linux-sysroot-<arch>`: `/usr/include` and the few `.so` files the
link names), so the Mac keeps building both architectures. Building natively in the VM, with the same script and
the distribution's clang, is the check that the cross build is honest.

Packages for the VM (Ubuntu 24.04 ARM64 suggested):

```
sudo apt install clang lld cmake ninja-build pkg-config git \
     libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl-dev \
     libasound2-dev libfreetype-dev libusb-1.0-0-dev libudev-dev
```

Clone inside the VM's own disk, not a Parallels shared folder (the Windows lesson: slow, and its case handling is not
to be trusted).

## The platform layers

| Layer | Mac | Windows | Linux |
|---|---|---|---|
| Plug-in entry points | `bundleEntry`/`bundleExit` | `InitDll`/`ExitDll` | `ModuleEntry`/`ModuleExit` - DONE in `synthlibPluginVst3.cpp` |
| VST3 editor window | `synthlibPluginVst3View.mm` | `synthlibPluginVst3ViewWin.cpp` (347 lines) | `synthlibPluginVst3ViewX11.cpp`: `kPlatformTypeX11EmbedWindowID`, and the host's `Steinberg::Linux::IRunLoop` (from the `IPlugFrame`) for the 30 Hz repaint timer and an fd handler on our X connection - a plug-in has no event loop of its own |
| Drawn panel | `synthlibPanelView.m` (Metal) | `synthlibPanelViewWin.c` (675 lines, HWND + WGL) | `synthlibPanelViewX11.c`: child window + GLX, the Win file's logic |
| G2Alike's canvas | `plugin/g2View.m` | `plugin/g2ViewWin.c` | `plugin/g2ViewX11.c` |
| Application window | GLFW | GLFW | GLFW (X11; Wayland later) |
| MIDI | CoreMIDI | winmm stand-ins | ALSA sequencer: `synthlibMidiAlsa.c`, `synthlibMidiPortsAlsa.c` |
| Audio (apps) | CoreAudio `device.c` | miniaudio (`audioOutputWin.c`) | miniaudio again - ALSA, PulseAudio, PipeWire and JACK behind one API |
| G2 over USB | libusb | libusb + WinUSB | libusb + a udev rule so a user can open the G2 without root |
| Prefs | `~/Library/Application Support/<app>` | `%APPDATA%\<app>` | `$XDG_CONFIG_HOME/<app>`, else `~/.config/<app>` - already in `prefs.cpp`, unverified |
| Log and backdoor | `/tmp` | `%TEMP%` | `/tmp` - already (`synthlibLog.c` has a `__linux__` branch from the MPC) |
| Fonts | Arial from the system | Arial from the system | no Arial on Linux: bundle one (DejaVu Sans or Liberation Sans) or find one with fontconfig |
| Update check | `synthlibUpdateMac.m` | `synthlibUpdateWin.c` | `synthlibUpdateLinux.c`: the whole of it, installing included (2026-12-25) |

`synthlibPluginRegistry.c` and `synthlibPluginState.c` use GCD under `__APPLE__` only; their other path is what
Windows already runs.

## Order of work, simplest first

1. **An editor-less VST3, cross-built.** DONE 2026-12-19 for Sn2Alike (prototype script, below): both
   architectures link with nothing unresolved (`-z defs`), export exactly `GetPluginFactory`, `ModuleEntry` and
   `ModuleExit`, and need only glibc 2.29+ (464 KB aarch64, 500 KB x86_64). The host draws its generic panel.
   NEXT, in the VM: load it in REAPER (it has an aarch64 Linux build), play a note, move a parameter, save and
   reopen a project.
2. **Plug-in editors on X11.** The two SynthLib files above, which bring every AllAlike plug-in and every other
   plug-in on `synthlibPanelView` (MidiSyncTool, GenBridge) at once. Needs the sysroot. Check in REAPER, Bitwig
   and Ardour: embedding, resize, HiDPI (`IPlugViewContentScaleSupport`), keyboard focus, and two instances open.
3. **Osmoser**, the simplest application: GLFW, OpenGL and MIDI only. It brings the ALSA MIDI layer into SynthLib.
4. **SynthPatchLibEdit**, then **EmuUtility** - MIDI applications on the same layers.
5. **G2Alike**: the application (libusb + udev rule, miniaudio, ALSA MIDI) and its plug-in (`g2ViewX11.c`).
6. **GenBridge and MidiSyncTool's applications** - their CoreAudio `device.c` users onto miniaudio.
7. **Releases**: `do-release-linux` beside each `do-release-windows`, chained from `do-release` with a
   `*_RELEASE_SKIP_LINUX` switch: one `.tar.gz` holding `Read Me First.txt`, LICENSE and an `x86_64/` and
   `aarch64/` folder, the VST3 bundles holding both architectures already. DONE 2026-12-22 for G2Alike, AllAlike,
   Osmoser, GenBridge and MidiSyncTool (SynthPatchLibEdit had it); how is in `build.md`, "Linux". Not EmuUtility, which
   cross-builds but has never been run on Linux.

## The scripts

`tools/do-linux-plugin` and `tools/do-linux-app` in SynthLib (2026-12-22; the owner's choice of place) cross-build every plug-in
and the applications; `build.md`, "Linux", says how. They replace the prototype `do-linux-plugin` the entries below speak of.

## Progress

**2026-12-19, Mac.** Plan written; step 1 done for Sn2Alike. `synthlibPluginVst3.cpp` has the Linux entry points
under `#elif defined (__linux__)`, between the Windows and Mac branches, which are unchanged; the Mac library builds.
Found on the way: Pulse2Alike's `P2_NO_EDITOR` build does not compile (`p2Plugin.c` includes `synthlibCcIn.h`
inside `#ifndef P2_NO_EDITOR` but uses it outside), so its MPC build fails too.

**2026-12-19, VM (Ubuntu 26.04 ARM64, REAPER 7.86 aarch64).** Step 1: Sn2Alike scans, loads, shows its 393
parameters with formatted values, plays, and keeps a parameter across save and reopen. It crashed REAPER on every
quit: a zig link has no crtbeginS, so nothing called `__cxa_finalize` and exit() ran the plug-in's static
destructors after dlclose. Fixed in `synthlibPluginState.c` (notes §8), so the MPC's VST2 has it too. Rerun with
the fix: ALL PASS, and REAPER quits cleanly. Only an offline render was checked; real-time playback needs the VM's
audio device set up in REAPER.
Step 3: Osmoser builds natively in the VM and draws on Wayland, with an ALSA sequencer branch in `src/hakenMidi.c`
and `platform/linux/`; MIDI loopback is clean. On the Mac the patch leaves the Mac and Windows preprocessed source
identical, builds, and passes uncrustify. Not yet tried with an Osmose.

**2026-12-19, VM: step 2.** `plugin/synthlibViewX11.h` (what createView() returns on Linux: window, fd, and attach,
dispatch, tick, resize, destroy), `synthlibPanelViewX11.c` (X11 + GLX, one Display per library, a shared root
context, events routed by window) and `synthlibPluginVst3ViewX11.cpp` (`kPlatformTypeX11EmbedWindowID`, the
host's IRunLoop fd handler and a 33 ms timer). AllAlike: `tools/linux/alikeLinux.{h,c}` (given with `-include`) and
one `__linux__` FONT_PATH line in each editor (Arial from msttcorefonts, else Liberation Sans). All ten AllAlike
editors build natively and draw in REAPER aarch64; dial drags, tabs, and two instances with one closed mid-draw
work. On the Mac the new SynthLib files compile to nothing on the Mac and Windows, `do-build check` passes, the ten
AllAlike files preprocess identically on both, and Sn2Alike builds for both. OPEN: in the VM, GL inside REAPER
draws nothing on the virgl driver (the same code standalone does); all results are with
`LIBGL_ALWAYS_SOFTWARE=1`. Needs real hardware or another host.

**2026-12-19, Mac: editors cross-built.** The sysroot came out of the VM into `~/Developer/linux-sysroot`:
`include/{X11,GL,KHR}`, and per architecture libX11 1.8.13 and libGL (glvnd 1.7.0) with what they need, the amd64
ones from Ubuntu's archive. The prototype `do-linux-plugin` now builds the editor by default (`--no-editor` for
stage 1): FreeType static per architecture (zig through cmake, into `SynthLib/build/linux-<arch>/deps`), SynthLib
and the SDK as an archive, Osmoser's `platform/linux` MIDI stand-ins, and `-Wno-date-time`, since zig makes
`__DATE__` an error. Sn2Alike, both architectures: 1.6-1.7 MB, no warnings, and it needs only libX11, libGL and
glibc 2.29. The aarch64 build PASSES in REAPER in the VM (software GL): the editor draws as the native build does,
a dial drag changes its parameter, and REAPER saves and quits cleanly. x86_64 not yet run anywhere.

**2026-12-19, VM: step 4a, SynthPatchLibEdit.** A new `platform/linux/` (`coreMidiLinux.h`, `synthlibMidiAlsa.c`,
`synthlibMidiPortsAlsa.c`, `miscLinux.c`, `swaps.txt`), and `__linux__` branches in `sysIncludes.h`, `graphics.c` (fonts)
and `midiComms.c`. ALSA specifics: SysEx to a card's port is paced at wire speed, because the sequencer drops what
overflows rawmidi's 4 KB buffer; a System:Announce subscription re-subscribes a replugged source, which CoreMIDI does
by itself; and a full client pool is retried. Tested in the VM against a fake device and Midi Through, not a real
synth. On the Mac it preprocesses identically for the Mac and Windows, builds for both, and is formatted. A plain GLFW
window is black on the VM's virgl driver too, so that problem is the VM's GL, not REAPER.

**2026-12-19, VM: step 4b, EmuUtility.** The same two ALSA files as SynthPatchLibEdit's (byte-identical copies), a
`coreMidiLinux.h` with a `MIDIPacketList` shape so `midi_read_cb` runs unchanged, and `__linux__` branches in
`midiComms.c` (a condition-variable `midi_wait()` in place of the run loop, polling the port list for changes),
`sysIncludes.h` (`<math.h>`, which CoreFoundation brings in on the Mac) and `graphics.c` (fonts). Tested in the VM
against a fake E-mu, replug included. On the Mac it preprocesses identically and builds. SynthPatchLibEdit's ALSA
layer now reports only other programs' subscribable ports as a change, since EmuUtility resets its session on each.

**2026-12-19, Mac: the MIDI move and the first Linux release scripts.** The ALSA layer moved into SynthLib (`src/synthlibMidiAlsa.{c,h}`,
`src/synthlibMidiPortsAlsa.c`, `src/coreMidiLinux.h`, each `.c` empty off Linux); on the Mac `do-build check` passes and
SynthPatchLibEdit (Mac, Windows) and EmuUtility build against it. Plug-ins leave both ALSA files out and keep their
stubs: a plug-in opens no MIDI of its own. SynthPatchLibEdit gained `tools/do-linux` (zig, GLFW X11 and FreeType from
ThirdParty) and `do-release-linux` (one `.tar.gz`, x86_64 and aarch64), run by `do-release` after Windows
(`SYNTHPATCHLIBEDIT_RELEASE_SKIP_LINUX`). The binaries need glibc 2.29, libGL and libasound; GLFW opens X11 itself.
The VM session closed here, so the release archive still waits for its first run on Linux.

**2026-12-22, VM: step 5, G2Alike, and the MIDI plug-ins.** Built natively from the Mac checkouts, output outside them.
Every changed existing file preprocesses as before for the Mac and Windows; nothing has been compiled there yet.
- **G2Alike, application**: a Linux block in `cmake/platform.cmake`, `platform/linux/` (`linuxCompat.h`, `miscLinux.c`, the
  udev rule `70-g2alike.rules`), a Linux transport in `src/midiInput.c`, and the Windows build's miniaudio output with
  Linux branches (PulseAudio/PipeWire, then ALSA). It draws, loads a patch, and plays from ALSA MIDI: 53-58% load for
  four voices of 02 Big Pad on this VM. No realtime priority for its audio threads yet. A G2 connects, reads and takes a knob edit over USB.
- **G2Alike, plug-in**: `plugin/g2ViewX11.c`. In REAPER it opens, draws, saves and quits. Its input, and sound from a
  patch in the plug-in, are untried. A build adds `g2ViewX11.c` and force-includes `linuxCompat.h`.
- **MidiSyncTool**: `platform/linux/msMidiAlsa.c` (with `swaps.txt`), on SynthLib's new `synthlibMidiTimedAlsa.{c,h}`
  (MIDI scheduled in the kernel) and `platform/linux/CoreAudio/HostTime.h`, which needs `-I SynthLib/platform/linux`.
  Clocks through Midi Through: median 0.13 ms late. Opens and draws in REAPER; untried with a real instrument.
- **MidiSeqTool**: needs no change.
- **SynthLib**: also `synthlibFontLinux.{c,h}`, the one list of Linux font paths; new ports use it.
- **Osmoser**: the font list, and `synthlibMidiTimedAlsa.c` left out in `swaps.txt`, as its other ALSA files are.
- **GenBridge**: `platform/linux/gbMidiAlsa.c` with `swaps.txt`, and SynthLib's new `audio/deviceLinux.c` in place of
  `audio/device.c` (miniaudio, from `ThirdParty/miniaudio`; `-ldl`). Builds, opens and draws in REAPER. The device code records
  all eight channels of a USB interface, in the unit's order; GenBridge itself has not bridged one yet.

**2026-12-25, Mac and VM: updates, the installer, and the products that had no Linux build.**
- **SynthLib**: `src/synthlibUpdateLinux.c` (`synthlibUpdate.md` §12), so Check for Updates and Download and Install work in every product built from now on.
- **ChrisPurushaInstaller, SwapHost, Turnaround, EmuUtility** have `do-release-linux`. The first two have been worked by hand in the VM.
- **SwapHost and Turnaround in REAPER** (aarch64): both open and draw; SwapHost changes sounds by program change, Turnaround plays its fills.
- **MidiSeqTool** builds; it has never been released.
- The x86_64 SwapHost and installer core have been run there through Rosetta, without their windows: the VM has no x86_64 libX11.
