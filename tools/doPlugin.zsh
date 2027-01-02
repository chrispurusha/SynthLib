# The body of every product's do-plugin: the VST3, the Audio Unit and the stand-alone application, universal, ad-hoc signed and installed. A do-plugin
# sets what is its own and sources this; Docs/code-notes/doPlugin.zsh.md lists the settings.
#
#   ./do-plugin            every format the product has, and installs them
#   ./do-plugin vst3       one format; also au, and app
#   ./do-plugin --no-install
#
# Environment, P being the product's PREFIX: P_VERSION, P_NO_INSTALL=1, P_NO_WERROR=1, P_PLUGIN_OUT_DIR, P_VST3_INSTALL,
# P_AU_INSTALL, P_APP_INSTALL; and for all of them VST3_SDK, SYNTHLIB_DIR, G2AM_DIR, SYNTHLIB_RELEASE_BUILD=1.

SL="${SYNTHLIB_DIR:-${${(%):-%x}:A:h:h}}"
SL="${SL:A}"

own() { print -r -- "${(P)${:-${PREFIX}_$1}}" }    # the environment's P_$1

# --- What a do-plugin leaves out - notes §2 -------------------------------------------------------------------------

: ${DEFINE_PREFIX:=$PREFIX} ${AU_TYPE:=aumu} ${AU_MANUFACTURER:=CPur} ${LOG_NAME:=${(L)PLUGIN_NAME}}
: ${AU_VIEW_CLASS:=${PLUGIN_NAME}AUView} ${BUNDLE_ID:=com.chrispurusha.${(L)PLUGIN_NAME}} ${AU_SANDBOX_SAFE:=false}
: ${AU_NAME:="Chris Purusha: $PLUGIN_NAME"} ${AU_DESCRIPTION:="$PLUGIN_NAME - $DESCRIPTION"}

plugin_version() {    # notes §3
    local v=$(own VERSION) f

    if [[ -z $v && -n $DEFAULT_VERSION ]]; then
        v=$DEFAULT_VERSION
    fi

    for f in $HERE/VERSION $HERE/../VERSION; do
        [[ -z $v && -f $f ]] && v=$(<$f)
    done
    [[ -z $v ]] && v=$(git -C $HERE describe --tags --always --dirty 2>/dev/null)
    v=${v#[Vv]}
    print -r -- ${v:-0.1.0}
}

: ${VERSION_STRING:=$(plugin_version)}
: ${BUNDLE_VERSION:=$VERSION_STRING}
VERSION_CORE="${BUNDLE_VERSION%%-*}"
VERSION_PARTS=(${(s:.:)VERSION_CORE})
# The Audio Unit's version as a number, 0xMMMMmmbb - the plist's and the component's own from one place
AU_VERSION=$(( (${VERSION_PARTS[1]:-0} << 16) | (${VERSION_PARTS[2]:-0} << 8) | ${VERSION_PARTS[3]:-0} ))

DEFS=(-D${DEFINE_PREFIX}_VERSION_STRING="\"$VERSION_STRING\"" -DSYNTHLIB_VERSION_STRING="\"$VERSION_STRING\"" -D${DEFINE_PREFIX}_AU_VERSION=$AU_VERSION
      $MORE_DEFS)
[[ -n $SYNTHLIB_RELEASE_BUILD ]] && DEFS+=(-DSYNTHLIB_RELEASE_BUILD=1)

[[ -n $DO_PLUGIN_READ ]] && return 0    # notes §4: another platform's build wanted the settings alone

# --- The command line ------------------------------------------------------------------------------------------------

set -e
unsetopt nomatch
HERE="${HERE:A}"
SDK="${VST3_SDK:-$HOME/Documents/vst3sdk}"
INSTALL=1
WANTED=()
CHOSEN=()
[[ -n $(own NO_INSTALL) ]] && INSTALL=0

for arg in "$@"; do
    case "$arg" in
        vst3|VST3)       WANTED+=(vst3) ;;
        au|AU|audiounit) WANTED+=(au) ;;
        app|App)         WANTED+=(app) ;;
        all)             WANTED=(vst3 au ${APP:+app}) ;;
        --no-install)    INSTALL=0 ;;
        *)
            if (( ${PLUGINS[(I)$arg]} )); then
                CHOSEN+=("$arg")
                continue
            fi
            print -u2 "usage: ${ZSH_ARGZERO:t} [vst3|au|app|all] ${PLUGINS:+[${(j:|:)PLUGINS}] }[--no-install]"
            exit 2
            ;;
    esac
