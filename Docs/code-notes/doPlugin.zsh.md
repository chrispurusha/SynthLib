# tools/doPlugin.zsh

The one build of a plug-in, and of its application, for the Mac. A product's `do-plugin` sets what is its own and sources this file as its last
line.

## 1. Settings

A `do-plugin` needs `HERE` (its own folder), `PREFIX`, `PLUGIN_NAME`, `DESCRIPTION`, `AU_SUBTYPE` and `SOURCES`:

```zsh
#!/bin/zsh
HERE="${${(%):-%x}:A:h}"
PREFIX=MY
PLUGIN_NAME="MySynth"
DESCRIPTION="a synthesizer"
AU_SUBTYPE="MySy"
SOURCES=(
    "$HERE/plugin/myPlugin.c"
)
source "${SYNTHLIB_DIR:-$HERE/../SynthLib}/tools/doPlugin.zsh"
```

`HERE` is written that way because `$0` is another script's name when the file is only read (§4).

| Setting | Default | |
|---|---|---|
| `PREFIX` | | names the environment's settings (`MY_VERSION`, `MY_PLUGIN_OUT_DIR`, ...) |
| `DEFINE_PREFIX` | `PREFIX` | names the defines, `MY_VERSION_STRING` and `MY_AU_VERSION`, where the sources use another |
| `AU_TYPE` | `aumu` | `aufx` for an effect |
| `AU_MANUFACTURER` | `CPur` | |
| `AU_NAME`, `AU_DESCRIPTION` | `Chris Purusha: <name>`, `<name> - <DESCRIPTION>` | what a host lists |
| `BUNDLE_ID` | `com.chrispurusha.<name in lower case>` | `.vst3` and `.au` are added |
| `AU_VIEW_CLASS` | `<name>AUView` | the Objective-C class of the Audio Unit's editor |
| `AU_SANDBOX_SAFE` | `false` | |
| `MORE_AUDIO_UNITS` | | further entries for the same component: `"type|subtype|name|description"` |
| `LOG_NAME` | the name in lower case | the log's gate file, `/tmp/<LOG_NAME>-log` |
| `DEFAULT_VERSION`, `VERSION_STRING`, `BUNDLE_VERSION` | | §3 |
| `FORMATS` | `(vst3 au)`, and `app` with `APP` | what no argument builds |
| `APP`, `APP_SOURCES`, `LIBRARIAN` | | §7 |
| `ARCHS` | `(-arch arm64 -arch x86_64)` | for a product that can only be built for one |
| `WARNFLAGS` | `(-Wall -Wextra)` | |
| `MORE_DEFS`, `MORE_INCLUDES`, `MORE_LIBS`, `ARCHIVES` | | added to the compiler's and the linker's |
| `PLUGINS`, `select_plugin` | | §6 |

The includes are the product's `src/` and `plugin/`, every folder a source is in, `MORE_INCLUDES` and SynthLib's. A `.m`
in `SOURCES` is compiled with ARC, a `.cpp` as C++14.

Three functions, each optional:

- `source_flags <source>` prints extra compiler flags for that file, one word each.
- `before_build` runs after SynthLib is built and before anything is compiled.
- `fill_bundle <bundle>` adds files to a bundle before it is signed.

## 2. What must match the C

`BUNDLE_ID`, `AU_TYPE`, `AU_SUBTYPE` and `AU_MANUFACTURER` must be the descriptor's. The wrapper finds its own bundle by
the identifier to tell a host where the editor's class is, so a mismatch is a plug-in that loads and plays with no editor.
`AU_VIEW_CLASS` is global to the process, so two plug-ins must never share one (synthlibPluginAuView.m).

## 3. The version

In order: `VERSION_STRING` if already set, the environment's `P_VERSION`, `DEFAULT_VERSION`, a `VERSION` file in the
product's folder or the one above, `git describe`, `0.1.0`. A release passes `P_VERSION`, because it builds before its tag
exists. `BUNDLE_VERSION` is what the plists say, the same unless a product sets it.

## 4. Read by the other platforms' builds

The Linux, Windows and MPC scripts compile the same list with their own compilers. They set `DO_PLUGIN_READ=1` and source
the `do-plugin`, in a function or a subshell; it returns once `PLUGIN_NAME`, `SOURCES`, `DEFS`, `VERSION_STRING` and
`AU_VERSION` are set and builds nothing. A script that wants another version sets `VERSION_STRING` first.

The PowerShell scripts cannot source zsh and read the text instead: keep `PLUGIN_NAME="..."` and `PREFIX=` at the start of
a line, and `SOURCES=(` on a line of its own with one quoted path to a line.

## 5. Installing

Each bundle is installed as soon as it is built, over the one before, since a host loads the copy in its plug-in folder
and never the one in `build/`.

- **A build sent somewhere else is not installed.** An old revision built into another folder for a comparison has the same
  class ids; a host indexes by those, so once both were installed it could load either.
- **The folder is checked before the old bundle is removed.** A macOS upgrade resets `Components` to `root:wheel 755`. An
  `rm -rf` there empties the bundle and then fails on the folder, leaving a hollow one that a host still lists.
- **Replaced, not copied over**: `cp -R` onto a bundle merges, so a file dropped from the build would live on.
- `AudioComponentRegistrar` is killed after an Audio Unit is installed; until it starts again macOS gives hosts the old one.

## 6. Several plug-ins from one product

`PLUGINS=(one two)` names them, and `select_plugin <name>` sets every setting that differs, `SOURCES` included. Each name is
also an argument: `./do-plugin two vst3`.

## 7. The application

`APP=1` gives the product an application, `<name>.app`, from the same objects; with several plug-ins (§6), `APP=<key>` names the
one that has it. `APP_SOURCES` are compiled for it alone, and `LIBRARIAN` is the `tSynthLibLibrarianDesc` in them; without one
there is no librarian. It is installed in `/Applications`, with an icon made from the product's `icon/AppIcon-1024.png`. Once installed,
the copy in `build/` is removed: with two, Spotlight lists both and macOS may open either.
