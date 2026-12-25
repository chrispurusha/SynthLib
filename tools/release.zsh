# release.zsh - what every product's do-release, do-release-windows, do-release-linux and do-release-mpc share: the version,
# the staging folder, the builds, the checks on what was built, and the .dmg, .zip or .tar.gz. Sourced, not run.
# SynthLib/Docs/code-notes/release.zsh.md says how a product uses it; the platform is the script's own name.
#
#   release_begin <Name> "$@"            the version from the arguments, and the staging folder $RELEASE_DIR
#   release_mac_app <Name>               the Xcode project's universal Release build, checked and signed
#   release_mac_plugins <folder>...      ./do-plugin, each bundle checked, and the application of one that has it
#   release_windows_exe <x64|arm64> <file>    a program tools/do-windows built, checked, into that folder
#   release_linux_app <folder> <file>...      tools/do-linux-app, both architectures
#   release_linux_plugins <folder>...    tools/do-linux-plugin, both architectures in each bundle
#   release_plugin_licences              FreeType's and the VST3 SDK's
#   release_read_me [file]               "Read Me First.txt", from the file or standard input
#   release_pack [what it contains]      the .dmg, .zip or .tar.gz in $DIST
#   release_others <PREFIX> <platform>...     the same release for the others, and what to do about the tag
#
# Between them a product adds its own files to $RELEASE_DIR. Sets VERSION (V1.2.0), VERSION_CLEAN (1.2.0), NEW_TAG,
# VOLUME (the .dmg's name when mounted) and SYNTHLIB_COMMIT.

RELEASE_TOOLS=${${(%):-%x}:A:h}
RELEASE_PLATFORM=${${${ZSH_ARGZERO:t}#do-release}#-}
: ${RELEASE_PLATFORM:=mac}

STAGE=""
trap '[[ -z $STAGE ]] || rm -rf "$STAGE"' EXIT    # here, not in a function: zsh runs a function's EXIT trap when it returns

release_error() { print -u2 "error: $1"; exit 1; }

# --- The version - notes §1 -------------------------------------------------------------------------------------------

release_begin() {
    local bump=$2 latest major minor patch beta me=./${ZSH_ARGZERO:t}
    latest=$(git tag --list --sort=-v:refname 'V*' 2>/dev/null | head -1)
    NEW_TAG=""

    case $bump in
        major|minor|patch|beta|final)
            [[ -n $latest ]] || release_error "no existing V* tag to bump from; give a version: $me 0.1.0-beta.1"
            [[ $latest =~ '^[Vv]([0-9]+)\.([0-9]+)\.([0-9]+)(-beta\.([0-9]+))?$' ]] \
                || release_error "newest tag '$latest' is not V<n>.<n>.<n>[-beta.<n>]; give a version instead."
            major=$match[1]; minor=$match[2]; patch=$match[3]; beta=$match[5]

            case $bump in
                major) major=$(( major + 1 )); minor=0; patch=0; beta=${beta:+1} ;;
                minor) minor=$(( minor + 1 )); patch=0; beta=${beta:+1} ;;
                patch) patch=$(( patch + 1 )); beta=${beta:+1} ;;
                beta)  [[ -n $beta ]] || release_error "'$latest' is finished, so it has no -beta.n to bump. Use patch, minor or major, or
       start a beta series with its first version, such as $major.$minor.$(( patch + 1 ))-beta.1."
                       beta=$(( beta + 1 )) ;;
                final) beta="" ;;
            esac
            VERSION="V$major.$minor.$patch${beta:+-beta.$beta}"
            git rev-parse -q --verify "refs/tags/$VERSION" >/dev/null && release_error "tag $VERSION already exists."
            print "==> version $VERSION ($bump bump from $latest)" ;;

        "")
            [[ -n $latest ]] || release_error "no git tag found and no version given; try: $me 0.1.0-beta.1"
            VERSION=$latest
            print "==> version $VERSION (reusing newest tag)"
            [[ -z $(git rev-list "$latest"..HEAD 2>/dev/null) ]] \
                || print -u2 "    WARNING: HEAD is ahead of $latest, so this holds code that is not in that tag. Did you mean $me patch?" ;;

        *)
            [[ $bump =~ '^[Vv]?[0-9]+\.' ]] || release_error "'$bump' is not a bump keyword (major minor patch beta final) or a version."
            VERSION="V${bump#[Vv]}"
            print "==> version $VERSION (specified)" ;;
    esac

    git rev-parse -q --verify "refs/tags/$VERSION" >/dev/null || NEW_TAG=$VERSION
    [[ -z $(git status --porcelain 2>/dev/null) ]] || print -u2 "    WARNING: working tree has uncommitted changes"
    release_stage "$1" "${VERSION#[Vv]}" "$3"
}

