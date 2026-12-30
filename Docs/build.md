# Building SynthLib

SynthLib is one checkout, beside the projects that use it, with one build.

```
GitHub/
  SynthLib/      this repo
  G2AlikeMaths/  the G2 sound engine: G2Alike compiles its engine/, ModAlike links its library
  G2Alike/       and every other project
  AllAlike/      holding Pulse2Alike/ and TiAlike/, one level further down
```

## Getting it

```
git clone --recurse-submodules https://github.com/chrispurusha/SynthLib.git
```

Or, in an existing clone, `git submodule update --init --recursive`. glfw, freetype and libusb are
submodules in `ThirdParty/`.

Needs Xcode's command line tools, and for the third-party libraries:

```
brew install cmake autoconf automake libtool
```

The VST3 half needs the [VST3 SDK](https://github.com/steinbergmedia/vst3sdk) at `~/Documents/vst3sdk`, or wherever
`$VST3_SDK` points. It is not built first: its headers and six source files go straight into the library. Without
it the library is built with a warning and no VST3 wrapper, so Audio Unit and application builds still work.

## Building it

```
./do-build              whatever is out of date
./do-build check        then link every object, to prove nothing is unresolved or defined twice
./do-build thirdparty   rebuild freetype, glfw and libusb
./do-build clean        remove build/
```

Nothing needs running by hand: every product runs `do-build` before it links, and it takes a twentieth of a second
when nothing has changed. A first build takes about 20 seconds on an M4, third-party libraries included.

Everything lands in `build/`, universal (arm64 + x86_64) at macOS 12.0, and nothing is written into the submodules
except libusb's generated `configure`:

| File | |
|---|---|
| `build/libSynthLib.a` | Every source in `src/`, `audio/` and `plugin/`, the VST3 wrapper, and the SDK files it needs |
| `build/libfreetype.a` | Every product that draws |
| `build/libglfw3.a` | Applications with a GLFW window |
| `build/libusb-1.0.a` | G2Alike |

A new source file in one of those three folders is picked up by itself. `plugin/synthlibPluginVst3ViewWin.cpp` is
Windows only and is left out.

The flags are the same for everything: `-O2 -g`, C17, C++17, ARC for Objective-C. A product's Debug configuration
does not change them, so SynthLib stays `-O2` in a Debug build.

## Using it

Includes, with `SL=../SynthLib`:

```
-I$SL/src -I$SL/audio -I$SL/plugin -I$SL/ThirdParty/glfw/include -I$SL/ThirdParty/freetype/include
```

A script sets `SL="${SYNTHLIB_DIR:-$HERE/../SynthLib}"` (`../../SynthLib` inside AllAlike) and runs `"$SL/do-build"` first.

**A plug-in links:**

```
-Wl,-dead_strip -Wl,-S -Wl,-u,_GetPluginFactory  $SL/build/libSynthLib.a $SL/build/libfreetype.a     (VST3)
-Wl,-dead_strip -Wl,-S -Wl,-u,_SynthLibAUFactory $SL/build/libSynthLib.a $SL/build/libfreetype.a     (Audio Unit)
```

**`-u` is essential.** A linker takes an object from an archive only if something refers to it, and nothing in a
plug-in refers to its entry point: only the host does. Without `-u` the wrapper is silently left out and the bundle
links, loads and has no factory. `-S` drops the library's debug map from the bundle.

**An application (Xcode)** has:

- a first build phase running `"$PROJECT_DIR/../SynthLib/do-build"`, which declares `build/libSynthLib.a` as its
  output, with `ENABLE_USER_SCRIPT_SANDBOXING = NO` because it writes outside the project;
- `libSynthLib.a`, the libraries it uses, and `-framework Metal -framework QuartzCore` in `OTHER_LDFLAGS`. Metal
  has to be named: the library is built without modules, so nothing links it automatically;
- the `SynthLib/src` group in the navigator for browsing, but not in the target's synchronized folders.

## Rules

- **SynthLib expects nothing from a product.** No application-named settings, no `#ifdef` for one application, and
  no symbol a product must define. What differs is passed in at run time: `SYNTHLIB_APP_INIT()`,
  `SYNTHLIB_LOG_INIT()`, `configure_synthlib_theme()`, the `synthlib_set_*_hook()` calls and
  `SYNTHLIB_PLUGIN_REGISTER()`. `./do-build check` proves the link half of this.
- **Run time, not compile time, for a product's own macros.** A product may give `synthlibDefs.h`'s names its own
  values in its own sources. SynthLib's objects were compiled with the defaults and do not see them.
- **Nothing registers itself from inside the library.** A constructor in an object nothing refers to never runs.
  Registration macros expand in the product's source for this reason.
- **The one thing a product compiles from SynthLib** is `SYNTHLIB_AU_VIEW_FACTORY`, because a host looks that class
  up by name. See `plugin/synthlibAuViewFactory.h`.

## Things worth knowing

- **libusb's `pipe2`.** The macOS 27 SDK declares it and `configure` finds it, but it exists only from macOS 27, so a
  library built that way would crash on anything older. `do-build` passes `ac_cv_func_pipe2=no`.
- **`make` compares whole seconds here.** A source saved in the same second its object was compiled is not seen as
  changed. Only a script can manage that; a test that edits and rebuilds in a loop should wait two seconds first.
- **The library is locked while it builds**, so two products building at once take turns.
- **A release records the commit.** Each `do-release` adds SynthLib's hash to the `.dmg`'s `Read Me First.txt`, as
  there is no longer a pin in the product's own history.

## Windows

Windows is a separate platform build and does not use this library. Its scripts compile SynthLib's sources directly,
with `SYNTHLIB_PLUGIN_BUILD` and `SYNTHLIB_NO_GL_BACKEND` still meaningful there, and build third-party code from
`ThirdParty/` for each architecture. See `Docs/windows-port-plan.md` in G2Alike.

A plug-in that draws its own panel (`synthlibPanelView.h`) uses `plugin/synthlibPanelViewWin.c` there in place
of `synthlibPanelView.m`; on the Mac that file compiles to nothing. The AllAlike plug-ins build this way with
`AllAlike/tools/do-windows-plugin`, which also links SynthLib's objects as an archive so unused files (the
GLFW window) drop out, and puts FreeType in `build/windows-<arch>/deps`.

