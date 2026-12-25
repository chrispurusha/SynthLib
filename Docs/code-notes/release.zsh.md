# tools/release.zsh

What every product's release scripts share. A script sources it from the product's folder, names what it builds and gives
its own Read Me; the platform is taken from the script's name, `do-release` (the Mac), `do-release-windows`,
`do-release-linux` or `do-release-mpc`.

```zsh
set -e
cd ${0:a:h}
source ../SynthLib/tools/release.zsh

release_begin MySynth "$@"
release_mac_app MySynth                    # MySynth.xcodeproj
release_mac_plugins .                      # ./do-plugin
release_read_me <<EOF
MySynth $VERSION_CLEAN
...
EOF
release_pack
release_others MYSYNTH windows linux       # MYSYNTH_RELEASE_SKIP_WINDOWS=1 leaves one out
```

## 1. The version

Tags are `V<major>.<minor>.<patch>[-beta.<n>]` and the newest tag is the source of truth, by version and not by date;
`MARKETING_VERSION` in an Xcode project is ignored. A release is built before its tag exists, so its first argument says
which part to raise.

| Argument | `V0.5.1-beta.1` becomes | `V1.1.1` becomes |
|---|---|---|
| `beta` | `V0.5.1-beta.2` | refused: it is finished |
| `patch` | `V0.5.2-beta.1` | `V1.1.2` |
| `minor` | `V0.6.0-beta.1` | `V1.2.0` |
| `major` | `V1.0.0-beta.1` | `V2.0.0` |
| `final` | `V0.5.1` | |

A version is used as given, with a `V` added; no argument rebuilds the newest tag. The second argument is the folder for the
result, the Desktop if there is none. No script makes or pushes a tag: `release_tag_hint` prints the commands when the
version has none, once, from the script that was run and not from those it runs.

`release_stage <Name> <version> [folder]` is `release_begin` without these rules, for a product with its own.

## 2. What is checked

A release stops when a program or plug-in is not built for every architecture, when the version is missing from its plist or
its binary (its About box or a host would show another), when a Mac bundle's signature does not verify, when a Windows
program would open a console window, or when a licence that must travel with it is missing.

## 3. Where it builds

Everything is staged in a temporary folder that is removed however the script ends. A plug-in left behind in a folder that a
host scans is a second bundle with the same name and ids, and the host may load that one. `do-plugin` is run with
`--no-install`, so what is installed for testing is untouched.

## 4. Hooks

`fill_app <app>`, if the product defines it, adds files to the application before the signature seals them. `$VST3_DIR` and
`$AU_DIR` send the two plug-in formats to folders of their own.

## 5. Applications

`release_mac_plugins` also takes the application of each product that has one, to the top of the disk image beside a link to
`/Applications`.

## 6. Private code

A private source file says so on a line of its own under its header: `// PRIVATE, never public.` or `// PRIVATE for now.`
A release stops if a tracked file of the product or of SynthLib has such a line, or matches a word in
`~/.config/synthlib/private-words` (or `$SYNTHLIB_PRIVATE_WORDS`): one extended regular expression a line, no empty lines,
kept off the repository. Without that file only the lines are looked for. A private product sets `RELEASE_PRIVATE=1` before
`release_begin` or `release_stage`.

## 7. What a Linux archive holds

The first file in a Linux `.tar.gz` is `Contents.txt`: each plug-in (`X.vst3`) and program (`X`) in it, one a line. ChrisPurushaInstaller reads the
archive's first bytes for it, so it offers only what is there. Being first is what makes that possible: a `.tar.gz` has no list of its own.
An archive from before 2026-12-25 has none, and everything the product's `installer.txt` names is offered.