# Private code, or a name only private work uses, must not go out with a public product - notes §6. RELEASE_PRIVATE=1: this
# one is private itself
release_check_private() {
    [[ -z $RELEASE_PRIVATE ]] || return 0
    local words=${SYNTHLIB_PRIVATE_WORDS:-$HOME/.config/synthlib/private-words} folder found ask
    ask=(-e '^(//|#) PRIVATE(,| for now)')

    [[ -f $words ]] && ask+=(-f "$words")
    for folder in "$PWD" $RELEASE_TOOLS/..; do
        found=$(git -C "$folder" grep -nIE $ask 2>/dev/null | cut -c1-160) || true
        [[ -z $found ]] || release_error "private code or names in ${folder:A:t}:\n$found"
    done
}

release_stage() {    # <Name> <version> [folder]: the rest of release_begin, for a product with a version rule of its own
    release_check_private
    PRODUCT=$1
    VERSION_CLEAN=$2
    : ${VERSION:=$2}
    DIST=${${3:-$HOME/Desktop}:a}
    VOLUME="${PRODUCT[1,15]} $VERSION_CLEAN"    # hdiutil's HFS+ allows 27 characters
    SYNTHLIB_COMMIT=$(git -C $RELEASE_TOOLS describe --always --dirty --abbrev=12)
    print "==> SynthLib $SYNTHLIB_COMMIT"
    ARCHIVE="$PRODUCT-$VERSION_CLEAN${${RELEASE_PLATFORM:#mac}:+-$RELEASE_PLATFORM}"
    # Never a folder a host scans, nor the working build/: a second bundle of the same name could be the one it loads
    STAGE=$(mktemp -d)
    RELEASE_DIR="$STAGE/$ARCHIVE"
    mkdir -p "$RELEASE_DIR"
}

release_build() {    # a command, its output shown only if it fails
    "$@" > "$STAGE/build.log" 2>&1 && return
    tail -25 "$STAGE/build.log" >&2
    release_error "${1:t} failed (log above)."
}

release_has_version() {    # <binary> [text]: or its About box, or the host, would say something else
    /usr/bin/grep -q -a -F -- "${2:-$VERSION_CLEAN}" "$1" || release_error "${2:-$VERSION_CLEAN} is not in $1"
}

# --- The Mac ----------------------------------------------------------------------------------------------------------

release_check_bundle() {    # <bundle>: universal, signed, and the version in its plist and its binary
    local plist="$1/Contents/Info.plist" binary archs shown
    binary="$1/Contents/MacOS/$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$plist")"
    archs=$(lipo -archs "$binary" 2>/dev/null)
    shown=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$plist" 2>/dev/null)
    [[ $archs == *arm64* && $archs == *x86_64* ]] || release_error "${1:t} is not universal, got '$archs'"
    [[ $shown == $VERSION_CLEAN ]] || release_error "${1:t}'s Info.plist says '$shown', expected '$VERSION_CLEAN'"
    release_has_version "$binary"
    codesign --verify --strict "$1"
    print "    ${1:t} ($archs)"
}

# A build from nothing, in a folder of its own, so nothing is left in it from Xcode's Debug builds. A product's fill_app
# <app> adds files before the signature seals them.
release_mac_app() {
    local app="$STAGE/xcode/Build/Products/Release/$1.app"
    print "==> $1.app, clean universal Release build"
    release_build xcodebuild -project "$1.xcodeproj" -scheme "$1" -configuration Release -derivedDataPath "$STAGE/xcode" \
        ARCHS="arm64 x86_64" ONLY_ACTIVE_ARCH=NO CODE_SIGN_IDENTITY="-" CODE_SIGN_STYLE=Manual DEVELOPMENT_TEAM="" \
        MARKETING_VERSION="$VERSION_CLEAN" \
        GCC_PREPROCESSOR_DEFINITIONS='$(inherited) SYNTHLIB_RELEASE_BUILD=1 SYNTHLIB_VERSION_STRING=\"'"$VERSION"'\"' clean build
    [[ -d $app ]] || release_error "the build succeeded but there is no $1.app"
    (( ! $+functions[fill_app] )) || fill_app "$app"
    xattr -cr "$app"
    codesign --force --options runtime --sign - "$app" 2>/dev/null
    release_check_bundle "$app"
    cp -R "$app" "$RELEASE_DIR/"
    ln -s /Applications "$RELEASE_DIR/Applications"
}