**`tools/do-windows-app <folder>`** (2026-12-24) builds an application, Osmoser or SynthPatchLibEdit, as `tools/do-linux-app` does
for Linux: `platform/windows/swaps.txt` names the files left out and every `.c` there is added. Both read
`platform/extras.zsh` for sources and include folders outside `src/`. MIDI is winmm (`src/synthlibMidiWin.c`,
`synthlibMidiPortsWin.c`); a product defines `SYNTHLIB_NO_WINDOWS_MIDI` to have none.

To try a plug-in on Windows without a DAW, `tools/do-vst3hostwin.ps1` builds `tools/vst3hostwin.exe`, a small
host with audio, MIDI in, the computer keyboard and both DPI modes (`Docs/code-notes/vst3hostwin.cpp.md`).

## Linux (2026-12-19, started)

Cross-built on the Mac with zig, as the MPC build is, for `x86_64-linux` and `aarch64-linux` at glibc 2.31; run in
a VM. The plan, the platform layers and the order of work are in `Docs/linux-port-plan.md`. SynthPatchLibEdit's
`tools/do-linux` was the first script that builds a product for Linux.

Two scripts here do it for the other products (2026-12-22), each given the product's folder:
- **`tools/do-linux-plugin <folder>...`** builds VST3 bundles, taking the sources and defines from each `do-plugin`, into
  `<folder>/build/linux/<Name>.vst3`, both architectures in one bundle. SynthLib and FreeType are built once per run.
  `--library` builds only those and libusb, into `build/linux-<arch>/plugin/`, for a product's own script to link.
- **`tools/do-linux-app <folder>`** builds an application, Osmoser or G2Alike, into `<folder>/build-linux-<arch>/`. G2Alike's
  libusb watches netlink and not udev, so the program needs no libudev.

What a product does differently on Linux is in its `platform/linux/`: `swaps.txt` names the files left out, every `.c` there is
added, and `linuxCompat.h` is included ahead of every file. `$LINUX_VERSION` sets the version shown.