done
(( ${#WANTED} )) && FORMATS=($WANTED)
(( ${#FORMATS} )) || FORMATS=(vst3 au ${APP:+app})    # notes §7: APP=1 in the do-plugin of a product that has one

if (( ${FORMATS[(I)app]} )) && [[ -z $APP ]]; then
    print "$PLUGIN_NAME has no stand-alone application."
    FORMATS=(${FORMATS:#app})
    (( ${#FORMATS} )) || exit 0
fi

OUT_DIR=$(own PLUGIN_OUT_DIR)
if [[ -n $OUT_DIR && $OUT_DIR != $HERE/build ]] && (( INSTALL )); then    # notes §5
    print "Not installing: ${PREFIX}_PLUGIN_OUT_DIR names a build of its own, not the working copy."
    INSTALL=0
fi
OUT_DIR="${OUT_DIR:-$HERE/build}"
VST3_INSTALL_DIR=${$(own VST3_INSTALL):-/Library/Audio/Plug-Ins/VST3}
AU_INSTALL_DIR=${$(own AU_INSTALL):-/Library/Audio/Plug-Ins/Components}
APP_INSTALL_DIR=${$(own APP_INSTALL):-/Applications}

if (( ${FORMATS[(I)vst3]} )) && [[ ! -d "$SDK/pluginterfaces" ]]; then
    print -u2 "error: VST3 SDK not found at $SDK"
    print -u2 "       set VST3_SDK to its location, or build the Audio Unit alone with: ${ZSH_ARGZERO:t} au"
    exit 1
fi

# --- Compile: the product's own sources once, linked into each format -----------------------------------------------

"$SL/do-build"
(( $+functions[before_build] )) && before_build

(( $+ARCHS )) || ARCHS=(-arch arm64 -arch x86_64)
MIN=-mmacosx-version-min=12.0
(( $+WARNFLAGS )) || WARNFLAGS=(-Wall -Wextra)
LIBS=($ARCHIVES "$SL/build/libSynthLib.a" "$SL/build/libfreetype.a"
      -framework CoreFoundation -framework CoreAudio -framework CoreMIDI -framework Cocoa -framework Metal -framework QuartzCore
      $MORE_LIBS)
AU_LIBS=(-framework AudioToolbox -framework AudioUnit)

OBJDIR="$(mktemp -d)"
trap 'rm -rf "$OBJDIR"' EXIT

compile() {    # <source> <object>
    local flags=() werror=(-Werror)

    # Warnings are errors in the product's own sources; a file it marks -w, or another project's, is not this one's to fix
    [[ -n $(own NO_WERROR) || $1 != $HERE/* ]] && werror=()
    (( $+functions[source_flags] )) && flags=($(source_flags "$1"))
    [[ -n ${flags[(r)-w]} ]] && werror=()

    case $1 in
        *.cpp) clang++ $ARCHS $MIN -O2 -std=c++14 $WARNFLAGS $werror $flags $DEFS $INCLUDES -c "$1" -o "$2" ;;
        *.m)   clang $ARCHS $MIN -O2 -std=gnu11 -fobjc-arc $WARNFLAGS $werror $flags $DEFS $INCLUDES -c "$1" -o "$2" ;;
        *)     clang $ARCHS $MIN -O2 -std=gnu11 $WARNFLAGS $werror $flags $DEFS $INCLUDES -c "$1" -o "$2" ;;
    esac
}

# The lists are this file's to work out for each product that makes more than one plug-in - notes §6
compile_sources() {
    local src

    print "$PLUGIN_NAME $VERSION_STRING - $FORMATS (${(j: + :)${(@)ARCHS:#-arch}})"
    # glfw for its headers only: SynthLib's key and mouse constants come from them
    INCLUDES=(-I"$HERE/src" -I"$HERE/plugin" ${${(u)SOURCES:h}/#/-I} $MORE_INCLUDES -I"$SL/src" -I"$SL/audio" -I"$SL/plugin"
              -I"$SL/ThirdParty/glfw/include" -I"$SL/ThirdParty/freetype/include")
    OBJECTS=()
    for src in $SOURCES; do
        OBJECTS+=("$OBJDIR/$PLUGIN_NAME-${${src:t}%.*}.o")
        compile "$src" "$OBJECTS[-1]"
    done
}

# --- Bundles ---------------------------------------------------------------------------------------------------------

print_permission_fix() {    # notes §5: a macOS upgrade resets Components to root:wheel 755
    print -u2 "         to fix, run once:  sudo chgrp admin '$1' && sudo chmod g+w '$1'"
    print -u2 "         then run ./do-plugin again"
}

install_bundle() {    # <bundle> <folder> <the per-user folder>
    local name="${1:t}"

    (( INSTALL )) || return 0

    if [[ ! -d $2 ]]; then
        print -u2 "warning: $2 does not exist - not installing $name"
        return 0
    fi

    if [[ ! -w $2 ]]; then    # checked before the rm, which would leave a hollow bundle: notes §5
        print -u2 "warning: $2 is not writable - not installing $name (left in $OUT_DIR)"
        print_permission_fix "$2"
        return 0
    fi

    if [[ -d "$3/$name" ]]; then
        print -u2 "warning: another copy is installed at $3/$name - your host may load that one"
    fi

    # Replaced, not copied over: cp -R onto a bundle merges, and a file dropped from the build would live on
    if ! rm -rf "$2/$name" 2>/dev/null || ! cp -R "$1" "$2/" 2>/dev/null; then
        print -u2 "warning: could not install into $2 (permission?) - $name left in $OUT_DIR"
        print_permission_fix "$2"
        return 0
    fi
    xattr -dr com.apple.quarantine "$2/$name" 2>/dev/null || true
    print "    installed: $2/$name"
    INSTALLED+=("$2/$name")
}

plist() {    # <bundle id> <the rest of the dictionary> [package type]
    cat <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>$PLUGIN_NAME</string>
    <key>CFBundleIdentifier</key><string>$1</string>
    <key>CFBundleName</key><string>$PLUGIN_NAME</string>
    <key>CFBundlePackageType</key><string>${3:-BNDL}</string>
    <key>CFBundleSignature</key><string>????</string>
    <key>CFBundleShortVersionString</key><string>$BUNDLE_VERSION</string>
    <key>CFBundleVersion</key><string>$BUNDLE_VERSION</string>
    <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
    <key>LSMinimumSystemVersion</key><string>12.0</string>
$2</dict>
</plist>
PLIST
}

au_components() {    # the array by which macOS finds an Audio Unit at all: it reads the plist, not the binary
    local each at

    print "    <key>AudioComponents</key>\n    <array>"
    for each in "$AU_TYPE|$AU_SUBTYPE|$AU_NAME|$AU_DESCRIPTION" $MORE_AUDIO_UNITS; do
        at=("${(@s:|:)each}")
        print "        <dict>
            <key>name</key><string>$at[3]</string>
            <key>description</key><string>$at[4]</string>
            <key>factoryFunction</key><string>SynthLibAUFactory</string>
            <key>type</key><string>$at[1]</string>
            <key>subtype</key><string>$at[2]</string>
            <key>manufacturer</key><string>$AU_MANUFACTURER</string>
            <key>version</key><integer>$AU_VERSION</integer>
            <key>sandboxSafe</key><$AU_SANDBOX_SAFE/>
        </dict>"
    done
    print "    </array>\n "
}

bundle() {    # <bundle> <entry point> <bundle id> <more of its plist> <install folder> <per-user folder> <objects and libraries...>
    local out=$1 entry=$2 id=$3 extra=$4 system=$5 user=$6
    shift 6
    rm -rf "$out"
    mkdir -p "$out/Contents/MacOS"
    # -u: without it the archive drops the wrapper
    clang++ $ARCHS $MIN -bundle -Wl,-dead_strip -Wl,-S -Wl,-u,$entry "$@" -o "$out/Contents/MacOS/$PLUGIN_NAME"
    plist "$id" "${extra% }" > "$out/Contents/Info.plist"
    printf 'BNDL????' > "$out/Contents/PkgInfo"
    (( $+functions[fill_bundle] )) && fill_bundle "$out"
    codesign --force --sign - "$out" 2>/dev/null || print -u2 "warning: ad-hoc signing failed for $out"
    BUILT+=("$out")
    install_bundle "$out" "$system" "$user"
}

build_vst3() {
    print "==> VST3"
    bundle "$OUT_DIR/$PLUGIN_NAME.vst3" _GetPluginFactory "$BUNDLE_ID.vst3" "" "$VST3_INSTALL_DIR" "$HOME/Library/Audio/Plug-Ins/VST3" \
           $OBJECTS $LIBS
}

build_au() {
    local factory="$OBJDIR/$PLUGIN_NAME-auViewFactory"

    print "==> Audio Unit"
    # The one class that must be compiled into the product, under a name of its own: synthlibAuViewFactory.h
    print "#import \"synthlibAuViewFactory.h\"\nSYNTHLIB_AU_VIEW_FACTORY($AU_VIEW_CLASS)" > "$factory.m"
    clang $ARCHS $MIN -O2 -std=gnu11 -fobjc-arc $WARNFLAGS $DEFS $INCLUDES -c "$factory.m" -o "$factory.o"
    bundle "$OUT_DIR/$PLUGIN_NAME.component" _SynthLibAUFactory "$BUNDLE_ID.au" "$(au_components)" "$AU_INSTALL_DIR" \
           "$HOME/Library/Audio/Plug-Ins/Components" $OBJECTS "$factory.o" $LIBS $AU_LIBS

    # A host goes on using the version the registrar last saw; killing it forces a rescan
    (( INSTALL )) && killall -9 AudioComponentRegistrar 2>/dev/null || true    # it may not be running
    return 0
}

app_icon() {    # <1024-pixel png> <.icns>
    local set="$OBJDIR/$PLUGIN_NAME.iconset" size

    mkdir -p "$set"
    for size in 16 32 128 256 512; do
        sips -z $size $size "$1" --out "$set/icon_${size}x${size}.png" >/dev/null
        sips -z $((size * 2)) $((size * 2)) "$1" --out "$set/icon_${size}x${size}@2x.png" >/dev/null
    done
    iconutil -c icns "$set" -o "$2"
}

build_app() {    # notes §7
    local out="$OUT_DIR/$PLUGIN_NAME.app" main="$OBJDIR/$PLUGIN_NAME-main" src own=() given=NULL

    print "==> Application"
    for src in $APP_SOURCES; do
        own+=("$OBJDIR/$PLUGIN_NAME-app-${${src:t}%.*}.o")
        compile "$src" "$own[-1]"
    done
    print "#include \"synthlibPluginApp.h\"" > "$main.c"
    if [[ -n $LIBRARIAN ]]; then
        print "extern const tSynthLibLibrarianDesc $LIBRARIAN;" >> "$main.c"
        given="&$LIBRARIAN"
    fi
    print "int main(void) { return synthlib_app_main($given); }" >> "$main.c"
    compile "$main.c" "$main.o"

    rm -rf "$out"
    mkdir -p "$out/Contents/MacOS" "$out/Contents/Resources"
    clang++ $ARCHS $MIN -Wl,-dead_strip -Wl,-S $OBJECTS $own "$main.o" $LIBS $AU_LIBS -framework UniformTypeIdentifiers -o "$out/Contents/MacOS/$PLUGIN_NAME"
    [[ -f $HERE/icon/AppIcon-1024.png ]] && app_icon "$HERE/icon/AppIcon-1024.png" "$out/Contents/Resources/AppIcon.icns"
    plist "$BUNDLE_ID.app" "    <key>CFBundleIconFile</key><string>AppIcon</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSPrincipalClass</key><string>NSApplication</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.music</string>
" APPL > "$out/Contents/Info.plist"
    (( $+functions[fill_bundle] )) && fill_bundle "$out"
    codesign --force --options runtime --sign - "$out" 2>/dev/null || print -u2 "warning: ad-hoc signing failed for $out"
    BUILT+=("$out")

    if (( INSTALL )) && pgrep -xq "$PLUGIN_NAME"; then
        print -u2 "warning: $PLUGIN_NAME is running - quit it and run ${ZSH_ARGZERO:t} app again to install the new one"
        return 0
    fi
    install_bundle "$out" "$APP_INSTALL_DIR" "$HOME/Applications"

    if [[ "${INSTALLED[-1]}" == "$APP_INSTALL_DIR/$PLUGIN_NAME.app" ]]; then    # one copy, or macOS may open the other
        rm -rf "$out"
        BUILT[-1]="${INSTALLED[-1]}"
    fi
}

BUILT=()
INSTALLED=()
mkdir -p "$OUT_DIR"

(( ${#CHOSEN} )) || CHOSEN=(${PLUGINS:-$PLUGIN_NAME})
for plugin in $CHOSEN; do    # notes §6
    (( $+functions[select_plugin] )) && select_plugin "$plugin"
    compile_sources
    for format in $FORMATS; do
        [[ $format == app && $APP != (1|$plugin) ]] || build_$format
    done
done

print ""

for bundle in $BUILT; do
    print "Built: $bundle  ($(lipo -archs "$bundle/Contents/MacOS/${${bundle:t}:r}"))"
done

if (( ${#INSTALLED} > 0 )); then
    print "Installed ${#INSTALLED} of ${#BUILT}; a host picks the plug-ins up on its next scan."
elif (( INSTALL )); then
    print "NOTHING WAS INSTALLED - see the warnings above."
else
    print "Not installed."
fi

print "\nLogging is OFF until the gate file exists:"
print "    touch /tmp/$LOG_NAME-log     # then reload the plug-in in the host"
print "    tail -f /tmp/$LOG_NAME.log"