release_mac_plugins() {    # BUNDLES lists what was built, applications too. $VST3_DIR and $AU_DIR, if set, put them elsewhere
    local folder prefix out b
    BUNDLES=()

    for folder in ${@:A}; do
        print "==> ${folder:t}'s plug-ins"
        prefix=$(DO_PLUGIN_READ=1; source $folder/do-plugin; print -r -- $PREFIX)
        out="$STAGE/plugins/${folder:t}"
        # --no-install: a release must not disturb what is installed for testing
        release_build env "${prefix}_VERSION=$VERSION_CLEAN" "${prefix}_PLUGIN_OUT_DIR=$out" SYNTHLIB_RELEASE_BUILD=1 \
            $folder/do-plugin --no-install all
        for b in "$out"/*.vst3(N) "$out"/*.component(N) "$out"/*.app(N); do
            release_check_bundle "$b"
            BUNDLES+=("${b:t}")
            case $b in
                *.vst3)      cp -R "$b" "${VST3_DIR:-$RELEASE_DIR}/" ;;
                *.component) cp -R "$b" "${AU_DIR:-$RELEASE_DIR}/" ;;
                *)           cp -R "$b" "$RELEASE_DIR/"
                             [[ -L $RELEASE_DIR/Applications ]] || ln -s /Applications "$RELEASE_DIR/Applications" ;;
            esac
        done
        [[ -n $(print "$out"/*.vst3(N)) && -n $(print "$out"/*.component(N)) ]] \
            || release_error "${folder:t} did not build both formats, and a release ships both"
    done
}

# --- Windows ----------------------------------------------------------------------------------------------------------

release_windows_exe() {
    local tools=${LLVM_MINGW:-$HOME/Developer/llvm-mingw}/bin subsystem
    subsystem=$($tools/llvm-objdump -p "$2" | awk '/^Subsystem/ {print $2}')
    [[ $subsystem == 00000002 ]] || release_error "$2 would open a console window (subsystem $subsystem)"
    release_has_version "$2" "$VERSION"
    mkdir -p "$RELEASE_DIR/$1"
    cp "$2" "$RELEASE_DIR/$1/"
}

# --- Linux ------------------------------------------------------------------------------------------------------------

release_check_linux() {    # <file> <architecture> [version text]: the right machine, or it will not start
    local machine=$(file -b $1) expected='x86-64'
    [[ $2 == aarch64 ]] && expected='ARM aarch64'
    [[ $machine == *"ELF 64-bit"*"$expected"* ]] || release_error "$1 is not a $2 Linux build ($machine)"
    release_has_version "$1" "$3"
}

release_linux_app() {
    local folder=${1:A} arch file; shift
    print "==> ${folder:t} for Linux (x86_64 + aarch64)"
    for arch in x86_64 aarch64; do rm -f $folder/build-linux-$arch/$1; done    # never an older one
    LINUX_VERSION=$VERSION SYNTHLIB_RELEASE_BUILD=1 release_build $RELEASE_TOOLS/do-linux-app $folder

    for arch in x86_64 aarch64; do
        release_check_linux $folder/build-linux-$arch/$1 $arch "$VERSION"
        mkdir -p "$RELEASE_DIR/$arch"
        for file in "$@"; do cp -Rp $folder/build-linux-$arch/$file "$RELEASE_DIR/$arch/"; done
    done
}

release_linux_plugins() {    # $PLUGIN_VERSION_TEXT: the version they show, where it is not VERSION_CLEAN
    local folders=(${@:A}) f bundle arch text=${PLUGIN_VERSION_TEXT:-$VERSION_CLEAN}
    print "==> plug-ins for Linux (x86_64 + aarch64): ${(j:, :)${folders:t}}"
    LINUX_VERSION=$text SYNTHLIB_RELEASE_BUILD=1 release_build $RELEASE_TOOLS/do-linux-plugin $folders

    for f in $folders; do
        bundle=$f/build/linux/${f:t}.vst3
        for arch in x86_64 aarch64; do release_check_linux $bundle/Contents/$arch-linux/${f:t}.so $arch "$text"; done
        cp -Rp $bundle "$RELEASE_DIR/"
    done
}

# --- What travels with it, and packing it -----------------------------------------------------------------------------

release_licence() {    # <file> <name in Licences>
    [[ -f $1 ]] || release_error "$1 is missing - a release must carry it (THIRD_PARTY.md)."
    mkdir -p "$RELEASE_DIR/Licences"
    cp "$1" "$RELEASE_DIR/Licences/$2"
}

release_plugin_licences() {    # FreeType is linked in, its credit mandatory; the VST3 SDK's notice travels with a plug-in
    release_licence $RELEASE_TOOLS/../ThirdParty/freetype/docs/FTL.TXT "FreeType FTL.txt"
    release_licence ${VST3_SDK:-$HOME/Documents/vst3sdk}/LICENSE.txt "VST3 SDK LICENSE.txt"
}

release_read_me() {    # the product's own text, and under it the build
    typeset -A for=(mac "" windows " for Windows" linux " for Linux" mpc " for the MPC")
    local lines=(cat)
    [[ $RELEASE_PLATFORM == (windows|mpc) ]] && lines=(sed $'s/$/\r/')    # CRLF, for Notepad on an older Windows
    { cat "$@"; print "\n$PRODUCT $VERSION_CLEAN$for[$RELEASE_PLATFORM], built with SynthLib $SYNTHLIB_COMMIT"; } \
        | $lines > "$RELEASE_DIR/Read Me First.txt"
}

release_contents() {    # the plug-ins and the programs a Linux release holds, one a line
    print -l $RELEASE_DIR/*.vst3(N:t) $RELEASE_DIR/x86_64/*(N.x:t)
}

release_pack() {
    local out="$DIST/$ARCHIVE" note
    mkdir -p "$DIST"

    case $RELEASE_PLATFORM in
        mac)
            out+=.dmg
            rm -f "$out"
            # macOS 27 deprecates `hdiutil create`; what replaces it makes an APFS volume, read by macOS 10.13 and later
            if diskutil image create from -h >/dev/null 2>&1; then
                diskutil image create from --format UDZO --volumeName "$VOLUME" "$RELEASE_DIR" "$out" >/dev/null
            else
                hdiutil create -volname "$VOLUME" -srcfolder "$RELEASE_DIR" -fs HFS+ -format UDZO -ov "$out" >/dev/null
            fi
            note="signature: ad-hoc, NOT notarized - users must clear quarantine" ;;
        linux)    # a .zip can lose a program's executable bit. Linux owners, not this Mac's; no AppleDouble files
            out+=.tar.gz
            rm -f "$out"
            local files=($RELEASE_DIR/*(N:t))
            release_contents > "$RELEASE_DIR/Contents.txt"    # first in the archive: notes §7
            ( cd "$STAGE" && COPYFILE_DISABLE=1 tar --uid 0 --gid 0 --uname root --gname root --no-xattrs --exclude '.DS_Store' \
                -czf "$out" "$ARCHIVE/Contents.txt" $ARCHIVE/${^files:#Contents.txt} )
            note="needs: glibc 2.31 or later, X11 (or XWayland), libGL, libasound" ;;
        *)    # no enclosing folder: Extract All makes one
            out+=.zip
            rm -f "$out"
            ( cd "$RELEASE_DIR" && zip -qrX "$out" . -x '*.DS_Store' )
            [[ $RELEASE_PLATFORM == windows ]] && note="signature: none - SmartScreen warns on a program's first run" ;;
    esac
    print "\ndone: $out ($(du -h "$out" | cut -f1))"
    print "contents: ${1:-${(j:, :)${(@f)$(ls "$RELEASE_DIR")}}}"
    [[ -z $note ]] || print $note
}

release_others() {
    local prefix=$1 platform skip; shift

    for platform in "$@"; do
        skip=${prefix}_RELEASE_SKIP_${(U)platform}
        if [[ -n ${(P)skip} ]]; then
            print "$platform: NOT built ($skip was set)"
        else
            print
            RELEASE_PART=1 ./do-release-$platform "$VERSION" "$DIST"
        fi
    done
    release_tag_hint
}

release_tag_hint() {    # a release is built and checked before its tag exists, and no script makes the tag
    [[ -z $NEW_TAG || -n $RELEASE_PART ]] && return 0
    print "\n$NEW_TAG does not exist yet. Once you are happy with what was built:\n"
    print "    git tag -a $NEW_TAG -m \"$NEW_TAG\""
    print "    git push origin $NEW_TAG"
}