**A release**: a product's `do-release-linux` makes one `<Name>-<version>-linux.tar.gz` ("Plug-ins and releases", below). Linux
builds have no update check yet.

**zig**: any recent one on the `PATH`, or `$ZIG`; the scripts also find the one the MPC plug-in SDK installs. zig
brings glibc's and libc++'s headers and stubs for every target, so nothing else of a Linux C library is needed.

**The sysroot** (`$LINUX_SYSROOT`, default `~/Developer/linux-sysroot`) holds what zig does not: the headers and
shared libraries of X11, GL and ALSA, copied from a Linux machine's `-dev` packages, for each architecture.

| | |
|---|---|
| `include/` | `X11/` (with `extensions/` and `Xcursor/`), `GL/`, `KHR/`, `alsa/` and `asoundlib.h` |
| `lib/<arch>-linux-gnu/` | `libX11`, `libxcb`, `libXau`, `libXdmcp`, `libGL` (glvnd: with `libGLX`, `libGLdispatch`), `libXrandr`, `libXinerama`, `libXcursor`, `libXi`, `libXrender`, `libXext`, `libXfixes`, `libasound`: each `.so.N` with its unversioned `.so` link |

The libraries may be newer than the glibc aimed at; the link does not check what they need themselves
(`--allow-shlib-undefined`), and the result's own glibc symbols are checked instead. Ubuntu's packages, from
`archive.ubuntu.com` (amd64) and `ports.ubuntu.com` (arm64), serve for both architectures.

## The Akai MPC and Force (2026-11-21)

`plugin/synthlibPluginVst2.c` is the VST2 wrapper those machines need (they run Linux on ARM and load nothing
else). It is not in `libSynthLib.a`: it needs the MPC plug-in SDK's `framework/mpc_vst2_abi.h` on the include
path and compiles to nothing without it. A product builds for the MPC with its own script, compiling the few
SynthLib files it needs from source with the SDK's zig, for `arm-linux-gnueabihf.2.31` (Cortex-A17) and
`aarch64-linux-gnu.2.31` (Cortex-A55), with `SYNTHLIB_NO_EDITOR` defined. AllAlike's `do-mpc` does this for
seven of its products, taking the sources from each product's `do-plugin`.

## Plug-ins and releases (2026-12-23)

Two scripts here are sourced by every product's own, which then hold only what is the product's:

- **`tools/doPlugin.zsh`** is the body of a `do-plugin`: the VST3, the Audio Unit and, where a product has one, the application
  (`./do-plugin app`), universal, signed and installed. The Windows,
  Linux and MPC builds take the name, sources and defines from the same `do-plugin`. Its settings are in
  `Docs/code-notes/doPlugin.zsh.md`.
- **`tools/release.zsh`** is the body of a `do-release` for every platform: the version, the checks, the `.dmg`, `.zip` or
  `.tar.gz`. See `Docs/code-notes/release.zsh.md`.

## Formatting (2026-12-24)

`uncrustify.cfg` here is every project's, and `tools/doUncrustify.zsh` the body of each `do-uncrustify`, which names the folders
(`format_sources`) and any files to leave (`SKIP`). One file is formatted at a time: uncrustify carries state from one file to the
next. Files that say `Generated; do not edit` are left alone. Needs `brew install uncrustify`.

## Playing a plug-in without a DAW

`tools/do-aurecord` builds `build/aurecord`, which plays an installed Audio Unit from a score to a WAV and films its window:
[aurecord.md](aurecord.md).

## Local signing

`tools/app-icon <1024-pixel png> <app>` puts an icon in an application, before it is signed; `tools/iconDraw.py` has the parts a product's own `icon/make_icon.py` draws one from. A `do-plugin`
takes `icon/AppIcon-1024.png` by itself.

`tools/sign-local <app>` signs an application built for this Mac. With a certificate called "Local App Signing" in the keychain every
build has the same identity, so macOS keeps the permissions given to it (folders, microphone). Without one it signs ad-hoc, and macOS may
ask again after each build. The certificate is self-made and trusted by nobody else, so releases stay ad-hoc. `$SYNTHLIB_SIGN_ID` names another.
The first use asks for the keychain's password in a window: Always Allow. A build waits 30 seconds for that, then signs ad-hoc.
